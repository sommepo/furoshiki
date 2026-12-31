// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <string>
#include <vector>
#include "reader/core/engine.h"
#include "reader/core/read_lines.h"
#include "reader/core/skip_read.h"
#include "reader/desktop/reader_database.h"

using Reader::ReadLines;
using Reader::SkipRead;

namespace {
/// A game that types its lines out and takes a press to finish one and to go on to the next, with a
/// script that reports a line some frames after it is whole (or as it begins).
struct TypingGame {
    u64 frames_per_line{30}; ///< To type one out; 0: whole at once
    int late{4};             ///< The script reports a line so long after it is whole
    bool at_start{};         ///< The script reports a line as it begins instead
    bool closes{true};       ///< The script says at once that a line went
    std::size_t first_unread{100000};

    std::size_t line{};
    u64 typed{};
    u64 whole_for{};
    bool reported{};
    bool was_down{};
    SkipRead::Seen seen{0, 1, 0, true, true};

    void Frame(bool down) {
        if (down && !was_down) {
            if (typed < frames_per_line) {
                typed = frames_per_line;
            } else {
                ++line;
                typed = 0;
                whole_for = 0;
                reported = false;
                if (closes) {
                    seen.up = seen.placed = false;
                }
            }
        }
        was_down = down;
        const bool whole = typed >= frames_per_line;
        if (!reported && (at_start || (whole && whole_for >= static_cast<u64>(late)))) {
            reported = true;
            ++seen.texts;
            seen.unread += line >= first_unread ? 1 : 0;
            seen.up = seen.placed = true;
        }
        whole_for += whole ? 1 : 0;
        typed += whole ? 0 : 1;
    }
};
} // namespace

TEST_CASE("skipping stops on the first line that is new, however late the script is", "[skip_read]") {
    TypingGame game;
    game.frames_per_line = GENERATE(0, 1, 3, 7, 19, 38, 39, 40, 41, 60, 100, 200);
    game.late = GENERATE(0, 1, 4, 12, 30);
    game.at_start = GENERATE(false, true);
    game.closes = GENERATE(true, false);
    game.first_unread = 15;
    game.typed = game.frames_per_line;
    game.reported = true;
    CAPTURE(game.frames_per_line, game.late, game.at_start, game.closes);

    SkipRead skip;
    skip.Begin(1000, game.seen);
    bool press = false;
    for (u64 frame = 1001; frame < 1001 + 60 * 600; ++frame) {
        game.Frame(press);
        const SkipRead::Step step = skip.OnFrame(frame, game.seen, false);
        press = step.press;
        if (step.end) {
            CHECK(step.end == SkipRead::End::NewLine);
            CHECK_FALSE(step.press);
            CHECK(game.line == 15);
            CHECK(skip.Passed() == 15);
            // The game goes on by itself and the line stays.
            for (int after = 0; after < 600; ++after) {
                game.Frame(false);
            }
            CHECK(game.line == 15);
            return;
        }
    }
    FAIL("it never stopped");
}

TEST_CASE("skipping presses again when a line does not go", "[skip_read]") {
    const bool tells = GENERATE(true, false);
    SkipRead skip;
    skip.Begin(0, {0, 4, 0, true, true});
    CHECK(skip.OnFrame(1, {0, 4, 0, true, true}, false).press);
    if (tells) {
        CHECK_FALSE(skip.OnFrame(2, {0, 4, 0, false, false}, false).press);
    }
    const SkipRead::Seen seen{0, 5, 0, true, true};
    std::vector<u64> pressed_at;
    bool was = false;
    for (u64 frame = 100; frame < 600; ++frame) {
        const bool press = skip.OnFrame(frame, seen, false).press;
        if (press && !was) {
            pressed_at.push_back(frame);
        }
        was = press;
        if (pressed_at.size() == 3) {
            break;
        }
    }
    if (tells) {
        CHECK(pressed_at == std::vector<u64>{100, 100 + SkipRead::AgainFrames,
                                             100 + SkipRead::AgainFrames + SkipRead::AgainLaterFrames});
    } else {
        // The script does not say when a line goes, and reported this one 99 frames after the press.
        CHECK(pressed_at == std::vector<u64>{100, 100 + SkipRead::BlindFrames, 100 + 2 * SkipRead::BlindFrames});
    }
}

TEST_CASE("skipping waits for a new line's place on the screen, but not for ever", "[skip_read]") {
    SkipRead skip;
    skip.Begin(0, {0, 5, 0, true, true});
    SkipRead::Seen seen{0, 6, 1, true, false};
    CHECK_FALSE(skip.OnFrame(1, seen, false).end);
    CHECK_FALSE(skip.OnFrame(2, seen, false).press);
    SECTION("it comes") {
        seen.placed = true;
        CHECK(skip.OnFrame(3, seen, false).end == SkipRead::End::NewLine);
    }
    SECTION("it does not") {
        CHECK_FALSE(skip.OnFrame(SkipRead::PlaceFrames, seen, false).end);
        CHECK(skip.OnFrame(SkipRead::PlaceFrames + 1, seen, false).end == SkipRead::End::NewLine);
    }
    CHECK_FALSE(skip.Running());
}

