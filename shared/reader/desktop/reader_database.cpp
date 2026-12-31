// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <string>
#include <vector>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMutexLocker>
#include <QVariant>
#include "reader/desktop/reader_database.h"
#include "reader/lookup/word_forms.h"
#include "stats/reading_history.h"
#include "stats/reading_time.h"

namespace ReaderApp {

namespace {

constexpr const char* SumColumns =
    "COALESCE(SUM(active_ms), 0), COALESCE(SUM(chars), 0), COALESCE(SUM(unique_chars), 0), "
    "COALESCE(SUM(reread_chars), 0), COALESCE(SUM(lines), 0), COALESCE(SUM(choice_chars), 0)";

ReadingCounters CountersFrom(const SqliteDb::Statement& statement, int first) {
    return ReadingCounters{statement.Int(first),     statement.Int(first + 1),
                           statement.Int(first + 2), statement.Int(first + 3),
                           statement.Int(first + 4), statement.Int(first + 5)};
}

SessionRecord SessionFrom(const SqliteDb::Statement& statement, const ReadingCounters& counters) {
    SessionRecord record;
    record.id = statement.Int(0);
    record.game = statement.Text(1);
    record.started = statement.Int(2);
    record.last_activity = statement.Int(3);
    if (!statement.IsNull(4)) {
        record.ended = statement.Int(4);
    }
    record.counters = counters;
    return record;
}

QJsonObject CountersJson(const ReadingCounters& c) {
    QJsonObject out;
    out.insert(QStringLiteral("activeMs"), c.active_ms);
    out.insert(QStringLiteral("characters"), c.characters);
    out.insert(QStringLiteral("uniqueCharacters"), c.unique_characters);
    out.insert(QStringLiteral("rereadCharacters"), c.reread_characters);
    out.insert(QStringLiteral("lines"), c.lines);
    out.insert(QStringLiteral("choiceCharacters"), c.choice_characters);
    return out;
}

void BindAll(SqliteDb::Statement& statement, const QList<QString>& arguments) {
    for (int i = 0; i < arguments.size(); ++i) {
        statement.Bind(i + 1, arguments.at(i));
    }
}

/// Takes a counted line's characters out of its session's day.
void TakeOutOfDaily(SqliteDb& db, qint64 session_id, const QString& day, int chars, bool choice,
                    bool reread) {
    if (choice) {
        SqliteDb::Statement(db, "UPDATE daily SET choice_chars = MAX(0, choice_chars - ?) "
                                "WHERE session_id = ? AND day = ?")
            .Bind(1, static_cast<qint64>(chars))
            .Bind(2, session_id)
            .Bind(3, day)
            .Run();
        return;
    }
    const std::string sql = std::string("UPDATE daily SET chars = MAX(0, chars - ?), ") +
                            (reread ? "reread_chars = MAX(0, reread_chars - ?)"
                                    : "unique_chars = MAX(0, unique_chars - ?)") +
                            ", lines = MAX(0, lines - 1) WHERE session_id = ? AND day = ?";
    SqliteDb::Statement(db, sql.c_str())
        .Bind(1, static_cast<qint64>(chars))
        .Bind(2, static_cast<qint64>(chars))
        .Bind(3, session_id)
        .Bind(4, day)
        .Run();
}

/// One counted presentation of a source fewer in `seen`; gone with the last one.
void Unsee(SqliteDb& db, const QString& game, const QString& source_id) {
    SqliteDb::Statement(db, "UPDATE seen SET count = count - 1 WHERE game = ? AND source_id = ?")
        .Bind(1, game)
        .Bind(2, source_id)
        .Run();
    SqliteDb::Statement(db, "DELETE FROM seen WHERE game = ? AND source_id = ? AND count <= 0")
        .Bind(1, game)
        .Bind(2, source_id)
        .Run();
}

/// One counted presentation more in `seen`, as MarkSeen does; true when it was seen before.
bool See(SqliteDb& db, const QString& game, const QString& source_id, qint64 timestamp) {
    bool seen_before;
    {
        SqliteDb::Statement statement(db, "SELECT 1 FROM seen WHERE game = ? AND source_id = ?");
        seen_before = statement.Bind(1, game).Bind(2, source_id).Step();
    }
    SqliteDb::Statement(db, "INSERT INTO seen(game, source_id, first_ts, count) VALUES(?, ?, ?, 1) "
                            "ON CONFLICT(game, source_id) DO UPDATE SET count = count + 1")
        .Bind(1, game)
        .Bind(2, source_id)
        .Bind(3, timestamp)
        .Run();
    return seen_before;
}

/// A line that repeats the one just before it (ClearDuplicateLines).
struct RepeatedLine {
    qint64 id{};
    qint64 kept{}; ///< The line of its run that stays
    std::optional<qint64> session_id;
    qint64 ts{};
    bool choice{};
    QString source_id;
    int chars{};
    bool reread{};
};

/**
 * The lines of `game` whose speaker and text are those of the line just before them in its
 * history: a hook that sent the same line twice. Of each run of such lines one stays, the first
 * that was counted, else the first. The same words met again later (a reread, a 「はい」) stay, and
 * so does a choice asked again that was answered in another way.
 */
QList<RepeatedLine> RepeatedLines(SqliteDb& db, const QString& game) {
    QList<RepeatedLine> out;
    QList<RepeatedLine> run;
    QString run_key;
    int run_answer = -1;
    const auto close_run = [&out, &run] {
        if (run.size() > 1) {
            qsizetype keep = 0;
            for (qsizetype i = 0; i < run.size(); ++i) {
                if (run[i].session_id.has_value() && run[i].chars > 0) {
                    keep = i;
                    break;
                }
            }
            for (qsizetype i = 0; i < run.size(); ++i) {
                if (i != keep) {
                    run[i].kept = run[keep].id;
                    out.append(run[i]);
                }
            }
        }
        run.clear();
    };
    SqliteDb::Statement st(
        db, "SELECT id, session_id, ts, channel, speaker, text, chars, reread, source_id, COALESCE(answer, -1) "
            "FROM lines LEFT JOIN choice_answers ON line = id WHERE game = ? ORDER BY id ASC");
    st.Bind(1, game);
    while (st.Step()) {
        RepeatedLine r;
        r.id = st.Int(0);
        if (!st.IsNull(1)) {
            r.session_id = st.Int(1);
        }
        r.ts = st.Int(2);
        r.choice = st.Text(3) == QStringLiteral("choice");
        const QString key = st.Text(4) + QChar(0x1f) + st.Text(5);
        r.chars = static_cast<int>(st.Int(6));
        r.reread = st.Int(7) != 0;
        r.source_id = st.Text(8);
        const int answer = static_cast<int>(st.Int(9));
        if (!run.isEmpty() && (key != run_key || (answer >= 0 && run_answer >= 0 && answer != run_answer))) {
            close_run();
        }
        run_answer = run.isEmpty() ? answer : std::max(run_answer, answer);
        run_key = key;
        run.append(std::move(r));
    }
    close_run();
    return out;
}

} // namespace

ReaderDatabase::ReaderDatabase(const QString& path) {
    db.Open(path);
    if (db.UserVersion() == 0) {
        SqliteDb::Transaction transaction(db);
        db.Exec("CREATE TABLE IF NOT EXISTS lines ("
                "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                "game TEXT NOT NULL,"
                "session_id INTEGER,"
                "ts INTEGER NOT NULL,"
                "channel TEXT NOT NULL,"
                "speaker TEXT NOT NULL,"
                "text TEXT NOT NULL,"
                "ruby TEXT NOT NULL,"
                "source_id TEXT NOT NULL,"
                "meta TEXT NOT NULL,"
                "chars INTEGER NOT NULL,"
                "reread INTEGER NOT NULL)");
        db.Exec("CREATE INDEX IF NOT EXISTS lines_game ON lines(game, id)");
        db.Exec("CREATE TABLE IF NOT EXISTS seen ("
                "game TEXT NOT NULL,"
                "source_id TEXT NOT NULL,"
                "first_ts INTEGER NOT NULL,"
                "count INTEGER NOT NULL,"
                "PRIMARY KEY (game, source_id)) WITHOUT ROWID");
        db.Exec("CREATE TABLE IF NOT EXISTS sessions ("
                "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                "game TEXT NOT NULL,"
                "started INTEGER NOT NULL,"
                "last_activity INTEGER NOT NULL,"
                "ended INTEGER)");
        db.Exec("CREATE INDEX IF NOT EXISTS sessions_game ON sessions(game, id)");
        db.Exec("CREATE TABLE IF NOT EXISTS daily ("
                "session_id INTEGER NOT NULL,"
                "day TEXT NOT NULL,"
                "game TEXT NOT NULL,"
                "active_ms INTEGER NOT NULL DEFAULT 0,"
                "chars INTEGER NOT NULL DEFAULT 0,"
                "unique_chars INTEGER NOT NULL DEFAULT 0,"
                "reread_chars INTEGER NOT NULL DEFAULT 0,"
                "lines INTEGER NOT NULL DEFAULT 0,"
                "choice_chars INTEGER NOT NULL DEFAULT 0,"
                "PRIMARY KEY (session_id, day)) WITHOUT ROWID");
        db.Exec("CREATE INDEX IF NOT EXISTS daily_game ON daily(game, day)");
        db.Exec("CREATE TABLE IF NOT EXISTS games ("
                "game TEXT PRIMARY KEY, title TEXT NOT NULL) WITHOUT ROWID");
        transaction.Commit();
        db.SetUserVersion(1);
    }
    if (db.UserVersion() == 1) {
        // Version 2 counts Japanese characters only: the same tables, counted again.
        RecountCharacters();
        db.SetUserVersion(2);
    }
    if (db.UserVersion() == 2) {
        // Version 3 keeps the words looked up, per game.
        db.Exec("CREATE TABLE IF NOT EXISTS lookups ("
                "expression TEXT NOT NULL,"
                "reading TEXT NOT NULL,"
                "game TEXT NOT NULL,"
                "count INTEGER NOT NULL,"
                "first_ts INTEGER NOT NULL,"
                "last_ts INTEGER NOT NULL,"
                "PRIMARY KEY (expression, reading, game)) WITHOUT ROWID");
        db.SetUserVersion(3);
    }
    if (db.UserVersion() == 3) {
        // Version 4 keeps a day's time as counted beside its tidied time (TidyReadingTime):
        // NULL until it is tidied, then the counted time, still added to.
        db.Exec("ALTER TABLE daily ADD COLUMN raw_active_ms INTEGER");
        db.SetUserVersion(4);
    }
    if (db.UserVersion() == 4) {
        // Version 5 keeps a day's time from before every session was tidied at once, for
        // UntidyReadingTime: the time as counted is also kept for a session tidied as its game stopped.
        db.Exec("ALTER TABLE daily ADD COLUMN before_recalc_ms INTEGER");
        db.SetUserVersion(5);
    }
    // The lines of one session (SessionSources), which every return to a game and every line counted
    // by hand asks for. An older program keeps it up without knowing it.
    db.Exec("CREATE INDEX IF NOT EXISTS lines_session ON lines(session_id, source_id)");
    // Reading that was deleted, with its session (DeleteReading). A table of its own that nothing
    // older reads, so the version stays and an older program still opens the file.
    db.Exec(
            "CREATE TABLE IF NOT EXISTS deleted_reading ("
            "deletion INTEGER NOT NULL,"
            "deleted_ts INTEGER NOT NULL,"
            "session_id INTEGER NOT NULL,"
            "day TEXT NOT NULL,"
            "game TEXT NOT NULL,"
            "started INTEGER NOT NULL,"
            "last_activity INTEGER NOT NULL,"
            "ended INTEGER,"
            "active_ms INTEGER NOT NULL,"
            "chars INTEGER NOT NULL,"
            "unique_chars INTEGER NOT NULL,"
            "reread_chars INTEGER NOT NULL,"
            "lines INTEGER NOT NULL,"
            "choice_chars INTEGER NOT NULL,"
            "raw_active_ms INTEGER,"
            "before_recalc_ms INTEGER,"
            "PRIMARY KEY (deletion, session_id, day)) WITHOUT ROWID");
    // The lines with a star, by their id, in a table of its own for the same reason.
    db.Exec("CREATE TABLE IF NOT EXISTS starred_lines (line INTEGER PRIMARY KEY)");
    // What is known of each choice beside its line, by the line's id: the answer given (-1: not
    // known), the line it was asked under, how the game came to it (ChoiceMap::Came) and the state
    // kept at it. Lines from before this table have no row here.
    db.Exec("CREATE TABLE IF NOT EXISTS choice_answers ("
            "line INTEGER PRIMARY KEY,"
            "answer INTEGER NOT NULL DEFAULT -1,"
            "before INTEGER NOT NULL DEFAULT 0,"
            "came INTEGER NOT NULL DEFAULT 0,"
            "origin INTEGER NOT NULL DEFAULT 0,"
            "state TEXT NOT NULL DEFAULT '')");
}

void ReaderDatabase::CountLookup(const QString& expression, const QString& reading,
                                 const QString& game, qint64 ts) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(
        db, "INSERT INTO lookups(expression, reading, game, count, first_ts, last_ts) "
            "VALUES(?, ?, ?, 1, ?, ?) ON CONFLICT(expression, reading, game) DO UPDATE SET "
            "count = count + 1, last_ts = MAX(last_ts, excluded.last_ts)");
    statement.Bind(1, expression).Bind(2, reading).Bind(3, game).Bind(4, ts).Bind(5, ts).Run();
}

