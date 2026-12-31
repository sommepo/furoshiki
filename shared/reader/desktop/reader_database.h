// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <optional>
#include <utility>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMutex>
#include <QSet>
#include <QString>
#include "reader/desktop/sqlite_db.h"
#include "reader/core/read_lines.h"
#include "reader/desktop/stats.h"
#include "reader/desktop/text_line.h"

namespace ReaderApp {

/// A line kept in the backlog.
struct BacklogEntry {
    qint64 id{};
    QString game;
    TextLine line;
    int characters{};
    bool reread{};
    bool counted{};
    bool starred{};
};

/// Totals of one game, for the statistics screen.
struct GameTotals {
    QString game;
    QString title;
    ReadingCounters counters;
};

/// How often a word was looked up: how many times, and when and in which game first.
struct LookupHistory {
    int count{};
    qint64 first_ts{};
    QString first_game;
    /// The first game's name, as the games table has it (empty when it has none).
    QString first_title;
};

/// A word looked up here, in every game together.
struct LookedUpWord {
    QString expression;
    QString reading;
    int count{};
};

/// Somebody whose lines were read in a game.
struct SpeakerRead {
    QString speaker;
    int lines{};
    qint64 first{}; ///< The ids of the first and the newest of those lines
    qint64 last{};
};

/// Lines to read a word in: the game, and what SearchLines finds them by.
struct WordPlace {
    QString game;
    QString query;
};

/// A choice of the backlog with what is kept of it (ReaderDatabase::Choices).
struct ChoiceRow {
    qint64 id{}, timestamp{};
    QString source_id, text;
    bool known{};     ///< It came since answers are kept: what follows was written then
    int answer{-1};   ///< Which answer was given; -1: not known
    int came{};       ///< ChoiceMap::Came
    qint64 origin{};  ///< The choice that `came` speaks of
    QString state;    ///< The ID of the state kept at it
    qint64 before{};  ///< The line it was asked under, with its speaker and text
    QString speaker, before_text;
    QString next;     ///< Where it is not `known`: the line after it
};

/**
 * Reading history kept on this machine: the backlog of presented lines, which sources were
 * seen, and reading activity per session and reading day. The file has the Android app's
 * tables.
 *
 * Activity is stored as one row per session and day, so a session, a day, a game or
 * everything can be totalled, and deleting a session subtracts exactly what it contributed.
 * Clearing activity never touches the backlog or the seen sources: text met again is still
 * rereading.
 */
class ReaderDatabase : public ActivityStore {
public:
    /// What one session read on one day.
    struct ReadingRecord {
        qint64 session{};
        QString day, game;
        qint64 started{}, last_activity{}; ///< The session's
        qint64 characters{}, active_ms{};
    };

    static constexpr const char* FileName = "reader.db";

    /// Opens (and creates) the database file, or ":memory:".
    explicit ReaderDatabase(const QString& path);

    // ---- Games ----
    void SetGameTitle(const QString& game, const QString& title);
    /// A game's title, or empty where none was kept.
    [[nodiscard]] QString GameTitle(const QString& game);

    // ---- Backlog ----
    qint64 InsertLine(const QString& game, const TextLine& line, const LineAccounting& accounting);
    /// The newest lines of `game`, newest first, optionally only those older than `before_id`.
    /// `starred`, here and below: only the lines that have a star.
    [[nodiscard]] QList<BacklogEntry> RecentLines(const QString& game, int limit,
                                                  std::optional<qint64> before_id = {}, bool starred = false);
    /// The newest lines of every game together, newest first, of those before line `before_id` (-1: all).
    [[nodiscard]] QList<BacklogEntry> LatestLines(int limit, qint64 before_id = -1);
    /// The lines of `game` that came right after line `after_id`, oldest first.
    [[nodiscard]] QList<BacklogEntry> LinesAfter(const QString& game, qint64 after_id, int limit, bool starred = false);
    /// Lines of `game` whose text or speaker contains `query`, newest first.
    [[nodiscard]] QList<BacklogEntry> SearchLines(const QString& game, const QString& query,
                                                  int limit, bool starred = false);
    /// A page of lines of every game, newest first: those whose text has one of `parts`, among the
    /// lines before `before_id` (-1: from the newest) whose IDs go back `rows` at most.
    struct LinesPage {
        QList<BacklogEntry> lines;
        qint64 next{-1}; ///< `before_id` of the page after this one, or -1 at the first line
    };
    [[nodiscard]] LinesPage LinesWithAny(const QStringList& parts, qint64 before_id, int rows);
    /// Gives line `id` a star or takes it away.
    void SetLineStarred(qint64 id, bool starred);
    // ---- Choices ----
    /// Notes a choice just stored as line `line`: the line it was asked under, and how the game came
    /// to it (ChoiceMap::Came with its `origin`).
    void AddChoice(qint64 line, qint64 before, int came, qint64 origin);
    void SetChoiceAnswer(qint64 line, int answer);
    void SetChoiceBefore(qint64 line, qint64 before);
    void SetChoiceState(qint64 line, const QString& state);
    /// The last choice of `game`, or 0.
    [[nodiscard]] qint64 LastChoice(const QString& game);
    /// Every choice of `game`, oldest first. Reads the whole backlog: for a worker thread.
    [[nodiscard]] QList<ChoiceRow> Choices(const QString& game);