TEST_CASE("skipping stops at a choice, at a button and without text", "[skip_read]") {
    SkipRead skip;
    skip.Begin(10, {2, 5, 0, true, true});
    CHECK(skip.OnFrame(11, {2, 5, 0, true, true}, false).press);
    SECTION("a choice") {
        CHECK(skip.OnFrame(12, {3, 6, 0, true, true}, false).end == SkipRead::End::Choice);
    }
    SECTION("a button of the player's") {
        CHECK(skip.OnFrame(12, {2, 5, 0, true, true}, true).end == SkipRead::End::UserInput);
    }
    SECTION("no text") {
        CHECK_FALSE(skip.OnFrame(10 + SkipRead::NoTextFrames - 1, {2, 5, 0, false, false}, false).end);
        CHECK(skip.OnFrame(10 + SkipRead::NoTextFrames, {2, 5, 0, false, false}, false).end == SkipRead::End::NoText);
    }
    CHECK_FALSE(skip.OnFrame(5000, {2, 5, 0, true, true}, false).press);
}

TEST_CASE("a very short line is read where it followed the same line before", "[skip_read]") {
    const std::string dots = "「……」";
    const std::string long_line = "今日は朝からずっと雨が降っている。";
    CHECK(ReadLines::IsShort(dots));
    CHECK(ReadLines::IsShort("「え、なに？」"));
    CHECK_FALSE(ReadLines::IsShort(long_line));
    ReadLines read;
    read.Add("only-seen");
    read.Add("a", "", long_line);
    read.Add("dots", "a", dots);
    read.Add("b", "dots", long_line);
    read.Finish();
    CHECK(read.Contains("a", "anything", long_line));
    CHECK(read.Contains("dots", "a", dots));
    CHECK_FALSE(read.Contains("dots", "b", dots)); // the same words in a place not read yet
    CHECK_FALSE(read.Contains("c", "b", long_line));
    CHECK(read.Contains("only-seen", "x", dots)); // nothing is known of the line before it
}

TEST_CASE("the lines read are the sources seen and the backlog's", "[skip_read]") {
    using ReaderApp::TextLine;
    ReaderApp::ReaderDatabase db(QStringLiteral(":memory:"));
    const QString game = QStringLiteral("TEST00001");
    const auto line = [](const char* id, const char* text, const char* channel = "dialogue") {
        TextLine made;
        made.source_id = QString::fromUtf8(id);
        made.text = QString::fromUtf8(text);
        made.channel = QString::fromUtf8(channel);
        return made;
    };
    const char* const dots = "「……」";
    db.InsertLine(game, line("a", "今日は朝からずっと雨が降っている。"), {});
    db.InsertLine(game, line("yes", "はい\nいいえ", "choice"), {});
    db.InsertLine(game, line("dots", dots), {}); // counts nothing, so it is not in `seen`
    db.InsertLine(QStringLiteral("OTHER"), line("elsewhere", "別のゲームの長い長い台詞です。"), {});
    REQUIRE_FALSE(db.MarkSeen(game, QStringLiteral("seen-only"), 1000));
    for (int i = 0; i < 2500; ++i) { // more than one stretch
        db.InsertLine(game, line(("l" + std::to_string(i)).c_str(), "これはとても長い台詞のひとつです。"), {});
        (void)db.MarkSeen(game, QStringLiteral("s%1").arg(i), 1000);
    }
    const auto read = db.LinesRead(game);
    CHECK(read->Size() == 2 + 1 + 2 * 2500);
    CHECK(read->Contains("a", "", "今日は朝からずっと雨が降っている。"));
    CHECK(read->Contains("seen-only", "", "まだ一度しか見ていない台詞です。"));
    CHECK(read->Contains("l2499", "", "これはとても長い台詞のひとつです。"));
    CHECK(read->Contains("s0", "", "これはとても長い台詞のひとつです。"));
    CHECK(read->Contains("dots", "a", dots)); // the choice between them is no line
    CHECK_FALSE(read->Contains("dots", "l3", dots));
    CHECK_FALSE(read->Contains("elsewhere", "", "別のゲームの長い長い台詞です。"));
}