bool ReaderDatabase::CountLookupOnce(const QString& expression, const QString& reading, const QString& game,
                                     const QString& line, qint64 ts) {
    {
        QMutexLocker lock(&mutex);
        const QString key = game + QChar(0x1f) + line + QChar(0x1f) + expression + QChar(0x1f) + reading;
        if (lookups_counted.contains(key)) {
            return false;
        }
        if (lookups_counted.size() > 5000) {
            lookups_counted.clear();
        }
        lookups_counted.insert(key);
    }
    CountLookup(expression, reading, game, ts);
    return true;
}

LookupHistory ReaderDatabase::Lookups(const QString& expression, const QString& reading) {
    QMutexLocker lock(&mutex);
    LookupHistory history;
    {
        SqliteDb::Statement total(
            db, "SELECT COALESCE(SUM(count), 0) FROM lookups WHERE expression = ? AND reading = ?");
        if (total.Bind(1, expression).Bind(2, reading).Step()) {
            history.count = static_cast<int>(total.Int(0));
        }
    }
    if (history.count == 0) {
        return history;
    }
    SqliteDb::Statement first(
        db, "SELECT l.first_ts, l.game, COALESCE(g.title, '') FROM lookups l "
            "LEFT JOIN games g ON g.game = l.game WHERE l.expression = ? AND l.reading = ? "
            "ORDER BY l.first_ts LIMIT 1");
    if (first.Bind(1, expression).Bind(2, reading).Step()) {
        history.first_ts = first.Int(0);
        history.first_game = first.Text(1);
        history.first_title = first.Text(2);
    }
    return history;
}

QString ReaderDatabase::GameTitle(const QString& game) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db, "SELECT title FROM games WHERE game = ?");
    return statement.Bind(1, game).Step() ? statement.Text(0) : QString();
}

void ReaderDatabase::SetGameTitle(const QString& game, const QString& title) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db, "INSERT INTO games(game, title) VALUES(?, ?) "
                                      "ON CONFLICT(game) DO UPDATE SET title = excluded.title");
    statement.Bind(1, game).Bind(2, title).Run();
}

QList<SpeakerRead> ReaderDatabase::SpeakersRead(const QString& game) {
    QMutexLocker lock(&mutex);
    QList<SpeakerRead> out;
    SqliteDb::Statement statement(db, "SELECT speaker, COUNT(*), MIN(id), MAX(id) FROM lines "
                                      "WHERE game = ? AND speaker <> '' GROUP BY speaker");
    statement.Bind(1, game);
    while (statement.Step()) {
        out.append(SpeakerRead{statement.Text(0), static_cast<int>(statement.Int(1)), statement.Int(2), statement.Int(3)});
    }
    return out;
}

qint64 ReaderDatabase::InsertLine(const QString& game, const TextLine& line,
                                  const LineAccounting& accounting) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(
        db, "INSERT INTO lines(game, session_id, ts, channel, speaker, text, ruby, source_id, "
            "meta, chars, reread) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    statement.Bind(1, game);
    if (accounting.session_id) {
        statement.Bind(2, *accounting.session_id);
    } else {
        statement.BindNull(2);
    }
    QJsonObject meta;
    for (auto it = line.meta.constBegin(); it != line.meta.constEnd(); ++it) {
        meta.insert(it.key(), it.value());
    }
    statement.Bind(3, line.timestamp)
        .Bind(4, line.channel)
        .Bind(5, line.speaker)
        .Bind(6, line.text)
        .Bind(7, QString::fromUtf8(
                     QJsonDocument(TextLine::RubyToJson(line.ruby)).toJson(QJsonDocument::Compact)))
        .Bind(8, line.source_id)
        .Bind(9, QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact)))
        .Bind(10, accounting.characters)
        .Bind(11, accounting.reread ? 1 : 0)
        .Run();
    return db.LastInsertId();
}

