// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The program's side of cores/reader_core.h, with the made-up console of cores/test: a core is
// found, loaded and checked; its console becomes the reader's; its game runs on its thread and
// a profile reads it, from its frame callback and from a hook with the core's registers.

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <quazip.h>
#include <quazipfile.h>
#include <quazipnewinfo.h>
#include <QHash>
#include <QSet>
#include <QUrl>
#include "controller_map.h"
#include "downloads.h"
#include "saved_pages.h"
#include "core_json.h"
#include "core_library.h"
#include "core_manifest.h"
#include "core_store.h"
#include "unpack.h"
#include "core_shelf.h"
#include "ed25519.h"
#include "pad_names.h"
#include "pad_shortcuts.h"
#include "core_session.h"
#include "game_id.h"
#include "kirikiri.h"
#include "catsystem2.h"
#include "siglus.h"
#include "nscripter.h"
#include "saves/saves_index.h"
#include "scene_store.h"
#include "reader/core/audio_tap.h"
#include "reader/core/console.h"
#include "reader/core/engine.h"
#include "reader/core/recording.h"
#include "reader/core/recording_run.h"
#include "libretro/save_watch.h"
#include "../../azahar/src/reader_core_library/old_saves.h"
#include "../../cores/disc_list.h"
#include "reader/core/registers.h"
#include "reader/desktop/catalog.h"
#include "reader/desktop/screen_text.h"
#include "reader/qt/reader_pad.h"

namespace {

int failures = 0;
#define CHECK(what)                                                                     \
    do {                                                                                \
        if (!(what)) {                                                                  \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #what);              \
            ++failures;                                                                 \
        }                                                                               \
    } while (false)

const char* const Profile = R"(-- the made-up console's game
local seen = ""
reader.on_frame(function()
    local line = mem.cstr(0x1000, 64)
    if line ~= "" and line ~= seen then
        seen = line
        reader.emit{text = line, window = "main"}
    end
end)
local ok, why = pcall(reader.hook, 0x2002, function() end)
reader.emit{text = "unaligned: " .. tostring(why), channel = "check"}
local once = false
reader.hook(0x2000, function(cpu)
    if once then return end
    once = true
    reader.emit{text = mem.cstr(cpu.w1, 64), channel = "hooked",
                speaker = string.format("%X %X %g %X %s", cpu.a0, cpu.w1, cpu.f0, cpu.pc, tostring(cpu.zz))}
end)
)";

struct Seen {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<Reader::TextEvent> events;

    bool WaitFor(std::size_t count) {
        std::unique_lock lock{mutex};
        return changed.wait_for(lock, std::chrono::seconds(5), [&] { return events.size() >= count; });
    }
};

/// What the core told, in order, from whatever thread it told it on.
struct Told {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<std::string> what;
    void Add(std::string line) {
        std::scoped_lock lock{mutex};
        what.push_back(std::move(line));
        changed.notify_all();
    }
    bool WaitFor(const std::string& line) {
        std::unique_lock lock{mutex};
        return changed.wait_for(lock, std::chrono::seconds(5), [&] {
            return std::find(what.begin(), what.end(), line) != what.end();
        });
    }
    std::ptrdiff_t Index(const std::string& line) {
        std::scoped_lock lock{mutex};
        const auto at = std::find(what.begin(), what.end(), line);
        return at == what.end() ? -1 : at - what.begin();
    }
};

std::string MemoryText(uint64_t address) {
    const std::string bytes = Reader::Engine::Instance().ReadMemory(address, 256);
    return bytes.substr(0, bytes.find('\0'));
}

} // namespace

/// Reading with a controller: the walk from word to word (ReaderApp::WordWalk, screen_text.h).
void TestWordWalk() {
    using namespace ReaderApp::WordWalk;
    const QString text = QStringLiteral("彼女は「死ぬほど疲れた」と\n言った。𠮷x");
    QList<Span> spans;
    for (const QString& word : {QStringLiteral("彼女"), QStringLiteral("は"), QStringLiteral("死ぬほど"), QStringLiteral("疲れた"),
                                QStringLiteral("と"), QStringLiteral("言った"), QStringLiteral("𠮷"), QStringLiteral("x")}) {
        const int first = static_cast<int>(text.indexOf(word, spans.isEmpty() ? 0 : spans.last().last + 1));
        spans.append({first, first + static_cast<int>(word.size()) - 1});
    }
    const auto said = [&](const Span& span) { return text.mid(span.first, span.last - span.first + 1); };

    // Shorter and longer at its end: a character at a time, never empty, on over a line break
    // (a word may wrap onto the next row), not past the text or the longest stretch looked for.
    const Span tired = spans.at(3); // 疲れた
    CHECK(said(Resized(text, tired, -1, 20)) == QStringLiteral("疲れ"));
    CHECK(said(Resized(text, Resized(text, tired, -1, 20), -1, 20)) == QStringLiteral("疲"));
    CHECK(Resized(text, Span{tired.first, tired.first}, -1, 20) == (Span{tired.first, tired.first}));
    CHECK(said(Resized(text, tired, 1, 20)) == QStringLiteral("疲れた」"));
    CHECK(Resized(text, tired, 1, 3) == tired);
    CHECK(said(Resized(text, spans.at(4), 1, 20)) == QStringLiteral("と\n言")); // past the line break
    CHECK(Resized(text, spans.at(7), 1, 20) == spans.at(7)); // the text's end
    const Span pair = spans.at(6);                            // 𠮷: two units
    CHECK(pair.last == pair.first + 1 && Resized(text, pair, -1, 20) == pair);
    CHECK(said(Resized(text, Span{pair.first - 1, pair.last}, -1, 20)) == QStringLiteral("。"));
    CHECK(said(Resized(text, Span{pair.first - 1, pair.first - 1}, 1, 20)) == QStringLiteral("。𠮷"));

    // Two rows of text and a name plate above them, in a picture:
    //   [plate]
    //   [w0][w1 ][w2    ][w3]
    //   [w4 ][w5][w6: not drawn yet]
    QList<Word> placed{
        {0, {0, 1}, QRectF(100, 100, 40, 20), false},  {0, {2, 2}, QRectF(140, 100, 20, 20), false},
        {0, {3, 6}, QRectF(160, 100, 80, 20), true},   {0, {7, 9}, QRectF(240, 100, 60, 20), false},
        {0, {10, 11}, QRectF(100, 130, 40, 20), true}, {0, {12, 14}, QRectF(140, 130, 60, 20), false},
        {0, {15, 15}, QRectF(), true},                 {1, {0, 2}, QRectF(100, 60, 60, 20), false},
    };
    CHECK(Step(placed, 0, 1) == 1 && Step(placed, 1, -1) == 0);
    CHECK(Step(placed, 0, -1) == 0);
    CHECK(Step(placed, 5, 1) == 7); // over the word not drawn, to the next text
    CHECK(Step(placed, 7, 1) == 7);
    CHECK(StepUnknown(placed, 0, 1) == 2 && StepUnknown(placed, 2, 1) == 4);
    CHECK(StepUnknown(placed, 4, 1) == 4); // the last one is not drawn
    CHECK(StepUnknown(placed, 4, -1) == 2 && StepUnknown(placed, 2, -1) == 2);
    // The line below and above, to the word nearest across.
    CHECK(Nearest(placed, 0, Way::Down) == 4);
    CHECK(Nearest(placed, 2, Way::Down) == 5);
    CHECK(Nearest(placed, 3, Way::Down) == 5); // nothing under it: the row's nearest
    CHECK(Nearest(placed, 5, Way::Up) == 2);
    CHECK(Nearest(placed, 4, Way::Down) == 4);
    CHECK(Nearest(placed, 1, Way::Up) == 7); // the name plate is the line above
    CHECK(Nearest(placed, 7, Way::Down) == 0);
    CHECK(Nearest(placed, 6, Way::Up) == 6); // from a word not drawn: nowhere
    // Text in rows: left and right are the words in order, also over the row's end.
    CHECK(Move(placed, 3, Way::Right, false) == 4 && Move(placed, 4, Way::Left, false) == 3);
    CHECK(Move(placed, 2, Way::Down, false) == 5 && Move(placed, 5, Way::Up, false) == 2);
    // A new word: not in Anki, and not passed over as common (rank 1 to the limit).
    CHECK(New(true, std::nullopt, 1000) && !New(false, std::nullopt, 1000)); // no rank: never common
    CHECK(!New(true, 1, 1000) && !New(true, 1000, 1000) && New(true, 1001, 1000));
    CHECK(New(true, 1, 0) && New(true, 500, 0));     // 0: the rule is off
    CHECK(!New(false, 5000, 1000) && !New(false, 5000, 0)); // in Anki: never new
    CHECK(New(true, 0, 1000) && New(true, -3, 1000)); // not a rank
    // Landing: the first new word, of one text or of all; else the first word.
    CHECK(Landing(placed) == 2 && Landing(placed, 0) == 2 && Landing(placed, 1) == 7);
    for (Word& word : placed) {
        word.unknown = false;
    }
    CHECK(Landing(placed) == 0 && Landing(placed, 1) == 7 && Landing({}) == -1);

    // The d-pad's own threshold: a word ranked 1 to the limit is common, in Anki or not.
    CHECK(Common(1, 500) && Common(500, 500) && !Common(501, 500));
    CHECK(!Common(std::nullopt, 500) && !Common(1, 0) && !Common(0, 500));
    // w1 and w2 common: left and right pass over them, up and down prefer the others.
    QList<Word> passing = placed;
    passing[1].common = true;
    passing[2].common = true;
    passing[5].common = true;
    CHECK(Step(passing, 0, 1) == 3 && Step(passing, 3, -1) == 0);
    CHECK(Move(passing, 0, Way::Right, false) == 3);
    CHECK(Nearest(passing, 2, Way::Down) == 4); // w5 is nearer but common
    CHECK(Nearest(passing, 4, Way::Up) == 0);   // w1 and w2 common: w0
    CHECK(Landing(passing) == 0);
    passing[0].common = true;
    CHECK(Landing(passing) == 3); // no new word: the first that is not common
    // Every word that way common: the next word all the same, never stuck.
    passing[3].common = true;
    passing[4].common = true;
    passing[6].common = true;
    passing[7].common = true;
    CHECK(Step(passing, 0, 1) == 1 && Step(passing, 5, 1) == 7 && Step(passing, 7, 1) == 7);
    CHECK(Nearest(passing, 2, Way::Down) == 5);
    CHECK(Landing(passing) == 0); // every word common: the first
    passing[2].unknown = true;
    CHECK(Landing(passing) == 2 && StepUnknown(passing, 0, 1) == 2); // a new word comes first

    // Text in columns, read down and from the right column to the left:
    //   column 2 (x 100)   column 1 (x 140)
    //   [v2]               [v0]
    //   [v3]               [v1]
    const QList<Word> columns{
        {0, {0, 1}, QRectF(140, 100, 20, 40), false}, {0, {2, 3}, QRectF(140, 140, 20, 40), false},
        {0, {4, 5}, QRectF(100, 100, 20, 40), false}, {0, {6, 8}, QRectF(100, 140, 20, 60), false},
    };
    CHECK(Move(columns, 0, Way::Down, true) == 1 && Move(columns, 1, Way::Up, true) == 0);
    CHECK(Move(columns, 1, Way::Down, true) == 2); // on to the next column's top
    CHECK(Move(columns, 1, Way::Left, true) == 3 && Move(columns, 3, Way::Right, true) == 1);
    CHECK(Move(columns, 0, Way::Left, true) == 2 && Move(columns, 0, Way::Right, true) == 0);
    QList<QRectF> down_cells;
    QList<QRectF> across_cells;
    for (int column = 0; column < 2; ++column) {
        for (int i = 0; i < 5; ++i) {
            down_cells.append(QRectF(140 - column * 40, 100 + i * 20, 20, 20));
            across_cells.append(QRectF(100 + i * 20, 100 + column * 30, 20, 20));
        }
    }
    CHECK(Vertical(down_cells) && !Vertical(across_cells) && !Vertical({}));
}

/// The setup's reading shortcuts, kept as the controller map keeps them (pad_shortcuts.h): one
/// button, a button already taken, two held together, and "Lookup mode with"'s own buttons.
void TestShortcuts() {
    using namespace Home;
    QHash<QString, QString> kept; // "console|key" to value
    ControllerMap::Store store;
    store.get = [&](const QString& key, const QString& console) { return kept.value(console + QLatin1Char('|') + key); };
    store.set = [&](const QString& key, const QString& value, const QString& console) {
        if (value.isEmpty()) {
            kept.remove(console + QLatin1Char('|') + key);
        } else {
            kept.insert(console + QLatin1Char('|') + key, value);
        }
    };
    const auto action = [](const QString& id) {
        for (const ControllerMap::Action& one : ControllerMap::Load().actions) {
            if (one.id == id) {
                return one;
            }
        }
        return ControllerMap::Action{};
    };
    const auto on = [&](const QString& id) {
        QStringList out;
        for (const ControllerMap::Binding& binding : ControllerMap::BindingsOf(store, action(id), {})) {
            out.append(binding.input);
        }
        return out;
    };
    QString start;
    const auto set_start = [&](const QString& value) { start = value; };
    // Each console's four face buttons are drawn at four places of its own controller, by the
    // marks printed there: the button that is A in a Nintendo game is the one on the right.
    for (auto it = ControllerMap::Load().pad_of.cbegin(); it != ControllerMap::Load().pad_of.cend(); ++it) {
        QSet<QString> spots;
        for (const char* const place : {"south", "east", "west", "north"}) {
            const QString id = QString::fromLatin1(place);
            spots.insert(ControllerMap::SpotOf(ControllerMap::PadOf(it.key()), id, PadNames::ConsoleFaceName(it.key(), id)));
        }
        CHECK(spots.size() == 4);
    }
    const auto spot_of_bottom = [](const char* console) {
        const QString key = QString::fromLatin1(console), south = QStringLiteral("south");
        return ControllerMap::SpotOf(ControllerMap::PadOf(key), south, PadNames::ConsoleFaceName(key, south));
    };
    CHECK(spot_of_bottom("switch") == QStringLiteral("east") && spot_of_bottom("3ds") == QStringLiteral("east"));
    CHECK(spot_of_bottom("dc") == QStringLiteral("south") && spot_of_bottom("ps2") == QStringLiteral("south"));
    // Every row of the setup is an action of the map's Shortcuts.
    for (const QString& id : PadShortcuts::Rows()) {
        CHECK(action(id).id == id);
    }
    CHECK(PadShortcuts::Assign(store, QStringLiteral("reader_backlog"), QStringLiteral("l3"), set_start));
    CHECK(on(QStringLiteral("reader_backlog")) == QStringList{QStringLiteral("l3")});
    // A button already taken: the new action has it, the old one leaves it.
    CHECK(PadShortcuts::Assign(store, QStringLiteral("reader_pause_game"), QStringLiteral("l3"), set_start));
    CHECK(on(QStringLiteral("reader_pause_game")) == QStringList{QStringLiteral("l3")});
    CHECK(on(QStringLiteral("reader_backlog")).isEmpty());
    // Two buttons held together, in either order, kept once; an action moves from a button to them.
    CHECK(PadShortcuts::Assign(store, QStringLiteral("reader_pause_game"), QStringLiteral("r3+select"), set_start));
    CHECK(on(QStringLiteral("reader_pause_game")) == QStringList{QStringLiteral("r3+select")} ||
          on(QStringLiteral("reader_pause_game")) == QStringList{QStringLiteral("select+r3")});
    const QList<ControllerMap::ChordBinding> chords = ControllerMap::Chords(store, {});
    CHECK(chords.size() == 1 && chords.value(0).action == QStringLiteral("reader_pause_game"));
    CHECK(chords.value(0).a == 107 && chords.value(0).b == 109); // R3 and Select, by the reader's numbers
    // The same chord for another action: that one has it now.
    CHECK(PadShortcuts::Assign(store, QStringLiteral("reader_backlog"), QStringLiteral("select+r3"), set_start));
    CHECK(ControllerMap::Chords(store, {}).size() == 1 && ControllerMap::Chords(store, {}).value(0).action == QStringLiteral("reader_backlog"));
    // A held action can be two buttons too: it is held while both are.
    CHECK(ControllerMap::Assign(store, action(QStringLiteral("pointer")), QStringLiteral("l3+r3"), {}));
    CHECK(on(QStringLiteral("pointer")) == QStringList{QStringLiteral("l3+r3")});
    CHECK(ControllerMap::SetCombo(store, action(QStringLiteral("pointer")), {}, {}) && on(QStringLiteral("pointer")).isEmpty());
    // Lookup mode on "Lookup mode with"'s own buttons sets that setting.
    CHECK(PadShortcuts::Assign(store, QStringLiteral("furoshiki_read"), QStringLiteral("south+select"), set_start) &&
          start == QStringLiteral("select+a"));
    CHECK(on(QStringLiteral("furoshiki_read")).isEmpty());
    CHECK(PadShortcuts::Assign(store, QStringLiteral("furoshiki_read"), QStringLiteral("l1+r3"), set_start));
    CHECK(on(QStringLiteral("furoshiki_read")).size() == 1);
    CHECK(PadShortcuts::ReadStartOf(QStringLiteral("r1+l1")) == QStringLiteral("lb+rb") &&
          PadShortcuts::ReadStartOf(QStringLiteral("l3")) == QStringLiteral("l3") && PadShortcuts::ReadStartOf(QStringLiteral("north")).isEmpty());
    // What reading already does with a button, and chords free.
    CHECK(!PadShortcuts::Conflict(QStringLiteral("east")).isEmpty() && !PadShortcuts::Conflict(QStringLiteral("up")).isEmpty());
    CHECK(PadShortcuts::Conflict(QStringLiteral("l3")).isEmpty() && PadShortcuts::Conflict(QStringLiteral("select+east")).isEmpty());
    // As reading with the d-pad has them (main_window.cpp, PollPads): west the card with audio, east "more".
    CHECK(PadShortcuts::Conflict(QStringLiteral("west")).contains(QStringLiteral("audio")) &&
          PadShortcuts::Conflict(QStringLiteral("east")).contains(QStringLiteral("more")) &&
          !PadShortcuts::Conflict(QStringLiteral("north")).contains(QStringLiteral("audio")));
}