    [[nodiscard]] qint64 LineCount(const QString& game);
    /// The first line of the newest session of `game` that has a counted line, or -1.
    [[nodiscard]] qint64 FirstLineOfLastSession(const QString& game);
    /// The lines of `game` after line `after` that have readings printed above them, oldest first.
    struct ReadLine {
        qint64 id{};
        QString text;
        QList<RubySpan> ruby;
    };
    [[nodiscard]] QList<ReadLine> LinesWithReadings(const QString& game, qint64 after);
    /// The speakers of `game`'s kept lines, as the game writes their names.
    [[nodiscard]] QList<SpeakerRead> SpeakersRead(const QString& game);
    /// Every line of `game` that was read: the sources in `seen`, and the backlog's lines, which has
    /// the ones that count nothing too (「……」, lines read while the statistics were paused). For a
    /// worker: a long novel's takes a moment, a stretch at a time, so that nobody waits for it.
    [[nodiscard]] std::shared_ptr<const Reader::ReadLines> LinesRead(const QString& game);
    /// One kept line by its id.
    [[nodiscard]] std::optional<BacklogEntry> LineById(qint64 id);
    /// The newest line of `game` that counted nothing, by its source, else its text.
    [[nodiscard]] std::optional<BacklogEntry> UncountedLineOf(const QString& game,
                                                              const QString& source_id,
                                                              const QString& text);
    /// Removes the newest line of `game` with this text that is not counted, unless it is starred: the
    /// beginning of a line that came whole after it.
    void RemoveUncounted(const QString& game, const QString& text);
    /// A line stored as not counted has been counted after all.
    void SetLineCounted(qint64 id, const LineAccounting& accounting);
    /// Toggles whether a backlog line is counted for reading stats, updating `lines`, `daily` and
    /// `seen` (as UncountLine and MarkSeen do). Returns true if the line's counted state changed.
    /// A running game's tracker does not know of it: ReaderUi::ReaderSession::SetLineCounted
    /// calls this with the tracker saved before and read again after.
    bool ToggleLineCounted(qint64 id, bool counted);
    /// How many lines ClearDuplicateLines would remove now.
    [[nodiscard]] int DuplicateLineCount(const QString& game);
    /// Removes the lines of `game` whose speaker and text are those of the line just before them
    /// (a hook that sent the same line twice), keeping one of each run (the first counted one,
    /// else the first), and takes the removed counted lines out of `daily` and `seen`. The same
    /// words met again later stay. A removed line's star goes to the one kept. Returns how many were
    /// removed.
    int ClearDuplicateLines(const QString& game);

    // ---- ActivityStore ----
    std::optional<SessionRecord> OpenSession(const QString& game) override;
    qint64 CreateSession(const QString& game, qint64 started) override;
    ReadingCounters SessionCounters(qint64 id) override;
    void CloseSession(qint64 id, qint64 ended) override;
    void AddActivity(qint64 session_id, const QString& game, const QString& day,
                     const ReadingCounters& delta, qint64 last_activity) override;
    bool MarkSeen(const QString& game, const QString& source_id, qint64 timestamp) override;
    std::optional<UncountedLine> UncountLine(const QString& game, const QString& source_id,
                                             const QString& text) override;
    QStringList SessionSources(qint64 id) override;
    /**
     * Counts every kept line again by today's rule and takes the difference out of the day it
     * was counted in, so that what was read before the rule changed is measured like what is
     * read after it. Run once when a database of the older rule is opened; public for tests.
     */
    void RecountCharacters();
    /// Takes out of the counts what was counted twice: text of a line that already stood in
    /// the lines just before it in its session (ReadingRules::WithoutOverlap), as a long
    /// text scrolled a screenful at a time was counted before that rule. With `apply` false
    /// nothing is changed. Returns how many characters are (or would be) taken out. Doing it
    /// twice takes nothing out the second time.
    qint64 StripOverlaps(bool apply);

    /**
     * Works each session's reading time out again from when its lines came and when words were
     * looked up (ReadingTime in stats.h), with `idle_timeout_ms` as the longest a passage is
     * read, and lowers each of its days to that where it was counted higher. Time is never
     * added. The time as counted is kept (`raw_active_ms`), so tidying again, with another
     * timeout, starts from it. One session (as its game stops), or every one but `skip_session`
     * (one still being added to), which UntidyReadingTime undoes. `day_of` is the tracker's.
     */
    TidyReport TidyReadingTime(qint64 idle_timeout_ms, std::optional<qint64> only_session = std::nullopt,
                               std::optional<qint64> skip_session = std::nullopt,
                               const std::function<QString(qint64)>& day_of = {});
    /// Puts back the time from before every session was tidied at once; how many sessions had any.
    int UntidyReadingTime();
    /// Whether UntidyReadingTime has anything to put back.
    [[nodiscard]] bool HasTidiedTime();