QList<BacklogEntry> ReaderDatabase::RecentLines(const QString& game, int limit,
                                                std::optional<qint64> before_id, bool starred) {
    QMutexLocker lock(&mutex);
    if (!before_id) {
        return QueryLines("game = ?", {game}, limit, false, starred);
    }
    return QueryLines("game = ? AND id < ?", {game, QString::number(*before_id)}, limit, false, starred);
}

QList<BacklogEntry> ReaderDatabase::LatestLines(int limit, qint64 before_id) {
    QMutexLocker lock(&mutex);
    return before_id < 0 ? QueryLines("1", {}, limit) : QueryLines("id < CAST(? AS INTEGER)", {QString::number(before_id)}, limit);
}

QList<BacklogEntry> ReaderDatabase::LinesAfter(const QString& game, qint64 after_id, int limit, bool starred) {
    QMutexLocker lock(&mutex);
    return QueryLines("game = ? AND id > ?", {game, QString::number(after_id)}, limit, true, starred);
}

QList<BacklogEntry> ReaderDatabase::SearchLines(const QString& game, const QString& query,
                                                int limit, bool starred) {
    QString escaped = query;
    escaped.replace(u'\\', QStringLiteral("\\\\"));
    escaped.replace(u'%', QStringLiteral("\\%"));
    escaped.replace(u'_', QStringLiteral("\\_"));
    const QString pattern = u'%' + escaped + u'%';
    QMutexLocker lock(&mutex);
    return QueryLines("game = ? AND (text LIKE ? ESCAPE '\\' OR speaker LIKE ? ESCAPE '\\')",
                      {game, pattern, pattern}, limit, false, starred);
}

ReaderDatabase::LinesPage ReaderDatabase::LinesWithAny(const QStringList& parts, qint64 before_id, int rows) {
    LinesPage page;
    if (parts.isEmpty()) {
        return page;
    }
    QMutexLocker lock(&mutex);
    if (before_id < 0) {
        SqliteDb::Statement newest(db, "SELECT MAX(id) FROM lines");
        before_id = newest.Step() && !newest.IsNull(0) ? newest.Int(0) + 1 : 0;
    }
    const qint64 from = std::max<qint64>(before_id - rows, 0);
    std::string where = "id < CAST(? AS INTEGER) AND id >= CAST(? AS INTEGER) AND (";
    QList<QString> arguments{QString::number(before_id), QString::number(from)};
    for (const QString& part : parts) {
        where += arguments.size() > 2 ? " OR instr(text, ?)" : "instr(text, ?)";
        arguments.append(part);
    }
    where += ")";
    page.lines = QueryLines(where.c_str(), arguments, rows);
    page.next = from > 0 ? from : -1;
    return page;
}

void ReaderDatabase::SetLineStarred(qint64 id, bool starred) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement(db, starred ? "INSERT OR IGNORE INTO starred_lines(line) VALUES(?)" : "DELETE FROM starred_lines WHERE line = ?")
        .Bind(1, id)
        .Run();
}

void ReaderDatabase::AddChoice(qint64 line, qint64 before, int came, qint64 origin) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement(db, "INSERT OR IGNORE INTO choice_answers(line, before, came, origin) VALUES(?, ?, ?, ?)")
        .Bind(1, line)
        .Bind(2, before)
        .Bind(3, came)
        .Bind(4, origin)
        .Run();
}

void ReaderDatabase::SetChoiceAnswer(qint64 line, int answer) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement(db, "UPDATE choice_answers SET answer = ? WHERE line = ?").Bind(1, answer).Bind(2, line).Run();
}

void ReaderDatabase::SetChoiceBefore(qint64 line, qint64 before) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement(db, "UPDATE choice_answers SET before = ? WHERE line = ?").Bind(1, before).Bind(2, line).Run();
}

void ReaderDatabase::SetChoiceState(qint64 line, const QString& state) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement(db, "UPDATE choice_answers SET state = ? WHERE line = ?").Bind(1, state).Bind(2, line).Run();
}

qint64 ReaderDatabase::LastChoice(const QString& game) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db, "SELECT id FROM lines WHERE game = ? AND channel = 'choice' ORDER BY id DESC LIMIT 1");
    return statement.Bind(1, game).Step() ? statement.Int(0) : 0;
}

QList<ChoiceRow> ReaderDatabase::Choices(const QString& game) {
    QMutexLocker lock(&mutex);
    // A choice from before the table: the line kept before it, and the one after it, which may say
    // which answer was given.
    SqliteDb::Statement statement(
        db, "WITH c AS (SELECT l.id, l.ts, l.source_id, l.text, a.line IS NOT NULL AS known, "
            "COALESCE(a.answer, -1) AS answer, COALESCE(a.came, 0) AS came, COALESCE(a.origin, 0) AS origin, "
            "COALESCE(a.state, '') AS state, CASE WHEN a.line IS NOT NULL THEN a.before ELSE COALESCE("
            "(SELECT b.id FROM lines b WHERE b.game = l.game AND b.id < l.id AND b.channel <> 'choice' "
            "ORDER BY b.id DESC LIMIT 1), 0) END AS before, CASE WHEN a.line IS NOT NULL THEN 0 ELSE COALESCE("
            "(SELECT n.id FROM lines n WHERE n.game = l.game AND n.id > l.id ORDER BY n.id LIMIT 1), 0) END AS after "
            "FROM lines l LEFT JOIN choice_answers a ON a.line = l.id WHERE l.game = ? AND l.channel = 'choice') "
            "SELECT c.id, c.ts, c.source_id, c.text, c.known, c.answer, c.came, c.origin, c.state, c.before, "
            "COALESCE(b.speaker, ''), COALESCE(b.text, ''), COALESCE(CASE WHEN n.channel <> 'choice' THEN n.text END, '') "
            "FROM c LEFT JOIN lines b ON b.id = c.before LEFT JOIN lines n ON n.id = c.after ORDER BY c.id");
    statement.Bind(1, game);
    QList<ChoiceRow> out;
    while (statement.Step()) {
        ChoiceRow row;
        row.id = statement.Int(0);
        row.timestamp = statement.Int(1);
        row.source_id = statement.Text(2);
        row.text = statement.Text(3);
        row.known = statement.Int(4) != 0;
        row.answer = static_cast<int>(statement.Int(5));
        row.came = static_cast<int>(statement.Int(6));
        row.origin = statement.Int(7);
        row.state = statement.Text(8);
        row.before = statement.Int(9);
        row.speaker = statement.Text(10);
        row.before_text = statement.Text(11);
        row.next = statement.Text(12);
        out.append(row);
    }
    return out;
}

qint64 ReaderDatabase::LineCount(const QString& game) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db, "SELECT COUNT(*) FROM lines WHERE game = ?");
    return statement.Bind(1, game).Step() ? statement.Int(0) : 0;
}

QList<ReaderDatabase::ReadLine> ReaderDatabase::LinesWithReadings(const QString& game, qint64 after) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db, "SELECT id, text, ruby FROM lines WHERE game = ? AND id > ? AND ruby != '[]' ORDER BY id ASC");
    statement.Bind(1, game).Bind(2, after);
    QList<ReadLine> out;
    while (statement.Step()) {
        ReadLine line{statement.Int(0), statement.Text(1), {}};
        line.ruby = TextLine::RubyFromJson(QJsonDocument::fromJson(statement.Text(2).toUtf8()).array(), line.text);
        out.append(std::move(line));
    }
    return out;
}

QList<BacklogEntry> ReaderDatabase::QueryLines(const char* where, const QList<QString>& arguments,
                                               int limit, bool oldest_first, bool starred) {
    const std::string sql =
        std::string("SELECT id, game, ts, channel, speaker, text, ruby, source_id, meta, chars, "
                    "reread, session_id, id IN (SELECT line FROM starred_lines) FROM lines WHERE ") +
        where + (starred ? " AND id IN (SELECT line FROM starred_lines)" : "") + (oldest_first ? " ORDER BY id ASC LIMIT " : " ORDER BY id DESC LIMIT ") + std::to_string(limit);
    SqliteDb::Statement statement(db, sql.c_str());
    BindAll(statement, arguments);
    QList<BacklogEntry> out;
    while (statement.Step()) {
        BacklogEntry entry;
        entry.id = statement.Int(0);
        entry.game = statement.Text(1);
        entry.line.timestamp = statement.Int(2);
        entry.line.audio_position = -1;
        entry.line.channel = statement.Text(3);
        entry.line.speaker = statement.Text(4);
        entry.line.text = statement.Text(5);
        entry.line.ruby = TextLine::RubyFromJson(
            QJsonDocument::fromJson(statement.Text(6).toUtf8()).array(), entry.line.text);
        entry.line.source_id = statement.Text(7);
        const QJsonObject meta = QJsonDocument::fromJson(statement.Text(8).toUtf8()).object();
        for (auto it = meta.constBegin(); it != meta.constEnd(); ++it) {
            entry.line.meta.insert(it.key(), it.value().toVariant().toString());
        }
        entry.characters = static_cast<int>(statement.Int(9));
        entry.reread = statement.Int(10) != 0;
        entry.counted = !statement.IsNull(11) && entry.characters > 0;
        entry.starred = statement.Int(12) != 0;
        out.append(entry);
    }
    return out;
}