void TestDiscList() {
    QTemporaryDir folder;
    const auto made = [&](const char* name) {
        QFile file(folder.filePath(QString::fromUtf8(name)));
        CHECK(file.open(QIODevice::WriteOnly));
        return folder.filePath(QString::fromUtf8(name)).toStdString();
    };
    const std::string first = made("物語 (Disc 1).chd"), second = made("物語 (Disc 2).chd");
    ReaderCore::DiscList discs;
    CHECK(discs.Count() == 0 && discs.File(0).empty() && discs.Find(first) == -1);
    discs.Start(first);
    // Added, not put in: the first stays disc 0, and one that is there keeps its place.
    CHECK(discs.Add(second) == 1 && discs.Add(first) == 0 && discs.Add(second) == 1);
    CHECK(discs.Add(folder.filePath(QStringLiteral("none.chd")).toStdString()) == -1 && discs.Add("") == -1);
    CHECK(discs.Count() == 2 && discs.File(0) == first && discs.File(1) == second && discs.File(2).empty() && discs.File(-1).empty());
    CHECK(discs.Find(second) == 1 && discs.Label(0) == "物語 (Disc 1)" && discs.Label(1) == "物語 (Disc 2)");
    // The next game has its own.
    discs.Start(second);
    CHECK(discs.Count() == 1 && discs.File(0) == second);
}

/// A preset combo beside a shortcut's one button (controller_map.h, SetCombo): kept with the
/// button, moved from another action, cycled through the presets, in a console's own layer.
/// The 3DS saves of an earlier version, copied into the program's folder (old_saves.h).
void TestOldSaves() {
    namespace fs = std::filesystem;
    QTemporaryDir made;
    const fs::path from = fs::u8path(made.path().toStdString()) / "old", to = fs::u8path(made.path().toStdString()) / "new" / "Azahar";
    const std::string card = "sdmc/Nintendo 3DS/0/0/", memory = "nand/data/0/";
    const auto write = [](const fs::path& file, const std::string& text) {
        fs::create_directories(file.parent_path());
        std::ofstream{file, std::ios::binary} << text;
    };
    const auto read = [](const fs::path& file) {
        std::ifstream in{file, std::ios::binary};
        return in ? std::string{std::istreambuf_iterator<char>{in}, {}} : std::string{"(none)"};
    };
    // Nothing to copy: no folder is made and no note is left.
    CHECK(ReaderCore::OldSaves::Copy(from, to).copied == 0);
    CHECK(!fs::exists(to));

    write(from / (card + "title/00040000/0000aaaa/data/00000001/save"), "a old");
    write(from / (card + "title/00040000/0000aaaa/data/00000001.metadata"), "a meta");
    write(from / (card + "title/00040000/0000aaaa/content/00000000.app"), "not a save");
    write(from / (card + "title/00040000/0000bbbb/data/00000001/save"), "b old");
    write(from / (card + "title/00040000/0000bbbb/data/00000001/only-old"), "b extra");
    write(from / (card + "title/00040000/0000cccc/data/00000001/save"), "c old");
    write(from / (card + "extdata/00000000/00000123/user/file"), "extra");
    write(from / (memory + "extdata/00048000/f000000b/user/gamecoin.dat"), "coins");
    write(from / (memory + "sysdata/00010017/00000000/config"), "config");
    write(from / "sysdata/seeddb.bin", "seeds");
    write(from / "shaders/cache.bin", "shaders");
    const auto day = fs::file_time_type::clock::now() - std::chrono::hours(48);
    fs::last_write_time(from / (card + "title/00040000/0000aaaa/data/00000001/save"), day);
    // The new folder has b's save already, and an empty folder for c's.
    write(to / (card + "title/00040000/0000bbbb/data/00000001/save"), "b new");
    fs::create_directories(to / (card + "title/00040000/0000cccc/data"));

    const auto result = ReaderCore::OldSaves::Copy(from, to);
    CHECK(result.copied == 6 && result.present == 1 && result.failed == 0);
    CHECK(read(to / (card + "title/00040000/0000aaaa/data/00000001/save")) == "a old");
    CHECK(read(to / (card + "title/00040000/0000aaaa/data/00000001.metadata")) == "a meta");
    CHECK(fs::last_write_time(to / (card + "title/00040000/0000aaaa/data/00000001/save")) ==
          fs::last_write_time(from / (card + "title/00040000/0000aaaa/data/00000001/save")));
    CHECK(!fs::exists(to / (card + "title/00040000/0000aaaa/content")));
    // The save that was here stays as it was, with none of the other's files among its own.
    CHECK(read(to / (card + "title/00040000/0000bbbb/data/00000001/save")) == "b new");
    CHECK(!fs::exists(to / (card + "title/00040000/0000bbbb/data/00000001/only-old")));
    CHECK(read(to / (card + "title/00040000/0000cccc/data/00000001/save")) == "c old");
    CHECK(read(to / (card + "extdata/00000000/00000123/user/file")) == "extra");
    CHECK(read(to / (memory + "extdata/00048000/f000000b/user/gamecoin.dat")) == "coins");
    CHECK(read(to / (memory + "sysdata/00010017/00000000/config")) == "config");
    CHECK(read(to / "sysdata/seeddb.bin") == "seeds");
    CHECK(!fs::exists(to / "shaders") && !fs::exists(to / "copying"));
    // The old folder keeps everything.
    CHECK(read(from / (card + "title/00040000/0000aaaa/data/00000001/save")) == "a old");
    CHECK(read(from / (card + "title/00040000/0000bbbb/data/00000001/save")) == "b old");
    // Done once: a save deleted here later does not come back.
    fs::remove_all(to / (card + "title/00040000/0000aaaa"));
    CHECK(ReaderCore::OldSaves::Copy(from, to).copied == 0);
    CHECK(!fs::exists(to / (card + "title/00040000/0000aaaa")));
    // A save that cannot be copied leaves nothing half done and no note, so it is tried again.
    const fs::path blocked = to.parent_path() / "blocked";
    write(blocked / (card + "title"), "a file where the folder should be");
    const auto failed = ReaderCore::OldSaves::Copy(from, blocked);
    CHECK(failed.failed == 3 && failed.copied == 4);
    CHECK(!fs::exists(blocked / "old-saves-copied.txt") && !fs::exists(blocked / "copying"));
    fs::remove(blocked / (card + "title"));
    const auto again = ReaderCore::OldSaves::Copy(from, blocked);
    CHECK(again.failed == 0 && again.copied == 3 && again.present == 4);
}

void TestCombos() {
    using namespace Home;
    QHash<QString, QString> kept; // "console|key" to value
    ControllerMap::Store store;
    store.get = [&](const QString& key, const QString& console) { return kept.value(console + QLatin1Char('|') + key); };
    store.set = [&](const QString& key, const QString& value, const QString& console) {
        if (value.isEmpty()) {
            kept.remove(console + QLatin1Char('|') + key);
        } else {
            kept.insert(console + QLatin1Char('|') + key, value);
        }
    };
    const auto action = [](const QString& id) {
        for (const ControllerMap::Action& one : ControllerMap::Load().actions) {
            if (one.id == id) {
                return one;
            }
        }
        return ControllerMap::Action{};
    };
    const QStringList presets = ControllerMap::Load().combos;
    CHECK(presets.size() == 9 && presets.first() == QStringLiteral("select+l1") && presets.contains(QStringLiteral("l3+r3")));
    // Start and Select together is the Game menu's, never a preset.
    CHECK(!presets.contains(QStringLiteral("start+select")) && !presets.contains(QStringLiteral("select+start")));
    const ControllerMap::Action backlog = action(QStringLiteral("reader_backlog"));
    const ControllerMap::Action stats = action(QStringLiteral("reader_pause_stats"));
    // The combo is kept beside the one button.
    CHECK(ControllerMap::Assign(store, backlog, QStringLiteral("l3"), {}));
    CHECK(ControllerMap::SetCombo(store, backlog, QStringLiteral("select+l2"), {}));
    QStringList inputs;
    for (const ControllerMap::Binding& binding : ControllerMap::BindingsOf(store, backlog, {})) {
        inputs.append(binding.input);
    }
    CHECK(inputs == (QStringList{QStringLiteral("l3"), QStringLiteral("select+l2")}));
    CHECK(ControllerMap::ComboOf(store, backlog, {}) == QStringLiteral("select+l2"));
    // Said in the order the presets have it, whichever order it was learnt in.
    CHECK(ControllerMap::Assign(store, stats, QStringLiteral("up+select"), {}));
    CHECK(ControllerMap::ComboOf(store, stats, {}) == QStringLiteral("select+up"));
    // Another action given the same combo takes it; the first keeps its button.
    CHECK(ControllerMap::SetCombo(store, stats, QStringLiteral("select+l2"), {}));
    CHECK(ControllerMap::ComboOf(store, backlog, {}).isEmpty() && ControllerMap::ComboOf(store, stats, {}) == QStringLiteral("select+l2"));
    CHECK(ControllerMap::Chords(store, {}).size() == 1);
    CHECK(ControllerMap::BindingsOf(store, backlog, {}).size() == 1);
    // A console's own combo over all consoles', and the chord the program acts on there.
    CHECK(ControllerMap::SetCombo(store, backlog, QStringLiteral("l3+r3"), QStringLiteral("ps2")));
    bool inherited = true;
    CHECK(ControllerMap::ComboOf(store, backlog, QStringLiteral("ps2"), &inherited) == QStringLiteral("l3+r3") && !inherited);
    CHECK(ControllerMap::ComboOf(store, stats, QStringLiteral("ps2"), &inherited) == QStringLiteral("select+l2") && inherited);
    CHECK(ControllerMap::ComboOf(store, backlog, {}).isEmpty());
    int found = 0;
    for (const ControllerMap::ChordBinding& chord : ControllerMap::Chords(store, QStringLiteral("ps2"))) {
        found += chord.action == QStringLiteral("reader_backlog") && chord.a == 106 && chord.b == 107 ? 1 : 0;
    }
    CHECK(found == 1);
    // Cycling: none, each preset in turn, none again; one learnt elsewhere goes to the first.
    QString combo;
    for (int i = 0; i < presets.size(); ++i) {
        combo = ControllerMap::NextCombo(combo);
        CHECK(combo == presets[i]);
    }
    CHECK(ControllerMap::NextCombo(combo).isEmpty());
    CHECK(ControllerMap::NextCombo(QStringLiteral("north+south")) == presets.first());
    CHECK(ControllerMap::NextCombo(QStringLiteral("l1+select")) == presets.value(1));
    // Not a combo of two numbered inputs, and none.
    CHECK(!ControllerMap::SetCombo(store, stats, QStringLiteral("select"), {}));
    CHECK(ControllerMap::SetCombo(store, stats, {}, {}) && ControllerMap::ComboOf(store, stats, {}).isEmpty());
}

// The Steam Deck's grips from its controller's state report (reader_pad.h).
void TestDeckGrips() {
    using ReaderUi::ReaderPad;
    unsigned char report[64] = {0x01, 0x00, 0x09, 0x40};
    CHECK(ReaderPad::DeckGrips(report, sizeof(report)) == 0);
    report[13] = 0x02; // L4
    CHECK(ReaderPad::DeckGrips(report, sizeof(report)) == 1);
    report[9] = 0x80; // L5
    CHECK(ReaderPad::DeckGrips(report, sizeof(report)) == 3);
    report[13] = 0x06; // L4 and R4
    report[10] = 0x01; // R5
    CHECK(ReaderPad::DeckGrips(report, sizeof(report)) == 15);
    // A, B and the d-pad (bytes 8 and 9 but L5's bit) are no grips.
    report[8] = 0xFF;
    report[9] = 0x7F;
    report[10] = 0;
    report[13] = 0;
    CHECK(ReaderPad::DeckGrips(report, sizeof(report)) == 0);
    // Another report, or one too short, is none.
    report[13] = 0x02;
    report[2] = 0x04;
    CHECK(ReaderPad::DeckGrips(report, sizeof(report)) == 0);
    report[2] = 0x09;
    CHECK(ReaderPad::DeckGrips(report, 12) == 0);
}

/// A back button given one of a console's buttons, and an action again; and what the Steam
/// Controller's bytes say of a grip, in a game or not.
void TestGripsAsGameButtons() {
    using namespace Home;
    QHash<QString, QString> kept;
    ControllerMap::Store store;
    store.get = [&](const QString& key, const QString& console) { return kept.value(console + QLatin1Char('|') + key); };
    store.set = [&](const QString& key, const QString& value, const QString& console) { kept.insert(console + QLatin1Char('|') + key, value); };
    QString grip;
    for (const ControllerMap::Input& input : ControllerMap::Load().inputs) {
        grip = input.back == 2 ? input.id : grip;
    }
    const QString psp = QStringLiteral("psp"), south = QStringLiteral("south"), on_grip = QStringLiteral("reader_back_button_2");
    CHECK(!grip.isEmpty());
    CHECK(!ControllerMap::AssignGame(store, south, grip, psp)); // a controller that never says it was let go
    CHECK(ControllerMap::GameSource(store, south, psp) == south);
    CHECK(ControllerMap::AssignGame(store, south, grip, psp, true));
    CHECK(ControllerMap::GameSource(store, south, psp) == grip && ControllerMap::Resolved(store, on_grip, psp) == QStringLiteral("none"));
    CHECK(ControllerMap::GameSource(store, south, {}) == south); // that console's only
    // An action put on the grip: the game's button is on its own again.
    for (const ControllerMap::Action& action : ControllerMap::Load().actions) {
        if (action.id == QStringLiteral("reader_backlog")) {
            CHECK(ControllerMap::Assign(store, action, grip, psp));
        }
    }
    CHECK(ControllerMap::GameSource(store, south, psp) == south && ControllerMap::Resolved(store, on_grip, psp) == QStringLiteral("reader_backlog"));
    // Several learnt at once.
    ControllerMap::SetGame(store, {{QStringLiteral("east"), grip}}, psp);
    CHECK(ControllerMap::GameSource(store, QStringLiteral("east"), psp) == grip && ControllerMap::Resolved(store, on_grip, psp) == QStringLiteral("none"));
}

/// The address that reading logs are opened at: the list, its files and nothing else.
void TestSavedPages() {
    using namespace Home;
    QTemporaryDir outer;
    const QString folder = outer.filePath(QStringLiteral("Reading logs"));
    const auto write = [](const QString& path, const QByteArray& text) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
    };
    const QString first = SaveIn(folder, QStringLiteral("雪 & 花"), {{QStringLiteral(".html"), "<p>one"}});
    const QString second = SaveIn(folder, QStringLiteral("雪 & 花"), {{QStringLiteral(".html"), "<p>two"}});
    CHECK(QFileInfo(first).fileName() == QStringLiteral("雪 & 花.html") && QFileInfo(second).fileName() == QStringLiteral("雪 & 花 (2).html"));
    CHECK(write(outer.filePath(QStringLiteral("secret.html")), "secret") && write(folder + QStringLiteral("/notes.txt"), "secret"));
    const SavedPages::Colours colours{QStringLiteral("#111111"), QStringLiteral("#eeeeee"), QStringLiteral("#888888"), QStringLiteral("#ffaa00")};
    const auto ask = [&](const QByteArray& path, const QByteArray& host = "127.0.0.1:4000", const QByteArray& method = "GET") {
        return SavedPages::Answer(method + ' ' + path + " HTTP/1.1\r\nHost: " + host + "\r\n\r\n", QStringLiteral("key"), 4000, folder, colours);
    };
    const QByteArray list = ask("/key/");
    CHECK(list.startsWith("HTTP/1.1 200") && list.contains("雪 &amp; 花") && list.contains("#ffaa00") && !list.contains("notes"));
    const QByteArray name = QUrl::toPercentEncoding(QStringLiteral("雪 & 花.html"));
    CHECK(list.contains("href=\"" + name + '"'));
    CHECK(ask("/key/" + name).endsWith("\r\n\r\n<p>one") && ask("/key/" + name, "localhost:4000").endsWith("<p>one"));
    CHECK(ask("/key/" + name, "127.0.0.1:4000", "HEAD").endsWith("\r\n\r\n"));
    for (const QByteArray& path : {QByteArray("/"), QByteArray("/other/"), QByteArray("/other/") + name, QByteArray("/key/notes.txt"), QByteArray("/key/../secret.html"),
                                   QByteArray("/key/%2e%2e%2fsecret.html"), QByteArray("/key/..%5csecret.html")}) {
        CHECK(ask(path).startsWith("HTTP/1.1 404") && !ask(path).contains("secret"));
    }
    CHECK(ask("/key/", "example.com:4000").startsWith("HTTP/1.1 403") && ask("/key/", "127.0.0.1").startsWith("HTTP/1.1 403"));
    CHECK(ask("/key/", "127.0.0.1:4000", "POST").startsWith("HTTP/1.1 405"));
    CHECK(SavedPages::Answer("\r\n\r\n", QStringLiteral("key"), 4000, folder, colours).startsWith("HTTP/1.1 405"));
    CHECK(!SavedPages::Answer("GET // HTTP/1.1\r\nHost: 127.0.0.1:4000\r\n\r\n", {}, 4000, folder, colours).startsWith("HTTP/1.1 200"));
}