    [[nodiscard]] bool HasSeen(const QString& game, const QString& source_id);

    // ---- Words looked up ----
    /// One more lookup of a word (by its expression and reading) in `game`, at `ts`.
    void CountLookup(const QString& expression, const QString& reading, const QString& game,
                     qint64 ts);
    /// The same, once a line: a word looked up again in the same line of the same game (the
    /// popup closed and opened again, the line shown again under another number, the backlog's
    /// own lookup of it) is not counted again while the program runs. Whether it was counted.
    bool CountLookupOnce(const QString& expression, const QString& reading, const QString& game,
                         const QString& line, qint64 ts);
    /// How often the word was looked up before, in every game together.
    [[nodiscard]] LookupHistory Lookups(const QString& expression, const QString& reading);

    // ---- Activity queries ----
    /// Totals for `game`, or for every game when it is empty.
    [[nodiscard]] ReadingCounters Totals(const QString& game = {});
    /// Totals of one reading day, for `game` or for every game when it is empty.
    [[nodiscard]] ReadingCounters DayTotals(const QString& day, const QString& game = {});
    /// Totals per reading day, newest first, at most `limit` days.
    [[nodiscard]] QList<std::pair<QString, ReadingCounters>> DailyHistory(const QString& game = {},
                                                                         int limit = 30);
    /// Every game that has activity, with its totals, most read first.
    [[nodiscard]] QList<GameTotals> AllGameTotals();
    /// Sessions of `game` (or all games), newest first, each with its totals.
    [[nodiscard]] QList<SessionRecord> Sessions(const QString& game = {});
    /// What every session read on each of its days, the newest day first, then the newest session.
    [[nodiscard]] QList<ReadingRecord> ReadingRecords();
    /**
     * Takes what those sessions read on those days out of the statistics; a session with no day
     * left goes with it. The backlog and the seen sources stay. What is taken out is kept for
     * ReadingHistory::KeepDeletedMs. Returns the number RestoreReading puts it back by.
     */
    qint64 DeleteReading(const QList<std::pair<qint64, QString>>& records, qint64 now);
    /// Puts back what one DeleteReading took out, or everything that is still kept.
    void RestoreReading(std::optional<qint64> deletion = std::nullopt);
    /// The characters of everything deleted that can still be put back; older ones are forgotten.
    [[nodiscard]] qint64 DeletedCharacters(qint64 now);
    /// Removes one session and everything it contributed to the totals.
    void DeleteSession(qint64 id);
    /**
     * Removes the sessions and daily totals of `game`, or of every game when it is empty. The
     * backlog and the seen sources stay, so passed text still counts as rereading afterwards.
     */
    void ClearActivity(const QString& game = {});

    // ---- Export ----
    /// Activity of every game: sessions with their per-day ledger, plus totals.
    [[nodiscard]] QJsonObject ExportActivityJson();
    /// What has been read, by reading day and game, with the games' names: what this install
    /// sends to the save sync service, whole each time ("days" and "games" of its record).
    [[nodiscard]] QJsonObject StatsRecord();
    /// The most words a record carries (the keeper takes records up to 4 MB; Furochibi's own
    /// record carries as many).
    static constexpr int RecordLookups = 20000;
    /**
     * The words looked up here, for the record this install sends (its "lookups"): each
     * {expression, reading, game, title, count, first, last}, the most looked up first, at most
     * `limit`. Furochibi adds every device's up for its words looked up most
     * (furochibi/server/console_ocr/library.py, merge_lookups).
     */
    [[nodiscard]] QJsonArray LookupsRecord(int limit = RecordLookups);
    /// The words looked up at least `times` times, the most looked up first, at most `limit`.
    [[nodiscard]] QList<LookedUpWord> OftenLookedUp(int times, int limit);
    /// How often a word was looked up in each game it was looked up in.
    [[nodiscard]] QList<std::pair<QString, int>> LookupsByGame(const QString& expression, const QString& reading);
    /// Where a word that was looked up can be read again: the game it was looked up in last, of
    /// those that still have a line with it.
    [[nodiscard]] std::optional<WordPlace> PlaceOfWord(const QString& expression, const QString& reading);
    /// One CSV row per session, oldest first.
    [[nodiscard]] QString ExportSessionsCsv();

private:
    QList<BacklogEntry> QueryLines(const char* where, const QList<QString>& arguments, int limit, bool oldest_first = false,
                                   bool starred = false);
    ReadingCounters SumDaily(const char* where, const QList<QString>& arguments);
    QList<SessionRecord> SessionsLocked(const QString& game);
    QList<GameTotals> AllGameTotalsLocked();

    SqliteDb db;
    QMutex mutex;
    QSet<QString> lookups_counted; ///< CountLookupOnce: game, line and word of each one counted
};

} // namespace ReaderApp