qint64 ReaderDatabase::FirstLineOfLastSession(const QString& game) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db, "SELECT MIN(id) FROM lines WHERE game = ?1 AND session_id = (SELECT session_id FROM lines "
                                      "WHERE game = ?1 AND session_id IS NOT NULL ORDER BY id DESC LIMIT 1)");
    return statement.Bind(1, game).Step() && !statement.IsNull(0) ? statement.Int(0) : -1;
}

std::optional<SessionRecord> ReaderDatabase::OpenSession(const QString& game) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db, "SELECT id, game, started, last_activity, ended FROM "
                                      "sessions WHERE game = ? AND ended IS NULL "
                                      "ORDER BY id DESC LIMIT 1");
    if (!statement.Bind(1, game).Step()) {
        return std::nullopt;
    }
    return SessionFrom(statement, ReadingCounters{});
}

qint64 ReaderDatabase::CreateSession(const QString& game, qint64 started) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(
        db, "INSERT INTO sessions(game, started, last_activity) VALUES(?, ?, ?)");
    statement.Bind(1, game).Bind(2, started).Bind(3, started).Run();
    return db.LastInsertId();
}

ReadingCounters ReaderDatabase::SessionCounters(qint64 id) {
    QMutexLocker lock(&mutex);
    return SumDaily("session_id = ?", {QString::number(id)});
}

void ReaderDatabase::CloseSession(qint64 id, qint64 ended) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db,
                                  "UPDATE sessions SET ended = ? WHERE id = ? AND ended IS NULL");
    statement.Bind(1, ended).Bind(2, id).Run();
}

void ReaderDatabase::AddActivity(qint64 session_id, const QString& game, const QString& day,
                                 const ReadingCounters& delta, qint64 last_activity) {
    QMutexLocker lock(&mutex);
    SqliteDb::Transaction transaction(db);
    // A session that was deleted while another process had its game open goes on as a new one.
    SqliteDb::Statement(db, "INSERT OR IGNORE INTO sessions(id, game, started, last_activity) VALUES(?1, ?2, ?3, ?3)")
        .Bind(1, session_id)
        .Bind(2, game)
        .Bind(3, last_activity)
        .Run();
    {
        SqliteDb::Statement statement(
            db, "INSERT INTO daily(session_id, day, game, active_ms, chars, unique_chars, "
                "reread_chars, lines, choice_chars) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(session_id, day) DO UPDATE SET "
                "active_ms = active_ms + excluded.active_ms, "
                "raw_active_ms = CASE WHEN raw_active_ms IS NULL THEN NULL "
                "ELSE raw_active_ms + excluded.active_ms END, "
                "before_recalc_ms = before_recalc_ms + excluded.active_ms, "
                "chars = chars + excluded.chars, "
                "unique_chars = unique_chars + excluded.unique_chars, "
                "reread_chars = reread_chars + excluded.reread_chars, "
                "lines = lines + excluded.lines, "
                "choice_chars = choice_chars + excluded.choice_chars");
        statement.Bind(1, session_id)
            .Bind(2, day)
            .Bind(3, game)
            .Bind(4, delta.active_ms)
            .Bind(5, delta.characters)
            .Bind(6, delta.unique_characters)
            .Bind(7, delta.reread_characters)
            .Bind(8, delta.lines)
            .Bind(9, delta.choice_characters)
            .Run();
    }
    {
        SqliteDb::Statement statement(
            db, "UPDATE sessions SET last_activity = MAX(last_activity, ?) WHERE id = ?");
        statement.Bind(1, last_activity).Bind(2, session_id).Run();
    }
    transaction.Commit();
}

void ReaderDatabase::RecountCharacters() {
    QMutexLocker lock(&mutex);
    struct Change {
        qint64 id;
        qint64 session;
        QString day;
        bool choice;
        bool reread;
        int was;
        int now;
    };
    QList<Change> changes;
    {
        SqliteDb::Statement statement(db, "SELECT id, session_id, ts, channel, text, chars, reread "
                                          "FROM lines WHERE session_id IS NOT NULL");
        while (statement.Step()) {
            const int now = ReadingRules::CountCharacters(statement.Text(4));
            const int was = static_cast<int>(statement.Int(5));
            if (now != was) {
                changes.append(Change{statement.Int(0), statement.Int(1),
                                      ReadingRules::ReadingDay(statement.Int(2)),
                                      statement.Text(3) == QStringLiteral("choice"),
                                      statement.Int(6) != 0, was, now});
            }
        }
    }
    if (changes.isEmpty()) {
        return;
    }
    SqliteDb::Transaction transaction(db);
    for (const Change& change : changes) {
        const qint64 less = change.was - change.now;
        SqliteDb::Statement(db, "UPDATE lines SET chars = ? WHERE id = ?")
            .Bind(1, static_cast<qint64>(change.now))
            .Bind(2, change.id)
            .Run();
        if (change.choice) {
            SqliteDb::Statement(db, "UPDATE daily SET choice_chars = MAX(0, choice_chars - ?) "
                                    "WHERE session_id = ? AND day = ?")
                .Bind(1, less)
                .Bind(2, change.session)
                .Bind(3, change.day)
                .Run();
        } else {
            const std::string sql =
                std::string("UPDATE daily SET chars = MAX(0, chars - ?), ") +
                (change.reread ? "reread_chars = MAX(0, reread_chars - ?)"
                               : "unique_chars = MAX(0, unique_chars - ?)") +
                ", lines = MAX(0, lines - ?) WHERE session_id = ? AND day = ?";
            SqliteDb::Statement(db, sql.c_str())
                .Bind(1, less)
                .Bind(2, less)
                .Bind(3, static_cast<qint64>(change.now == 0 ? 1 : 0))
                .Bind(4, change.session)
                .Bind(5, change.day)
                .Run();
        }
    }
    transaction.Commit();
}

qint64 ReaderDatabase::StripOverlaps(bool apply) {
    QMutexLocker lock(&mutex);
    struct Change {
        qint64 id;
        qint64 session;
        QString day;
        bool reread;
        int was;
        int now;
    };
    QList<Change> changes;
    qint64 taken = 0;
    {
        SqliteDb::Statement statement(db, "SELECT id, session_id, ts, channel, text, chars, reread "
                                          "FROM lines WHERE session_id IS NOT NULL ORDER BY session_id, id");
        qint64 session = -1;
        QStringList before;
        while (statement.Step()) {
            if (statement.Int(1) != session) {
                session = statement.Int(1);
                before.clear();
            }
            const QString text = statement.Text(4);
            if (statement.Text(3) != QStringLiteral("choice")) {
                const int was = static_cast<int>(statement.Int(5));
                const int now = std::min(
                    was, ReadingRules::CountCharacters(ReadingRules::WithoutOverlap(text, before)));
                if (now < was) {
                    taken += was - now;
                    changes.append(Change{statement.Int(0), session, ReadingRules::ReadingDay(statement.Int(2)),
                                          statement.Int(6) != 0, was, now});
                }
            }
            // The same text again says nothing new about what came before.
            if (!before.contains(text)) {
                before.append(text);
                if (before.size() > ReadingRules::FreshWindow) {
                    before.removeFirst();
                }
            }
        }
    }
    if (!apply || changes.isEmpty()) {
        return taken;
    }
    SqliteDb::Transaction transaction(db);
    for (const Change& change : changes) {
        const qint64 less = change.was - change.now;
        SqliteDb::Statement(db, "UPDATE lines SET chars = ? WHERE id = ?")
            .Bind(1, static_cast<qint64>(change.now))
            .Bind(2, change.id)
            .Run();
        const std::string sql =
            std::string("UPDATE daily SET chars = MAX(0, chars - ?), ") +
            (change.reread ? "reread_chars = MAX(0, reread_chars - ?)"
                           : "unique_chars = MAX(0, unique_chars - ?)") +
            ", lines = MAX(0, lines - ?) WHERE session_id = ? AND day = ?";
        SqliteDb::Statement(db, sql.c_str())
            .Bind(1, less)
            .Bind(2, less)
            .Bind(3, static_cast<qint64>(change.now == 0 ? 1 : 0))
            .Bind(4, change.session)
            .Bind(5, change.day)
            .Run();
    }
    transaction.Commit();
    return taken;
}