TEST_CASE("the engine hands over the new line a skip stops on", "[skip_read]") {
    auto& engine = Reader::Engine::Instance();
    engine.StartDetached([](u64, std::size_t) { return std::string{}; }, "TEST00001");
    std::vector<std::string> lines;
    std::vector<bool> layouts;
    engine.SetEventCallback([&](const Reader::TextEvent& event) { lines.push_back(event.text); });
    engine.SetLayoutCallback([&](const Reader::TextLayout& layout) { layouts.push_back(!layout.closed); });
    REQUIRE(engine.LoadProfile("test.lua", ""));
    std::string out;
    const auto run = [&](const std::string& code) { REQUIRE(engine.Execute(code, out)); };
    run("reader.emit{text='いち', id='1', window='w'} reader.layout('w', {glyphs={{0,0,1,1}}})");
    REQUIRE(lines.size() == 1);

    auto read = std::make_shared<ReadLines>();
    for (const char* id : {"1", "2"}) {
        read->Add(id);
    }
    read->Finish();
    engine.SkipFrom(read);
    CHECK(engine.Skipped().up);
    run("reader.layout('w', nil)");
    CHECK_FALSE(engine.Skipped().up);
    run("reader.emit{text='に', id='2', window='w'} reader.layout('w', {glyphs={{0,0,1,1}}})");
    CHECK(engine.Skipped().unread == 0);
    CHECK(engine.Skipped().up);
    run("reader.layout('w', nil) reader.emit{text='さん', id='3', window='w'}");
    CHECK(engine.Skipped().unread == 1);
    CHECK_FALSE(engine.Skipped().placed);
    CHECK(lines.size() == 1); // what was passed is not handed over
    SECTION("with its place") {
        run("reader.layout('w', {glyphs={{0,0,1,1},{1,0,1,1}}})");
        CHECK(engine.Skipped().placed);
        engine.EndSkip(true);
        CHECK(lines == std::vector<std::string>{"いち", "さん"});
        CHECK(layouts.back());
    }
    SECTION("before its place is known") {
        engine.EndSkip(true);
        CHECK(lines == std::vector<std::string>{"いち", "さん"});
        run("reader.layout('w', {glyphs={{0,0,1,1},{1,0,1,1}}})");
        CHECK(layouts.back());
    }
    engine.SetEventCallback({});
    engine.SetLayoutCallback({});
    engine.StopDetached();
}

TEST_CASE("a short line that a skip stopped on is passed by the next one", "[skip_read]") {
    auto& engine = Reader::Engine::Instance();
    engine.StartDetached([](u64, std::size_t) { return std::string{}; }, "TEST00001");
    REQUIRE(engine.LoadProfile("test.lua", ""));
    std::string out;
    const auto run = [&](const std::string& code) { REQUIRE(engine.Execute(code, out)); };
    const auto skip = [&] {
        auto read = std::make_shared<ReadLines>();
        read->Add("1");
        read->Add("2");
        read->Add("はい", "elsewhere", "はい");
        read->Finish();
        run("reader.emit{text='いち', id='1', window='w'}");
        engine.SkipFrom(read);
        run("reader.emit{text='に', id='2', window='w'} reader.emit{text='はい', id='はい', window='w'}");
        const u64 unread = engine.Skipped().unread;
        engine.EndSkip(true);
        return unread;
    };
    CHECK(skip() == 1);
    CHECK(skip() == 0);
    engine.StopDetached();
}

TEST_CASE("the line that a skip stops on says which answer came before it", "[skip_read]") {
    auto& engine = Reader::Engine::Instance();
    engine.StartDetached([](u64, std::size_t) { return std::string{}; }, "TEST00001");
    std::vector<Reader::TextEvent> events;
    engine.SetEventCallback([&](const Reader::TextEvent& event) { events.push_back(event); });
    REQUIRE(engine.LoadProfile("test.lua", ""));
    std::string out;
    const auto run = [&](const std::string& code) { REQUIRE(engine.Execute(code, out)); };
    run("reader.emit{text='はい\\nいいえ', id='c', window='c', channel='choice'} reader.layout('c', {glyphs={{0,0,1,1}}})");
    REQUIRE(events.size() == 1);
    CHECK_FALSE(events[0].answered);
    run("reader.layout('c', nil)");

    auto read = std::make_shared<ReadLines>();
    read->Add("1");
    read->Finish();
    engine.SkipFrom(read);
    run("reader.emit{text='いち', id='1', window='w'} reader.emit{text='に', id='2', window='w'}");
    engine.EndSkip(true);
    REQUIRE(events.size() == 2);
    CHECK(events[1].text == "に");
    CHECK(events[1].answered); // -1: the script tells no cursor
    run("reader.emit{text='さん', id='3', window='w'}");
    REQUIRE(events.size() == 3);
    CHECK_FALSE(events[2].answered);
    engine.SetEventCallback({});
    engine.StopDetached();
}
