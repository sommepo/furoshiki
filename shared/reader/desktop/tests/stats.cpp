// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include "reader/desktop/reader_database.h"
#include "reader/desktop/settings.h"
#include "reader/desktop/stats.h"
#include "reader/desktop/tests/test_util.h"

using namespace ReaderApp;

namespace {

constexpr qint64 Minute = 60'000;
constexpr qint64 Hour = 60 * Minute;

TextLine Line(const QString& text, const QString& source,
              const QString& channel = QStringLiteral("dialogue")) {
    TextLine line;
    line.text = text;
    line.source_id = source;
    line.channel = channel;
    return line;
}

/// A tracker over a database in memory, with every moment in one made-up reading day.
struct Fixture {
    ReaderDatabase db{QStringLiteral(":memory:")};
    QString game{QStringLiteral("0100000000000001")};
    ActivityTracker tracker{db, game, [](qint64 ms) {
                                return QStringLiteral("day-%1").arg(ms / (24 * Hour));
                            }};
};

} // namespace

TEST_CASE("ActivityTracker: a line taken back and counted again", "[reader][stats]") {
    Fixture f;
    const qint64 now = 10 * 24 * Hour;
    const TextLine first = Line(Q(u"こんにちは。"), QStringLiteral("a"));
    const TextLine second = Line(Q(u"さようなら。"), QStringLiteral("b"));
    f.db.InsertLine(f.game, first, f.tracker.OnLine(first, now));
    f.db.InsertLine(f.game, second, f.tracker.OnLine(second, now + 1000));
    REQUIRE(f.tracker.Session()->characters == 10);

    // Unsaved, and by its source.
    REQUIRE(f.tracker.TakeBack(QStringLiteral("a"), {}) == 5);
    REQUIRE(f.tracker.Session()->characters == 5);
    REQUIRE(f.tracker.Session()->unique_characters == 5);
    REQUIRE(f.tracker.Session()->lines == 1);
    f.tracker.Flush();
    REQUIRE(f.db.Totals(f.game) == *f.tracker.Session());
    REQUIRE_FALSE(f.db.HasSeen(f.game, QStringLiteral("a")));
    // Once only.
    REQUIRE(f.tracker.TakeBack(QStringLiteral("a"), {}) == 0);
    REQUIRE(f.db.Totals(f.game).characters == 5);

    // By its text; a repeat, then, is new again.
    const auto entry = f.db.UncountedLineOf(f.game, {}, first.text);
    REQUIRE(entry);
    f.tracker.paused = true;
    const LineAccounting again = f.tracker.Count(entry->line, now + 2000);
    REQUIRE(f.tracker.paused);
    REQUIRE(again.counted);
    REQUIRE_FALSE(again.reread);
    f.db.SetLineCounted(entry->id, again);
    f.tracker.Flush();
    REQUIRE(f.db.Totals(f.game).characters == 10);
    REQUIRE_FALSE(f.db.UncountedLineOf(f.game, {}, first.text));

    // A paused line, counted by asking; the same again is a repeat.
    const TextLine paused = Line(Q(u"静かに。"), QStringLiteral("c"));
    f.db.InsertLine(f.game, paused, f.tracker.OnLine(paused, now + 3000));
    REQUIRE(f.db.Totals(f.game).characters == 10);
    const auto waiting = f.db.UncountedLineOf(f.game, QStringLiteral("c"), {});
    REQUIRE(waiting);
    REQUIRE(f.tracker.Count(waiting->line, now + 4000).counted);
    REQUIRE_FALSE(f.tracker.Count(waiting->line, now + 5000).counted);
    f.tracker.paused = false;

    // From a day and a session before this one: taken from those.
    const qint64 later = now + 3 * 24 * Hour;
    const TextLine next = Line(Q(u"次の日。"), QStringLiteral("d"));
    f.db.SetLineCounted(waiting->id, LineAccounting{3, false, true, f.tracker.CurrentSessionId()});
    f.db.InsertLine(f.game, next, f.tracker.OnLine(next, later));
    f.tracker.Flush();
    const qint64 before = f.db.Totals(f.game).characters;
    REQUIRE(f.tracker.TakeBack(QStringLiteral("b"), {}) == 5);
    REQUIRE(f.db.Totals(f.game).characters == before - 5);
}

TEST_CASE("ReaderDatabase: a half-written line leaves the backlog", "[reader][stats]") {
    Fixture f;
    const qint64 now = 10 * 24 * Hour;
    const auto lines = [&f] { return f.db.UncountedLineOf(f.game, {}, Q(u"あるいはオー")).has_value(); };
    const TextLine part = Line(Q(u"あるいはオー"), QStringLiteral("a"));
    f.db.InsertLine(f.game, part, f.tracker.OnLine(part, now));
    f.db.RemoveUncounted(f.game, part.text); // still counted: it stays
    f.tracker.TakeBack(QStringLiteral("a"), part.text);
    REQUIRE(lines());
    f.db.RemoveUncounted(f.game, part.text);
    REQUIRE_FALSE(lines());
    // Read while the clock was paused: never counted, and it goes all the same.
    f.tracker.paused = true;
    f.db.InsertLine(f.game, part, f.tracker.OnLine(part, now + 1000));
    REQUIRE(lines());
    f.db.RemoveUncounted(f.game, part.text);
    REQUIRE_FALSE(lines());
}

TEST_CASE("ReadingRules: only Japanese characters are counted", "[reader][stats]") {
    // Kana and kanji; not punctuation, the line break or a space.
    REQUIRE(ReadingRules::CountCharacters(Q(u"君の事は、\n忘れない。")) == 8);
    REQUIRE(ReadingRules::CountCharacters(Q(u"…君は旅人だ？\n道を見張れ")) == 10);
    // Nothing of signs, digits and Latin letters, in either width.
    REQUIRE(ReadingRules::CountCharacters(Q(u" a\tb　c d ")) == 0);
    REQUIRE(ReadingRules::CountCharacters(Q(u"！？「」（）、。・…―〜♪★ 123 １２３ abc ＡＢＣ %")) == 0);
    REQUIRE(ReadingRules::CountCharacters(Q(u"Lv.5の「剣」を3本")) == 4);
    // The long vowel mark and the iteration marks are part of words; so is half-width kana.
    REQUIRE(ReadingRules::CountCharacters(Q(u"コーヒー")) == 4);
    REQUIRE(ReadingRules::CountCharacters(Q(u"時々、ゝゞ")) == 4);
    REQUIRE(ReadingRules::CountCharacters(Q(u"ｶﾞｷ")) == 2);
    REQUIRE(ReadingRules::CountCharacters(Q(u"𠮷野家")) == 3);
    REQUIRE(ReadingRules::CountCharacters(QString()) == 0);
}