TidyReport ReaderDatabase::TidyReadingTime(qint64 idle_timeout_ms, std::optional<qint64> only_session,
                                           std::optional<qint64> skip_session,
                                           const std::function<QString(qint64)>& day_of_) {
    const auto day_of = day_of_ ? day_of_ : std::function<QString(qint64)>(ReadingRules::ReadingDay);
    QMutexLocker lock(&mutex);
    TidyReport report;
    // The games to look at, and their sessions.
    QHash<QString, QList<qint64>> sessions_of;
    QStringList games;
    {
        SqliteDb::Statement statement(
            db, only_session ? "SELECT id, game FROM sessions WHERE id = ?" : "SELECT id, game FROM sessions ORDER BY id");
        if (only_session) {
            statement.Bind(1, *only_session);
        }
        while (statement.Step()) {
            if (skip_session && statement.Int(0) == *skip_session) {
                continue;
            }
            const QString game = statement.Text(1);
            if (!sessions_of.contains(game)) {
                games.append(game);
            }
            sessions_of[game].append(statement.Int(0));
        }
    }
    SqliteDb::Transaction transaction(db);
    for (const QString& game : games) {
        // Every counted line of the game, and the moments words were looked up.
        std::vector<ReadingTime::Line> lines;
        {
            SqliteDb::Statement statement(
                db, "SELECT session_id, ts, chars FROM lines WHERE game = ? AND session_id IS NOT NULL "
                    "ORDER BY ts, id");
            statement.Bind(1, game);
            while (statement.Step()) {
                lines.push_back({statement.Int(1), static_cast<int>(statement.Int(2)), statement.Int(0)});
            }
        }
        std::vector<std::int64_t> lookups;
        {
            SqliteDb::Statement statement(db, "SELECT first_ts, last_ts FROM lookups WHERE game = ?");
            statement.Bind(1, game);
            while (statement.Step()) {
                lookups.push_back(statement.Int(0));
                lookups.push_back(statement.Int(1));
            }
        }
        const std::vector<std::int64_t> credits = ReadingTime::CreditLines(
            lines, std::move(lookups), idle_timeout_ms, only_session ? std::optional<std::int64_t>(*only_session) : std::nullopt);
        QHash<qint64, QHash<QString, qint64>> credited_of;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (credits[i] >= 0) {
                credited_of[lines[i].session][day_of(lines[i].ts)] += credits[i];
            }
        }
        for (const qint64 session : sessions_of.value(game)) {
            if (!credited_of.contains(session)) {
                continue;
            }
            ++report.sessions;
            const QHash<QString, qint64> credited = credited_of.value(session);
            struct Row {
                QString day;
                qint64 active;
                qint64 raw;
                qint64 chars;
            };
            QList<Row> rows;
            {
                SqliteDb::Statement statement(
                    db, "SELECT day, active_ms, COALESCE(raw_active_ms, active_ms), chars + choice_chars "
                        "FROM daily WHERE session_id = ?");
                statement.Bind(1, session);
                while (statement.Step()) {
                    rows.append(Row{statement.Text(0), statement.Int(1), statement.Int(2), statement.Int(3)});
                }
            }
            qint64 before = 0;
            qint64 after = 0;
            for (const Row& row : rows) {
                const qint64 now = std::min(row.raw, credited.value(row.day));
                before += row.active;
                after += now;
                report.characters += row.chars;
                // Tidied with every other session: what it was goes beside it, for UntidyReadingTime.
                SqliteDb::Statement(db, only_session ? "UPDATE daily SET active_ms = ?, raw_active_ms = ? "
                                                       "WHERE session_id = ? AND day = ?"
                                                     : "UPDATE daily SET active_ms = ?, raw_active_ms = ?, "
                                                       "before_recalc_ms = COALESCE(before_recalc_ms, active_ms) "
                                                       "WHERE session_id = ? AND day = ?")
                    .Bind(1, now)
                    .Bind(2, row.raw)
                    .Bind(3, session)
                    .Bind(4, row.day)
                    .Run();
            }
            report.before_ms += before;
            report.after_ms += after;
            if (after < before) {
                ++report.changed;
            }
        }
    }
    transaction.Commit();
    return report;
}

int ReaderDatabase::UntidyReadingTime() {
    QMutexLocker lock(&mutex);
    int sessions = 0;
    {
        SqliteDb::Statement statement(db, "SELECT COUNT(DISTINCT session_id) FROM daily WHERE before_recalc_ms IS NOT NULL");
        if (statement.Step()) {
            sessions = static_cast<int>(statement.Int(0));
        }
    }
    db.Exec("UPDATE daily SET active_ms = before_recalc_ms, before_recalc_ms = NULL WHERE before_recalc_ms IS NOT NULL");
    return sessions;
}

bool ReaderDatabase::HasTidiedTime() {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db, "SELECT 1 FROM daily WHERE before_recalc_ms IS NOT NULL LIMIT 1");
    return statement.Step();
}

QStringList ReaderDatabase::SessionSources(qint64 id) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(
        db, "SELECT DISTINCT source_id FROM lines WHERE session_id = ? AND source_id != ''");
    statement.Bind(1, id);
    QStringList out;
    while (statement.Step()) {
        out.append(statement.Text(0));
    }
    return out;
}

std::shared_ptr<const Reader::ReadLines> ReaderDatabase::LinesRead(const QString& game) {
    constexpr int Stretch = 1000;
    auto read = std::make_shared<Reader::ReadLines>();
    for (QString after;;) {
        QMutexLocker lock(&mutex);
        SqliteDb::Statement statement(
            db, "SELECT source_id FROM seen WHERE game = ? AND source_id > ? ORDER BY source_id LIMIT ?");
        statement.Bind(1, game).Bind(2, after).Bind(3, Stretch);
        int found = 0;
        for (; statement.Step(); ++found) {
            after = statement.Text(0);
            read->Add(after.toStdString());
        }
        if (found < Stretch) {
            break;
        }
    }
    std::string before;
    for (qint64 after = -1;;) {
        QMutexLocker lock(&mutex);
        SqliteDb::Statement statement(db, "SELECT id, source_id, text, channel FROM lines "
                                          "WHERE game = ? AND id > ? ORDER BY id LIMIT ?");
        statement.Bind(1, game).Bind(2, after).Bind(3, Stretch);
        int found = 0;
        for (; statement.Step(); ++found) {
            after = statement.Int(0);
            TextLine probe;
            probe.channel = statement.Text(3);
            const std::string id = statement.Text(1).toStdString();
            if (id.empty() || probe.IsChoice()) {
                continue;
            }
            read->Add(id, before, statement.Text(2).toStdString());
            before = id;
        }
        if (found < Stretch) {
            break;
        }
    }
    read->Finish();
    return read;
}

bool ReaderDatabase::MarkSeen(const QString& game, const QString& source_id, qint64 timestamp) {
    QMutexLocker lock(&mutex);
    bool seen_before;
    {
        SqliteDb::Statement statement(db, "SELECT 1 FROM seen WHERE game = ? AND source_id = ?");
        seen_before = statement.Bind(1, game).Bind(2, source_id).Step();
    }
    SqliteDb::Statement statement(
        db, "INSERT INTO seen(game, source_id, first_ts, count) VALUES(?, ?, ?, 1) "
            "ON CONFLICT(game, source_id) DO UPDATE SET count = count + 1");
    statement.Bind(1, game).Bind(2, source_id).Bind(3, timestamp).Run();
    return seen_before;
}

std::optional<UncountedLine> ReaderDatabase::UncountLine(const QString& game,
                                                         const QString& source_id,
                                                         const QString& text) {
    QMutexLocker lock(&mutex);
    SqliteDb::Transaction transaction(db);
    UncountedLine line;
    qint64 id{};
    TextLine probe;
    {
        SqliteDb::Statement statement(
            db, "SELECT id, session_id, ts, channel, chars, reread, source_id, text FROM lines "
                "WHERE game = ? AND session_id IS NOT NULL "
                "AND ((source_id = ? AND source_id <> '') OR text = ?) ORDER BY id DESC LIMIT 1");
        statement.Bind(1, game).Bind(2, source_id).Bind(3, text);
        if (!statement.Step()) {
            return std::nullopt;
        }
        id = statement.Int(0);
        line.session_id = statement.Int(1);
        line.timestamp = statement.Int(2);
        probe.channel = statement.Text(3);
        line.characters = static_cast<int>(statement.Int(4));
        line.reread = statement.Int(5) != 0;
        line.source_id = statement.Text(6);
        line.text = statement.Text(7);
    }
    line.choice = probe.IsChoice();
    {
        SqliteDb::Statement statement(db, "UPDATE lines SET session_id = NULL WHERE id = ?");
        statement.Bind(1, id).Run();
    }
    {
        SqliteDb::Statement statement(
            db, line.reread ? "UPDATE seen SET count = count - 1 WHERE game = ? AND source_id = ?"
                            : "DELETE FROM seen WHERE game = ? AND source_id = ?");
        statement.Bind(1, game).Bind(2, line.source_id).Run();
    }
    transaction.Commit();
    return line;
}