/// Engine::CloseLayout -> Engine::Emit backdates audio_position within the typewriter window so
/// profiles that wait for typing to settle do not lose the beginning of a spoken line.
void TestLayoutCloseAudioBackdate() {
    auto& engine = Reader::Engine::Instance();
    auto& tap = Reader::AudioTap::Instance();
    constexpr std::size_t Rate = Reader::AudioTap::SampleRate;
    tap.SetEnabled(true, 30);
    std::vector<int16_t> silence(Rate / 10 * 2, 0); // 100 ms chunks
    const auto advance_ms = [&](int ms) {
        for (int elapsed = 0; elapsed < ms; elapsed += 100) {
            tap.Push(silence.data(), silence.size() / 2);
        }
    };
    std::vector<Reader::TextEvent> got;
    engine.SetEventCallback([&](const Reader::TextEvent& ev) { got.push_back(ev); });
    const auto emit_line = [&](const char* text) {
        Reader::TextEvent ev;
        ev.window = "message";
        ev.text = text;
        engine.Emit(ev);
    };
    const auto show_layout = [&] {
        Reader::TextLayout layout;
        layout.window = "message";
        layout.space_width = 640;
        layout.space_height = 480;
        engine.ShowLayout(layout);
    };

    // 1. Line 1 at 500 ms, shown; closed at 1000 ms (next line starts typing); emitted at 1800 ms.
    advance_ms(500);
    emit_line("一行目");
    show_layout();
    advance_ms(500); // now 1000 ms
    const uint64_t closed_at = tap.Position();
    engine.CloseLayout("message");
    advance_ms(800); // typing out for 800 ms -> now 1800 ms
    emit_line("二行目");
    show_layout();
    CHECK(got.size() == 2);
    CHECK(got.back().audio_position == closed_at);

    // 2. Closing and restoring the same line (e.g. pause menu) clears the close timestamp.
    advance_ms(500);
    engine.CloseLayout("message");
    advance_ms(400);
    show_layout();
    advance_ms(400);
    const uint64_t before_line3 = tap.Position();
    emit_line("三行目");
    show_layout();
    CHECK(got.size() == 3);
    CHECK(got.back().audio_position == before_line3);

    // 3. A long box-closed gap (> 2.5 s, e.g. walking around) is NOT backdated.
    advance_ms(200);
    engine.CloseLayout("message");
    advance_ms(3200);
    const uint64_t before_line4 = tap.Position();
    emit_line("四行目");
    CHECK(got.size() == 4);
    CHECK(got.back().audio_position == before_line4);

    engine.SetEventCallback(nullptr);
    engine.OnStateLoaded();
    tap.SetEnabled(false);
}

namespace {

// A zip of `files` (name, bytes); a name ending in "@link" is stored as a link.
bool MakeZip(const QString& path, const QList<QPair<QString, QByteArray>>& files) {
    QuaZip zip(path);
    if (!zip.open(QuaZip::mdCreate)) {
        return false;
    }
    for (const auto& [given, bytes] : files) {
        QString name = given;
        const bool link = name.endsWith(QStringLiteral("@link"));
        if (link) {
            name.chop(5);
        }
        QuaZipNewInfo info(name);
        info.externalAttr = (link ? 0120777u : 0100644u) << 16;
        QuaZipFile out(&zip);
        if (!out.open(QIODevice::WriteOnly, info)) {
            return false;
        }
        out.write(bytes);
        out.close();
    }
    zip.close();
    return zip.getZipError() == 0;
}

} // namespace

/// Cores installed from a zip, updated, rolled back and removed, as the Cores page does it
/// (core_store.h): the index read, the checksum, the safe unpack, the swap and the markers.
void TestCoreStore(const Home::Core& core, const QString& built) {
    namespace C = Home::Cores;
    const auto check = [](const QString& folder, const std::string& id, ::Cores::PackedCore& found) {
        return ::Cores::CheckCore(folder.toStdString(), id, "dev", found);
    };
    {
        Home::CoreRow missing;
        missing.listed = true;
        missing.download_size = 100;
        CHECK(missing.Suggest());
        missing.installed = true;
        CHECK(!missing.Suggest());
        missing.installed = false;
        missing.removed = true;
        CHECK(!missing.Suggest());
    }
    {
        // The library's missing cores: one a system, none for a system that has a core, and never
        // one that the user removed.
        const auto row = [](const char* id, const char* console, qint64 size) {
            Home::CoreRow out;
            out.id = QString::fromLatin1(id);
            out.console = QString::fromLatin1(console);
            out.listed = true;
            out.latest = 1;
            out.download_size = size;
            return out;
        };
        QList<Home::CoreRow> rows{row("a", "ps1", 10), row("b", "ps1", 20), row("c", "ps2", 40), row("d", "psp", 80), row("e", "dc", 160),
                                  row("f", "3ds", 320), row("g", "3ds", 640)};
        rows[3].removed = true;
        rows[5].installed = true;
        const QSet<QString> consoles{QStringLiteral("ps1"), QStringLiteral("ps2"), QStringLiteral("psp"), QStringLiteral("3ds"), QStringLiteral("nds")};
        const Home::MissingCores found = Home::MissingFor(rows, consoles);
        CHECK(found.ids == QStringList({QStringLiteral("a"), QStringLiteral("c")}));
        CHECK(found.bytes == 50);
        CHECK(Home::MissingFor(rows, {}).ids.isEmpty());
        CHECK(Home::SizeSaid(0).isEmpty());
        CHECK(Home::SizeSaid(84 << 20) == QStringLiteral("84 MB"));
        CHECK(Home::SizeSaid(qint64{1536} << 20) == QStringLiteral("1.5 GB"));
        CHECK(!(Home::CoreSpace{100, 99}.Enough()));
        CHECK((Home::CoreSpace{100, -1}.Enough()));
    }
    QTemporaryDir place;
    const QString cores = place.filePath(QStringLiteral("program/cores"));
    QDir().mkpath(cores);
    const ::Cores::CoresFolder store(cores.toStdString());
    QFile binary_file(built);
    CHECK(binary_file.open(QIODevice::ReadOnly));
    const QByteArray binary = binary_file.readAll();
    const auto json_of = [&core](int revision) {
        QJsonObject root = QJsonDocument::fromJson(QByteArray::fromStdString(Home::CoreJson(core, "test"))).object();
        root.insert(QStringLiteral("revision"), revision);
        root.insert(QStringLiteral("licence"), QStringLiteral("GPL-2.0"));
        return QJsonDocument(root).toJson();
    };
    const QString file_name = QString::fromStdString(::Cores::CoreFileName("test"));
    const auto zip_of = [&](int revision) {
        const QString path = place.filePath(QStringLiteral("test-r%1.zip").arg(revision));
        CHECK(MakeZip(path, {{QStringLiteral("core.json"), json_of(revision)}, {file_name, binary},
                             {QStringLiteral("COPYING.txt"), "licence"}, {QStringLiteral("licenses/third-party/test.txt"), "notices"}}));
        return path;
    };
    const auto install = [&](int revision, bool loaded) {
        const QString zip = zip_of(revision);
        CHECK(C::Sha256Of(zip).size() == 64);
        QString error;
        const QString fresh = cores + QStringLiteral("/test.new");
        if (!Home::Unpack(zip, fresh, 4 * binary.size() + 4096, error)) {
            std::printf("FAILED: unpack: %s\n", qPrintable(error));
            ++failures;
            return;
        }
        ::Cores::PackedCore installed;
        CHECK(check(fresh, "test", installed).empty());
        CHECK(installed.revision == revision && installed.licence == "GPL-2.0");
        CHECK(store.Place("test", loaded).empty());
    };
    const auto revision_in = [&](const QString& folder) {
        ::Cores::PackedCore installed;
        return check(folder, "test", installed).empty() ? installed.revision : -1;
    };
    install(1, false);
    CHECK(revision_in(cores + QStringLiteral("/test")) == 1 && !store.Previous("test"));
    // Found as the program finds cores, from its own folder.
    const QList<Home::InstalledCore> found = Home::FindInstalledCores({cores}, cores);
    CHECK(found.size() == 1 && found.value(0).user_data && found.value(0).id == QStringLiteral("test"));
    install(2, false);
    CHECK(revision_in(cores + QStringLiteral("/test")) == 2 && store.Previous("test") == 1);
    // A loaded core is updated at the next start.
    install(3, true);
    CHECK(store.Pending("test") == "update");
    CHECK(revision_in(cores + QStringLiteral("/test")) == 2);
    std::vector<std::string> done = store.ApplyPending();
    CHECK(done.size() == 1 && revision_in(cores + QStringLiteral("/test")) == 3);
    CHECK(store.Previous("test") == 2);
    CHECK(store.Pending("test").empty());
    // Roll back: now, and for a loaded core at the next start.
    QString error;
    CHECK(store.RollBack("test").empty());
    CHECK(revision_in(cores + QStringLiteral("/test")) == 2 && !store.Previous("test"));
    CHECK(!store.RollBack("test").empty());
    install(3, false);
    CHECK(store.RollBack("test", true).empty());
    CHECK(store.Pending("test") == "rollback");
    done = store.ApplyPending();
    CHECK(revision_in(cores + QStringLiteral("/test")) == 2);
    // The crash mark, and licences listed.
    store.MarkLoading("test", true);
    CHECK(store.CrashedLoading("test"));
    store.MarkLoading("test", false);
    CHECK(!store.CrashedLoading("test"));
    const QList<C::LicenceFile> licences = C::LicenceFiles(cores);
    CHECK(licences.size() == 2 && licences.value(1).title.endsWith(QStringLiteral("licenses/third-party/test.txt")));
    // Remove: a loaded core at the next start; leftovers of a stopped install cleared.
    CHECK(store.Remove("test", true).empty());
    CHECK(store.Pending("test") == "remove");
    QDir().mkpath(cores + QStringLiteral("/other.new"));
    QDir().mkpath(cores + QStringLiteral("/.tmp"));
    done = store.ApplyPending();
    CHECK(!QFileInfo::exists(cores + QStringLiteral("/test")) && !QFileInfo::exists(cores + QStringLiteral("/other.new")) &&
          !QFileInfo::exists(cores + QStringLiteral("/.tmp")));
    // A zip in a folder of its own is unpacked without it.
    const QString wrapped = place.filePath(QStringLiteral("wrapped.zip"));
    CHECK(MakeZip(wrapped, {{QStringLiteral("test/core.json"), json_of(4)}, {QStringLiteral("test/") + file_name, binary}}));
    CHECK(Home::Unpack(wrapped, cores + QStringLiteral("/test.new"), 4 * binary.size() + 4096, error));
    CHECK(revision_in(cores + QStringLiteral("/test.new")) == 4);
    // Only one folder of a zip, without that folder; a folder it does not have is an error.
    CHECK(Home::Unpack(wrapped, cores + QStringLiteral("/part.new"), 4 * binary.size() + 4096, error, QStringLiteral("test/")));
    CHECK(revision_in(cores + QStringLiteral("/part.new")) == 4);
    CHECK(!Home::Unpack(wrapped, cores + QStringLiteral("/part.new"), 4 * binary.size() + 4096, error, QStringLiteral("none/")));
    CHECK(!QFileInfo::exists(cores + QStringLiteral("/part.new")));
    // What is refused: paths out of the folder, links, too much, no core.json, a newer interface.
    const auto refused = [&](const QList<QPair<QString, QByteArray>>& files, qint64 cap) {
        const QString zip = place.filePath(QStringLiteral("bad.zip"));
        QFile::remove(zip);
        CHECK(MakeZip(zip, files));
        QString why;
        const bool ok = Home::Unpack(zip, cores + QStringLiteral("/bad.new"), cap, why);
        CHECK(ok || !QFileInfo::exists(cores + QStringLiteral("/bad.new")));
        return !ok && !why.isEmpty();
    };
    CHECK(refused({{QStringLiteral("../escape.txt"), "x"}}, 1000));
    CHECK(refused({{QStringLiteral("a/../../escape.txt"), "x"}}, 1000));
    CHECK(refused({{QStringLiteral("/abs.txt"), "x"}}, 1000));
    CHECK(refused({{QStringLiteral("C:/abs.txt"), "x"}}, 1000));
    CHECK(refused({{QStringLiteral("core.json"), "{}"}, {QStringLiteral("lib@link"), "/etc"}}, 1000));
    CHECK(refused({{QStringLiteral("big.bin"), QByteArray(5000, 'x')}}, 1000));
    CHECK(!QFileInfo::exists(place.filePath(QStringLiteral("program/escape.txt"))));
    CHECK(!QFileInfo::exists(place.filePath(QStringLiteral("escape.txt"))));
    QDir().mkpath(cores + QStringLiteral("/plain"));
    ::Cores::PackedCore installed;
    CHECK(!check(cores + QStringLiteral("/plain"), {}, installed).empty());
    QDir().mkpath(cores + QStringLiteral("/newer"));
    {
        QJsonObject root = QJsonDocument::fromJson(json_of(1)).object();
        root.insert(QStringLiteral("api_version"), static_cast<int>(READER_CORE_API_VERSION) + 1);
        QFile out(cores + QStringLiteral("/newer/core.json"));
        CHECK(out.open(QIODevice::WriteOnly));
        out.write(QJsonDocument(root).toJson());
    }
    QFile::copy(built, cores + QStringLiteral("/newer/") + file_name);
    CHECK(check(cores + QStringLiteral("/newer"), {}, installed) == "This core needs a newer version of Furoshiki.");
    // Installed from a file: marked so.
    ::Cores::MarkLocal((cores + QStringLiteral("/test.new")).toStdString());
    CHECK(check(cores + QStringLiteral("/test.new"), {}, installed).empty() && installed.local);
    // A zip whose core has an id that is a path is refused.
    {
        QString why;
        QJsonObject root = QJsonDocument::fromJson(json_of(1)).object();
        root.insert(QStringLiteral("id"), QStringLiteral("../escape"));
        const QString evil_zip = place.filePath(QStringLiteral("evil-id.zip"));
        CHECK(MakeZip(evil_zip, {{QStringLiteral("core.json"), QJsonDocument(root).toJson()}}));
        ::Cores::PackedCore peeked;
        CHECK(!C::PeekZip(evil_zip, peeked, why));
    }
#if !defined(_WIN32)
    // ApplyPending keeps pending markers and staged folders when a swap or removal fails.
    {
        QTemporaryDir stuck_dir;
        const QString sc = stuck_dir.filePath(QStringLiteral("cores"));
        const ::Cores::CoresFolder stuck(sc.toStdString());
        QDir().mkpath(sc + QStringLiteral("/locked/sub"));
        QFile child(sc + QStringLiteral("/locked/sub/file"));
        CHECK(child.open(QIODevice::WriteOnly) && child.write("x", 1) == 1);
        child.close();
        QFile(sc + QStringLiteral("/locked/sub")).setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner);
        if (!QFileInfo(sc + QStringLiteral("/locked/sub")).isWritable()) {
            CHECK(stuck.Remove("locked", true).empty());
            CHECK(stuck.Pending("locked") == "remove");
            const std::vector<std::string> log = stuck.ApplyPending();
            CHECK(!log.empty() && stuck.Pending("locked") == "remove");
        }
        QFile(sc + QStringLiteral("/locked/sub"))
            .setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

        // Staged update preserved when moving the current core to .prev fails because .prev cannot be cleared.
        QDir().mkpath(sc + QStringLiteral("/upd"));
        QDir().mkpath(sc + QStringLiteral("/upd.staged"));
        QDir().mkpath(sc + QStringLiteral("/upd.prev/sub"));
        QFile prev_child(sc + QStringLiteral("/upd.prev/sub/file"));
        CHECK(prev_child.open(QIODevice::WriteOnly) && prev_child.write("x", 1) == 1);
        prev_child.close();
        QFile(sc + QStringLiteral("/upd.prev/sub")).setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner);
        if (!QFileInfo(sc + QStringLiteral("/upd.prev/sub")).isWritable()) {
            CHECK(!stuck.Remove("upd").empty());
            CHECK(QFileInfo(sc + QStringLiteral("/upd")).isDir());
            QDir().mkpath(sc + QStringLiteral("/upd.staged"));
            const std::vector<std::string> log = stuck.ApplyPending();
            CHECK(!log.empty() && stuck.Pending("upd") == "update");
        }
        QFile(sc + QStringLiteral("/upd.prev/sub"))
            .setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
#endif
    std::printf("core installs checked\n");
}