TEST_CASE("ReadingRules: a reading day starts at 04:01", "[reader][stats]") {
    const auto at = [](int hour, int minute, int second) {
        return QDateTime(QDate(2026, 3, 10), QTime(hour, minute, second)).toMSecsSinceEpoch();
    };
    REQUIRE(ReadingRules::ReadingDay(at(12, 0, 0)) == QStringLiteral("2026-03-10"));
    REQUIRE(ReadingRules::ReadingDay(at(4, 1, 0)) == QStringLiteral("2026-03-10"));
    REQUIRE(ReadingRules::ReadingDay(at(4, 0, 59)) == QStringLiteral("2026-03-09"));
    REQUIRE(ReadingRules::ReadingDay(at(0, 30, 0)) == QStringLiteral("2026-03-09"));
    REQUIRE_FALSE(ReadingRules::CharactersPerHour(100, 999).has_value());
    REQUIRE(ReadingRules::CharactersPerHour(100, 60'000) == 6000.0);
}

TEST_CASE("ActivityTracker: lines are counted; a source met again is rereading",
          "[reader][stats]") {
    Fixture f;
    qint64 now = 10 * Hour;
    const LineAccounting first = f.tracker.OnLine(Line(Q(u"こんにちは。"), QStringLiteral("a")), now);
    REQUIRE(first.counted);
    REQUIRE(first.characters == 5);
    REQUIRE_FALSE(first.reread);
    REQUIRE(first.session_id.has_value());
    // Shown again in the same session: the same reading, counted once. So are the same words
    // under another source, as a game gives them after a menu.
    const LineAccounting again =
        f.tracker.OnLine(Line(Q(u"こんにちは。"), QStringLiteral("a")), now + 1000);
    REQUIRE(again.reread);
    REQUIRE_FALSE(again.counted);
    REQUIRE_FALSE(
        f.tracker.OnLine(Line(Q(u" こんにちは。\n"), QStringLiteral("a2")), now + 1100).counted);
    // A line of signs alone is no reading.
    REQUIRE_FALSE(f.tracker.OnLine(Line(Q(u"……！？"), QStringLiteral("dots")), now + 1200).counted);
    const LineAccounting choice = f.tracker.OnLine(
        Line(Q(u"はい"), QStringLiteral("c"), QStringLiteral("choice")), now + 2000);
    REQUIRE(choice.counted);
    const LineAccounting blank = f.tracker.OnLine(Line(Q(u" 　\n"), QStringLiteral("b")), now);
    REQUIRE_FALSE(blank.counted);

    const ReadingCounters session = *f.tracker.Session();
    REQUIRE(session.characters == 5);
    REQUIRE(session.unique_characters == 5);
    REQUIRE(session.reread_characters == 0);
    REQUIRE(session.lines == 1);
    REQUIRE(session.choice_characters == 2);
    // Nothing is saved until it is flushed.
    REQUIRE(f.db.Totals().IsEmpty());
    f.tracker.Flush();
    REQUIRE(f.db.Totals() == session);
    REQUIRE(f.db.Totals(f.game) == session);
    REQUIRE(f.db.Totals(QStringLiteral("other")).IsEmpty());
    // Met again in a later session it is rereading, and counted as that.
    const LineAccounting later =
        f.tracker.OnLine(Line(Q(u"こんにちは。"), QStringLiteral("a")), now + 5 * Hour);
    REQUIRE(later.reread);
    REQUIRE(later.counted);
    REQUIRE(f.tracker.Session()->reread_characters == 5);
    // The app closed and opened within a session: the database knows what the session
    // counted, and a line of it is still not counted twice.
    {
        ReaderDatabase db(QStringLiteral(":memory:"));
        const auto day = [](qint64) { return QStringLiteral("day"); };
        ActivityTracker before(db, f.game, day);
        const TextLine line = Line(Q(u"道を見張れ"), QStringLiteral("s"));
        const LineAccounting counted = before.OnLine(line, now);
        db.InsertLine(f.game, line, counted);
        before.Flush();
        ActivityTracker after(db, f.game, day);
        REQUIRE_FALSE(after.OnLine(line, now + 1000).counted);
    }
}

TEST_CASE("ActivityTracker: time accrues only while reading, in small steps", "[reader][stats]") {
    Fixture f;
    qint64 now = 10 * Hour;
    // No narrative yet: time does not count.
    f.tracker.OnHeartbeat(now, true);
    f.tracker.OnLine(Line(Q(u"一行目"), QStringLiteral("a")), now);
    f.tracker.OnHeartbeat(now + 1000, true);
    REQUIRE(f.tracker.Session()->active_ms == 1000);
    // Not in front: nothing.
    f.tracker.OnHeartbeat(now + 2000, false);
    REQUIRE(f.tracker.Session()->active_ms == 1000);
    // A heartbeat that comes late credits five seconds at most.
    f.tracker.OnHeartbeat(now + 62'000, true);
    REQUIRE(f.tracker.Session()->active_ms == 6000);
    // Past the idle timeout nothing counts until there is activity again.
    f.tracker.OnHeartbeat(now + 6 * Minute, true);
    f.tracker.OnHeartbeat(now + 6 * Minute + 1000, true);
    REQUIRE(f.tracker.Session()->active_ms == 6000);
    f.tracker.OnLine(Line(Q(u"二行目"), QStringLiteral("b")), now + 7 * Minute);
    f.tracker.OnHeartbeat(now + 7 * Minute + 1000, true);
    REQUIRE(f.tracker.Session()->active_ms == 7000);
    // An interaction keeps the clock going without a new line.
    f.tracker.OnInteraction(now + 11 * Minute);
    f.tracker.OnHeartbeat(now + 15 * Minute, true);
    f.tracker.OnHeartbeat(now + 15 * Minute + 1000, true);
    REQUIRE(f.tracker.Session()->active_ms == 13'000);
    // Paused by hand: neither characters nor time.
    f.tracker.paused = true;
    REQUIRE_FALSE(f.tracker.OnLine(Line(Q(u"三行目"), QStringLiteral("c")), now + 16 * Minute).counted);
    f.tracker.OnHeartbeat(now + 16 * Minute, true);
    REQUIRE(f.tracker.Session()->active_ms == 13'000);
}

TEST_CASE("ActivityTracker: a long line is read for longer than the idle timeout", "[reader][stats]") {
    Fixture f;
    f.tracker.idle_timeout_ms = 30'000;
    const auto wait = [&f](qint64 from, int seconds) {
        for (int i = 1; i <= seconds; ++i) {
            f.tracker.OnHeartbeat(from + i * 1000, true);
        }
        return from + seconds * 1000;
    };
    // Sixty characters: 111 seconds, then the clock stops.
    qint64 now = 10 * Hour;
    f.tracker.OnLine(Line(QString(60, QChar(0x3042)), QStringLiteral("a")), now);
    now = wait(now, 200);
    REQUIRE(f.tracker.Session()->active_ms == 111'000);
    // A short line after it: the idle timeout again.
    f.tracker.OnLine(Line(Q(u"一行"), QStringLiteral("b")), now);
    wait(now, 200);
    REQUIRE(f.tracker.Session()->active_ms == 141'000);
}

TEST_CASE("ActivityTracker: a long break starts a new session", "[reader][stats]") {
    Fixture f;
    qint64 now = 10 * Hour;
    const qint64 first = *f.tracker.OnLine(Line(Q(u"一"), QStringLiteral("a")), now).session_id;
    const qint64 same =
        *f.tracker.OnLine(Line(Q(u"二"), QStringLiteral("b")), now + 3 * Hour).session_id;
    REQUIRE(same == first);
    const qint64 next =
        *f.tracker.OnLine(Line(Q(u"三"), QStringLiteral("c")), now + 8 * Hour).session_id;
    REQUIRE(next != first);
    f.tracker.Flush();
    const QList<SessionRecord> sessions = f.db.Sessions();
    REQUIRE(sessions.size() == 2);
    // Newest first; the earlier one was closed at its last activity.
    REQUIRE(sessions.at(0).id == next);
    REQUIRE_FALSE(sessions.at(0).ended.has_value());
    REQUIRE(sessions.at(1).ended == now + 3 * Hour);
    REQUIRE(sessions.at(1).counters.characters == 2);

    // A tracker started later (the app was restarted) picks an open session up again.
    ActivityTracker restarted(f.db, f.game);
    const qint64 resumed =
        *restarted.OnLine(Line(Q(u"四"), QStringLiteral("d")), now + 9 * Hour).session_id;
    REQUIRE(resumed == next);
    REQUIRE(restarted.Session()->characters == 2);
}

TEST_CASE("ReaderDatabase: where the last session of a game begins", "[reader][stats]") {
    ReaderDatabase db(QStringLiteral(":memory:"));
    const QString game = QStringLiteral("0100000000000001");
    REQUIRE(db.FirstLineOfLastSession(game) == -1);
    // Lines read while the statistics were paused belong to no session.
    db.InsertLine(game, Line(Q(u"一"), QStringLiteral("s:1")), {});
    REQUIRE(db.FirstLineOfLastSession(game) == -1);
    const qint64 before = db.CreateSession(game, 1000);
    const qint64 last = db.CreateSession(game, 9000);
    db.InsertLine(game, Line(Q(u"二"), QStringLiteral("s:2")), LineAccounting{1, false, true, before});
    const qint64 first = db.InsertLine(game, Line(Q(u"三"), QStringLiteral("s:3")), LineAccounting{1, false, true, last});
    db.InsertLine(game, Line(Q(u"四"), QStringLiteral("s:4")), LineAccounting{1, false, true, last});
    db.InsertLine(game, Line(Q(u"五"), QStringLiteral("s:5")), {});
    db.InsertLine(QStringLiteral("other"), Line(Q(u"六"), QStringLiteral("s:6")), LineAccounting{1, false, true, last + 1});
    REQUIRE(db.FirstLineOfLastSession(game) == first);
}

TEST_CASE("ReaderDatabase: the backlog keeps lines with their ruby", "[reader][stats]") {
    ReaderDatabase db(QStringLiteral(":memory:"));
    const QString game = QStringLiteral("0100000000000001");
    db.SetGameTitle(game, Q(u"テスト"));
    TextLine line = Line(Q(u"漢字を読む"), QStringLiteral("s:1"));
    line.speaker = Q(u"先生");
    line.ruby = {{0, 2, Q(u"かんじ")}};
    line.meta.insert(QStringLiteral("k"), QStringLiteral("v"));
    line.timestamp = 123;
    const qint64 first = db.InsertLine(game, line, LineAccounting{5, false, true, 1});
    const qint64 second = db.InsertLine(
        game, Line(Q(u"100%_本気"), QStringLiteral("s:2")), LineAccounting{6, true, true, 1});
    db.InsertLine(QStringLiteral("other"), Line(Q(u"別"), QStringLiteral("x")), {});
    REQUIRE(db.LineCount(game) == 2);

    const QList<BacklogEntry> recent = db.RecentLines(game, 10);
    REQUIRE(recent.size() == 2);
    REQUIRE(recent.at(0).id == second);
    REQUIRE(recent.at(0).reread);
    REQUIRE(recent.at(1).id == first);
    REQUIRE(recent.at(1).line.text == Q(u"漢字を読む"));
    REQUIRE(recent.at(1).line.speaker == Q(u"先生"));
    REQUIRE(recent.at(1).line.ruby == line.ruby);
    REQUIRE(recent.at(1).line.meta == line.meta);
    REQUIRE(recent.at(1).line.timestamp == 123);
    REQUIRE(recent.at(1).characters == 5);
    REQUIRE(db.RecentLines(game, 10, second).size() == 1);
    REQUIRE(db.RecentLines(game, 1).size() == 1);
    REQUIRE(db.LinesAfter(game, first - 1, 10).size() == 2);
    REQUIRE(db.LinesAfter(game, first - 1, 1).at(0).id == first);
    REQUIRE(db.LinesAfter(game, first, 10).at(0).id == second);
    REQUIRE(db.LinesAfter(game, second, 10).isEmpty());

    REQUIRE(db.SearchLines(game, Q(u"読"), 10).size() == 1);
    REQUIRE(db.SearchLines(game, Q(u"先生"), 10).size() == 1);
    // What would be a wildcard is looked for as written.
    REQUIRE(db.SearchLines(game, QStringLiteral("%"), 10).size() == 1);
    REQUIRE(db.SearchLines(game, QStringLiteral("0%_"), 10).size() == 1);
    REQUIRE(db.SearchLines(game, QStringLiteral("_"), 10).size() == 1);
    REQUIRE(db.SearchLines(game, Q(u"無い"), 10).isEmpty());
}

TEST_CASE("ReaderDatabase: starred lines, and a star kept when repeats go", "[reader][stats]") {
    ReaderDatabase db(QStringLiteral(":memory:"));
    const QString game = QStringLiteral("g");
    const auto add = [&](const QString& text) { return db.InsertLine(game, Line(text, text), LineAccounting{}); };
    const qint64 kept = add(Q(u"一"));
    const qint64 repeat = add(Q(u"一"));
    const qint64 last = add(Q(u"二一"));
    db.SetLineStarred(repeat, true);
    db.SetLineStarred(repeat, true);
    db.SetLineStarred(last, true);
    CHECK(db.RecentLines(game, 10, {}, true).size() == 2);
    CHECK(db.RecentLines(game, 10, last, true).size() == 1);
    CHECK(db.LinesAfter(game, repeat, 10, true).size() == 1);
    CHECK(db.SearchLines(game, Q(u"一"), 10, true).size() == 2);
    CHECK_FALSE(db.LineById(kept)->starred);

    REQUIRE(db.ClearDuplicateLines(game) == 1);
    CHECK(db.LineById(kept)->starred);
    db.SetLineStarred(last, false);
    const auto left = db.RecentLines(game, 10, {}, true);
    REQUIRE(left.size() == 1);
    CHECK(left.at(0).id == kept);
    CHECK(left.at(0).starred);
}

TEST_CASE("ReaderDatabase: choices with the answers given", "[reader][stats][choices]") {
    ReaderDatabase db(QStringLiteral(":memory:"));
    const QString game = QStringLiteral("g");
    const auto add = [&](const QString& text, bool choice = false) {
        ReaderApp::TextLine line = Line(text, text);
        line.channel = choice ? QStringLiteral("choice") : QStringLiteral("dialogue");
        return db.InsertLine(game, line, LineAccounting{});
    };
    CHECK(db.LastChoice(game) == 0);
    CHECK(db.Choices(game).isEmpty());
    // From before answers were kept: the lines round it say what they can.
    const qint64 asked = add(Q(u"行く？"));
    const qint64 old = add(Q(u"行く\n行かない"), true);
    add(Q(u"行かない"));
    const qint64 before = add(Q(u"見る？"));
    const qint64 first = add(Q(u"はい\nいいえ"), true);
    db.AddChoice(first, before, 1, old);
    db.SetChoiceAnswer(first, 1);
    db.SetChoiceState(first, QStringLiteral("abc"));
    const qint64 again = add(Q(u"はい\nいいえ"), true);
    db.AddChoice(again, 0, 3, first);
    const qint64 late = add(Q(u"そう？"));
    db.SetChoiceBefore(again, late);

    CHECK(db.LastChoice(game) == again);
    QList<ReaderApp::ChoiceRow> rows = db.Choices(game);
    REQUIRE(rows.size() == 3);
    CHECK_FALSE(rows[0].known);
    CHECK((rows[0].before == asked && rows[0].before_text == Q(u"行く？") && rows[0].next == Q(u"行かない") && rows[0].answer == -1));
    CHECK((rows[1].known && rows[1].answer == 1 && rows[1].came == 1 && rows[1].origin == old && rows[1].state == QStringLiteral("abc")));
    CHECK((rows[1].before_text == Q(u"見る？") && rows[1].next.isEmpty()));
    CHECK((rows[2].answer == -1 && rows[2].came == 3 && rows[2].origin == first && rows[2].before_text == Q(u"そう？")));

    SECTION("another answer is no repeat") {
        db.SetChoiceAnswer(again, 0);
        CHECK(db.DuplicateLineCount(game) == 0);
    }
    SECTION("a repeat gives what it knows to the one that stays") {
        db.SetChoiceState(again, QStringLiteral("def"));
        REQUIRE(db.ClearDuplicateLines(game) == 1);
        rows = db.Choices(game);
        REQUIRE(rows.size() == 2);
        CHECK((rows[1].id == first && rows[1].answer == 1 && rows[1].state == QStringLiteral("def") && rows[1].before == before));
    }
}

TEST_CASE("ReaderDatabase: totals, deleting and clearing", "[reader][stats]") {
    Fixture f;
    qint64 now = 30 * Hour;
    f.db.SetGameTitle(f.game, Q(u"ゲーム"));
    f.tracker.OnLine(Line(Q(u"一二三"), QStringLiteral("a")), now);
    f.tracker.OnHeartbeat(now + 2000, true);
    // Later the same reading day, in the same session.
    f.tracker.OnLine(Line(Q(u"四五"), QStringLiteral("b")), now + 2 * Hour);
    f.tracker.Flush();
    ActivityTracker other(f.db, QStringLiteral("0100000000000002"),
                          [](qint64) { return QStringLiteral("day-1"); });
    other.OnLine(Line(Q(u"六七八九"), QStringLiteral("z")), now);
    other.Flush();

    REQUIRE(f.db.Totals().characters == 9);
    REQUIRE(f.db.Totals(f.game).characters == 5);
    REQUIRE(f.db.DayTotals(QStringLiteral("day-1")).characters == 9);
    REQUIRE(f.db.DayTotals(QStringLiteral("day-1"), f.game).characters == 5);
    const auto games = f.db.AllGameTotals();
    REQUIRE(games.size() == 2);
    REQUIRE(games.at(0).counters.characters == 5);
    REQUIRE(games.at(0).title == Q(u"ゲーム"));
    // A game without a known title goes by its ID.
    REQUIRE(games.at(1).title == QStringLiteral("0100000000000002"));
    REQUIRE(f.db.DailyHistory().size() == 1);
    REQUIRE(f.db.HasSeen(f.game, QStringLiteral("a")));
    REQUIRE_FALSE(f.db.HasSeen(f.game, QStringLiteral("z")));

    const QJsonObject exported = f.db.ExportActivityJson();
    REQUIRE(exported.value(QStringLiteral("sessions")).toArray().size() == 2);
    REQUIRE(exported.value(QStringLiteral("total")).toObject().value(QStringLiteral("characters")).toInt() == 9);
    const QString csv = f.db.ExportSessionsCsv();
    REQUIRE(csv.count(u'\n') == 3);
    REQUIRE(csv.contains(Q(u",\"ゲーム\",")));

    const qint64 session = f.db.Sessions(f.game).first().id;
    f.db.DeleteSession(session);
    REQUIRE(f.db.Totals().characters == 4);
    f.db.ClearActivity();
    REQUIRE(f.db.Totals().IsEmpty());
    REQUIRE(f.db.Sessions().isEmpty());
    // Clearing never touches what counts as read already.
    REQUIRE(f.db.HasSeen(f.game, QStringLiteral("a")));
}

TEST_CASE("ReaderDatabase: what was counted by the older rule is counted again",
          "[reader][stats]") {
    ReaderDatabase db(QStringLiteral(":memory:"));
    const QString game = QStringLiteral("0100000000000001");
    const qint64 ts = QDateTime(QDate(2026, 10, 1), QTime(12, 0)).toMSecsSinceEpoch();
    const QString day = ReadingRules::ReadingDay(ts);
    const qint64 session = db.CreateSession(game, ts);
    // As the older rule counted them: every character that is not a space.
    TextLine first = Line(Q(u"…君は旅人だ？"), QStringLiteral("a"));
    TextLine signs = Line(Q(u"……！"), QStringLiteral("b"));
    TextLine again = Line(Q(u"道を、見張れ。"), QStringLiteral("c"));
    TextLine choice = Line(Q(u"はい！"), QStringLiteral("d"), QStringLiteral("choice"));
    for (TextLine* line : {&first, &signs, &again, &choice}) {
        line->timestamp = ts;
    }
    db.InsertLine(game, first, LineAccounting{7, false, true, session});
    db.InsertLine(game, signs, LineAccounting{3, false, true, session});
    db.InsertLine(game, again, LineAccounting{7, true, true, session});
    db.InsertLine(game, choice, LineAccounting{3, false, true, session});
    db.AddActivity(session, game, day, ReadingCounters{60000, 17, 10, 7, 3, 3}, ts);

    db.RecountCharacters();
    // 君は旅人だ 5, nothing, 道を見張れ 5 (reread), はい 2 (a choice); the line of signs is gone.
    REQUIRE(db.Totals(game) == ReadingCounters{60000, 10, 5, 5, 2, 2});
    // A second time changes nothing.
    db.RecountCharacters();
    REQUIRE(db.Totals(game) == ReadingCounters{60000, 10, 5, 5, 2, 2});
}

TEST_CASE("ReaderDatabase: the record sent to the save sync service", "[reader][stats]") {
    QTemporaryDir folder;
    ReaderDatabase db(folder.filePath(QStringLiteral("reader.db")));
    const QString game = TestGame;
    const QString other = TestOtherGame;
    REQUIRE(db.StatsRecord().value(QStringLiteral("days")).toArray().isEmpty());
    const qint64 s1 = db.CreateSession(game, 1000);
    const qint64 s2 = db.CreateSession(game, 5000);
    const qint64 s3 = db.CreateSession(other, 2000);
    db.AddActivity(s1, game, QStringLiteral("2026-10-01"), ReadingCounters{60000, 100, 80, 20, 5, 7}, 1500);
    db.AddActivity(s2, game, QStringLiteral("2026-10-01"), ReadingCounters{30000, 50, 50, 0, 2, 0}, 5800);
    db.AddActivity(s2, game, QStringLiteral("2026-10-02"), ReadingCounters{10000, 10, 10, 0, 1, 0}, 5900);
    db.AddActivity(s3, other, QStringLiteral("2026-10-02"), ReadingCounters{5000, 4, 4, 0, 1, 0}, 2100);
    db.SetGameTitle(game, Q(u"大逆転裁判1&2"));
    db.SetGameTitle(QStringLiteral("0100000000000009"), QStringLiteral("nothing was read of this"));

    const QJsonObject record = db.StatsRecord();
    const QJsonArray days = record.value(QStringLiteral("days")).toArray();
    REQUIRE(days.size() == 3);
    // By day, then by game; two sessions of a day are one entry that says so.
    const QJsonObject first = days.at(0).toObject();
    REQUIRE(first.value(QStringLiteral("day")).toString() == QStringLiteral("2026-10-01"));
    REQUIRE(first.value(QStringLiteral("game")).toString() == game);
    REQUIRE(first.value(QStringLiteral("active_ms")).toInteger() == 90000);
    REQUIRE(first.value(QStringLiteral("chars")).toInteger() == 150);
    REQUIRE(first.value(QStringLiteral("unique_chars")).toInteger() == 130);
    REQUIRE(first.value(QStringLiteral("reread_chars")).toInteger() == 20);
    REQUIRE(first.value(QStringLiteral("lines")).toInteger() == 7);
    REQUIRE(first.value(QStringLiteral("choice_chars")).toInteger() == 7);
    REQUIRE(first.value(QStringLiteral("sessions")).toInteger() == 2);
    REQUIRE(days.at(1).toObject().value(QStringLiteral("day")).toString() == QStringLiteral("2026-10-02"));
    REQUIRE(days.at(2).toObject().value(QStringLiteral("day")).toString() == QStringLiteral("2026-10-02"));
    // The names of the games that were read, and of no other.
    const QJsonObject games = record.value(QStringLiteral("games")).toObject();
    REQUIRE(games.size() == 1);
    REQUIRE(games.value(game).toString() == Q(u"大逆転裁判1&2"));
    // Cleared here, it is gone from the next record: the record is the whole of it.
    db.ClearActivity(game);
    REQUIRE(db.StatsRecord().value(QStringLiteral("days")).toArray().size() == 1);

    // The install's ID is made up once and kept.
    ReaderSettings settings(folder.filePath(QStringLiteral("reader.ini")));
    const QString install = settings.StatsInstall();
    REQUIRE(QRegularExpression(QStringLiteral("^[0-9a-f]{16}$")).match(install).hasMatch());
    REQUIRE(ReaderSettings(folder.filePath(QStringLiteral("reader.ini"))).StatsInstall() == install);
}

TEST_CASE("SessionSummary: a session in a few characters", "[reader][stats]") {
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    ReadingCounters counters;
    counters.characters = 1234;
    counters.active_ms = 30'000;
    // Too little reading for a speed worth showing.
    REQUIRE(SessionSummary::Format(counters) == Q(u"1,234字 · <1m"));
    counters.active_ms = 12 * Minute;
    REQUIRE(SessionSummary::Format(counters) == Q(u"1,234字 · 6,170/h · 12m"));
    REQUIRE(SessionSummary::Format(counters, true) == Q(u"paused · 1,234字 · 6,170/h · 12m"));
    REQUIRE(SessionSummary::Format(counters, false, 5000, -1) == Q(u"1,234/5,000字 · 6,170/h · 12m"));
    REQUIRE(SessionSummary::Format(counters, false, 5000, 2500) == Q(u"1,234字 · 6,170/h · 12m · 2,500/5,000字"));
    REQUIRE(SessionSummary::Duration(65 * Minute) == QStringLiteral("1h05m"));
    REQUIRE(SessionSummary::Duration(0) == QStringLiteral("<1m"));
}

// A long text read by scrolling: every stop shows mostly what the stop before showed.
namespace {
const QString MailRow1 = Q(u"今日は実験の日だからラボに来てほしいのだが");
const QString MailRow2 = Q(u"途中でドクターペッパーを買ってきてくれると助かる");
const QString MailRow3 = Q(u"それから電話レンジの件はまだ誰にも話していない");
const QString MailRow4 = Q(u"くれぐれも機関の連中には気づかれないようにな");
const QString MailRow5 = Q(u"エルプサイコングルゥ");
} // namespace

TEST_CASE("ReadingRules: what stood in the lines just before is not new", "[reader][stats]") {
    using ReadingRules::CountCharacters;
    using ReadingRules::WithoutOverlap;
    const QString first = MailRow1 + MailRow2 + MailRow3;
    const QString second = MailRow2 + MailRow3 + MailRow4;
    REQUIRE(WithoutOverlap(first, {}) == first);
    REQUIRE(CountCharacters(WithoutOverlap(second, {first})) == CountCharacters(MailRow4));
    // Scrolled back up: nothing new. Scrolled on: the last rows only, whatever lies between.
    REQUIRE(CountCharacters(WithoutOverlap(first, {first, second})) == 0);
    REQUIRE(CountCharacters(WithoutOverlap(MailRow3 + MailRow4 + MailRow5, {first, second})) ==
            CountCharacters(MailRow5));
    // What two lines share by chance, a few characters, is read both times.
    const QString one = Q(u"それはどういう意味だ、オカリン");
    const QString other = Q(u"どういう意味だと聞かれても困る");
    REQUIRE(WithoutOverlap(other, {one}) == other);
    // Only the lines just before count: a text from long ago is read again.
    QStringList long_ago{second};
    for (int i = 0; i < ReadingRules::FreshWindow; ++i) {
        long_ago.append(QStringLiteral("line %1").arg(i));
    }
    REQUIRE(WithoutOverlap(second, long_ago) == second);
}

TEST_CASE("ActivityTracker: a text scrolled a screenful at a time is counted once", "[reader][stats]") {
    Fixture f;
    qint64 now = 10 * Hour;
    const int row = [](const QString& text) { return ReadingRules::CountCharacters(text); }(MailRow1);
    const auto count = [](const QString& text) { return ReadingRules::CountCharacters(text); };
    const LineAccounting a = f.tracker.OnLine(Line(MailRow1 + MailRow2 + MailRow3, QStringLiteral("m1")), now);
    REQUIRE(a.counted);
    REQUIRE(a.characters == row + count(MailRow2) + count(MailRow3));
    const LineAccounting b =
        f.tracker.OnLine(Line(MailRow2 + MailRow3 + MailRow4, QStringLiteral("m2")), now + 2000);
    REQUIRE(b.counted);
    REQUIRE(b.characters == count(MailRow4));
    // Back up: shown again, nothing counted.
    const LineAccounting c =
        f.tracker.OnLine(Line(MailRow1 + MailRow2 + MailRow3 + Q(u"。"), QStringLiteral("m3")), now + 4000);
    REQUIRE_FALSE(c.counted);
    const LineAccounting d =
        f.tracker.OnLine(Line(MailRow3 + MailRow4 + MailRow5, QStringLiteral("m4")), now + 6000);
    REQUIRE(d.characters == count(MailRow5));
    REQUIRE(f.tracker.Session()->characters ==
            count(MailRow1) + count(MailRow2) + count(MailRow3) + count(MailRow4) + count(MailRow5));
}

TEST_CASE("ReaderDatabase: what was counted twice is taken out, once", "[reader][stats]") {
    ReaderDatabase db(QStringLiteral(":memory:"));
    const QString game = TestUnknownGame;
    const auto count = [](const QString& text) { return ReadingRules::CountCharacters(text); };
    // As it was counted before the rule: every screenful in full.
    const qint64 ts = 1791600000000;
    const QString day = ReadingRules::ReadingDay(ts);
    const qint64 session = db.CreateSession(game, ts);
    const QStringList screens{MailRow1 + MailRow2 + MailRow3, MailRow2 + MailRow3 + MailRow4,
                              MailRow3 + MailRow4 + MailRow5, Q(u"別の話をしよう")};
    int counted = 0;
    for (int i = 0; i < screens.size(); ++i) {
        TextLine line = Line(screens[i], QStringLiteral("s%1").arg(i));
        line.timestamp = ts + i * 1000;
        const int characters = count(screens[i]);
        counted += characters;
        db.InsertLine(game, line, LineAccounting{characters, false, true, session});
        ReadingCounters delta;
        delta.characters = characters;
        delta.unique_characters = characters;
        delta.lines = 1;
        db.AddActivity(session, game, day, delta, line.timestamp);
    }
    REQUIRE(db.Totals(game).characters == counted);
    const int once = count(MailRow1) + count(MailRow2) + count(MailRow3) + count(MailRow4) + count(MailRow5) +
                     count(screens[3]);
    // Asked only: nothing changes.
    REQUIRE(db.StripOverlaps(false) == counted - once);
    REQUIRE(db.Totals(game).characters == counted);
    REQUIRE(db.StripOverlaps(true) == counted - once);
    REQUIRE(db.Totals(game).characters == once);
    REQUIRE(db.Totals(game).unique_characters == once);
    REQUIRE(db.Totals(game).lines == screens.size());
    REQUIRE(db.StripOverlaps(true) == 0);
    REQUIRE(db.Totals(game).characters == once);
}

TEST_CASE("ReaderDatabase: a word looked up again in the same line is counted once", "[reader][stats]") {
    ReaderDatabase db(QStringLiteral(":memory:"));
    // Once a line: the same word in the same line of the same game is not counted again,
    // in another line or another game it is.
    const QString line = Q(u"死ぬほど疲れた。");
    REQUIRE(db.CountLookupOnce(Q(u"疲れる"), Q(u"つかれる"), QStringLiteral("SLPM-65550"), line, 4000));
    REQUIRE(!db.CountLookupOnce(Q(u"疲れる"), Q(u"つかれる"), QStringLiteral("SLPM-65550"), line, 4500));
    REQUIRE(!db.CountLookupOnce(Q(u"疲れる"), Q(u"つかれる"), QStringLiteral("SLPM-65550"), line, 9000));
    REQUIRE(db.Lookups(Q(u"疲れる"), Q(u"つかれる")).count == 1);
    REQUIRE(db.CountLookupOnce(Q(u"疲れる"), Q(u"つかれる"), QStringLiteral("SLPM-65550"), Q(u"もう疲れた。"), 5000));
    REQUIRE(db.CountLookupOnce(Q(u"疲れる"), Q(u"つかれる"), QStringLiteral("SLPM-66302"), line, 6000));
    REQUIRE(db.CountLookupOnce(Q(u"死ぬほど"), Q(u"しぬほど"), QStringLiteral("SLPM-65550"), line, 7000));
    REQUIRE(db.Lookups(Q(u"疲れる"), Q(u"つかれる")).count == 3);
    REQUIRE(db.Lookups(Q(u"死ぬほど"), Q(u"しぬほど")).count == 1);
}

TEST_CASE("ReaderDatabase: words looked up are counted per game and added up", "[reader][stats]") {
    ReaderDatabase db(QStringLiteral(":memory:"));
    REQUIRE(db.Lookups(Q(u"死ぬほど"), Q(u"しぬほど")).count == 0);
    db.SetGameTitle(QStringLiteral("SLPM-65550"), Q(u"テスト"));
    db.CountLookup(Q(u"死ぬほど"), Q(u"しぬほど"), QStringLiteral("SLPM-66302"), 2000);
    db.CountLookup(Q(u"死ぬほど"), Q(u"しぬほど"), QStringLiteral("SLPM-65550"), 1000);
    db.CountLookup(Q(u"死ぬほど"), Q(u"しぬほど"), QStringLiteral("SLPM-65550"), 3000);
    // Another reading is another word.
    db.CountLookup(Q(u"死ぬほど"), Q(u"しぬほと"), QStringLiteral("SLPM-65550"), 500);

    const LookupHistory history = db.Lookups(Q(u"死ぬほど"), Q(u"しぬほど"));
    REQUIRE(history.count == 3);
    REQUIRE(history.first_ts == 1000);
    REQUIRE(history.first_game == QStringLiteral("SLPM-65550"));
    REQUIRE(history.first_title == Q(u"テスト"));
    REQUIRE(db.Lookups(Q(u"死ぬほど"), Q(u"しぬほと")).count == 1);
    // A game without a name has its key only.
    db.CountLookup(Q(u"猫"), Q(u"ねこ"), QStringLiteral("SLPM-66302"), 10);
    REQUIRE(db.Lookups(Q(u"猫"), Q(u"ねこ")).first_title.isEmpty());

    // What the record sent to the keeper carries, as Furochibi reads it: one row a word and
    // game, the most looked up first, as many as asked.
    const QJsonArray record = db.LookupsRecord();
    REQUIRE(record.size() == 4);
    const QJsonObject top = record.at(0).toObject();
    REQUIRE(top.value(QStringLiteral("expression")).toString() == Q(u"死ぬほど"));
    REQUIRE(top.value(QStringLiteral("reading")).toString() == Q(u"しぬほど"));
    REQUIRE(top.value(QStringLiteral("game")).toString() == QStringLiteral("SLPM-65550"));
    REQUIRE(top.value(QStringLiteral("title")).toString() == Q(u"テスト"));
    REQUIRE(top.value(QStringLiteral("count")).toInt() == 2);
    REQUIRE(top.value(QStringLiteral("first")).toInteger() == 1000);
    REQUIRE(top.value(QStringLiteral("last")).toInteger() == 3000);
    REQUIRE(db.LookupsRecord(1).size() == 1);

    // The words looked up often: every game's lookups added up, another reading apart.
    const QList<LookedUpWord> often = db.OftenLookedUp(2, 10);
    REQUIRE(often.size() == 1);
    REQUIRE(often[0].expression == Q(u"死ぬほど"));
    REQUIRE(often[0].reading == Q(u"しぬほど"));
    REQUIRE(often[0].count == 3);
    REQUIRE(db.OftenLookedUp(1, 2).size() == 2);
    const auto games = db.LookupsByGame(Q(u"死ぬほど"), Q(u"しぬほど"));
    REQUIRE(games.size() == 2);
    REQUIRE(games[0] == std::pair(QStringLiteral("SLPM-65550"), 2));
    REQUIRE(games[1] == std::pair(QStringLiteral("SLPM-66302"), 1));
}

TEST_CASE("ReaderDatabase: a word looked up is found again where a line still has it", "[reader][stats]") {
    ReaderDatabase db(QStringLiteral(":memory:"));
    const auto line = [&db](const QString& game, const QString& text) {
        TextLine each;
        each.text = text;
        db.InsertLine(game, each, {});
    };
    const QString first = QStringLiteral("SLPM-65550"), second = QStringLiteral("SLPM-66302");
    line(first, Q(u"もう食べた。"));
    line(second, Q(u"疲れた。"));
    db.CountLookup(Q(u"食べる"), Q(u"たべる"), first, 1000);
    REQUIRE(db.PlaceOfWord(Q(u"食べる"), Q(u"たべる"))->query == Q(u"食べ"));
    // Looked up later in a game whose lines are gone: the one that still has a line.
    db.CountLookup(Q(u"食べる"), Q(u"たべる"), second, 2000);
    REQUIRE(db.PlaceOfWord(Q(u"食べる"), Q(u"たべる"))->game == first);
    line(second, Q(u"たべるよ。"));
    REQUIRE(db.PlaceOfWord(Q(u"食べる"), Q(u"たべる"))->game == second);
    REQUIRE(!db.PlaceOfWord(Q(u"猫"), Q(u"ねこ")));
    db.CountLookup(Q(u"猫"), Q(u"ねこ"), second, 10);
    REQUIRE(!db.PlaceOfWord(Q(u"猫"), Q(u"ねこ")));
}

namespace {

/// Reads `count` lines of 10 to 40 characters at 1.5 s plus 100 ms a character, with the
/// heartbeat every second, from `now`; returns the moment after the last line's reading.
qint64 ReadLines(Fixture& f, qint64 now, int count, const QString& prefix) {
    for (int i = 0; i < count; ++i) {
        const int characters = 10 + (i * 7) % 31;
        // As the session does: counted, then kept in the backlog with how it was counted.
        QString text;
        for (int k = 0; k < characters; ++k) {
            // Kanji of their own in every line, so nothing stands in a line before.
            text += QChar(static_cast<char16_t>(0x4E00 + prefix.at(0).unicode() * 1600 % 9000 + i * 50 + k));
        }
        TextLine line = Line(text, prefix + QString::number(i));
        line.timestamp = now;
        f.db.InsertLine(f.game, line, f.tracker.OnLine(line, now));
        const qint64 next = now + 1500 + 100 * characters;
        for (qint64 beat = now + 1000; beat < next; beat += 1000) {
            f.tracker.OnHeartbeat(beat, true);
        }
        f.tracker.OnHeartbeat(next, true);
        now = next;
    }
    return now;
}

/// Play without new text: heartbeats only, for `ms`.
qint64 Play(Fixture& f, qint64 now, qint64 ms) {
    for (qint64 beat = now + 1000; beat <= now + ms; beat += 1000) {
        f.tracker.OnHeartbeat(beat, true);
    }
    return now + ms;
}

} // namespace

TEST_CASE("ReaderDatabase: reading time tidied from when the lines came, and put back", "[reader][stats]") {
    Fixture f;
    const auto day_of = [](qint64 ms) { return QStringLiteral("day-%1").arg(ms / (24 * Hour)); };
    qint64 now = 10 * Hour;
    now = ReadLines(f, now, 20, QStringLiteral("a"));
    const qint64 read_ms = now - 10 * Hour;
    // Four minutes of play with no new text, then more reading.
    now = Play(f, now, 4 * Minute);
    now = ReadLines(f, now, 10, QStringLiteral("b"));
    f.tracker.Flush();
    const qint64 session = *f.tracker.CurrentSessionId();
    const qint64 counted = f.db.Totals(f.game).active_ms;
    REQUIRE(counted > read_ms + 4 * Minute - 10'000);

    CHECK_FALSE(f.db.HasTidiedTime());
    const TidyReport report = f.db.TidyReadingTime(30'000, session, std::nullopt, day_of);
    REQUIRE(report.sessions == 1);
    REQUIRE(report.changed == 1);
    REQUIRE(report.before_ms == counted);
    const qint64 tidied = f.db.Totals(f.game).active_ms;
    REQUIRE(tidied == report.after_ms);
    // What was read stays (the 20th line counts at most its slow pace instead of 4 minutes).
    const qint64 all_read = now - 10 * Hour - 4 * Minute;
    REQUIRE(tidied < all_read + 30'000);
    REQUIRE(tidied > all_read - 10'000);

    // Again, nothing more goes; time added later is kept as counted beside the tidied time.
    REQUIRE(f.db.TidyReadingTime(30'000, session, std::nullopt, day_of).after_ms == tidied);
    now = ReadLines(f, now, 2, QStringLiteral("c"));
    f.tracker.Flush();
    const qint64 more = f.db.Totals(f.game).active_ms - tidied;
    REQUIRE(more > 0);
    // Tidied again with the new lines: from the time as counted, which went on being added to;
    // the play stays out whatever the timeout, as the pace says how long a line takes.
    const TidyReport longer = f.db.TidyReadingTime(5 * Minute, session, std::nullopt, day_of);
    REQUIRE(longer.before_ms == tidied + more);
    REQUIRE(longer.after_ms < tidied + more + 30'000);
    REQUIRE(longer.after_ms < counted);
    // Tidying one session, as its game stops, is not undone.
    REQUIRE(f.db.UntidyReadingTime() == 0);
    REQUIRE(f.db.Totals(f.game).active_ms == longer.after_ms);
}

TEST_CASE("ReaderDatabase: tidying every session is undone, time added since stays", "[reader][stats]") {
    Fixture f;
    const auto day_of = [](qint64 ms) { return QStringLiteral("day-%1").arg(ms / (24 * Hour)); };
    qint64 now = 10 * Hour;
    now = ReadLines(f, now, 20, QStringLiteral("a"));
    now = Play(f, now, 4 * Minute);
    now = ReadLines(f, now, 10, QStringLiteral("b"));
    f.tracker.Flush();
    const qint64 session = *f.tracker.CurrentSessionId();
    const qint64 counted = f.db.Totals(f.game).active_ms;
    // Twice: the time before the first is what comes back.
    const TidyReport report = f.db.TidyReadingTime(30'000, std::nullopt, std::nullopt, day_of);
    REQUIRE(report.after_ms < counted);
    REQUIRE(f.db.TidyReadingTime(30'000, std::nullopt, std::nullopt, day_of).after_ms == report.after_ms);
    now = ReadLines(f, now, 2, QStringLiteral("c"));
    f.tracker.Flush();
    const qint64 more = f.db.Totals(f.game).active_ms - report.after_ms;
    REQUIRE(more > 0);
    REQUIRE(f.db.UntidyReadingTime() == 1);
    REQUIRE(f.db.Totals(f.game).active_ms == counted + more);
    REQUIRE(f.db.UntidyReadingTime() == 0);
    // Every session but the open one: none here.
    REQUIRE(f.db.TidyReadingTime(30'000, std::nullopt, session, day_of).sessions == 0);
}

TEST_CASE("ReaderDatabase: a backlog line counted by hand, with the tracker read again", "[reader][stats]") {
    // The tracker's own days, as in the program: ToggleLineCounted works out the line's day so.
    ReaderDatabase db{QStringLiteral(":memory:")};
    const QString game = QStringLiteral("0100000000000002");
    ActivityTracker tracker{db, game};
    const qint64 now = QDateTime(QDate(2026, 11, 2), QTime(12, 0)).toMSecsSinceEpoch();
    TextLine first = Line(Q(u"こんにちは。"), QStringLiteral("a"));
    first.timestamp = now;
    TextLine second = Line(Q(u"さようなら。"), QStringLiteral("b"));
    second.timestamp = now + 1000;
    const qint64 id = db.InsertLine(game, first, tracker.OnLine(first, now));
    db.InsertLine(game, second, tracker.OnLine(second, now + 1000));

    // Taken out while the tracker still holds it unsaved: saved first, then read again.
    tracker.Flush();
    REQUIRE(db.ToggleLineCounted(id, false));
    tracker.Reload({first.text});
    REQUIRE(tracker.Session()->characters == 5);
    REQUIRE_FALSE(db.HasSeen(game, QStringLiteral("a")));
    tracker.Flush();
    REQUIRE(db.Totals(game) == *tracker.Session());
    REQUIRE_FALSE(db.ToggleLineCounted(id, false));

    // Shown again in the same session, it counts again, as new text.
    TextLine again = first;
    again.timestamp = now + 2000;
    const LineAccounting accounting = tracker.OnLine(again, now + 2000);
    REQUIRE(accounting.counted);
    REQUIRE_FALSE(accounting.reread);
    db.InsertLine(game, again, accounting);

    // Counted by hand after that: a reread, as its source was seen.
    tracker.Flush();
    REQUIRE(db.ToggleLineCounted(id, true));
    tracker.Reload();
    REQUIRE(tracker.Session()->reread_characters == 5);
    tracker.Flush();
    REQUIRE(db.Totals(game) == *tracker.Session());
    REQUIRE(db.Totals(game).characters == 15);
}

TEST_CASE("ReaderDatabase: only a line that repeats the one just before it is a duplicate", "[reader][stats]") {
    ReaderDatabase db{QStringLiteral(":memory:")};
    const QString game = QStringLiteral("0100000000000003");
    const qint64 now = 10 * 24 * Hour;
    const qint64 session = db.CreateSession(game, now);
    const auto add = [&](const QString& speaker, const QString& text, const QString& source,
                         qint64 ts, bool counted) {
        TextLine line = Line(text, source);
        line.speaker = speaker;
        line.timestamp = ts;
        const int n = ReadingRules::CountCharacters(text);
        bool reread = false;
        if (counted) {
            reread = db.MarkSeen(game, source, ts);
            ReadingCounters delta;
            delta.characters = n;
            delta.unique_characters = reread ? 0 : n;
            delta.reread_characters = reread ? n : 0;
            delta.lines = 1;
            db.AddActivity(session, game, ReadingRules::ReadingDay(ts), delta, ts);
        }
        db.InsertLine(game, line,
                      LineAccounting{n, reread, counted,
                                     counted ? std::optional<qint64>(session) : std::nullopt});
    };
    add({}, Q(u"はい"), QStringLiteral("1"), now, true);
    add({}, Q(u"はい"), QStringLiteral("2"), now + 1, true);  // the hook sent it twice
    add({}, Q(u"はい"), QStringLiteral("2"), now + 2, false); // and a third time
    add({}, Q(u"いいえ"), QStringLiteral("3"), now + 3, true);
    add({}, Q(u"はい"), QStringLiteral("4"), now + 4, true);  // said again later: stays
    add(Q(u"彼"), Q(u"いいえ"), QStringLiteral("5"), now + 5, true); // another speaker: stays
    REQUIRE(db.Totals(game).characters == 12);
    REQUIRE(db.DuplicateLineCount(game) == 2);

    REQUIRE(db.ClearDuplicateLines(game) == 2);
    REQUIRE(db.LineCount(game) == 4);
    REQUIRE(db.Totals(game).characters == 10);
    REQUIRE(db.HasSeen(game, QStringLiteral("1")));
    REQUIRE_FALSE(db.HasSeen(game, QStringLiteral("2")));
    REQUIRE(db.DuplicateLineCount(game) == 0);
    REQUIRE(db.ClearDuplicateLines(game) == 0);
}

TEST_CASE("ReaderDatabase: reading deleted by session and day, and put back", "[reader][stats]") {
    Fixture f;
    const QString first = QStringLiteral("2026-12-20"), second = QStringLiteral("2026-12-21");
    const qint64 night = f.db.CreateSession(f.game, 1000);
    f.db.AddActivity(night, f.game, first, {60'000, 100, 80, 20, 5, 3}, 2000);
    f.db.AddActivity(night, f.game, second, {30'000, 40, 40, 0, 2, 0}, 3000);
    f.db.CloseSession(night, 3000);
    const qint64 day = f.db.CreateSession(f.game, 5000);
    f.db.AddActivity(day, f.game, second, {10'000, 7, 7, 0, 1, 0}, 6000);
    const ReadingCounters before = f.db.Totals();

    const auto records = f.db.ReadingRecords();
    REQUIRE(records.size() == 3);
    REQUIRE(records[0].session == day);
    REQUIRE(records[1].session == night);
    REQUIRE(records[1].day == second);
    REQUIRE(records[2].characters == 100);

    // One of a session's two days: the session stays with the other.
    const qint64 now = 100 * 24 * Hour;
    const qint64 one = f.db.DeleteReading({{night, first}}, now);
    REQUIRE(f.db.Totals().characters == 47);
    REQUIRE(f.db.Sessions().size() == 2);
    // Its last day: the session goes too.
    const qint64 two = f.db.DeleteReading({{night, second}, {day, second}}, now);
    REQUIRE(two != one);
    REQUIRE(f.db.Totals().IsEmpty());
    REQUIRE(f.db.Sessions().isEmpty());
    REQUIRE(f.db.DeletedCharacters(now) == 147);

    // The last deletion undone, then the rest.
    f.db.RestoreReading(two);
    REQUIRE(f.db.Totals().characters == 47);
    REQUIRE(f.db.DeletedCharacters(now) == 100);
    f.db.RestoreReading();
    REQUIRE(f.db.Totals() == before);
    REQUIRE(f.db.DeletedCharacters(now) == 0);
    const auto sessions = f.db.Sessions();
    REQUIRE(sessions.size() == 2);
    REQUIRE(sessions[1].started == 1000);
    REQUIRE(sessions[1].ended == 3000);

    // Forgotten after thirty days.
    f.db.DeleteReading({{day, second}}, now);
    REQUIRE(f.db.DeletedCharacters(now + 30 * 24 * Hour) == 7);
    REQUIRE(f.db.DeletedCharacters(now + 30 * 24 * Hour + 1) == 0);
    f.db.RestoreReading();
    REQUIRE(f.db.Totals().characters == 140);
}

TEST_CASE("ReaderDatabase: a deleted day that was read on again is added up", "[reader][stats]") {
    Fixture f;
    const QString day = QStringLiteral("2026-12-20");
    const qint64 id = f.db.CreateSession(f.game, 1000);
    f.db.AddActivity(id, f.game, day, {60'000, 100, 100, 0, 5, 0}, 2000);
    f.db.AddActivity(id, f.game, QStringLiteral("2026-12-21"), {1000, 1, 1, 0, 1, 0}, 2000);
    const qint64 deletion = f.db.DeleteReading({{id, day}}, 1);
    f.db.AddActivity(id, f.game, day, {5'000, 10, 10, 0, 1, 0}, 3000);
    f.db.RestoreReading(deletion);
    REQUIRE(f.db.DayTotals(day).characters == 110);
    REQUIRE(f.db.DayTotals(day).active_ms == 65'000);
}