std::optional<BacklogEntry> ReaderDatabase::LineById(qint64 id) {
    QMutexLocker lock(&mutex);
    const QList<BacklogEntry> found = QueryLines("id = ?", {QString::number(id)}, 1);
    return found.isEmpty() ? std::nullopt : std::make_optional(found.first());
}

std::optional<BacklogEntry> ReaderDatabase::UncountedLineOf(const QString& game,
                                                            const QString& source_id,
                                                            const QString& text) {
    QMutexLocker lock(&mutex);
    const QList<BacklogEntry> found = QueryLines(
        "game = ? AND session_id IS NULL AND ((source_id = ? AND source_id <> '') OR text = ?)",
        {game, source_id, text}, 1);
    return found.isEmpty() ? std::nullopt : std::make_optional(found.first());
}

void ReaderDatabase::RemoveUncounted(const QString& game, const QString& text) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement(db, "DELETE FROM lines WHERE id = (SELECT id FROM lines WHERE game = ? AND text = ? "
                            "AND session_id IS NULL ORDER BY id DESC LIMIT 1) "
                            "AND id NOT IN (SELECT line FROM starred_lines)")
        .Bind(1, game)
        .Bind(2, text)
        .Run();
}

void ReaderDatabase::SetLineCounted(qint64 id, const LineAccounting& accounting) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(
        db, "UPDATE lines SET session_id = ?, chars = ?, reread = ? WHERE id = ?");
    if (accounting.session_id) {
        statement.Bind(1, *accounting.session_id);
    } else {
        statement.BindNull(1);
    }
    statement.Bind(2, accounting.characters).Bind(3, accounting.reread ? 1 : 0).Bind(4, id).Run();
}

bool ReaderDatabase::ToggleLineCounted(qint64 id, bool counted) {
    QMutexLocker lock(&mutex);
    QString game;
    std::optional<qint64> session_id;
    qint64 ts{};
    bool choice{};
    QString text;
    QString source_id;
    int chars{};
    bool reread{};
    {
        SqliteDb::Statement st(
            db, "SELECT game, session_id, ts, channel, text, chars, reread, source_id FROM lines WHERE id = ?");
        if (!st.Bind(1, id).Step()) {
            return false;
        }
        game = st.Text(0);
        if (!st.IsNull(1)) {
            session_id = st.Int(1);
        }
        ts = st.Int(2);
        choice = st.Text(3) == QStringLiteral("choice");
        text = st.Text(4);
        chars = static_cast<int>(st.Int(5));
        reread = st.Int(6) != 0;
        source_id = st.Text(7);
    }
    const bool was_counted = session_id.has_value() && chars > 0;
    if (was_counted == counted) {
        return false;
    }
    const QString day = ReadingRules::ReadingDay(ts);
    SqliteDb::Transaction transaction(db);
    if (!counted) {
        SqliteDb::Statement(db, "UPDATE lines SET session_id = NULL, chars = 0 WHERE id = ?")
            .Bind(1, id)
            .Run();
        TakeOutOfDaily(db, *session_id, day, chars, choice, reread);
        // Not seen this time, as UncountLine does: met again, it is not a reread of itself.
        Unsee(db, game, source_id);
    } else {
        const int n = ReadingRules::CountCharacters(text);
        if (n <= 0) {
            return false;
        }
        qint64 target_session = 0;
        if (session_id.has_value()) {
            target_session = *session_id;
        } else {
            SqliteDb::Statement open(
                db, "SELECT id FROM sessions WHERE game = ? AND ended IS NULL ORDER BY id DESC LIMIT 1");
            if (open.Bind(1, game).Step()) {
                target_session = open.Int(0);
            } else {
                SqliteDb::Statement latest(
                    db, "SELECT id FROM sessions WHERE game = ? ORDER BY id DESC LIMIT 1");
                if (latest.Bind(1, game).Step()) {
                    target_session = latest.Int(0);
                } else {
                    SqliteDb::Statement ins(
                        db, "INSERT INTO sessions(game, started, last_activity) VALUES(?, ?, ?)");
                    ins.Bind(1, game).Bind(2, ts).Bind(3, ts).Run();
                    target_session = db.LastInsertId();
                }
            }
        }
        // Seen now, as a line counted when it came is (MarkSeen): a reread when it was seen before.
        reread = See(db, game, source_id, ts);
        SqliteDb::Statement(db, "UPDATE lines SET session_id = ?, chars = ?, reread = ? WHERE id = ?")
            .Bind(1, target_session)
            .Bind(2, static_cast<qint64>(n))
            .Bind(3, reread ? 1 : 0)
            .Bind(4, id)
            .Run();
        const qint64 d_chars = choice ? 0 : n;
        const qint64 d_unique = (!choice && !reread) ? n : 0;
        const qint64 d_reread = (!choice && reread) ? n : 0;
        const qint64 d_lines = choice ? 0 : 1;
        const qint64 d_choice = choice ? n : 0;
        SqliteDb::Statement(
            db, "INSERT INTO daily(session_id, day, game, active_ms, chars, unique_chars, "
                "reread_chars, lines, choice_chars) VALUES(?, ?, ?, 0, ?, ?, ?, ?, ?) "
                "ON CONFLICT(session_id, day) DO UPDATE SET "
                "chars = chars + excluded.chars, "
                "unique_chars = unique_chars + excluded.unique_chars, "
                "reread_chars = reread_chars + excluded.reread_chars, "
                "lines = lines + excluded.lines, "
                "choice_chars = choice_chars + excluded.choice_chars")
            .Bind(1, target_session)
            .Bind(2, day)
            .Bind(3, game)
            .Bind(4, d_chars)
            .Bind(5, d_unique)
            .Bind(6, d_reread)
            .Bind(7, d_lines)
            .Bind(8, d_choice)
            .Run();
    }
    transaction.Commit();
    return true;
}

int ReaderDatabase::DuplicateLineCount(const QString& game) {
    QMutexLocker lock(&mutex);
    return static_cast<int>(RepeatedLines(db, game).size());
}

int ReaderDatabase::ClearDuplicateLines(const QString& game) {
    QMutexLocker lock(&mutex);
    const QList<RepeatedLine> to_delete = RepeatedLines(db, game);
    if (to_delete.isEmpty()) {
        return 0;
    }
    SqliteDb::Transaction transaction(db);
    for (const RepeatedLine& r : to_delete) {
        SqliteDb::Statement(db, "DELETE FROM lines WHERE id = ?").Bind(1, r.id).Run();
        SqliteDb::Statement(db, "UPDATE OR IGNORE starred_lines SET line = ? WHERE line = ?").Bind(1, r.kept).Bind(2, r.id).Run();
        SqliteDb::Statement(db, "DELETE FROM starred_lines WHERE line = ?").Bind(1, r.id).Run();
        if (r.choice) {
            // The one kept has the answer that is known, the last state, and what followed.
            SqliteDb::Statement(db, "UPDATE choice_answers SET answer = MAX(answer, COALESCE((SELECT o.answer FROM choice_answers o WHERE o.line = ?1), -1)), "
                                    "state = COALESCE(NULLIF((SELECT o.state FROM choice_answers o WHERE o.line = ?1), ''), state) WHERE line = ?2")
                .Bind(1, r.id)
                .Bind(2, r.kept)
                .Run();
            SqliteDb::Statement(db, "UPDATE OR IGNORE choice_answers SET line = ? WHERE line = ?").Bind(1, r.kept).Bind(2, r.id).Run();
            SqliteDb::Statement(db, "DELETE FROM choice_answers WHERE line = ?").Bind(1, r.id).Run();
            SqliteDb::Statement(db, "UPDATE choice_answers SET origin = ? WHERE origin = ?").Bind(1, r.kept).Bind(2, r.id).Run();
        } else {
            SqliteDb::Statement(db, "UPDATE choice_answers SET before = ? WHERE before = ?").Bind(1, r.kept).Bind(2, r.id).Run();
        }
        if (r.session_id.has_value() && r.chars > 0) {
            TakeOutOfDaily(db, *r.session_id, ReadingRules::ReadingDay(r.ts), r.chars, r.choice,
                           r.reread);
            Unsee(db, game, r.source_id);
        }
    }
    transaction.Commit();
    return static_cast<int>(to_delete.size());
}

bool ReaderDatabase::HasSeen(const QString& game, const QString& source_id) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement statement(db, "SELECT 1 FROM seen WHERE game = ? AND source_id = ?");
    return statement.Bind(1, game).Bind(2, source_id).Step();
}

ReadingCounters ReaderDatabase::Totals(const QString& game) {
    QMutexLocker lock(&mutex);
    return game.isEmpty() ? SumDaily(nullptr, {}) : SumDaily("game = ?", {game});
}