/// Game identification without a core (shared/identify/game_id.cpp): GD-ROM CHD track offsets
/// (both CHGD and CHGT metadata with nonzero PAD) and malformed/commented VPK zips.
void TestIdentify() {
    QTemporaryDir dir;
    auto put_be32 = [](QByteArray& buf, qsizetype at, uint32_t v) {
        buf[at] = static_cast<char>((v >> 24) & 0xFF);
        buf[at + 1] = static_cast<char>((v >> 16) & 0xFF);
        buf[at + 2] = static_cast<char>((v >> 8) & 0xFF);
        buf[at + 3] = static_cast<char>(v & 0xFF);
    };
    auto put_be64 = [&](QByteArray& buf, qsizetype at, uint64_t v) {
        put_be32(buf, at, static_cast<uint32_t>(v >> 32));
        put_be32(buf, at + 4, static_cast<uint32_t>(v & 0xFFFFFFFFu));
    };
    auto put_le16 = [](QByteArray& buf, qsizetype at, uint16_t v) {
        buf[at] = static_cast<char>(v & 0xFF);
        buf[at + 1] = static_cast<char>((v >> 8) & 0xFF);
    };
    auto put_le32 = [](QByteArray& buf, qsizetype at, uint32_t v) {
        buf[at] = static_cast<char>(v & 0xFF);
        buf[at + 1] = static_cast<char>((v >> 8) & 0xFF);
        buf[at + 2] = static_cast<char>((v >> 16) & 0xFF);
        buf[at + 3] = static_cast<char>((v >> 24) & 0xFF);
    };
    // Minimal uncompressed CHDv5 with 3 GD-ROM tracks (Track 2 has FRAMES:5 PAD:150; CHD stores
    // it padded to 8 frames, so Track 3 starts at frame 12, not 4 + 5 + 150).
    auto make_gdrom_chd = [&](const QString& path, const char tag[4]) {
        constexpr uint32_t unit = 2448;
        constexpr uint32_t hunk = 8 * unit;
        QByteArray out(static_cast<qsizetype>(3 * hunk), '\0');
        out.replace(0, 8, "MComprHD");
        put_be32(out, 8, 124); // v5 header length
        put_be32(out, 12, 5);  // version 5
        put_be64(out, 32, 16ULL * unit); // logicalbytes (2 hunks)
        put_be64(out, 40, 124);          // mapoffset
        put_be64(out, 48, 132);          // metaoffset
        put_be32(out, 56, hunk);
        put_be32(out, 60, unit);
        // Uncompressed map: hunk 0 at 1*hunk, hunk 1 at 2*hunk.
        put_be32(out, 124, 1);
        put_be32(out, 128, 2);
        const QList<QByteArray> metas{
            "TRACK:1 TYPE:MODE1 SUBTYPE:NONE FRAMES:4 PAD:0 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0",
            "TRACK:2 TYPE:AUDIO SUBTYPE:NONE FRAMES:5 PAD:150 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0",
            "TRACK:3 TYPE:MODE1 SUBTYPE:NONE FRAMES:4 PAD:0 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0",
        };
        qsizetype pos = 132;
        for (qsizetype i = 0; i < metas.size(); ++i) {
            const QByteArray& m = metas[i];
            const qsizetype next = i + 1 < metas.size() ? pos + 16 + m.size() : 0;
            out.replace(pos, 4, tag, 4);
            put_be32(out, pos + 4, static_cast<uint32_t>(m.size()) & 0x00FFFFFFu);
            put_be64(out, pos + 8, static_cast<uint64_t>(next));
            out.replace(pos + 16, m.size(), m);
            pos += 16 + m.size();
        }
        // Frame 12 is frame 4 inside hunk 1 (offset 2*hunk + 4*unit).
        const qsizetype ip_at = static_cast<qsizetype>(2 * hunk + 4 * unit);
        out.replace(ip_at, 15, "SEGA SEGAKATANA");
        out.replace(ip_at + 0x40, 8, "HDR-0164");
        out.replace(ip_at + 0x80, 10, "TEST GDROM");
        QFile file(path);
        CHECK(file.open(QIODevice::WriteOnly) && file.write(out) == out.size());
    };
    {
        const QString chgd = dir.filePath(QStringLiteral("gdrom-new.chd"));
        make_gdrom_chd(chgd, "CHGD");
        Identify::Game game;
        CHECK(Identify::IdentifyFile(chgd.toStdString(), game) == Identify::Result::Found);
        CHECK(game.console == "dc" && game.id == "HDR-0164");

        const QString chgt = dir.filePath(QStringLiteral("gdrom-old.chd"));
        make_gdrom_chd(chgt, "CHGT");
        CHECK(Identify::IdentifyFile(chgt.toStdString(), game) == Identify::Result::Found);
        CHECK(game.console == "dc" && game.id == "HDR-0164");
    }
    // Minimal Vita PARAM.SFO holding TITLE_ID = PCSG00488.
    auto make_sfo = [&]() {
        const QByteArray key("TITLE_ID\0", 9);
        const QByteArray val("PCSG00488\0", 10);
        const uint32_t key_off = 20 + 16;
        const uint32_t data_off = (key_off + static_cast<uint32_t>(key.size()) + 3u) & ~3u;
        QByteArray sfo(static_cast<qsizetype>(data_off + val.size()), '\0');
        std::memcpy(sfo.data(), "\0PSF", 4);
        put_le32(sfo, 4, 0x00000101u);
        put_le32(sfo, 8, key_off);
        put_le32(sfo, 12, data_off);
        put_le32(sfo, 16, 1);
        put_le16(sfo, 20, 0);
        put_le16(sfo, 22, 0x0204);
        put_le32(sfo, 24, static_cast<uint32_t>(val.size()));
        put_le32(sfo, 28, static_cast<uint32_t>(val.size()));
        put_le32(sfo, 32, 0);
        sfo.replace(static_cast<qsizetype>(key_off), key.size(), key);
        sfo.replace(static_cast<qsizetype>(data_off), val.size(), val);
        return sfo;
    };
    // Build a raw stored zip containing one entry, with optional archive comment, CD extra field,
    // and overridden packed/unpacked central-directory sizes.
    auto make_raw_zip = [&](const QString& path, const QByteArray& name, const QByteArray& body,
                            const QByteArray& extra, const QByteArray& comment,
                            uint32_t cd_packed, uint32_t cd_unpacked) {
        QByteArray lh(30, '\0');
        put_le32(lh, 0, 0x04034b50u);
        put_le32(lh, 18, static_cast<uint32_t>(body.size()));
        put_le32(lh, 22, static_cast<uint32_t>(body.size()));
        put_le16(lh, 26, static_cast<uint16_t>(name.size()));
        const uint32_t cd_off = static_cast<uint32_t>(lh.size() + name.size() + body.size());
        QByteArray cd(46, '\0');
        put_le32(cd, 0, 0x02014b50u);
        put_le32(cd, 20, cd_packed);
        put_le32(cd, 24, cd_unpacked);
        put_le16(cd, 28, static_cast<uint16_t>(name.size()));
        put_le16(cd, 30, static_cast<uint16_t>(extra.size()));
        const uint32_t cd_size = static_cast<uint32_t>(cd.size() + name.size() + extra.size());
        QByteArray eocd(22, '\0');
        put_le32(eocd, 0, 0x06054b50u);
        put_le16(eocd, 8, 1);
        put_le16(eocd, 10, 1);
        put_le32(eocd, 12, cd_size);
        put_le32(eocd, 16, cd_off);
        put_le16(eocd, 20, static_cast<uint16_t>(comment.size()));
        const QByteArray full = lh + name + body + cd + name + extra + eocd + comment;
        QFile file(path);
        CHECK(file.open(QIODevice::WriteOnly) && file.write(full) == full.size());
    };
    {
        const QByteArray sfo = make_sfo();
        const QByteArray name = "sce_sys/param.sfo";
        // EOCD signature bytes inside the archive comment must not fool EOCD discovery.
        QByteArray comment(24, 'x');
        put_le32(comment, 0, 0x06054b50u);
        const QString commented = dir.filePath(QStringLiteral("comment-eocd.vpk"));
        make_raw_zip(commented, name, sfo, {}, comment, static_cast<uint32_t>(sfo.size()), static_cast<uint32_t>(sfo.size()));
        Identify::Game game;
        CHECK(Identify::IdentifyFile(commented.toStdString(), game) == Identify::Result::Found);
        CHECK(game.console == "psvita" && game.id == "PCSG00488");

        // Truncated ZIP64 extra field claiming 24 bytes when only 4 bytes exist must not over-read.
        QByteArray bad_extra(4, '\0');
        put_le16(bad_extra, 0, 0x0001);
        put_le16(bad_extra, 2, 24);
        const QString trunc_zip64 = dir.filePath(QStringLiteral("trunc-zip64.vpk"));
        make_raw_zip(trunc_zip64, name, sfo, bad_extra, {}, 0xFFFFFFFFu, 0xFFFFFFFFu);
        CHECK(Identify::IdentifyFile(trunc_zip64.toStdString(), game) == Identify::Result::NotAGame);

        // Stored entry whose packed size exceeds the 64 KiB cap despite small declared unpacked size.
        const QByteArray oversized = sfo + QByteArray(70000, '\0');
        const QString big_stored = dir.filePath(QStringLiteral("big-stored.vpk"));
        make_raw_zip(big_stored, name, oversized, {}, {}, static_cast<uint32_t>(oversized.size()), static_cast<uint32_t>(sfo.size()));
        CHECK(Identify::IdentifyFile(big_stored.toStdString(), game) == Identify::Result::NotAGame);
    }
    // A BGI game's folder: the engine's program is left to the cores (the OpenBGI core reads its
    // ID from the archives); another program beside it, and a program with no sysprg.arc, are not games.
    {
        QDir bgi(dir.filePath(QStringLiteral("bgi-game")));
        bgi.mkpath(QStringLiteral("."));
        const auto write = [&](const QString& name, const QByteArray& bytes) {
            QFile file(bgi.filePath(name));
            CHECK(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size());
        };
        const QString ethornell = QStringLiteral("Ethornell");
        QByteArray program("MZ", 2);
        program += QByteArray(64, '\0');
        program += QByteArray(reinterpret_cast<const char*>(ethornell.utf16()), ethornell.size() * 2);
        write(QStringLiteral("BGI.exe"), program);
        write(QStringLiteral("Uninstaller.exe"), QByteArray("MZ") + QByteArray(64, '\0'));
        Identify::Game game;
        CHECK(Identify::IdentifyFile(bgi.filePath(QStringLiteral("BGI.exe")).toStdString(), game) ==
              Identify::Result::NotAGame);
        write(QStringLiteral("sysprg.arc"), QByteArray("BURIKO ARC20"));
        CHECK(Identify::IdentifyFile(bgi.filePath(QStringLiteral("BGI.exe")).toStdString(), game) ==
              Identify::Result::Unknown);
        CHECK(Identify::IdentifyFile(bgi.filePath(QStringLiteral("Uninstaller.exe")).toStdString(), game) ==
              Identify::Result::NotAGame);
        CHECK(Identify::EngineOfProgram(bgi.filePath(QStringLiteral("BGI.exe")).toStdString()) == "bgi");
        // A Lucifen game's folder: its program names the engine's first file, and SCRIPT.LPK is
        // beside it, in capitals or not. The settings program is not a game.
        const QByteArray settings = QByteArray("MZ") + QByteArray(64, '\0') + QByteArray("SCRIPT\\LL_APP.INF\0", 18);
        write(QStringLiteral("GAME.EXE"), settings + QByteArray("%s%s.SOB\0", 9));
        write(QStringLiteral("UserConfig.exe"), settings);
        CHECK(Identify::EngineOfProgram(bgi.filePath(QStringLiteral("GAME.EXE")).toStdString()).empty());
        write(QStringLiteral("Script.lpk"), QByteArray("LPK1"));
        CHECK(Identify::EngineOfProgram(bgi.filePath(QStringLiteral("GAME.EXE")).toStdString()) == "lucifen");
        CHECK(Identify::IdentifyFile(bgi.filePath(QStringLiteral("GAME.EXE")).toStdString(), game) ==
              Identify::Result::Unknown);
        CHECK(Identify::EngineOfProgram(bgi.filePath(QStringLiteral("UserConfig.exe")).toStdString()).empty());
        CHECK(Identify::EngineOfProgram(bgi.filePath(QStringLiteral("Uninstaller.exe")).toStdString()).empty());
    }
    {
        QTemporaryDir games;
        const auto write = [&games](const QString& name, const QByteArray& data) {
            QDir(games.path()).mkpath(QFileInfo(name).path());
            QFile file(games.filePath(name));
            CHECK(file.open(QIODevice::WriteOnly));
            file.write(data);
        };
        const auto engine = [&games](const QString& name) {
            return Identify::EngineOfProgram(games.filePath(name).toStdString());
        };
        const QByteArray plain = QByteArray("MZ") + QByteArray(62, '\0');
        Identify::Game game;

        // NScripter games: the engine's program beside its script. nscript.___ needs a key from
        // the program and is not taken.
        const QByteArray names("\0nscript.dat\0", 13);
        write(QStringLiteral("five/game.exe"), plain + names);
        write(QStringLiteral("five/nscript.___"), QByteArray("x"));
        CHECK(engine(QStringLiteral("five/game.exe")).empty());
        write(QStringLiteral("five/NScript.dat"), QByteArray("x"));
        write(QStringLiteral("five/viewer.exe"), plain + QByteArray(8192, 'v'));
        CHECK(engine(QStringLiteral("five/game.exe")) == "nscripter");
        CHECK(engine(QStringLiteral("five/viewer.exe")).empty());
        write(QStringLiteral("six/0.txt"), QByteArray("*define"));
        write(QStringLiteral("six/packed.exe"), plain + QByteArray(4096, 'p'));
        write(QStringLiteral("six/setup.exe"), plain + QByteArray(8192, 's'));
        CHECK(engine(QStringLiteral("six/packed.exe")) == "nscripter");
        CHECK(engine(QStringLiteral("six/setup.exe")).empty());
        // The same core plays Ponscripter's games.
        write(QStringLiteral("seven/pscript.dat"), QByteArray("x"));
        write(QStringLiteral("seven/game.exe"), plain + QByteArray("\0pscript.dat\0", 13));
        CHECK(engine(QStringLiteral("seven/game.exe")) == "nscripter");

        // PC-98 disks: the title without what stands in brackets, and an ID of the name, the size and
        // the disk's start, whichever way the disk is reached.
        const auto disk = [&](const char* name, Identify::Result expected) {
            CHECK(Identify::IdentifyFile(games.filePath(QString::fromLatin1(name)).toStdString(), game) == expected);
            return game;
        };
        write(QStringLiteral("pc98/Yume (Disk 1).d88"), QByteArray(80000, 'a'));
        write(QStringLiteral("pc98/Yume (Disk 2).d88"), QByteArray(80000, 'b'));
        write(QStringLiteral("pc98/yume.m3u"), QByteArray("Yume (Disk 1).d88\nYume (Disk 2).d88\n"));
        write(QStringLiteral("pc98/short.hdi"), QByteArray(100, 'a'));
        const Identify::Game one = disk("pc98/Yume (Disk 1).d88", Identify::Result::Found);
        CHECK(one.console == "pc98" && one.title == "Yume" && one.id.starts_with("YUME_") && one.id.size() == 13);
        CHECK(disk("pc98/Yume (Disk 2).d88", Identify::Result::Found).id != one.id);
        CHECK(disk("pc98/yume.m3u", Identify::Result::Found).id == one.id);
        disk("pc98/short.hdi", Identify::Result::NotAGame);
        CHECK(Identify::ConsoleOfExtension("hdi") == "pc98" && Identify::ConsoleOfExtension("iso").empty());
        // SiglusEngine games: the engine's program, whatever it is called, beside Scene.pck and
        // Gameexe.dat. The ID comes from the start of the locked settings, after their sizes.
        const auto siglus = [&games](const QString& path) {
            return Identify::Siglus::GameOf(std::filesystem::path(games.filePath(path).toStdString()));
        };
        const auto locked = [](char length, char end, char header = '\0') {
            QByteArray data(8, '\0');
            data[0] = header;
            data[4] = 1;
            return data + QByteArray(8, length) + QByteArray(48, 's') + QByteArray(64, end);
        };
        const QString data = QStringLiteral("\u6708/StartData/GameData/");
        write(data + QStringLiteral("SiglusEngine.exe"), plain + QByteArray(8192, 'e'));
        write(data + QStringLiteral("Scene.pck"), QByteArray("x"));
        CHECK(engine(data + QStringLiteral("SiglusEngine.exe")).empty());
        write(data + QStringLiteral("Gameexe.dat"), locked('a', '1', 'x'));
        CHECK(engine(data + QStringLiteral("SiglusEngine.exe")).empty());
        write(data + QStringLiteral("Gameexe.dat"), locked('a', '1'));
        write(data + QStringLiteral("viewer.exe"), plain);
        write(data + QStringLiteral("uninstall.exe"), plain + QByteArray(16384, 'u'));
        CHECK(engine(data + QStringLiteral("SiglusEngine.exe")) == "siglus");
        CHECK(engine(data + QStringLiteral("viewer.exe")).empty());
        CHECK(engine(data + QStringLiteral("uninstall.exe")).empty());
        const auto moon = siglus(data + QStringLiteral("SiglusEngine.exe"));
        CHECK(moon.id.starts_with("SIGLUS_") && moon.title == "\xe6\x9c\x88");
        write(data + QStringLiteral("Gameexe.dat"), locked('b', '2'));
        CHECK(siglus(data + QStringLiteral("SiglusEngine.exe")).id == moon.id);


        // The PC engines' IDs: two games whose programs have the same name have IDs of their own, which a
        // patch, a new version in the title or another folder leaves alone.
        namespace fs = std::filesystem;
        const fs::path root = fs::path(games.path().toStdString());
        const auto nscripter = [&root](const char* path, const char* title) {
            const fs::path program_file = root / path;
            return Identify::Nscripter::IdOf(program_file, Identify::Nscripter::Script(program_file), title);
        };
        CHECK(nscripter("six/packed.exe", "物語 ver1.0").starts_with("PACKED_"));
        CHECK(nscripter("six/packed.exe", "物語 ver1.0") == nscripter("six/packed.exe", "物語 ver1.02a"));
        CHECK(nscripter("six/packed.exe", "物語") != nscripter("six/packed.exe", "物語２"));
        CHECK(nscripter("five/game.exe", "物語").starts_with("NS_"));
        CHECK(Identify::Nscripter::FormerIdOf(root / "six/packed.exe", "物語") == "PACKED");
        const std::string longest = Identify::PcGame::Numbered(std::string(60, 'A'), 1);
        CHECK(longest.size() == 32);

        // Saves made under a former ID are copied to both games that shared it, once.
        namespace Pc = Identify::PcGame;
        const fs::path saves = root / "saves";
        write(QStringLiteral("saves/YUME/save1.dat"), QByteArray("old"));
        write(QStringLiteral("saves/YUME/sav/page.dat"), QByteArray("page"));
        const auto old_time = fs::file_time_type::clock::now() - std::chrono::hours(48);
        fs::last_write_time(saves / "YUME/save1.dat", old_time);
        const auto text_of = [&saves](const char* path) {
            QFile file(QString::fromStdString((saves / path).string()));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        CHECK(Pc::SaveFolder(saves, "YUME_1", "YUME") == saves / "YUME");
        CHECK(Pc::CarrySaves(saves, "YUME_1", "YUME") && Pc::SaveFolder(saves, "YUME_1", "YUME") == saves / "YUME_1");
        CHECK(text_of("YUME_1/save1.dat") == "old" && text_of("YUME_1/sav/page.dat") == "page");
        CHECK(std::chrono::abs(fs::last_write_time(saves / "YUME_1/save1.dat") - old_time) < std::chrono::seconds(2));
        write(QStringLiteral("saves/YUME_1/save1.dat"), QByteArray("new"));
        CHECK(Pc::CarrySaves(saves, "YUME_1", "YUME") && text_of("YUME_1/save1.dat") == "new");
        CHECK(Pc::CarrySaves(saves, "YUME_2", "YUME") && text_of("YUME_2/save1.dat") == "old" && text_of("YUME/save1.dat") == "old");
        // A game without saves under a former ID starts with none; a copy cut off halfway is made again.
        CHECK(Pc::CarrySaves(saves, "HANA_1", "HANA") && !fs::exists(saves / "HANA_1"));
        write(QStringLiteral("saves/YUME_3.part/save1.dat"), QByteArray("half"));
        CHECK(Pc::CarrySaves(saves, "YUME_3", "YUME") && text_of("YUME_3/save1.dat") == "old" && !fs::exists(saves / "YUME_3.part"));
    }
}

/// A game's script chosen among the places scripts are kept (Reader::ChooseScript): the game's
/// own first, the user's folder before the program's own, then an engine script that fits.
void TestScriptChoice() {
    using Files = std::map<std::string, std::string>;
    const auto place = [](const Files& files) {
        Reader::ScriptPlace out;
        out.read = [&files](const std::string& name) -> std::optional<std::string> {
            const auto found = files.find(name);
            return found == files.end() ? std::nullopt : std::optional<std::string>{found->second};
        };
        out.names = [&files] {
            std::vector<std::string> names;
            for (const auto& [name, source] : files) {
                names.push_back(name);
            }
            return names;
        };
        return out;
    };
    const std::string sact2 = "-- reader: no hooks\n-- reader: engine system4-sact2\n-- reader: modules SACT2 MsgLogManager\nengine = 1\n";
    const std::string parts = "-- reader: engine system4-parts\n-- reader: modules PartsEngine\n-- reader: games OLDGAME\n";
    const Files bundled{{"engine-system4-sact2.lua", sact2},
                        {"engine-system4-parts.lua", parts},
                        {"RANCE6.lua", "-- reader: no hooks\n-- reader: title Rance VI\n-- reader: uses system4-sact2\nown = 1\n"},
                        {"RANCE01.lua", "-- reader: title Rance 01\n"},
                        {"LOST.lua", "-- reader: uses nothing-here\n"},
                        {"notes.txt", "-- reader: engine wrong\n-- reader: games SENGOKU\n"}};
    Files user;
    const std::vector<std::string> sact_game{"sact2", "MsgLogManager", "DrawGraph"};

    // A game's own script, which nothing else replaces.
    auto choice = Reader::ChooseScript("RANCE01", {"PartsEngine"}, {place(user), place(bundled)});
    CHECK(choice && choice->name == "RANCE01.lua" && choice->engine.empty() && choice->game_name.empty());
    // A game's own file that asks for an engine script: the engine script, then the game's file.
    choice = Reader::ChooseScript("RANCE6", {}, {place(user), place(bundled)});
    CHECK(choice && choice->name == "engine-system4-sact2.lua" && choice->engine == "system4-sact2" &&
          choice->game_name == "RANCE6.lua" && choice->source == sact2 && !choice->WantsHooks());
    // The engine script it asks for is missing: the game's file alone.
    choice = Reader::ChooseScript("LOST", {}, {place(user), place(bundled)});
    CHECK(choice && choice->name == "LOST.lua" && choice->engine.empty());
    // No script of its own: the engine script whose modules the game has (in any case), or
    // that lists its ID; none when neither fits, and never a file that is not an engine script.
    choice = Reader::ChooseScript("SENGOKU", sact_game, {place(user), place(bundled)});
    CHECK(choice && choice->name == "engine-system4-sact2.lua" && choice->game_name.empty());
    choice = Reader::ChooseScript("OLDGAME", {}, {place(user), place(bundled)});
    CHECK(choice && choice->engine == "system4-parts");
    CHECK(!Reader::ChooseScript("SENGOKU", {"SACT2"}, {place(user), place(bundled)}));
    CHECK(!Reader::ChooseScript("SENGOKU", {}, {place(user), place(bundled)}));
    CHECK(!Reader::ChooseScript("", sact_game, {place(user), place(bundled)}));
    // A script written for another interface version than the core's is passed over, and the
    // first one is reported: a game's own file (the choice goes on to an engine script that
    // fits), a game's file whose engine script is for another version (both passed over), and
    // engine scripts found by modules.
    {
        Files versions{{"engine-system4-sact2.lua", sact2},
                       {"NEWER.lua", "-- reader: script_api 2\n"},
                       {"USESNEW.lua", "-- reader: script_api 2\n-- reader: uses system4-sact2\n"}};
        std::optional<Reader::ScriptPassedOver> passed;
        choice = Reader::ChooseScript("NEWER", sact_game, {place(versions)}, 1, &passed);
        CHECK(choice && choice->name == "engine-system4-sact2.lua" && choice->game_name.empty());
        CHECK(passed && passed->name == "NEWER.lua" && passed->script_api == 2);
        passed.reset();
        choice = Reader::ChooseScript("NEWER", sact_game, {place(versions)}, 2, &passed);
        CHECK(choice && choice->name == "NEWER.lua" && !passed);
        choice = Reader::ChooseScript("USESNEW", sact_game, {place(versions)}, 2, &passed);
        CHECK(!choice && passed && passed->name == "engine-system4-sact2.lua" && passed->script_api == 1);
        passed.reset();
        choice = Reader::ChooseScript("RANCE01", {}, {place(user), place(bundled)}, 2, &passed);
        CHECK(!choice && passed && passed->name == "RANCE01.lua" && passed->script_api == 1);
        CHECK(Reader::ScriptApiOf("-- reader: title A\n-- reader: script_api 3\n") == 3);
        CHECK(Reader::ScriptApiOf("-- reader: script_api x\n") == 1);
        CHECK(Reader::ScriptApiOf("local a\n-- reader: script_api 3\n") == 1);
        CHECK(Reader::ScriptApiOf("\xEF\xBB\xBF-- reader: script_api 3\n") == 3);
    }
    // The user's folder first: its engine script before the program's, its game script before
    // any engine script, and its engine script for a game file of the program's that asks for it.
    user["engine-system4-sact2.lua"] = "-- reader: engine system4-sact2\n-- reader: modules SACT2\n";
    choice = Reader::ChooseScript("SENGOKU", sact_game, {place(user), place(bundled)});
    CHECK(choice && choice->source == user["engine-system4-sact2.lua"]);
    choice = Reader::ChooseScript("RANCE6", {}, {place(user), place(bundled)});
    CHECK(choice && choice->source == user["engine-system4-sact2.lua"] && choice->game_name == "RANCE6.lua");
    user["SENGOKU.lua"] = "-- its own\n";
    choice = Reader::ChooseScript("SENGOKU", sact_game, {place(user), place(bundled)});
    CHECK(choice && choice->name == "SENGOKU.lua" && choice->engine.empty());

    CHECK(Reader::ScriptHeader("-- reader: title A  B \n--reader:uses x\nlocal a\n-- reader: engine late\n", "title") == "A  B");
    CHECK(Reader::ScriptHeader("-- reader: title A\n--reader:uses x\nlocal a\n-- reader: engine late\n", "uses") == "x");
    CHECK(Reader::ScriptHeader("-- reader: title A\nlocal a\n-- reader: engine late\n", "engine").empty());
    CHECK(Reader::ScriptHeader("-- reader: engines x\n", "engine").empty());

    // Both files run in one Lua state, the engine script first.
    Reader::Engine& engine = Reader::Engine::Instance();
    engine.StartDetached([](std::uint64_t, std::size_t size) { return std::string(size, '\0'); });
    choice = Reader::ChooseScript("RANCE6", {}, {place(bundled)});
    CHECK(choice && engine.LoadProfile(*choice));
    std::string said;
    CHECK(engine.Execute("return engine + own", said) && said == "2");
    engine.StopDetached();
}

/// A recording of a script's session replays to the same texts with no game, and a changed
/// script is noticed (reader/core/recording.h).
void TestRecording() {
    Reader::Engine& engine = Reader::Engine::Instance();
    const auto script = [](const char* word, int counter_at) {
        return std::string{"local last = 0\n"
                           "reader.on_frame(function(frame)\n"
                           "    local n = mem.u32("} +
               std::to_string(counter_at) +
               ")\n"
               "    if n ~= last then last = n; reader.emit({ text = '" +
               word +
               " ' .. n .. ' ' .. mem.cstr(0x2000, 16) }) end\n"
               "end)\n"
               "reader.hook(0x8C001000, function(cpu)\n"
               "    reader.emit({ text = 'hook ' .. cpu.r4, speaker = mem.cstr(cpu.r4, 16) })\n"
               "end)\n"
               "reader.hook(0x8C002000, function(cpu) local unused = cpu.r4 end)\n";
    };
    // The game's memory: a counter, a text that changes with it, and a name a hook points at.
    std::uint32_t counter = 0;
    const auto memory = [&counter](std::uint64_t address, std::size_t size) {
        std::string bytes(size, '\0');
        if (address == 0x1000 && size >= 4) {
            std::memcpy(bytes.data(), &counter, 4);
        } else if (address == 0x2000) {
            const std::string text = counter == 1 ? "first" : "second";
            std::memcpy(bytes.data(), text.data(), std::min(size, text.size()));
        } else if (address == 0x3000) {
            std::memcpy(bytes.data(), "name", std::min<std::size_t>(size, 4));
        }
        return bytes;
    };
    const reader_core_register_name names[] = {{"r4", 0, READER_CORE_REGISTER_INTEGER, 32}};
    const reader_core_cpu kept = Reader::Registers::Cpu;
    Reader::Registers::SetCpu(reader_core_cpu{"test", 1, names, 1, 2, 0, 0xFFFFFFFFULL});
    const auto hook = [&engine](std::uint64_t pc, std::uint64_t r4) {
        const reader_core_registers snapshot{pc, &r4, 1};
        engine.Dispatch(Reader::GuestRegisters{&snapshot});
    };

    Reader::ScriptChoice choice;
    choice.name = "TEST.lua";
    choice.source = script("count", 0x1000);
    Reader::RecordingHeader header;
    header.game = "TEST";
    header.script = choice.name;
    header.cpu = "2 0 ffffffff";
    std::string written;
    const auto recorder =
        std::make_shared<Reader::Recorder>(header, [&written](std::string_view text) { written += text; });
    engine.StartDetached(memory, "TEST");
    engine.SetTrace(recorder);
    CHECK(engine.LoadProfile(choice));
    for (int frame = 1; frame <= 12; ++frame) {
        counter = frame < 4 ? 0 : frame < 8 ? 1 : 2;
        engine.OnFrame();
        if (frame == 5) {
            hook(0x8C001000, 0x3000);
            hook(0x8C001000, 0x3000);
            for (int i = 0; i < 5; ++i) {
                hook(0x8C002000, 7);
            }
        }
    }
    recorder->Finish(engine.Frame());
    engine.SetTrace(nullptr);
    engine.StopDetached();

    std::string error;
    const auto recording = Reader::ParseRecording(written, error);
    CHECK(recording);
    if (!recording) {
        qInfo("%s\n%s", error.c_str(), written.c_str());
        return;
    }
    CHECK(recording->TextCount() == 4);
    CHECK(recording->end_frame == 12);
    // Five hooks that read the same register value: one written with it, four counted.
    CHECK(written.find("h 8c002000\ng r4 7\nh 8c002000 x4\n") != std::string::npos);
    CHECK(written.find("r 2000 16 6669727374+11\n") != std::string::npos);

    const Reader::ReplayDispatch dispatch = [&hook](std::uint64_t pc, const auto& registers) {
        hook(pc, registers.empty() ? 0 : registers.front().bits);
    };
    Reader::ReplayResult result = Reader::Replay(engine, *recording, choice, nullptr, dispatch);
    CHECK(result.Same());
    CHECK(result.unknown_reads == 0);
    CHECK(result.replayed.size() == 4);
    if (!result.Same()) {
        qInfo("%s\n%s", result.error.c_str(), written.c_str());
        for (const std::string& line : result.replayed) {
            qInfo("%s", line.c_str());
        }
    }
    // A script that says something else is not the same; one that reads another place cannot
    // be answered, and says so.
    choice.source = script("Count", 0x1000);
    result = Reader::Replay(engine, *recording, choice, nullptr, dispatch);
    CHECK(result.ran && !result.Same() && result.unknown_reads == 0);
    choice.source = script("count", 0x1004);
    result = Reader::Replay(engine, *recording, choice, nullptr, dispatch);
    CHECK(result.ran && !result.Same() && result.unknown_reads > 0);
    choice.source = "this is not Lua";
    result = Reader::Replay(engine, *recording, choice, nullptr, dispatch);
    CHECK(!result.ran && !result.error.empty());
    CHECK(!Reader::ParseRecording("something else\n", error));
    Reader::Registers::Cpu = kept;
}

/// The running game's script recorded to a file and replayed from it (reader/core/recording_run.h),
/// ended by a stop, by the game's end and before it began.
void TestRecordingRun() {
    Reader::Engine& engine = Reader::Engine::Instance();
    QTemporaryDir folder;
    const std::filesystem::path path(folder.filePath(QStringLiteral("録.rec")).toStdU16String());
    const auto content = [&path] {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    Reader::ScriptChoice choice;
    choice.name = "RUN.lua";
    // A window's layout is on the screen when the recording ends.
    choice.source = "reader.on_frame(function(frame)\n"
                    "    if frame % 2 ~= 0 then return end\n"
                    "    reader.emit({ text = 'n' .. mem.u8(0x1000) .. ' ' .. frame, window = 'w' })\n"
                    "    reader.layout('w', { space = { 640, 480 }, glyphs = { { 0, 0, 16, 16 } } })\n"
                    "end)\n";
    const auto files = [&choice](const std::string& name) {
        return name == choice.name ? std::optional(choice.source) : std::nullopt;
    };
    const auto reload = [&engine, &choice] { engine.Post([&engine, &choice] { engine.LoadProfile(choice); }); };
    const auto play = [&engine](int frames) {
        for (int i = 0; i < frames; ++i) {
            engine.OnFrame();
        }
    };
    const auto start = [&engine] {
        engine.StartDetached([](std::uint64_t, std::size_t size) { return std::string(size, '\1'); }, "RUN");
    };

    start();
    play(5);
    CHECK(!Reader::StopRecording());
    CHECK(!Reader::StartRecording(path, {}, reload).empty());
    CHECK(!Reader::StartRecording(path / "no folder" / "x.rec", {choice.name, {}}, reload).empty());
    CHECK(Reader::StartRecording(path, {choice.name, {}}, reload).empty());
    play(6);
    CHECK(Reader::StopRecording());
    CHECK(!Reader::StopRecording());
    std::string whole = content();
    CHECK(whole.ends_with("end 11\n"));
    play(4); // nothing is written after the end
    CHECK(content() == whole);

    // The game's end ends the recording, before the script goes.
    CHECK(Reader::StartRecording(path, {choice.name, {}}, reload).empty());
    play(3);
    engine.OnShutdown();
    whole = content();
    CHECK(whole.ends_with("end 18\n") && whole.find("\nl ") != std::string::npos);
    CHECK(whole.find("\nc ") == std::string::npos);
    engine.StopDetached();
    Reader::StopRecording();
    CHECK(content() == whole);

    const reader_core_cpu kept = Reader::Registers::Cpu;
    Reader::ReplayReport report = Reader::ReplayRecording("a.rec", whole, files);
    CHECK(report.verdict == Reader::ReplayReport::Verdict::Same);
    CHECK(report.text == "same     a.rec (RUN.lua, 2 texts)\n");
    CHECK(report.texts.size() == 2);
    choice.source.replace(choice.source.find("'n'"), 3, "'m'");
    report = Reader::ReplayRecording("a.rec", whole, files);
    CHECK(report.verdict == Reader::ReplayReport::Verdict::Changed && report.text.starts_with("CHANGED  a.rec"));
    report = Reader::ReplayRecording("a.rec", whole, [](const std::string&) { return std::nullopt; });
    CHECK(report.verdict == Reader::ReplayReport::Verdict::NotRun);
    Reader::Registers::SetCpu(kept);

    // Stopped before a frame came: the script is loaded again but no longer recorded.
    start();
    CHECK(Reader::StartRecording(path, {choice.name, {}}, reload).empty());
    CHECK(Reader::StopRecording());
    whole = content();
    play(2);
    CHECK(content() == whole);
    engine.StopDetached();
}

/// An address with two handlers is one hit of a recording, so a replay calls each handler as
/// often as the game did.
void TestRecordingTwoHandlers() {
    Reader::Engine& engine = Reader::Engine::Instance();
    const reader_core_register_name names[] = {{"r4", 0, READER_CORE_REGISTER_INTEGER, 32},
                                               {"r5", 1, READER_CORE_REGISTER_INTEGER, 32}};
    const reader_core_cpu kept = Reader::Registers::Cpu;
    Reader::Registers::SetCpu(reader_core_cpu{"test", 1, names, 2, 2, 0, 0xFFFFFFFFULL});
    const auto hook = [&engine](std::uint64_t r4, std::uint64_t r5) {
        const std::uint64_t values[] = {r4, r5};
        const reader_core_registers snapshot{0x8C001000, values, 2};
        engine.Dispatch(Reader::GuestRegisters{&snapshot});
    };
    Reader::ScriptChoice choice;
    choice.name = "TWO.lua";
    choice.source = "local calls = 0\n"
                    "reader.hook(0x8C001000, function(cpu)\n"
                    "    calls = calls + 1\n"
                    "    reader.emit({ text = 'first ' .. calls .. ' ' .. cpu.r4 })\n"
                    "end)\n"
                    "reader.hook(0x8C001000, function(cpu)\n"
                    "    calls = calls + 1\n"
                    "    reader.emit({ text = 'second ' .. calls .. ' ' .. cpu.r5 })\n"
                    "end)\n";
    Reader::RecordingHeader header;
    header.game = "TWO";
    header.script = choice.name;
    header.cpu = "2 0 ffffffff";
    std::string written;
    const auto recorder =
        std::make_shared<Reader::Recorder>(header, [&written](std::string_view text) { written += text; });
    const auto memory = [](std::uint64_t, std::size_t size) { return std::string(size, '\0'); };
    engine.StartDetached(memory, "TWO");
    engine.SetTrace(recorder);
    CHECK(engine.LoadProfile(choice));
    engine.OnFrame();
    hook(1, 2);
    hook(1, 3);
    engine.OnFrame();
    recorder->Finish(engine.Frame());
    engine.SetTrace(nullptr);
    engine.StopDetached();

    std::string error;
    const auto recording = Reader::ParseRecording(written, error);
    CHECK(recording && recording->complete);
    if (recording) {
        const auto hits = std::count_if(recording->segments.begin(), recording->segments.end(), [](const auto& segment) {
            return segment.kind == Reader::Recording::Segment::Kind::Hook;
        });
        CHECK(hits == 2);
        const auto replay = [&](const Reader::Recording& what) {
            return Reader::Replay(engine, what, choice, nullptr, [&hook](std::uint64_t, const auto& registers) {
                std::uint64_t r4 = 0;
                std::uint64_t r5 = 0;
                for (const auto& value : registers) {
                    (value.name == "r4" ? r4 : r5) = value.bits;
                }
                hook(r4, r5);
            });
        };
        const Reader::ReplayResult result = replay(*recording);
        CHECK(result.Same() && !result.PartlySame());
        CHECK(result.replayed.size() == 4);

        // Cut before its end, in the middle of the last line, and stopped at the size limit: each
        // replays and none of them counts as the same.
        const std::string no_end = written.substr(0, written.rfind("end "));
        for (const std::string& cut : {no_end, written.substr(0, written.size() - 1),
                                       no_end.substr(0, no_end.size() - 5), no_end + "truncated\n"}) {
            const auto partial = Reader::ParseRecording(cut, error);
            CHECK(partial && !partial->complete);
            if (partial) {
                const Reader::ReplayResult half = replay(*partial);
                CHECK(!half.Same() && half.PartlySame());
            }
        }
        // One that differs as far as it goes is changed, not partly the same.
        std::string other = no_end;
        other.replace(other.find("first 1"), 7, "other 1");
        const auto changed = Reader::ParseRecording(other, error);
        CHECK(changed && !replay(*changed).PartlySame());
        CHECK(!Reader::ParseRecording(no_end + "end soon\n", error));
    }
    Reader::Registers::Cpu = kept;
}

/// The watch of a folder the game writes its saves in (cores/libretro/save_watch.h).
void TestSaveWatch() {
    namespace fs = std::filesystem;
    using Clock = std::chrono::steady_clock;
    QTemporaryDir made;
    const fs::path root = made.path().toStdString();
    const fs::path first = root / "first";
    const fs::path second = root / "second";
    const auto write = [](const fs::path& file, const char* text) {
        fs::create_directories(file.parent_path());
        std::ofstream{file} << text;
    };
    Clock::time_point now = Clock::now();
    const auto later = [&now] { return now += std::chrono::seconds(3); };

    ReaderLibretro::SaveWatch top{false};
    CHECK(!top.Changed(first, later())); // not there yet
    write(first / "a.sav", "1");
    CHECK(!top.Changed(first, now + std::chrono::seconds(1))); // not looked at again so soon
    CHECK(top.Changed(first, later()));                        // the game's first save
    CHECK(!top.Changed(first, later()));
    write(first / "a.sav", "12");
    CHECK(top.Changed(first, later()));
    write(first / "below" / "b.sav", "1");
    CHECK(!top.Changed(first, later())); // a folder inside is not looked at
    fs::remove(first / "a.sav");
    CHECK(top.Changed(first, later()));

    ReaderLibretro::SaveWatch all{true};
    CHECK(!all.Changed(first, later()));
    write(first / "below" / "b.sav", "12");
    CHECK(all.Changed(first, later()));

    // A second game: its saves from before are no write, and nor is what the first one had.
    write(second / "c.sav", "123");
    write(first / "below" / "b.sav", "123");
    all.Reset();
    CHECK(!all.Changed(second, now)); // looked at once, whenever the last look was
    CHECK(!all.Changed(second, later()));
    write(second / "c.sav", "1");
    CHECK(all.Changed(second, later()));
    CHECK(!all.Changed({}, later()));
}

/// Settings › Cores' shelf against a list served on this computer: a list kept from before stays
/// when the address answers 404, a removed core with no copy on the disk is not said to be
/// installed, the cores folder stays locked for the whole of a download, and ending the program
/// during a download tells the page nothing more.
void TestCoreShelf() {
    namespace C = Home::Cores;
    QTemporaryDir home;
    const QString program = home.filePath(QStringLiteral("program"));
    const QString app = home.filePath(QStringLiteral("app"));
    const QString cores = program + QStringLiteral("/cores");
    QDir().mkpath(cores);
    QDir().mkpath(app + QStringLiteral("/cores/packed"));
    {
        QFile packed(app + QStringLiteral("/cores/packed/reader_core_packed.") + QFileInfo(QStringLiteral(HOME_TEST_CORE)).suffix());
        CHECK(packed.open(QIODevice::WriteOnly));
    }

    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost));
    const QString address = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    int index_status = 200;
    int downloads_open = 0;
    const QByteArray index = QByteArrayLiteral(R"({"format":1,"cores":[{"id":"listed","console":"test","system":"Test Console","releases":[)"
                                               R"({"revision":1,"api_version":)") +
                             QByteArray::number(READER_CORE_API_VERSION) + QByteArrayLiteral(R"(,"platforms":{")") + QByteArray::fromStdString(C::Platform) +
                             QByteArrayLiteral(R"(":{"url":")") + address.toUtf8() +
                             QByteArrayLiteral(R"(/core.zip","size":1000000,"sha256":")") + QByteArray(64, 'a') + QByteArrayLiteral(R"("}}}]},)") +
                             // A core larger than any disk.
                             QByteArrayLiteral(R"({"id":"huge","console":"huge","system":"Huge Console","releases":[{"revision":1,"api_version":)") +
                             QByteArray::number(READER_CORE_API_VERSION) + QByteArrayLiteral(R"(,"platforms":{")") + QByteArray::fromStdString(C::Platform) +
                             QByteArrayLiteral(R"(":{"url":")") + address.toUtf8() +
                             QByteArrayLiteral(R"(/core.zip","size":4000000000000000,"sha256":")") + QByteArray(64, 'a') + QByteArrayLiteral(R"("}}}]}]})");
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (QTcpSocket* socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                const QByteArray request = socket->readAll();
                if (request.contains("/core.zip")) {
                    // A download that never ends: the head and a little of the file.
                    ++downloads_open;
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nContent-Length: 1000000\r\n\r\n" + QByteArray(100, 'z'));
                    socket->flush();
                    return;
                }
                if (index_status == 200) {
                    socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(index.size()) + "\r\nConnection: close\r\n\r\n" + index);
                } else {
                    socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                }
                socket->disconnectFromHost();
            });
        }
    });

    const QByteArray index_before = qgetenv("READER_HOME_CORES_INDEX");
    const QByteArray key_before = qgetenv("READER_HOME_CORES_PUBKEY");
    const QByteArray cores_before = qgetenv("READER_HOME_CORES");
    qputenv("READER_HOME_CORES_INDEX", (address + QStringLiteral("/index.json")).toUtf8());
    qunsetenv("READER_HOME_CORES_PUBKEY");
    qunsetenv("READER_HOME_CORES");
    const auto wait = [](const std::function<bool()>& done) {
        QElapsedTimer timer;
        timer.start();
        while (!done() && timer.elapsed() < 8000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        return done();
    };
    const auto row_of = [](Home::CoreShelf& shelf, const QString& id) {
        for (const Home::CoreRow& row : shelf.Cores()) {
            if (row.id == id) {
                return row;
            }
        }
        return Home::CoreRow{};
    };
    const auto kept_cores = [&] {
        QFile kept(program + QStringLiteral("/core-index/public.json"));
        std::string why;
        const auto parsed = kept.open(QIODevice::ReadOnly) ? ::Cores::ParseIndex(kept.readAll().toStdString(), why) : std::nullopt;
        return parsed ? static_cast<int>(parsed->size()) : -1;
    };
    const auto locked = [&] {
        QLockFile probe(cores + QStringLiteral("/.lock"));
        probe.setStaleLockTime(0);
        return !probe.tryLock(0);
    };

    QStringList said;
    std::unique_ptr<Home::CoreShelf> shelf = Home::MakeCoreShelf(program, app, {});
    shelf->say = [&](const QString& text) { said.append(text); };

    // The list is fetched and kept.
    shelf->Refresh();
    CHECK(wait([&] { return shelf->Fetched(); }));
    CHECK(!shelf->Offline());
    CHECK(kept_cores() == 2);
    CHECK(row_of(*shelf, QStringLiteral("listed")).listed);

    // The address answers 404 for once: the kept list stays, and the page says it is offline.
    index_status = 404;
    shelf->Refresh();
    CHECK(wait([&] { return shelf->Fetched(); }));
    CHECK(shelf->Offline());
    CHECK(kept_cores() == 2);
    CHECK(row_of(*shelf, QStringLiteral("listed")).listed);

    // A core removed here that came with the program is put back; one with no copy on the disk
    // and none to download keeps its mark and is not said to be installed.
    const QString packed_mark = cores + QStringLiteral("/packed.disabled");
    const QString gone_mark = cores + QStringLiteral("/gone.disabled");
    for (const QString& mark : {packed_mark, gone_mark}) {
        QFile file(mark);
        CHECK(file.open(QIODevice::WriteOnly));
    }
    CHECK(row_of(*shelf, QStringLiteral("packed")).built_in_available);
    said.clear();
    shelf->Install({QStringLiteral("gone")});
    CHECK(QFile::exists(gone_mark));
    CHECK(said.size() == 1 && said.first().startsWith(QStringLiteral("Couldn't install")));
    said.clear();
    shelf->Install({QStringLiteral("packed")});
    CHECK(!QFile::exists(packed_mark));
    CHECK(said.size() == 1 && said.first().startsWith(QStringLiteral("Installed")));
    CHECK(!locked());

    // A batch that does not fit is not begun, the small core of it neither.
    CHECK(shelf->SpaceFor({QStringLiteral("listed")}).Enough());
    CHECK(shelf->SpaceFor({QStringLiteral("listed")}).needed == ::Cores::SpaceNeeded(1000000, 0));
    said.clear();
    shelf->Install({QStringLiteral("listed"), QStringLiteral("huge")});
    CHECK(!shelf->Work().busy);
    CHECK(downloads_open == 0);
    CHECK(said.size() == 1 && said.first().startsWith(QStringLiteral("Couldn't install 2 cores: ")));

    // While a core downloads the cores folder is locked, and putting another core back waits
    // for the download instead of taking the lock from it.
    {
        QFile file(packed_mark);
        CHECK(file.open(QIODevice::WriteOnly));
    }
    shelf->Install({QStringLiteral("listed")});
    CHECK(wait([&] { return shelf->Work().busy && downloads_open == 1; }));
    CHECK(locked());
    shelf->Install({QStringLiteral("packed")});
    CHECK(locked());
    CHECK(QFile::exists(packed_mark));
    CHECK(shelf->Work().busy);

    // The program ends during the download: the page hears nothing more, and the lock is let go.
    said.clear();
    int changes = 0;
    shelf->changed = [&] { ++changes; };
    shelf.reset();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    CHECK(said.isEmpty());
    CHECK(changes == 0);
    CHECK(!locked());

    // With nothing kept, a 404 still means no list is published yet: no cores, not offline.
    QDir(program + QStringLiteral("/core-index")).removeRecursively();
    shelf = Home::MakeCoreShelf(program, app, {});
    shelf->Refresh();
    CHECK(wait([&] { return shelf->Fetched(); }));
    CHECK(!shelf->Offline());
    CHECK(kept_cores() == 0);
    shelf.reset();

    const auto put_back = [](const char* name, const QByteArray& value) {
        if (value.isEmpty()) {
            qunsetenv(name);
        } else {
            qputenv(name, value);
        }
    };
    put_back("READER_HOME_CORES_INDEX", index_before);
    put_back("READER_HOME_CORES_PUBKEY", key_before);
    put_back("READER_HOME_CORES", cores_before);
}