ReadingCounters ReaderDatabase::DayTotals(const QString& day, const QString& game) {
    QMutexLocker lock(&mutex);
    return game.isEmpty() ? SumDaily("day = ?", {day})
                          : SumDaily("day = ? AND game = ?", {day, game});
}

QList<std::pair<QString, ReadingCounters>> ReaderDatabase::DailyHistory(const QString& game,
                                                                        int limit) {
    QMutexLocker lock(&mutex);
    const std::string sql = std::string("SELECT day, ") + SumColumns + " FROM daily " +
                            (game.isEmpty() ? "" : "WHERE game = ? ") +
                            "GROUP BY day ORDER BY day DESC LIMIT " + std::to_string(limit);
    SqliteDb::Statement statement(db, sql.c_str());
    if (!game.isEmpty()) {
        statement.Bind(1, game);
    }
    QList<std::pair<QString, ReadingCounters>> out;
    while (statement.Step()) {
        out.append({statement.Text(0), CountersFrom(statement, 1)});
    }
    return out;
}

QList<GameTotals> ReaderDatabase::AllGameTotals() {
    QMutexLocker lock(&mutex);
    return AllGameTotalsLocked();
}

QList<GameTotals> ReaderDatabase::AllGameTotalsLocked() {
    const std::string sql =
        std::string("SELECT d.game, COALESCE(g.title, d.game), ") + SumColumns +
        " FROM daily d LEFT JOIN games g ON g.game = d.game "
        "GROUP BY d.game ORDER BY SUM(d.chars) DESC";
    SqliteDb::Statement statement(db, sql.c_str());
    QList<GameTotals> out;
    while (statement.Step()) {
        out.append(GameTotals{statement.Text(0), statement.Text(1), CountersFrom(statement, 2)});
    }
    return out;
}

QList<SessionRecord> ReaderDatabase::Sessions(const QString& game) {
    QMutexLocker lock(&mutex);
    return SessionsLocked(game);
}

QList<SessionRecord> ReaderDatabase::SessionsLocked(const QString& game) {
    const std::string sql =
        std::string("SELECT s.id, s.game, s.started, s.last_activity, s.ended, "
                    "COALESCE(SUM(d.active_ms), 0), COALESCE(SUM(d.chars), 0), "
                    "COALESCE(SUM(d.unique_chars), 0), COALESCE(SUM(d.reread_chars), 0), "
                    "COALESCE(SUM(d.lines), 0), COALESCE(SUM(d.choice_chars), 0) "
                    "FROM sessions s LEFT JOIN daily d ON d.session_id = s.id ") +
        (game.isEmpty() ? "" : "WHERE s.game = ? ") + "GROUP BY s.id ORDER BY s.id DESC";
    SqliteDb::Statement statement(db, sql.c_str());
    if (!game.isEmpty()) {
        statement.Bind(1, game);
    }
    QList<SessionRecord> out;
    while (statement.Step()) {
        out.append(SessionFrom(statement, CountersFrom(statement, 5)));
    }
    return out;
}

QList<ReaderDatabase::ReadingRecord> ReaderDatabase::ReadingRecords() {
    QMutexLocker lock(&mutex);
    QList<ReadingRecord> out;
    SqliteDb::Statement statement(
        db, "SELECT d.session_id, d.day, d.game, s.started, s.last_activity, d.chars, d.active_ms "
            "FROM daily d JOIN sessions s ON s.id = d.session_id ORDER BY d.day DESC, s.started DESC, s.id DESC");
    while (statement.Step()) {
        out.append({statement.Int(0), statement.Text(1), statement.Text(2), statement.Int(3), statement.Int(4),
                    statement.Int(5), statement.Int(6)});
    }
    return out;
}

qint64 ReaderDatabase::DeleteReading(const QList<std::pair<qint64, QString>>& records, qint64 now) {
    QMutexLocker lock(&mutex);
    SqliteDb::Transaction transaction(db);
    qint64 deletion = 1;
    {
        SqliteDb::Statement last(db, "SELECT COALESCE(MAX(deletion), 0) + 1 FROM deleted_reading");
        if (last.Step()) {
            deletion = last.Int(0);
        }
    }
    for (const auto& [session, day] : records) {
        SqliteDb::Statement(
            db, "INSERT INTO deleted_reading SELECT ?, ?, d.session_id, d.day, d.game, s.started, s.last_activity, "
                "s.ended, d.active_ms, d.chars, d.unique_chars, d.reread_chars, d.lines, d.choice_chars, "
                "d.raw_active_ms, d.before_recalc_ms FROM daily d JOIN sessions s ON s.id = d.session_id "
                "WHERE d.session_id = ? AND d.day = ?")
            .Bind(1, deletion)
            .Bind(2, now)
            .Bind(3, session)
            .Bind(4, day)
            .Run();
        SqliteDb::Statement(db, "DELETE FROM daily WHERE session_id = ? AND day = ?").Bind(1, session).Bind(2, day).Run();
        SqliteDb::Statement(db, "DELETE FROM sessions WHERE id = ?1 AND NOT EXISTS (SELECT 1 FROM daily WHERE session_id = ?1)")
            .Bind(1, session)
            .Run();
    }
    transaction.Commit();
    return deletion;
}

void ReaderDatabase::RestoreReading(std::optional<qint64> deletion) {
    QMutexLocker lock(&mutex);
    SqliteDb::Transaction transaction(db);
    // 0 is no deletion's number: every one.
    const qint64 which = deletion.value_or(0);
    SqliteDb::Statement(db, "INSERT OR IGNORE INTO sessions(id, game, started, last_activity, ended) "
                            "SELECT session_id, game, started, last_activity, ended FROM deleted_reading "
                            "WHERE ?1 = 0 OR deletion = ?1")
        .Bind(1, which)
        .Run();
    // A session that went on after its day was deleted has that day again: the two are added up.
    SqliteDb::Statement(
        db, "INSERT INTO daily(session_id, day, game, active_ms, chars, unique_chars, reread_chars, lines, "
            "choice_chars, raw_active_ms, before_recalc_ms) "
            "SELECT session_id, day, game, active_ms, chars, unique_chars, reread_chars, lines, choice_chars, "
            "raw_active_ms, before_recalc_ms FROM deleted_reading WHERE ?1 = 0 OR deletion = ?1 "
            "ON CONFLICT(session_id, day) DO UPDATE SET active_ms = active_ms + excluded.active_ms, "
            "raw_active_ms = raw_active_ms + COALESCE(excluded.raw_active_ms, excluded.active_ms), "
            "before_recalc_ms = before_recalc_ms + COALESCE(excluded.before_recalc_ms, excluded.active_ms), "
            "chars = chars + excluded.chars, unique_chars = unique_chars + excluded.unique_chars, "
            "reread_chars = reread_chars + excluded.reread_chars, lines = lines + excluded.lines, "
            "choice_chars = choice_chars + excluded.choice_chars")
        .Bind(1, which)
        .Run();
    SqliteDb::Statement(db, "DELETE FROM deleted_reading WHERE ?1 = 0 OR deletion = ?1").Bind(1, which).Run();
    transaction.Commit();
}

qint64 ReaderDatabase::DeletedCharacters(qint64 now) {
    QMutexLocker lock(&mutex);
    SqliteDb::Statement(db, "DELETE FROM deleted_reading WHERE deleted_ts < ?")
        .Bind(1, static_cast<qint64>(now - ReadingHistory::KeepDeletedMs))
        .Run();
    SqliteDb::Statement statement(db, "SELECT COALESCE(SUM(chars), 0) FROM deleted_reading");
    return statement.Step() ? statement.Int(0) : 0;
}

void ReaderDatabase::DeleteSession(qint64 id) {
    QMutexLocker lock(&mutex);
    SqliteDb::Transaction transaction(db);
    for (const char* sql :
         {"DELETE FROM daily WHERE session_id = ?", "DELETE FROM sessions WHERE id = ?"}) {
        SqliteDb::Statement statement(db, sql);
        statement.Bind(1, id).Run();
    }
    transaction.Commit();
}

void ReaderDatabase::ClearActivity(const QString& game) {
    QMutexLocker lock(&mutex);
    SqliteDb::Transaction transaction(db);
    if (game.isEmpty()) {
        db.Exec("DELETE FROM daily");
        db.Exec("DELETE FROM sessions");
    } else {
        for (const char* sql :
             {"DELETE FROM daily WHERE game = ?", "DELETE FROM sessions WHERE game = ?"}) {
            SqliteDb::Statement statement(db, sql);
            statement.Bind(1, game).Run();
        }
    }
    transaction.Commit();
}

ReadingCounters ReaderDatabase::SumDaily(const char* where, const QList<QString>& arguments) {
    const std::string sql = std::string("SELECT ") + SumColumns + " FROM daily" +
                            (where ? std::string(" WHERE ") + where : std::string());
    SqliteDb::Statement statement(db, sql.c_str());
    BindAll(statement, arguments);
    return statement.Step() ? CountersFrom(statement, 0) : ReadingCounters{};
}

QJsonObject ReaderDatabase::StatsRecord() {
    QMutexLocker lock(&mutex);
    QJsonObject games;
    {
        SqliteDb::Statement statement(
            db, "SELECT game, title FROM games WHERE game IN (SELECT DISTINCT game FROM daily)");
        while (statement.Step()) {
            games.insert(statement.Text(0), statement.Text(1));
        }
    }
    QJsonArray days;
    {
        SqliteDb::Statement statement(
            db, "SELECT day, game, SUM(active_ms), SUM(chars), SUM(unique_chars), "
                "SUM(reread_chars), SUM(lines), SUM(choice_chars), COUNT(DISTINCT session_id) "
                "FROM daily GROUP BY day, game ORDER BY day, game");
        while (statement.Step()) {
            QJsonObject day;
            day.insert(QStringLiteral("day"), statement.Text(0));
            day.insert(QStringLiteral("game"), statement.Text(1));
            day.insert(QStringLiteral("active_ms"), statement.Int(2));
            day.insert(QStringLiteral("chars"), statement.Int(3));
            day.insert(QStringLiteral("unique_chars"), statement.Int(4));
            day.insert(QStringLiteral("reread_chars"), statement.Int(5));
            day.insert(QStringLiteral("lines"), statement.Int(6));
            day.insert(QStringLiteral("choice_chars"), statement.Int(7));
            day.insert(QStringLiteral("sessions"), statement.Int(8));
            days.append(day);
        }
    }
    QJsonObject record;
    record.insert(QStringLiteral("games"), games);
    record.insert(QStringLiteral("days"), days);
    return record;
}

QJsonArray ReaderDatabase::LookupsRecord(int limit) {
    QMutexLocker lock(&mutex);
    QJsonArray out;
    SqliteDb::Statement statement(
        db, "SELECT l.expression, l.reading, l.game, COALESCE(g.title, ''), l.count, l.first_ts, "
            "l.last_ts FROM lookups l LEFT JOIN games g ON g.game = l.game "
            "ORDER BY l.count DESC, l.last_ts DESC LIMIT ?");
    statement.Bind(1, static_cast<qint64>(limit));
    while (statement.Step()) {
        out.append(QJsonObject{{QStringLiteral("expression"), statement.Text(0)},
                               {QStringLiteral("reading"), statement.Text(1)},
                               {QStringLiteral("game"), statement.Text(2)},
                               {QStringLiteral("title"), statement.Text(3)},
                               {QStringLiteral("count"), statement.Int(4)},
                               {QStringLiteral("first"), statement.Int(5)},
                               {QStringLiteral("last"), statement.Int(6)}});
    }
    return out;
}

QList<LookedUpWord> ReaderDatabase::OftenLookedUp(int times, int limit) {
    QMutexLocker lock(&mutex);
    QList<LookedUpWord> out;
    SqliteDb::Statement statement(
        db, "SELECT expression, reading, SUM(count) AS times FROM lookups GROUP BY expression, reading "
            "HAVING times >= ? ORDER BY times DESC, MAX(last_ts) DESC LIMIT ?");
    statement.Bind(1, static_cast<qint64>(times)).Bind(2, static_cast<qint64>(limit));
    while (statement.Step()) {
        out.append({statement.Text(0), statement.Text(1), static_cast<int>(statement.Int(2))});
    }
    return out;
}

QList<std::pair<QString, int>> ReaderDatabase::LookupsByGame(const QString& expression, const QString& reading) {
    QMutexLocker lock(&mutex);
    QList<std::pair<QString, int>> out;
    SqliteDb::Statement statement(
        db, "SELECT game, count FROM lookups WHERE expression = ? AND reading = ? ORDER BY count DESC, game");
    statement.Bind(1, expression).Bind(2, reading);
    while (statement.Step()) {
        out.append({statement.Text(0), static_cast<int>(statement.Int(1))});
    }
    return out;
}

std::optional<WordPlace> ReaderDatabase::PlaceOfWord(const QString& expression, const QString& reading) {
    QStringList games;
    {
        QMutexLocker lock(&mutex);
        SqliteDb::Statement statement(
            db, "SELECT game FROM lookups WHERE expression = ? AND reading = ? ORDER BY last_ts DESC");
        statement.Bind(1, expression).Bind(2, reading);
        while (statement.Step()) {
            games.append(statement.Text(0));
        }
    }
    const auto forms = ReaderLookup::WordForms(expression.toStdU16String(), reading.toStdU16String());
    for (const QString& game : std::as_const(games)) {
        for (const std::u16string& form : forms) {
            const QString query = QString::fromStdU16String(form);
            if (!SearchLines(game, query, 1).isEmpty()) {
                return WordPlace{game, query};
            }
        }
    }
    return std::nullopt;
}

QJsonObject ReaderDatabase::ExportActivityJson() {
    QMutexLocker lock(&mutex);
    QJsonObject root;
    // The same format as the 3DS sibling writes, so that one tool reads both.
    root.insert(QStringLiteral("format"), QStringLiteral("azahar-reader.activity"));
    root.insert(QStringLiteral("version"), 1);
    QHash<QString, QString> titles;
    {
        SqliteDb::Statement statement(db, "SELECT game, title FROM games");
        while (statement.Step()) {
            titles.insert(statement.Text(0), statement.Text(1));
        }
    }
    QHash<qint64, QJsonArray> ledger;
    {
        SqliteDb::Statement statement(
            db, "SELECT session_id, day, active_ms, chars, unique_chars, reread_chars, lines, "
                "choice_chars FROM daily ORDER BY session_id, day");
        while (statement.Step()) {
            QJsonObject day = CountersJson(CountersFrom(statement, 2));
            day.insert(QStringLiteral("day"), statement.Text(1));
            ledger[statement.Int(0)].append(day);
        }
    }
    QList<SessionRecord> oldest_first = SessionsLocked({});
    std::reverse(oldest_first.begin(), oldest_first.end());
    QJsonArray sessions;
    for (const SessionRecord& s : oldest_first) {
        QJsonObject session = CountersJson(s.counters);
        session.insert(QStringLiteral("id"), s.id);
        session.insert(QStringLiteral("game"), s.game);
        session.insert(QStringLiteral("title"), titles.value(s.game, s.game));
        session.insert(QStringLiteral("started"), s.started);
        session.insert(QStringLiteral("lastActivity"), s.last_activity);
        session.insert(QStringLiteral("ended"), s.ended ? QJsonValue(*s.ended) : QJsonValue());
        session.insert(QStringLiteral("days"), ledger.value(s.id));
        sessions.append(session);
    }
    root.insert(QStringLiteral("sessions"), sessions);
    QJsonArray games;
    for (const GameTotals& g : AllGameTotalsLocked()) {
        QJsonObject game = CountersJson(g.counters);
        game.insert(QStringLiteral("game"), g.game);
        game.insert(QStringLiteral("title"), g.title);
        games.append(game);
    }
    root.insert(QStringLiteral("games"), games);
    root.insert(QStringLiteral("total"), CountersJson(SumDaily(nullptr, {})));
    return root;
}

QString ReaderDatabase::ExportSessionsCsv() {
    QMutexLocker lock(&mutex);
    QString out = QStringLiteral(
        "session,game,title,started,last_activity,ended,active_seconds,characters,"
        "unique_characters,reread_characters,lines,choice_characters\n");
    QHash<QString, QString> titles;
    {
        SqliteDb::Statement statement(db, "SELECT game, title FROM games");
        while (statement.Step()) {
            titles.insert(statement.Text(0), statement.Text(1));
        }
    }
    QList<SessionRecord> oldest_first = SessionsLocked({});
    std::reverse(oldest_first.begin(), oldest_first.end());
    for (const SessionRecord& s : oldest_first) {
        QString title = titles.value(s.game, s.game);
        title.replace(u'"', QStringLiteral("\"\""));
        out += QString::number(s.id) + u',' + s.game + QStringLiteral(",\"") + title +
               QStringLiteral("\",") + QString::number(s.started) + u',' +
               QString::number(s.last_activity) + u',' +
               (s.ended ? QString::number(*s.ended) : QString()) + u',' +
               QString::number(s.counters.active_ms / 1000) + u',' +
               QString::number(s.counters.characters) + u',' +
               QString::number(s.counters.unique_characters) + u',' +
               QString::number(s.counters.reread_characters) + u',' +
               QString::number(s.counters.lines) + u',' +
               QString::number(s.counters.choice_characters) + u'\n';
    }
    return out;
}

} // namespace ReaderApp