/// A card's scene: the state moved out of the slot, found again, put back, and given up.
void TestScenes() {
    namespace Scenes = Home::Scenes;
    QTemporaryDir folder;
    const QString root = folder.filePath(QStringLiteral("scenes")), states = folder.filePath(QStringLiteral("states"));
    QDir().mkpath(states);
    const auto write = [](const QString& path, const char* what) {
        QFile file(path);
        CHECK(file.open(QIODevice::WriteOnly) && file.write(what) > 0);
    };
    const auto read = [](const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("none");
    };
    const auto name = [](int slot) { return QString::fromStdString(Saves::StateName("GAME", "TEST-00001", slot)); };
    const QString in_slot = states + u'/' + name(Scenes::Slot), own = states + u'/' + name(3), resume = states + u'/' + name(Saves::ResumeSlot);

    const QString id = Scenes::NewId();
    CHECK(id.size() == 16 && id != Scenes::NewId());
    CHECK(Scenes::IdOf(Scenes::LinkOf(id)) == id && Scenes::IdOf(Scenes::LinkOf(id) + u'/') == id);
    for (const char* bad : {"", "furoshiki://scene/", "furoshiki://scene/../../../../etc", "furoshiki://scene/0123456789abcdeg", "https://scene/0123456789abcdef",
                            "furoshiki://scene/0123456789abcdef0"}) {
        CHECK(Scenes::IdOf(QString::fromLatin1(bad)).isEmpty());
    }
    // A Dreamcast or DS state brings an old save back.
    CHECK(Scenes::Suits(QStringLiteral("psp")) && !Scenes::Suits(QStringLiteral("dreamcast")) && !Scenes::Suits(QStringLiteral("nds")));

    const Scenes::Scene scene{id, QStringLiteral("psp"), {}, QStringLiteral("TEST-00001"), QStringLiteral("/games/a.iso"), {}, QStringLiteral("一行"), 5};
    CHECK(!Scenes::Keep(root, scene, states).isEmpty()); // nothing in the slot
    CHECK(!Scenes::Find(root, id));
    write(own, "own");
    write(resume, "resume");
    write(in_slot, "scene");
    CHECK(Scenes::Keep(root, scene, states).isEmpty());
    CHECK(!QFile::exists(in_slot));
    const auto found = Scenes::Find(root, id);
    CHECK(found && found->console == scene.console && found->game == scene.game && found->path == scene.path && found->line == scene.line && found->made_ms == 5);
    CHECK(Scenes::Fetch(root, id, states) && Scenes::Fetch(root, id, states));
    CHECK(read(in_slot) == "scene");
    Scenes::Clear(states);
    CHECK(!QFile::exists(in_slot));
    CHECK(Scenes::Find(root, id).has_value());
    Scenes::Drop(root, QStringLiteral("..")); // not an ID: nothing goes
    CHECK(Scenes::Find(root, id).has_value());
    Scenes::Drop(root, id);
    CHECK(!Scenes::Find(root, id) && !Scenes::Fetch(root, id, states));

    // Compressed, and read back the same.
    const QByteArray big = QByteArray(200000, 'a') + "end";
    const auto keep = [&](qint64 made) {
        Scenes::Scene next = scene;
        next.id = Scenes::NewId();
        next.made_ms = made;
        write(in_slot, big.constData());
        CHECK(Scenes::Keep(root, next, states).isEmpty());
        return next.id;
    };
    const auto state_of = [&](const QString& of) { return root + u'/' + of + u'/' + name(Scenes::Slot); };
    const QString oldest = keep(10), middle = keep(20), newest = keep(30);
    CHECK(Scenes::Bytes(root) == 3 * big.size());
    Scenes::Tidy(root);
    CHECK(Scenes::Bytes(root) > 0 && Scenes::Bytes(root) < big.size() / 10);
    CHECK(!QFile::exists(state_of(oldest)) && QFile::exists(state_of(oldest) + QStringLiteral(".z")));
    CHECK(Scenes::Fetch(root, oldest, states) && read(in_slot) == big);
    Scenes::Clear(states);

    // Over the limit: the oldest go, the newest stays whatever its size, and nothing else is touched.
    const QString stranger = root + QStringLiteral("/notes"), beside = root + u'/' + oldest + QStringLiteral("/mine.txt");
    const QString save_like = root + u'/' + oldest + u'/' + name(3), no_note = root + QStringLiteral("/0123456789abcdef");
    QDir().mkpath(stranger);
    QDir().mkpath(no_note);
    write(stranger + u'/' + name(Scenes::Slot), "not a scene");
    write(no_note + u'/' + name(Scenes::Slot), "no note");
    write(beside, "mine");
    write(save_like, "another slot");
    const qint64 each = Scenes::Bytes(root) / 3;
    Scenes::Tidy(root, each * 2 + each / 2);
    CHECK(Scenes::Look(root, oldest) == Scenes::Found::Removed && !Scenes::Find(root, oldest) && !Scenes::Fetch(root, oldest, states));
    CHECK(Scenes::Look(root, middle) == Scenes::Found::Here && Scenes::Look(root, newest) == Scenes::Found::Here);
    Scenes::Tidy(root, 0);
    CHECK(Scenes::Look(root, middle) == Scenes::Found::Removed && Scenes::Look(root, newest) == Scenes::Found::Here);
    CHECK(read(beside) == "mine" && read(save_like) == "another slot");
    CHECK(read(stranger + u'/' + name(Scenes::Slot)) == "not a scene" && read(no_note + u'/' + name(Scenes::Slot)) == "no note");
    QFile::remove(state_of(newest) + QStringLiteral(".z"));
    CHECK(Scenes::Look(root, newest) == Scenes::Found::Deleted);
    CHECK(Scenes::Look(root, Scenes::NewId()) == Scenes::Found::Unknown && Scenes::Look(root, {}) == Scenes::Found::Unknown);
    Scenes::Drop(root, oldest);
    CHECK(read(beside) == "mine" && read(save_like) == "another slot");

    // A choice's state and the place kept before going back to it, each through its own slot.
    const QString choices = folder.filePath(QStringLiteral("choices")), places = choices + QStringLiteral("/places");
    const auto keep_place = [&](qint64 made, const QString& game) {
        Scenes::Scene place = scene;
        place.id = Scenes::NewId();
        place.made_ms = made;
        place.game = game;
        place.came = 3;
        place.origin = 77;
        write(states + u'/' + name(Scenes::PlaceSlot), "place");
        CHECK(Scenes::Keep(places, place, states, Scenes::PlaceSlot).isEmpty());
        return place.id;
    };
    write(in_slot, "scene");
    write(states + u'/' + name(Scenes::ChoiceSlot), "choice");
    CHECK(Scenes::Keep(choices, scene, states, Scenes::ChoiceSlot).isEmpty());
    CHECK(read(in_slot) == "scene" && !QFile::exists(states + u'/' + name(Scenes::ChoiceSlot)));
    CHECK(!Scenes::Newest(places, scene.game));
    const QString before = keep_place(10, scene.game), last = keep_place(20, scene.game);
    keep_place(30, QStringLiteral("TEST-00002"));
    const auto place = Scenes::Newest(places, scene.game);
    CHECK(place && place->id == last && place->came == 3 && place->origin == 77);
    Scenes::Drop(places, last);
    CHECK(Scenes::Newest(places, scene.game)->id == before);
    Scenes::Tidy(choices, 0); // the places are not the choices'
    CHECK(Scenes::Find(places, before) && Scenes::Fetch(choices, id, states, Scenes::ChoiceSlot));
    CHECK(read(states + u'/' + name(Scenes::ChoiceSlot)) == "choice" && read(in_slot) == "scene");
    Scenes::Clear(states, Scenes::ChoiceSlot);
    Scenes::Clear(states);
    // The player's own states were left alone throughout.
    CHECK(read(own) == "own" && read(resume) == "resume");
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir folder;
    TestWordWalk();
    TestShortcuts();
    TestCombos();
    TestOldSaves();
    TestDiscList();
    TestDeckGrips();
    TestGripsAsGameButtons();
    TestSavedPages();
    TestLayoutCloseAudioBackdate();
    TestIdentify();
    TestScriptChoice();
    TestRecording();
    TestRecordingTwoHandlers();
    TestRecordingRun();
    TestSaveWatch();
    TestScenes();
    TestCoreShelf();

    // Found by its name, loaded, checked.
    const QString built = QStringLiteral(HOME_TEST_CORE);
    const QString suffix = QFileInfo(built).suffix();
    CHECK(QFile::copy(built, folder.filePath(QStringLiteral("reader_core_test.") + suffix)));
    QFile::copy(built, folder.filePath(QStringLiteral("other_library.") + suffix));
    const QStringList found = Home::FindCores(folder.path());
    CHECK(found.size() == 1);
    Home::Core core;
    QString error;
    std::string session_error;
    CHECK(!Home::LoadCore(folder.filePath(QStringLiteral("nothing.so")), core, error));
    CHECK(!error.isEmpty());
    CHECK(Home::LoadCore(found.value(0), core, error));
    if (core.api == nullptr) {
        std::printf("FAILED: no core (%s)\n", qPrintable(error));
        return 1;
    }
    CHECK(QString::fromUtf8(core.info->system) == QStringLiteral("Test Console"));
    CHECK(Home::CheckCore(*core.api, *core.info).isEmpty());
    // What a careless core might say is refused.
    {
        reader_core_info wrong = *core.info;
        wrong.key = "";
        CHECK(!Home::CheckCore(*core.api, wrong).isEmpty());
        wrong = *core.info;
        reader_core_register_name names[] = {{"r9", 9, READER_CORE_REGISTER_INTEGER, 64}};
        wrong.cpu.names = names;
        wrong.cpu.name_count = 1;
        CHECK(!Home::CheckCore(*core.api, wrong).isEmpty());
        wrong = *core.info;
        wrong.cpu.hook_alignment = 3;
        CHECK(!Home::CheckCore(*core.api, wrong).isEmpty());
        wrong = *core.info;
        wrong.api_version = READER_CORE_API_VERSION + 1;
        CHECK(!Home::CheckCore(*core.api, wrong).isEmpty());
        reader_core_api short_api = *core.api;
        short_api.struct_size = 8;
        CHECK(!Home::CheckCore(short_api, *core.info).isEmpty());
        // A core that says it can do more than it has (discs, without disc_count) is refused;
        // one built before the additions (a shorter description) has none of them, and is fine.
        reader_core_api no_discs = *core.api;
        no_discs.disc_count = nullptr;
        CHECK(!Home::CheckCore(no_discs, *core.info).isEmpty());
        wrong = *core.info;
        wrong.struct_size = offsetof(reader_core_info, features);
        CHECK(Home::CheckCore(*core.api, wrong).isEmpty());
        CHECK(Home::Features(wrong) == 0 && Home::PortCount(wrong) == 1);
    }
    // Word-like game ID patterns still ignore documentation filenames and accept underscores.
    {
        const char* saved = Reader::ConsoleTraits::GameIdPattern;
        Reader::ConsoleTraits::GameIdPattern = "[A-Z0-9_]{2,32}";
        CHECK(ReaderApp::Catalog::TitleIdOf(QStringLiteral("RANCE10.lua")) == QStringLiteral("RANCE10"));
        CHECK(ReaderApp::Catalog::TitleIdOf(QStringLiteral("RANCE_01.lua")) == QStringLiteral("RANCE_01"));
        CHECK(!ReaderApp::Catalog::TitleIdOf(QStringLiteral("README.lua")).has_value());
        CHECK(!ReaderApp::Catalog::TitleIdOf(QStringLiteral("LICENSE.lua")).has_value());
        Reader::ConsoleTraits::GameIdPattern = saved;
    }
    // core.json: what the core says of itself, read back without the core.
    {
        CHECK(::Cores::CoreIdOfFile("reader_core_pcsx2.dll") == "pcsx2");
        CHECK(::Cores::CoreIdOfFile("libreader_core_eden.so") == "eden");
        CHECK(::Cores::CoreIdOfFile("reader_core_test.so") == "test");
        CHECK(::Cores::CoreIdOfFile("other_library.so").empty());
        const std::string json = Home::CoreJson(core, "test");
        Home::CoreManifest manifest;
        QString why;
        CHECK(Home::ParseCoreJson(QByteArray::fromStdString(json), manifest, why));
        CHECK(manifest.id == QStringLiteral("test"));
        CHECK(manifest.key == QString::fromUtf8(core.info->key));
        CHECK(manifest.system == QStringLiteral("Test Console"));
        CHECK(manifest.app == QString::fromUtf8(core.info->app_key));
        CHECK(manifest.api_version == READER_CORE_API_VERSION);
        CHECK(manifest.features == Home::Features(*core.info));
        // The script interface: the version the core gives, and 1 where it gives none or was built
        // before the field.
        const auto script_api_of = [&core](uint32_t said, std::size_t size) {
            reader_core_info info = *core.info;
            info.script_api = said;
            info.struct_size = static_cast<uint32_t>(size);
            Home::Core described = core;
            described.info = &info;
            const QByteArray text = QByteArray::fromStdString(Home::CoreJson(described, "test"));
            return QJsonDocument::fromJson(text).object().value(QStringLiteral("script_api")).toInt();
        };
        CHECK(manifest.script_api == 1);
        CHECK(script_api_of(0, sizeof(reader_core_info)) == 1);
        CHECK(script_api_of(2, sizeof(reader_core_info)) == 2);
        CHECK(script_api_of(2, offsetof(reader_core_info, script_api)) == 1);
        CHECK(manifest.ports == Home::PortCount(*core.info));
        CHECK(manifest.identifies == (core.api->identify != nullptr));
        CHECK(manifest.types.size() == static_cast<qsizetype>(core.info->file_type_count));
        CHECK(manifest.settings.size() == static_cast<qsizetype>(core.info->setting_count));
        for (qsizetype i = 0; i < manifest.settings.size(); ++i) {
            CHECK(manifest.settings[i].key == QString::fromUtf8(core.info->settings[i].key));
            CHECK(manifest.settings[i].choices.size() == static_cast<qsizetype>(core.info->settings[i].choice_count));
        }
        CHECK(!Home::ParseCoreJson("{\"format\":99,\"key\":\"x\",\"app\":\"y\"}", manifest, why));
        CHECK(!Home::ParseCoreJson("not json", manifest, why));
        TestCoreStore(core, built);
        // Found without loading: a core's own folder in the user-data folder wins over the same
        // core straight in the program's folder; the description is kept while the file is the same.
        QTemporaryDir place;
        const QString user = place.filePath(QStringLiteral("program/cores"));
        const QString app = place.filePath(QStringLiteral("app"));
        QDir().mkpath(user + QStringLiteral("/test"));
        QDir().mkpath(app + QStringLiteral("/cores"));
        QDir().mkpath(user + QStringLiteral("/.test.new"));
        CHECK(QFile::copy(built, app + QStringLiteral("/cores/reader_core_test.") + suffix));
        const QList<Home::InstalledCore> bundled =
            Home::FindInstalledCores(Home::CoreFolders({}, place.filePath(QStringLiteral("program")), app), user);
        CHECK(bundled.size() == 1 && !bundled.value(0).user_data);
        CHECK(QFile::copy(built, user + QStringLiteral("/test/reader_core_test.") + suffix));
        const QList<Home::InstalledCore> both =
            Home::FindInstalledCores(Home::CoreFolders({}, place.filePath(QStringLiteral("program")), app), user);
        CHECK(both.size() == 1 && both.value(0).user_data && both.value(0).id == QStringLiteral("test"));
        const QString cache = place.filePath(QStringLiteral("program/core-info"));
        CHECK(Home::StoredCoreJson(bundled.value(0), cache).isEmpty());
        Home::KeepCoreJson(bundled.value(0), cache, json);
        CHECK(Home::ParseCoreJson(Home::StoredCoreJson(bundled.value(0), cache), manifest, why));
        CHECK(manifest.key == QString::fromUtf8(core.info->key));
        // A core in a folder of its own says itself in core.json beside it.
        QFile beside(user + QStringLiteral("/test/core.json"));
        CHECK(beside.open(QIODevice::WriteOnly));
        beside.write(QByteArray::fromStdString(json));
        beside.close();
        CHECK(Home::StoredCoreJson(both.value(0), cache) == QByteArray::fromStdString(json));
        // A changed file is asked again.
        QFile changed(app + QStringLiteral("/cores/reader_core_test.") + suffix);
        CHECK(changed.open(QIODevice::Append));
        changed.write("x");
        changed.close();
        CHECK(Home::StoredCoreJson(bundled.value(0), cache).isEmpty());
        // Removing an override must not bring back the older packaged copy.
        const auto folders = Home::CoreFolders({}, place.filePath(QStringLiteral("program")), app);
        const ::Cores::CoresFolder store(user.toStdString());
        CHECK(store.Remove("test").empty());
        CHECK(Home::FindInstalledCores(folders, user).isEmpty());
        CHECK(QFileInfo::exists(bundled.first().binary));
        CHECK(QDir().mkpath(user + QStringLiteral("/test")));
        CHECK(QFile::copy(built, both.first().binary));
        CHECK(Home::FindInstalledCores(folders, user).value(0).user_data);
        CHECK(store.Remove("test", true).empty());
        store.ApplyPending();
        CHECK(Home::FindInstalledCores(folders, user).isEmpty());
    }
    // What it can do beyond the first version.
    CHECK(Home::Features(*core.info) == 127u);
    CHECK(Home::PortCount(*core.info) == 2);
    CHECK(Home::SettingFlags(*core.info, 1) == READER_CORE_SETTING_AT_START);
    CHECK(Home::SettingFlags(*core.info, 2) == READER_CORE_SETTING_PER_GAME);
    CHECK(Home::SettingFlags(*core.info, 9) == 0);
    // The names a core gives its choices, which the pages show (PlaySetting::Said).
    CHECK(Home::SettingChoiceLabel(*core.info, 1, 1) == QStringLiteral("Fast"));
    CHECK(Home::SettingChoiceLabel(*core.info, 0, 0).isEmpty() && Home::SettingChoiceLabel(*core.info, 1, 7).isEmpty());

    Home::CoreSession session(core);
    const QByteArray data = folder.filePath(QStringLiteral("data")).toUtf8();
    const reader_core_paths paths{sizeof(reader_core_paths), data.constData(), data.constData(), data.constData(),
                                  data.constData()};
    // Started only to identify files, it leaves the console of a game that runs as it was.
    Reader::Registers::HighestAddress = ~0ULL;
    Reader::ConsoleTraits::AppKey = "other-reader";
    CHECK(session.Start(paths, session_error));
    CHECK(Reader::Registers::HighestAddress == ~0ULL);
    CHECK(std::strcmp(Reader::ConsoleTraits::AppKey, "other-reader") == 0);

    // Its game, read by a profile.
    Seen seen;
    Reader::Engine::Instance().SetEventCallback([&](const Reader::TextEvent& event) {
        std::scoped_lock lock{seen.mutex};
        seen.events.push_back(event);
        seen.changed.notify_all();
    });
    session.SetProfileSource([](const std::string& id) -> std::optional<std::string> {
        return id == "TEST-00001" ? std::optional<std::string>(Profile) : std::nullopt;
    });
    session.SetPadSource([](uint32_t port, reader_core_pad& pad) {
        pad.connected = 1;
        pad.buttons = port == 0 ? 2 : 8;
    });
    // The additions' callbacks, each noted in order.
    Told told;
    std::string opened_path;
    session.SetSavesOpeningCallback([&](const Home::CoreSession::SavesOpening& saves) {
        if (saves.locations.size() == 1) {
            opened_path = saves.locations[0].path;
        }
        told.Add("opening " + saves.game_id + " " + std::to_string(saves.locations.size()));
        return 0;
    });
    session.SetGameListener([&](const std::string& id) { told.Add("loaded " + id); });
    session.SetSavesWrittenCallback([&](const std::string& id, const std::string& path, uint32_t kind) {
        told.Add("written " + id + " " + std::to_string(kind) + (path == opened_path ? "" : " elsewhere"));
    });
    session.SetRumbleCallback([&](uint32_t port, uint16_t strong, uint16_t weak) {
        told.Add("rumble " + std::to_string(port) + " " + std::to_string(strong) + " " + std::to_string(weak));
    });
    session.SetDiscCallback([&](int32_t index, int32_t result) {
        told.Add("disc " + std::to_string(index) + " " + std::to_string(result));
    });
    session.SetStateCallback([&](uint32_t what, int32_t slot, int32_t result, const std::string& message) {
        told.Add("state " + std::to_string(what) + " " + std::to_string(slot) + " " + std::to_string(result) +
                 (message.empty() ? "" : " " + message));
    });
    // Missing or unreadable game files are caught before passing them to a core
    // (MainWindow::Play checks first): nonexistent paths, dangling symlinks, and unreadable
    // files. A bare name without directory separators may be an installed title ID, and a
    // directory itself may be a game.
    {
        const auto missing = [&](const QString& path) {
            return Home::CoreSession::MissingGame(path.toStdString());
        };
        CHECK(missing(folder.filePath(QStringLiteral("no-such-game.iso"))).find("Couldn't find") != std::string::npos);
        CHECK(!missing(QString()).empty());
        CHECK(missing(QStringLiteral("game.test")).empty());
        CHECK(missing(QStringLiteral("PCSG00488")).empty());
        CHECK(missing(folder.path()).empty());
        QFile there(folder.filePath(QStringLiteral("ゲーム (Japan).iso")));
        CHECK(there.open(QIODevice::WriteOnly) && there.write("CD001", 5) == 5);
        there.close();
        CHECK(missing(there.fileName()).empty());
#if !defined(_WIN32)
        const QString dangling = folder.filePath(QStringLiteral("SteinsGate.iso"));
        CHECK(QFile::link(folder.filePath(QStringLiteral("moved/Steins;Gate (Japan).iso")), dangling));
        const std::string said = missing(dangling);
        CHECK(said.find("link") != std::string::npos && said.find("Steins;Gate (Japan).iso") != std::string::npos);
        const QString linked = folder.filePath(QStringLiteral("linked.iso"));
        CHECK(QFile::link(there.fileName(), linked));
        CHECK(missing(linked).empty());
        CHECK(there.setPermissions(QFileDevice::Permissions{}));
        if (!QFileInfo(there.fileName()).isReadable()) { // not as root, who reads everything
            CHECK(missing(there.fileName()).find("Couldn't read") != std::string::npos);
        }
        there.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
    }
    CHECK(!session.LoadGame("missing", session_error));
    CHECK(session.LoadGame("game.test", session_error));
    // Its console is the reader's once its game is loaded.
    CHECK(std::strcmp(Reader::ConsoleTraits::AppKey, "test-reader") == 0);
    CHECK(Reader::ConsoleTraits::LowerScreenWidth == 320.0f);
    CHECK(Reader::ConsoleTraits::ButtonPressMs == 50);
    CHECK(Reader::Registers::HighestAddress == 0xFFFFFFFFULL);
    CHECK(seen.WaitFor(3));
    {
        std::scoped_lock lock{seen.mutex};
        bool line = false, hooked = false, unaligned = false;
        for (const Reader::TextEvent& event : seen.events) {
            if (event.channel == "check") {
                unaligned = event.text.find("not a multiple of 4") != std::string::npos;
            } else if (event.channel == "hooked") {
                hooked = event.text == "フックの行" && event.speaker == "ABCD00003000 3000 0.5 2000 nil";
                if (!hooked) {
                    std::printf("hooked: %s / %s\n", event.text.c_str(), event.speaker.c_str());
                }
            } else {
                line = event.text == "テストの行";
            }
        }
        CHECK(line);
        CHECK(hooked);
        CHECK(unaligned);
    }
    CHECK(session.Running());
    CHECK(session.Title() == "Test Game");
    CHECK(Reader::Engine::Instance().GameId() == "TEST-00001");
    CHECK(Reader::Engine::Instance().HookCount() == 1);
    CHECK(Reader::Engine::Instance().MemoryRegions().size() == 1);
    // The program's controller, and a button the reader presses, reach the console.
    core.api->press_button(0, 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    const std::string pad = Reader::Engine::Instance().ReadMemory(0x4000, 8);
    CHECK(pad.size() == 8 && static_cast<unsigned char>(pad[0]) == 3);
    core.api->press_button(0, 0);
    // Settings as text, by key.
    const reader_core_setting_value values[] = {{"test.speed", "fast"}, {READER_CORE_SETTING_VOLUME, "40"}};
    core.api->apply_settings(values, 2);
    CHECK(MemoryText(0x5000) == "test.speed=fast\nsound.volume=40\n");

    // The save: asked for before the game was loaded, its writes told.
    CHECK(told.WaitFor("written TEST-00001 0"));
    CHECK(told.Index("opening TEST-00001 1") >= 0 && told.Index("opening TEST-00001 1") < told.Index("loaded TEST-00001"));
    CHECK(QFileInfo(QString::fromStdString(opened_path)).fileName() == QStringLiteral("TEST-00001"));
    CHECK(session.SaveLocations("TEST-00001").size() == 1 && session.SaveLocations("TEST-00001")[0].path == opened_path);
    CHECK(session.SaveLocations("OTHER-00002").empty());
    // The second controller, and the first's rumble while B is held.
    CHECK(told.WaitFor("rumble 0 65535 32768"));
    const std::string second = Reader::Engine::Instance().ReadMemory(0x4008, 8);
    CHECK(second.size() == 8 && static_cast<unsigned char>(second[0]) == 8);
    CHECK(session.SetPortDevice(1, 2));
    CHECK(!session.SetPortDevice(0, 2));
    // Discs.
    CHECK(session.DiscCount() == 2 && session.DiscCurrent() == 0 && session.DiscLabel(1) == "Disc 2");
    CHECK(session.InsertDisc(1));
    CHECK(told.WaitFor("disc 1 0"));
    CHECK(session.DiscCurrent() == 1);
    // The pointer, on the lower screen.
    session.Pointer(1, 0, READER_CORE_POINTER_PRESSED, 0.25f, 0.5f);
    {
        const std::string at = Reader::Engine::Instance().ReadMemory(0x7000, 16);
        int32_t values4[4] = {};
        std::memcpy(values4, at.data(), std::min<std::size_t>(at.size(), sizeof(values4)));
        CHECK(values4[0] == 1 && values4[1] == 1 && values4[2] == 250 && values4[3] == 500);
    }
    // Savestates, answered.
    CHECK(session.StateInfo(3).has_value() && !session.StateInfo(3)->exists);
    CHECK(session.SaveState(3));
    CHECK(told.WaitFor("state 0 3 0"));
    CHECK(session.StateInfo(3).has_value() && session.StateInfo(3)->exists && session.StateInfo(3)->saved_ms > 0);
    CHECK(session.LoadState(3));
    CHECK(told.WaitFor("state 1 3 0"));
    CHECK(session.LoadState(4));
    CHECK(told.WaitFor("state 1 4 1 nothing in that slot"));
    // The program's resume slot, and the ways a core may answer (the byte at 0x8000 of the test
    // core): each in a slot of its own, so that an answer is told from the others'.
    {
        const auto answer = [&](char how) { CHECK(session.Api().write_memory(0x8000, &how, 1) == 0); };
        const auto state_file = [&](int slot) {
            return QString::fromUtf8(data) + QStringLiteral("/TEST-00001.%1.state").arg(slot);
        };
        const auto bytes_of = [&](int slot) {
            QFile file(state_file(slot));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        CHECK(session.StateInfo(99).has_value() && !session.StateInfo(99)->exists);
        CHECK(session.SaveState(99));
        CHECK(told.WaitFor("state 0 99 0"));
        CHECK(session.StateInfo(99).has_value() && session.StateInfo(99)->exists);
        CHECK(session.LoadState(99));
        CHECK(told.WaitFor("state 1 99 0"));
        CHECK(!session.SaveState(11) && !session.SaveState(98));
        // A write that fails: the answer says so and the slot's file is the one of before.
        const QByteArray before = bytes_of(99);
        CHECK(!before.isEmpty());
        answer(2);
        CHECK(session.SaveState(99));
        CHECK(told.WaitFor("state 0 99 1 the state was not written"));
        CHECK(bytes_of(99) == before);
        CHECK(session.SaveState(5));
        CHECK(told.WaitFor("state 0 5 1 the state was not written"));
        CHECK(!QFile::exists(state_file(5)));
        // A late answer: nothing for a while, then the state and its answer.
        answer(1);
        CHECK(session.SaveState(6));
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        CHECK(told.Index("state 0 6 0") < 0);
        CHECK(told.WaitFor("state 0 6 0"));
        CHECK(QFile::exists(state_file(6)));
        // No answer at all: the state is written and nothing is told.
        answer(3);
        CHECK(session.SaveState(7));
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        CHECK(told.Index("state 0 7 0") < 0 && QFile::exists(state_file(7)));
        // A file the core does not take.
        answer(4);
        CHECK(session.LoadState(99));
        CHECK(told.WaitFor("state 1 99 1 the emulator did not take it"));
        answer(0);
    }
    // Patches.
    const auto patches = session.Patches("TEST-00001");
    CHECK(patches.size() == 2 && patches[0].name == "widescreen" && patches[0].on_by_default && !patches[1].on_by_default);
    CHECK(session.Patches("OTHER-00002").empty());

    session.Stop();
    CHECK(!session.Running());
    // What the emulator wrote of its own at the end was told, before the game stopped.
    CHECK(told.Index("written TEST-00001 1") > told.Index("written TEST-00001 0"));
    CHECK(session.TakeStopProblem().empty());

    // A running game the core gives up on: why is kept, once, and it is not a failed start.
    CHECK(session.LoadGame("breaks.test", session_error));
    for (int i = 0; i < 250 && !session.Ended(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(session.Ended());
    CHECK(session.TakeStartProblem().empty());
    CHECK(session.TakeStopProblem() == "The test core gave up");
    CHECK(session.TakeStopProblem().empty());
    session.Stop();
    Reader::Engine::Instance().SetEventCallback(nullptr);

    // A real core, where one is named: Station's (READER_HOME_STATION_CORE, built by
    // ../station/tools/reader/build-core.sh). It is loaded beside the test core, its description
    // checked and made the reader's; a game it cannot draw (there is no window here) ends at
    // once and says so. Its games themselves are played with tools/desktop.sh.
    if (const QString station = qEnvironmentVariable("READER_HOME_STATION_CORE"); !station.isEmpty()) {
        Home::Core ps1;
        CHECK(Home::LoadCore(station, ps1, error));
        if (ps1.api != nullptr) {
            CHECK(std::strcmp(ps1.info->key, "ps1") == 0);
            CHECK(std::strcmp(ps1.info->app_key, "station-reader") == 0);
            CHECK(ps1.info->cpu.name_count == 66 && ps1.info->cpu.value_count == 34);
            CHECK(ps1.info->button_count == 16 && ps1.info->file_type_count > 0);
            CHECK(ps1.api->grab != nullptr);
            Home::CoreSession ps1_session(ps1);
            const QByteArray ps1_data = folder.filePath(QStringLiteral("ps1")).toUtf8();
            const reader_core_paths ps1_paths{sizeof(reader_core_paths), ps1_data.constData(), ps1_data.constData(),
                                              ps1_data.constData(), ps1_data.constData()};
            CHECK(ps1_session.Start(ps1_paths, session_error));
            CHECK(ps1_session.LoadGame("no-such-disc.cue", session_error));
            CHECK(std::strcmp(Reader::ConsoleTraits::AppKey, "station-reader") == 0);
            CHECK(Reader::ConsoleTraits::ButtonYes == 13);
            CHECK(Reader::Registers::Cpu.hook_alignment == 4);
            for (int i = 0; i < 250 && !ps1_session.Ended(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            CHECK(ps1_session.Ended());
            char word[4];
            CHECK(ps1_session.Api().read_memory(0x80010000, word, sizeof(word)) == 0);
            ps1_session.Stop();
            std::printf("Station's core checked: %s\n", qPrintable(station));
        } else {
            std::printf("FAILED: Station's core did not load (%s)\n", qPrintable(error));
        }
    }
    // Flycast's core (READER_HOME_FLYCAST_CORE, ../flycast/tools/reader/build-core.sh), made from
    // its libretro build with the shared libretro host: its description, and a game it cannot
    // draw (no window here) ending at once.
    if (const QString flycast = qEnvironmentVariable("READER_HOME_FLYCAST_CORE"); !flycast.isEmpty()) {
        Home::Core dc;
        CHECK(Home::LoadCore(flycast, dc, error));
        if (dc.api != nullptr) {
            CHECK(std::strcmp(dc.info->key, "dc") == 0);
            CHECK(std::strcmp(dc.info->app_key, "flycast-reader") == 0);
            CHECK(dc.info->button_yes == 0); // A, as libretro's joypad has it
            CHECK(dc.api->identify != nullptr);
            Home::CoreSession dc_session(dc);
            const QByteArray dc_data = folder.filePath(QStringLiteral("dc")).toUtf8();
            const reader_core_paths dc_paths{sizeof(reader_core_paths), dc_data.constData(), dc_data.constData(),
                                             dc_data.constData(), dc_data.constData()};
            CHECK(dc_session.Start(dc_paths, session_error));
            char id[64] = {}, title[128] = {};
            CHECK(dc.api->identify("no-such-disc.chd", id, sizeof(id), title, sizeof(title)) != 0);
            CHECK(dc_session.LoadGame("no-such-disc.chd", session_error));
            CHECK(std::strcmp(Reader::ConsoleTraits::AppKey, "flycast-reader") == 0);
            for (int i = 0; i < 250 && !dc_session.Ended(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            CHECK(dc_session.Ended());
            dc_session.Stop();
            std::printf("Flycast's core checked: %s\n", qPrintable(flycast));
        } else {
            std::printf("FAILED: Flycast's core did not load (%s)\n", qPrintable(error));
        }
    }
    // Every core in a folder (READER_HOME_CORE_FOLDER: tools/desktop.sh links the built ones into
    // private/desktop/cores), loaded side by side in this one process: each describes itself
    // whole, is started and made the reader's, says a missing file is no game of its, takes a
    // game it cannot load (there is no window here either) and ends it, and stops.
    if (const QString cores = qEnvironmentVariable("READER_HOME_CORE_FOLDER"); !cores.isEmpty()) {
        const QStringList found = Home::FindCores(cores);
        CHECK(!found.isEmpty());
        std::vector<std::unique_ptr<Home::Core>> loaded; // kept loaded until the end, as in the program
        for (const QString& path : found) {
            auto real = std::make_unique<Home::Core>();
            if (!Home::LoadCore(path, *real, error) || real->api == nullptr) {
                std::printf("FAILED: %s did not load (%s)\n", qPrintable(path), qPrintable(error));
                ++failures;
                continue;
            }
            const reader_core_info& info = *real->info;
            const bool described = info.key != nullptr && *info.key != 0 && info.app_key != nullptr &&
                                   info.name != nullptr && info.screen_width > 0 && info.screen_height > 0 &&
                                   info.button_count > 0 && info.file_type_count > 0 && info.cpu.family != nullptr &&
                                   info.setting_count > 0; // registers only where hooks are (not Flycast's)
            CHECK(described);
            CHECK(real->api->identify != nullptr);
            Home::CoreSession real_session(*real);
            const QByteArray data = folder.filePath(QString::fromUtf8(info.key)).toUtf8();
            const reader_core_paths paths{sizeof(reader_core_paths), data.constData(), data.constData(),
                                          data.constData(), data.constData()};
            const bool started = real_session.Start(paths, session_error);
            CHECK(started);
            if (started) {
                const QByteArray missing = folder.filePath(QStringLiteral("no-such-game.") +
                                                           QString::fromUtf8(info.file_types[0])).toUtf8();
                char id[64] = {}, title[128] = {};
                CHECK(real->api->identify(missing.constData(), id, sizeof(id), title, sizeof(title)) != 0);
                if (std::strcmp(info.key, "3ds") == 0 && READER_CORE_HAS_FIELD(*real->api, save_locations)) {
                    // Asked before any game has started, its saves are in the folder it was given.
                    std::string where;
                    real->api->save_locations("0004000000078B00", [](void* context, const reader_core_save_location* at) {
                        *static_cast<std::string*>(context) = at->path;
                    }, &where);
                    CHECK(where.rfind(data.toStdString() + "/Azahar/sdmc/", 0) == 0);
                    std::printf("3DS saves: %s\n", where.c_str());
                }
                const bool asked_to_load = real_session.LoadGame(missing.constData(), session_error);
                if (std::strcmp(info.key, "nds") == 0 && asked_to_load) {
                    // The DS game's save, whether its core says where it is or not.
                    const auto spots = real_session.SaveLocations("TEST");
                    CHECK(spots.size() == 1 && spots[0].kind == READER_CORE_SAVE_FILE);
                    CHECK(!spots.empty() && QFileInfo(QString::fromStdString(spots[0].path)).fileName() ==
                                                QFileInfo(QString::fromUtf8(missing)).completeBaseName() + QStringLiteral(".sav"));
                }
                if (asked_to_load) {
                    CHECK(std::strcmp(Reader::ConsoleTraits::AppKey, info.app_key) == 0);
                    for (int i = 0; i < 500 && !real_session.Ended(); ++i) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                    CHECK(real_session.Ended());
                }
                real_session.Stop();
            }
            // Each of its own settings has a group on the console's page (cores/setting_groups.json);
            // the common ones (picture.*, sound.*, emulation.*) have none.
            static const QSet<QString> grouped = [] {
                QSet<QString> keys;
                QFile file(QStringLiteral(HOME_SETTING_GROUPS));
                if (file.open(QIODevice::ReadOnly)) {
                    for (const QJsonValue& group : QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("groups")).toArray()) {
                        for (const QJsonValue& key : group.toObject().value(QStringLiteral("keys")).toArray()) {
                            keys.insert(key.toString());
                        }
                    }
                }
                return keys;
            }();
            for (uint32_t i = 0; i < info.setting_count; ++i) {
                const QString key = QString::fromUtf8(info.settings[i].key);
                if (!key.startsWith(QStringLiteral("picture.")) && !key.startsWith(QStringLiteral("sound.")) &&
                    !key.startsWith(QStringLiteral("emulation.")) && info.settings[i].kind != READER_CORE_SETTING_TEXT &&
                    info.settings[i].kind != READER_CORE_SETTING_FOLDER && !grouped.contains(key)) {
                    std::printf("FAILED: %s has no group in cores/setting_groups.json\n", qPrintable(key));
                    ++failures;
                }
            }
            std::printf("%s's core checked (%s, %u settings, %u buttons): %s\n", info.name, info.key,
                        info.setting_count, info.button_count, qPrintable(path));
            loaded.push_back(std::move(real));
        }
    }
    std::printf(failures == 0 ? "All tests passed\n" : "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
