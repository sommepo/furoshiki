// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.store

import android.content.ContentValues
import android.content.Context
import android.database.Cursor
import android.database.sqlite.SQLiteDatabase
import android.database.sqlite.SQLiteOpenHelper
import org.readers.app.reader.NativeLogic
import org.readers.app.reader.model.TextLine
import org.readers.app.reader.stats.ActivityStore
import org.readers.app.reader.stats.LineAccounting
import org.readers.app.reader.stats.ReadingCounters
import org.readers.app.reader.stats.ReadingRules
import org.readers.app.reader.stats.SessionRecord
import org.json.JSONArray
import org.json.JSONObject

/** A line kept in the backlog. */
data class BacklogEntry(
    val id: Long,
    val game: String,
    val line: TextLine,
    val characters: Int,
    val reread: Boolean,
    val counted: Boolean = characters > 0
)

/** Totals of one game, for the statistics screen. */
/** How often a word was looked up: how many times, and when and in which game first. */
data class LookupHistory(
    val count: Int = 0,
    val firstTs: Long = 0,
    val firstGame: String = "",
    /** The first game's name, as the games table has it (empty when it has none). */
    val firstTitle: String = ""
)

/** A word looked up here, in every game together. */
data class LookedUpWord(val expression: String, val reading: String, val count: Int) {
    val key: String get() = "$expression\t$reading"

    companion object {
        /** The word of a [key], without its lookups. */
        fun of(key: String) = LookedUpWord(key.substringBefore('\t'), key.substringAfter('\t', ""), 0)
    }
}

/** Lines to read a word in: the game, and what [ReaderDatabase.searchLines] finds them by. */
data class WordPlace(val game: String, val query: String)

/** A game's totals; [lastDay] is the newest reading day it has ("2026-10-02"). */
data class GameTotals(val game: String, val title: String, val counters: ReadingCounters, val lastDay: String? = null)

/**
 * Reading history kept on this device: the backlog of presented lines, which sources were seen,
 * and reading activity per session and reading day.
 *
 * Activity is stored as one row per session and day, so a session, a day, a game or everything
 * can be totalled, and deleting a session subtracts exactly what it contributed. Clearing
 * activity never touches the backlog or the seen sources: text met again is still rereading.
 */
class ReaderDatabase(context: Context, name: String? = DATABASE_NAME) :
    SQLiteOpenHelper(context, name, null, VERSION),
    ActivityStore {

    override fun onConfigure(db: SQLiteDatabase) {
        db.setForeignKeyConstraintsEnabled(false)
    }

    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL(
            """CREATE TABLE lines (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                game TEXT NOT NULL,
                session_id INTEGER,
                ts INTEGER NOT NULL,
                channel TEXT NOT NULL,
                speaker TEXT NOT NULL,
                text TEXT NOT NULL,
                ruby TEXT NOT NULL,
                source_id TEXT NOT NULL,
                meta TEXT NOT NULL,
                chars INTEGER NOT NULL,
                reread INTEGER NOT NULL
            )"""
        )
        db.execSQL("CREATE INDEX lines_game ON lines(game, id)")
        db.execSQL(
            """CREATE TABLE seen (
                game TEXT NOT NULL,
                source_id TEXT NOT NULL,
                first_ts INTEGER NOT NULL,
                count INTEGER NOT NULL,
                PRIMARY KEY (game, source_id)
            ) WITHOUT ROWID"""
        )
        db.execSQL(
            """CREATE TABLE sessions (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                game TEXT NOT NULL,
                started INTEGER NOT NULL,
                last_activity INTEGER NOT NULL,
                ended INTEGER
            )"""
        )
        db.execSQL("CREATE INDEX sessions_game ON sessions(game, id)")
        db.execSQL(
            """CREATE TABLE daily (
                session_id INTEGER NOT NULL,
                day TEXT NOT NULL,
                game TEXT NOT NULL,
                active_ms INTEGER NOT NULL DEFAULT 0,
                chars INTEGER NOT NULL DEFAULT 0,
                unique_chars INTEGER NOT NULL DEFAULT 0,
                reread_chars INTEGER NOT NULL DEFAULT 0,
                lines INTEGER NOT NULL DEFAULT 0,
                choice_chars INTEGER NOT NULL DEFAULT 0,
                raw_active_ms INTEGER,
                before_recalc_ms INTEGER,
                PRIMARY KEY (session_id, day)
            ) WITHOUT ROWID"""
        )
        db.execSQL("CREATE INDEX daily_game ON daily(game, day)")
        db.execSQL("CREATE TABLE games (game TEXT PRIMARY KEY, title TEXT NOT NULL) WITHOUT ROWID")
        createLookups(db)
    }

    override fun onOpen(db: SQLiteDatabase) {
        // Reading that was deleted, with its session ([deleteReading]). A table of its own that
        // nothing older reads, so the version stays and an older app still opens the file.
        if (!db.isReadOnly) db.execSQL(
            """CREATE TABLE IF NOT EXISTS deleted_reading (
               deletion INTEGER NOT NULL,
               deleted_ts INTEGER NOT NULL,
               session_id INTEGER NOT NULL,
               day TEXT NOT NULL,
               game TEXT NOT NULL,
               started INTEGER NOT NULL,
               last_activity INTEGER NOT NULL,
               ended INTEGER,
               active_ms INTEGER NOT NULL,
               chars INTEGER NOT NULL,
               unique_chars INTEGER NOT NULL,
               reread_chars INTEGER NOT NULL,
               lines INTEGER NOT NULL,
               choice_chars INTEGER NOT NULL,
               raw_active_ms INTEGER,
               before_recalc_ms INTEGER,
               PRIMARY KEY (deletion, session_id, day)) WITHOUT ROWID"""
        )
    }

    override fun onUpgrade(db: SQLiteDatabase, oldVersion: Int, newVersion: Int) {
        // Version 2 counts Japanese characters only: the same tables, counted again.
        if (oldVersion < 2) recountCharacters(db)
        // Version 3 keeps the words looked up, per game.
        if (oldVersion < 3) createLookups(db)
        // Version 4 keeps a day's time as counted beside its recalculated time
        // (recalculateReadingTime): null until then, and still added to afterwards.
        if (oldVersion < 4) db.execSQL("ALTER TABLE daily ADD COLUMN raw_active_ms INTEGER")
        // Version 5 keeps a day's time from before *Recalculate reading time*, for restoreReadingTime:
        // the time as counted is also kept for a session corrected as its game stopped.
        if (oldVersion < 5) db.execSQL("ALTER TABLE daily ADD COLUMN before_recalc_ms INTEGER")
    }

    private fun createLookups(db: SQLiteDatabase) = db.execSQL(
        """CREATE TABLE IF NOT EXISTS lookups (
            expression TEXT NOT NULL,
            reading TEXT NOT NULL,
            game TEXT NOT NULL,
            count INTEGER NOT NULL,
            first_ts INTEGER NOT NULL,
            last_ts INTEGER NOT NULL,
            PRIMARY KEY (expression, reading, game)
        ) WITHOUT ROWID"""
    )

    /** The lookups counted of late, by game, line and word ([countLookupOnLine]). */
    private val countedOnLine = LinkedHashSet<String>()

    /**
     * Increments the lookup count for a word unless it was already counted on the same line of
     * [game], preventing repeated hovers on the same line from inflating the count. Lines are
     * deduplicated by normalized text rather than backlog ID so re-displayed, OCR re-read, or
     * secondary-display lines match. Tracks the last [COUNTED_LINES] lookups in memory and
     * returns true if the lookup was counted.
     */
    fun countLookupOnLine(expression: String, reading: String, game: String, line: String, ts: Long): Boolean {
        val key = listOf(game, line.filterNot { it.isWhitespace() }, expression, reading).joinToString("\u001f")
        synchronized(countedOnLine) {
            if (!countedOnLine.add(key)) return false
            if (countedOnLine.size > COUNTED_LINES) countedOnLine.iterator().let { it.next(); it.remove() }
        }
        countLookup(expression, reading, game, ts)
        return true
    }

    /** One more lookup of a word (by its expression and reading) in [game], at [ts]. */
    fun countLookup(expression: String, reading: String, game: String, ts: Long) {
        writableDatabase.execSQL(
            "INSERT INTO lookups(expression, reading, game, count, first_ts, last_ts) VALUES(?, ?, ?, 1, ?, ?) " +
                "ON CONFLICT(expression, reading, game) DO UPDATE SET " +
                "count = count + 1, last_ts = MAX(last_ts, excluded.last_ts)",
            arrayOf<Any>(expression, reading, game, ts, ts)
        )
    }

    /**
     * The words looked up here, for the record this install sends (its "lookups"): each
     * {expression, reading, game, title, count, first, last}, the most looked up first, at most
     * [limit]. Furochibi adds every device's up for its words looked up most (the desktop's
     * ReaderDatabase::LookupsRecord).
     */
    fun lookupsRecord(limit: Int = RECORD_LOOKUPS): JSONArray {
        val out = JSONArray()
        readableDatabase.rawQuery(
            "SELECT l.expression, l.reading, l.game, COALESCE(g.title, ''), l.count, l.first_ts, l.last_ts " +
                "FROM lookups l LEFT JOIN games g ON g.game = l.game ORDER BY l.count DESC, l.last_ts DESC LIMIT ?",
            arrayOf(limit.toString())
        ).use { c ->
            while (c.moveToNext()) {
                out.put(
                    JSONObject().put("expression", c.getString(0)).put("reading", c.getString(1))
                        .put("game", c.getString(2)).put("title", c.getString(3)).put("count", c.getInt(4))
                        .put("first", c.getLong(5)).put("last", c.getLong(6))
                )
            }
        }
        return out
    }

    /** The words looked up at least [times] times, the most looked up first, at most [limit]. */
    fun oftenLookedUp(times: Int, limit: Int): List<LookedUpWord> = readableDatabase.rawQuery(
        "SELECT expression, reading, SUM(count) AS times FROM lookups GROUP BY expression, reading " +
            "HAVING times >= CAST(? AS INTEGER) ORDER BY times DESC, MAX(last_ts) DESC LIMIT ?",
        arrayOf(times.toString(), limit.toString())
    ).use { c -> buildList { while (c.moveToNext()) add(LookedUpWord(c.getString(0), c.getString(1), c.getInt(2))) } }

    /** How often a word was looked up in each game it was looked up in. */
    fun lookupsByGame(expression: String, reading: String): List<Pair<String, Int>> = readableDatabase.rawQuery(
        "SELECT game, count FROM lookups WHERE expression = ? AND reading = ? ORDER BY count DESC, game", arrayOf(expression, reading)
    ).use { c -> buildList { while (c.moveToNext()) add(c.getString(0) to c.getInt(1)) } }

    /**
     * Where a word that was looked up can be read again: the game it was looked up in last, of
     * those that still have a line with it.
     */
    fun placeOfWord(expression: String, reading: String): WordPlace? {
        val games = readableDatabase.rawQuery(
            "SELECT game FROM lookups WHERE expression = ? AND reading = ? ORDER BY last_ts DESC", arrayOf(expression, reading)
        ).use { c -> buildList { while (c.moveToNext()) add(c.getString(0)) } }
        val forms = NativeLogic.wordForms(expression, reading)
        for (game in games) {
            forms.firstOrNull { searchLines(game, it, 1).isNotEmpty() }?.let { return WordPlace(game, it) }
        }
        return null
    }

    /** How often the word was looked up before, in every game together. */
    fun lookups(expression: String, reading: String): LookupHistory {
        val db = readableDatabase
        val count = db.rawQuery(
            "SELECT COALESCE(SUM(count), 0) FROM lookups WHERE expression = ? AND reading = ?",
            arrayOf(expression, reading)
        ).use { if (it.moveToFirst()) it.getInt(0) else 0 }
        if (count == 0) return LookupHistory()
        return db.rawQuery(
            "SELECT l.first_ts, l.game, COALESCE(g.title, '') FROM lookups l " +
                "LEFT JOIN games g ON g.game = l.game WHERE l.expression = ? AND l.reading = ? " +
                "ORDER BY l.first_ts LIMIT 1",
            arrayOf(expression, reading)
        ).use {
            if (it.moveToFirst()) LookupHistory(count, it.getLong(0), it.getString(1), it.getString(2))
            else LookupHistory(count)
        }
    }

    /**
     * Counts every kept line again by today's rule and takes the difference out of the day it
     * was counted in, so that what was read before the rule changed is measured like what is
     * read after it. A line that no longer has anything to count is no longer a line read.
     */
    internal fun recountCharacters(db: SQLiteDatabase) {
        data class Change(val id: Long, val session: Long, val day: String, val choice: Boolean,
                          val reread: Boolean, val was: Int, val now: Int)
        val changes = ArrayList<Change>()
        db.rawQuery(
            "SELECT id, session_id, ts, channel, text, chars, reread FROM lines WHERE session_id IS NOT NULL",
            emptyArray()
        ).use { c ->
            while (c.moveToNext()) {
                val now = ReadingRules.countCharacters(c.getString(4))
                val was = c.getInt(5)
                if (now == was) continue
                changes.add(
                    Change(c.getLong(0), c.getLong(1), ReadingRules.readingDay(c.getLong(2)),
                        c.getString(3) == TextLine.CHANNEL_CHOICE, c.getInt(6) != 0, was, now)
                )
            }
        }
        for (change in changes) {
            val less = change.was - change.now
            db.execSQL("UPDATE lines SET chars = ? WHERE id = ?", arrayOf<Any>(change.now, change.id))
            if (change.choice) {
                db.execSQL(
                    "UPDATE daily SET choice_chars = MAX(0, choice_chars - ?) WHERE session_id = ? AND day = ?",
                    arrayOf<Any>(less, change.session, change.day)
                )
            } else {
                val kind = if (change.reread) "reread_chars" else "unique_chars"
                val gone = if (change.now == 0) 1 else 0
                db.execSQL(
                    "UPDATE daily SET chars = MAX(0, chars - ?), $kind = MAX(0, $kind - ?), " +
                        "lines = MAX(0, lines - ?) WHERE session_id = ? AND day = ?",
                    arrayOf<Any>(less, less, gone, change.session, change.day)
                )
            }
        }
    }

    // ---- Games ----

    /** A game's title as it is shown, or "" where none was kept. */
    fun gameTitle(game: String): String =
        readableDatabase.rawQuery("SELECT title FROM games WHERE game = ?", arrayOf(game)).use {
            if (it.moveToFirst()) org.readers.app.reader.TitleText.clean(it.getString(0).orEmpty()) else ""
        }

    fun setGameTitle(game: String, title: String) {
        writableDatabase.execSQL(
            "INSERT INTO games(game, title) VALUES(?, ?) " +
                "ON CONFLICT(game) DO UPDATE SET title = excluded.title",
            arrayOf(game, title)
        )
    }

    // ---- Backlog ----

    fun insertLine(game: String, line: TextLine, accounting: LineAccounting): Long {
        val values = ContentValues().apply {
            put("game", game)
            accounting.sessionId?.let { put("session_id", it) }
            put("ts", line.timestamp)
            put("channel", line.channel)
            put("speaker", line.speaker)
            put("text", line.text)
            put("ruby", TextLine.rubyToJson(line.ruby).toString())
            put("source_id", line.sourceId)
            put("meta", JSONObject(line.meta as Map<*, *>).toString())
            put("chars", accounting.characters)
            put("reread", if (accounting.reread) 1 else 0)
        }
        return writableDatabase.insert("lines", null, values)
    }

    /** The newest lines of [game], newest first, optionally only those older than [beforeId]. */
    fun recentLines(game: String, limit: Int, beforeId: Long? = null): List<BacklogEntry> {
        val (where, args) = if (beforeId == null) {
            "game = ?" to arrayOf(game)
        } else {
            "game = ? AND id < ?" to arrayOf(game, beforeId.toString())
        }
        return queryLines(where, args, limit)
    }

    /** The newest lines of every game together, newest first, of those before line [beforeId] (-1: all). */
    fun latestLines(limit: Int, beforeId: Long = -1): List<BacklogEntry> =
        if (beforeId < 0) queryLines("1", emptyArray(), limit)
        else queryLines("id < CAST(? AS INTEGER)", arrayOf(beforeId.toString()), limit)

    /**
     * The line the shelf shows as the last one read of [game]: the newest line counted in the
     * statistics, else (none counted) the newest line. A line read while the statistics were
     * paused is in the backlog but is not where the reading stands.
     */
    fun lastReadLine(game: String): BacklogEntry? =
        queryLines("game = ? AND session_id IS NOT NULL AND chars > 0", arrayOf(game), 1).firstOrNull()
            ?: recentLines(game, 1).firstOrNull()

    /** Lines of [game] whose text or speaker contains [query], newest first. */
    fun searchLines(game: String, query: String, limit: Int): List<BacklogEntry> {
        val pattern = "%" + query.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_") + "%"
        return queryLines(
            "game = ? AND (text LIKE ? ESCAPE '\\' OR speaker LIKE ? ESCAPE '\\')",
            arrayOf(game, pattern, pattern),
            limit
        )
    }

    fun lineCount(game: String): Long = readableDatabase.rawQuery(
        "SELECT COUNT(*) FROM lines WHERE game = ?",
        arrayOf(game)
    ).use { if (it.moveToFirst()) it.getLong(0) else 0 }

    private fun queryLines(where: String, args: Array<String>, limit: Int): List<BacklogEntry> {
        val out = ArrayList<BacklogEntry>()
        readableDatabase.query(
            "lines",
            arrayOf(
                "id", "game", "ts", "channel", "speaker", "text", "ruby", "source_id", "meta",
                "chars", "reread", "session_id"
            ),
            where,
            args,
            null,
            null,
            "id DESC",
            limit.toString()
        ).use { c ->
            while (c.moveToNext()) {
                val text = c.getString(5)
                val meta = LinkedHashMap<String, String>()
                runCatching { JSONObject(c.getString(8)) }.getOrNull()?.let { m ->
                    for (key in m.keys()) meta[key] = m.get(key).toString()
                }
                val ruby = runCatching { JSONArray(c.getString(6)) }.getOrNull()
                val chars = c.getInt(9)
                out.add(
                    BacklogEntry(
                        id = c.getLong(0),
                        game = c.getString(1),
                        line = TextLine(
                            sequence = 0,
                            frame = 0,
                            audioPosition = -1,
                            channel = c.getString(3),
                            speaker = c.getString(4),
                            text = text,
                            ruby = TextLine.rubyFromJson(ruby, text),
                            sourceId = c.getString(7),
                            meta = meta,
                            timestamp = c.getLong(2)
                        ),
                        characters = chars,
                        reread = c.getInt(10) != 0,
                        counted = !c.isNull(11) && chars > 0
                    )
                )
            }
        }
        return out
    }

    /** One kept line by its id. */
    fun lineById(id: Long): BacklogEntry? = queryLines("id = ?", arrayOf(id.toString()), 1).firstOrNull()

    /**
     * Toggles whether a backlog line is counted for reading stats, updating `lines`, `daily` and
     * `seen` (as [markSeen] does for a line counted when it came). Returns true if the line's
     * counted state changed. A running game's tracker does not know of it:
     * ReaderSession.setLineCounted calls this with the tracker saved before and read again after.
     */
    fun toggleLineCounted(id: Long, counted: Boolean): Boolean {
        val db = writableDatabase
        var game = ""
        var sessionId: Long? = null
        var ts = 0L
        var choice = false
        var text = ""
        var sourceId = ""
        var chars = 0
        var reread = false
        db.rawQuery(
            "SELECT game, session_id, ts, channel, text, chars, reread, source_id FROM lines WHERE id = ?",
            arrayOf(id.toString())
        ).use { c ->
            if (!c.moveToFirst()) return false
            game = c.getString(0)
            sessionId = if (c.isNull(1)) null else c.getLong(1)
            ts = c.getLong(2)
            choice = c.getString(3) == TextLine.CHANNEL_CHOICE
            text = c.getString(4)
            chars = c.getInt(5)
            reread = c.getInt(6) != 0
            sourceId = c.getString(7)
        }
        val wasCounted = sessionId != null && chars > 0
        if (wasCounted == counted) return false
        val day = ReadingRules.readingDay(ts)
        db.beginTransaction()
        try {
            if (!counted) {
                db.execSQL("UPDATE lines SET session_id = NULL, chars = 0 WHERE id = ?", arrayOf<Any>(id))
                takeOutOfDaily(db, sessionId!!, day, chars, choice, reread)
                // Not seen this time: met again, it is not a reread of itself.
                unsee(db, game, sourceId)
            } else {
                val n = ReadingRules.countCharacters(text)
                if (n <= 0) return false
                val targetSession = sessionId
                    ?: db.rawQuery(
                        "SELECT id FROM sessions WHERE game = ? AND ended IS NULL ORDER BY id DESC LIMIT 1",
                        arrayOf(game)
                    ).use { if (it.moveToFirst()) it.getLong(0) else null }
                    ?: db.rawQuery(
                        "SELECT id FROM sessions WHERE game = ? ORDER BY id DESC LIMIT 1",
                        arrayOf(game)
                    ).use { if (it.moveToFirst()) it.getLong(0) else null }
                    ?: run {
                        val v = ContentValues().apply {
                            put("game", game)
                            put("started", ts)
                            put("last_activity", ts)
                        }
                        db.insert("sessions", null, v)
                    }
                // Seen now, as a line counted when it came is: a reread when it was seen before.
                reread = see(db, game, sourceId, ts)
                db.execSQL(
                    "UPDATE lines SET session_id = ?, chars = ?, reread = ? WHERE id = ?",
                    arrayOf<Any>(targetSession, n, if (reread) 1 else 0, id)
                )
                val dChars = if (choice) 0 else n
                val dUnique = if (!choice && !reread) n else 0
                val dReread = if (!choice && reread) n else 0
                val dLines = if (choice) 0 else 1
                val dChoice = if (choice) n else 0
                db.execSQL(
                    """INSERT INTO daily(session_id, day, game, active_ms, chars, unique_chars,
                           reread_chars, lines, choice_chars)
                       VALUES(?, ?, ?, 0, ?, ?, ?, ?, ?)
                       ON CONFLICT(session_id, day) DO UPDATE SET
                           chars = chars + excluded.chars,
                           unique_chars = unique_chars + excluded.unique_chars,
                           reread_chars = reread_chars + excluded.reread_chars,
                           lines = lines + excluded.lines,
                           choice_chars = choice_chars + excluded.choice_chars""",
                    arrayOf<Any>(targetSession, day, game, dChars, dUnique, dReread, dLines, dChoice)
                )
            }
            db.setTransactionSuccessful()
        } finally {
            db.endTransaction()
        }
        return true
    }

    /** A line that repeats the one just before it ([clearDuplicateLines]). */
    private data class RepeatedLine(
        val id: Long,
        val sessionId: Long?,
        val ts: Long,
        val choice: Boolean,
        val sourceId: String,
        val chars: Int,
        val reread: Boolean
    ) {
        val counted get() = sessionId != null && chars > 0
    }

    /**
     * The lines of [game] whose speaker and text are those of the line just before them in its
     * history: a hook that sent the same line twice. Of each run of such lines one stays, the
     * first that was counted, else the first. The same words met again later (a reread, a 「はい」)
     * stay.
     */
    private fun repeatedLines(db: SQLiteDatabase, game: String): List<RepeatedLine> {
        val out = ArrayList<RepeatedLine>()
        val run = ArrayList<RepeatedLine>()
        var runKey = ""
        fun closeRun() {
            if (run.size > 1) {
                val keep = run.indexOfFirst { it.counted }.coerceAtLeast(0)
                run.forEachIndexed { i, line -> if (i != keep) out.add(line) }
            }
            run.clear()
        }
        db.rawQuery(
            "SELECT id, session_id, ts, channel, speaker, text, chars, reread, source_id FROM lines " +
                "WHERE game = ? ORDER BY id ASC",
            arrayOf(game)
        ).use { c ->
            while (c.moveToNext()) {
                val key = "${c.getString(4)}\u001f${c.getString(5)}"
                if (run.isNotEmpty() && key != runKey) closeRun()
                runKey = key
                run.add(
                    RepeatedLine(
                        id = c.getLong(0),
                        sessionId = if (c.isNull(1)) null else c.getLong(1),
                        ts = c.getLong(2),
                        choice = c.getString(3) == TextLine.CHANNEL_CHOICE,
                        sourceId = c.getString(8),
                        chars = c.getInt(6),
                        reread = c.getInt(7) != 0
                    )
                )
            }
        }
        closeRun()
        return out
    }

    /** How many lines [clearDuplicateLines] would remove now. */
    fun duplicateLineCount(game: String): Int = repeatedLines(readableDatabase, game).size

    /**
     * Removes the lines of [game] whose speaker and text are those of the line just before them
     * (a hook that sent the same line twice), keeping one of each run (the first counted one, else
     * the first), and takes the removed counted lines out of `daily` and `seen`. The same words
     * met again later stay. Returns how many were removed.
     */
    fun clearDuplicateLines(game: String): Int {
        val db = writableDatabase
        val toDelete = repeatedLines(db, game)
        if (toDelete.isEmpty()) return 0
        db.beginTransaction()
        try {
            for (r in toDelete) {
                db.delete("lines", "id = ?", arrayOf(r.id.toString()))
                if (r.counted) {
                    takeOutOfDaily(db, r.sessionId!!, ReadingRules.readingDay(r.ts), r.chars, r.choice, r.reread)
                    unsee(db, game, r.sourceId)
                }
            }
            db.setTransactionSuccessful()
        } finally {
            db.endTransaction()
        }
        return toDelete.size
    }

    /** Takes a counted line's characters out of its session's day. */
    private fun takeOutOfDaily(db: SQLiteDatabase, sessionId: Long, day: String, chars: Int, choice: Boolean, reread: Boolean) {
        if (choice) {
            db.execSQL(
                "UPDATE daily SET choice_chars = MAX(0, choice_chars - ?) WHERE session_id = ? AND day = ?",
                arrayOf<Any>(chars, sessionId, day)
            )
        } else {
            val kind = if (reread) "reread_chars" else "unique_chars"
            db.execSQL(
                "UPDATE daily SET chars = MAX(0, chars - ?), $kind = MAX(0, $kind - ?), " +
                    "lines = MAX(0, lines - 1) WHERE session_id = ? AND day = ?",
                arrayOf<Any>(chars, chars, sessionId, day)
            )
        }
    }

    /** One counted presentation of a source fewer in `seen`; gone with the last one. */
    private fun unsee(db: SQLiteDatabase, game: String, sourceId: String) {
        db.execSQL("UPDATE seen SET count = count - 1 WHERE game = ? AND source_id = ?", arrayOf<Any>(game, sourceId))
        db.execSQL("DELETE FROM seen WHERE game = ? AND source_id = ? AND count <= 0", arrayOf<Any>(game, sourceId))
    }

    /** One counted presentation more in `seen`, as [markSeen] does; true when it was seen before. */
    private fun see(db: SQLiteDatabase, game: String, sourceId: String, timestamp: Long): Boolean {
        val seenBefore = db.rawQuery(
            "SELECT 1 FROM seen WHERE game = ? AND source_id = ?",
            arrayOf(game, sourceId)
        ).use { it.moveToFirst() }
        db.execSQL(
            "INSERT INTO seen(game, source_id, first_ts, count) VALUES(?, ?, ?, 1) " +
                "ON CONFLICT(game, source_id) DO UPDATE SET count = count + 1",
            arrayOf<Any>(game, sourceId, timestamp)
        )
        return seenBefore
    }

    // ---- ActivityStore ----

    override fun openSession(game: String): SessionRecord? = readableDatabase.rawQuery(
        "SELECT id, game, started, last_activity, ended FROM sessions " +
            "WHERE game = ? AND ended IS NULL ORDER BY id DESC LIMIT 1",
        arrayOf(game)
    ).use { c -> if (c.moveToFirst()) sessionFrom(c, ReadingCounters()) else null }

    override fun createSession(game: String, started: Long): Long {
        val values = ContentValues().apply {
            put("game", game)
            put("started", started)
            put("last_activity", started)
        }
        return writableDatabase.insert("sessions", null, values)
    }

    override fun sessionCounters(id: Long): ReadingCounters =
        sumDaily("session_id = ?", arrayOf(id.toString()))

    override fun closeSession(id: Long, ended: Long) {
        writableDatabase.execSQL(
            "UPDATE sessions SET ended = ? WHERE id = ? AND ended IS NULL",
            arrayOf<Any>(ended, id)
        )
    }

    override fun addActivity(
        sessionId: Long,
        game: String,
        day: String,
        delta: ReadingCounters,
        lastActivity: Long
    ) {
        val db = writableDatabase
        db.beginTransaction()
        try {
            // A session that was deleted while another process had its game open goes on as a new one.
            db.execSQL(
                "INSERT OR IGNORE INTO sessions(id, game, started, last_activity) VALUES(?, ?, ?, ?)",
                arrayOf<Any>(sessionId, game, lastActivity, lastActivity)
            )
            db.execSQL(
                """INSERT INTO daily(session_id, day, game, active_ms, chars, unique_chars,
                       reread_chars, lines, choice_chars)
                   VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)
                   ON CONFLICT(session_id, day) DO UPDATE SET
                       active_ms = active_ms + excluded.active_ms,
                       raw_active_ms = raw_active_ms + excluded.active_ms,
                       before_recalc_ms = before_recalc_ms + excluded.active_ms,
                       chars = chars + excluded.chars,
                       unique_chars = unique_chars + excluded.unique_chars,
                       reread_chars = reread_chars + excluded.reread_chars,
                       lines = lines + excluded.lines,
                       choice_chars = choice_chars + excluded.choice_chars""",
                arrayOf<Any>(
                    sessionId, day, game, delta.activeMs, delta.characters,
                    delta.uniqueCharacters, delta.rereadCharacters, delta.lines,
                    delta.choiceCharacters
                )
            )
            db.execSQL(
                "UPDATE sessions SET last_activity = MAX(last_activity, ?) WHERE id = ?",
                arrayOf<Any>(lastActivity, sessionId)
            )
            db.setTransactionSuccessful()
        } finally {
            db.endTransaction()
        }
    }

    /** What recalculating the reading time did: the desktop's TidyReport. */
    data class Recalculated(val sessions: Int, val changed: Int, val beforeMs: Long, val afterMs: Long, val characters: Long)

    /**
     * Works the time read out again from when the lines came and words were looked up (the shared
     * stats/reading_time.h), as the desktop's TidyReadingTime does: time a game was played with
     * no new text is not reading. A day never gains time. The time as counted is kept and is what
     * a later call starts from. One session with [only] (as its game stops), else every one but
     * [skip], which [restoreReadingTime] undoes.
     */
    fun recalculateReadingTime(
        idleTimeoutMs: Long,
        only: Long? = null,
        skip: Long? = null,
        dayOf: (Long) -> String = { ReadingRules.readingDay(it) }
    ): Recalculated {
        val db = writableDatabase
        val sessionsOf = LinkedHashMap<String, MutableSet<Long>>()
        db.rawQuery(
            "SELECT id, game FROM sessions" + (if (only == null) " ORDER BY id" else " WHERE id = ?"),
            if (only == null) emptyArray() else arrayOf(only.toString())
        ).use { c ->
            while (c.moveToNext()) {
                if (c.getLong(0) != skip) sessionsOf.getOrPut(c.getString(1)) { LinkedHashSet() }.add(c.getLong(0))
            }
        }
        var looked = 0
        var changed = 0
        var before = 0L
        var after = 0L
        var characters = 0L
        db.beginTransaction()
        try {
            for ((game, sessions) in sessionsOf) {
                for ((session, credited) in creditedDays(db, game, idleTimeoutMs, only, dayOf)) {
                    if (session !in sessions) continue
                    looked++
                    var was = 0L
                    var now = 0L
                    db.rawQuery(
                        "SELECT day, active_ms, COALESCE(raw_active_ms, active_ms), chars + choice_chars FROM daily WHERE session_id = ?",
                        arrayOf(session.toString())
                    ).use { c ->
                        while (c.moveToNext()) {
                            val counted = c.getLong(2)
                            val kept = minOf(counted, credited[c.getString(0)] ?: 0L)
                            was += c.getLong(1)
                            now += kept
                            characters += c.getLong(3)
                            db.execSQL(
                                "UPDATE daily SET active_ms = ?, raw_active_ms = ?" +
                                    (if (only == null) ", before_recalc_ms = COALESCE(before_recalc_ms, active_ms)" else "") +
                                    " WHERE session_id = ? AND day = ?",
                                arrayOf<Any>(kept, counted, session, c.getString(0))
                            )
                        }
                    }
                    before += was
                    after += now
                    if (now < was) changed++
                }
            }
            db.setTransactionSuccessful()
        } finally {
            db.endTransaction()
        }
        return Recalculated(looked, changed, before, after, characters)
    }

    /** The reading time of [game]'s sessions by day, from its counted lines; without the sessions that have none. */
    private fun creditedDays(
        db: SQLiteDatabase, game: String, idleTimeoutMs: Long, only: Long?, dayOf: (Long) -> String
    ): Map<Long, Map<String, Long>> {
        val times = ArrayList<Long>()
        val characters = ArrayList<Int>()
        val sessions = ArrayList<Long>()
        db.rawQuery(
            "SELECT ts, chars, session_id FROM lines WHERE game = ? AND session_id IS NOT NULL ORDER BY ts, id", arrayOf(game)
        ).use { c ->
            while (c.moveToNext()) {
                times.add(c.getLong(0))
                characters.add(c.getInt(1))
                sessions.add(c.getLong(2))
            }
        }
        val lookups = ArrayList<Long>()
        db.rawQuery("SELECT first_ts, last_ts FROM lookups WHERE game = ?", arrayOf(game)).use { c ->
            while (c.moveToNext()) {
                lookups.add(c.getLong(0))
                lookups.add(c.getLong(1))
            }
        }
        val credits = NativeLogic.readingCredits(
            times.toLongArray(), characters.toIntArray(), sessions.toLongArray(), lookups.toLongArray(), idleTimeoutMs, only ?: -1
        )
        val out = LinkedHashMap<Long, MutableMap<String, Long>>()
        for (i in credits.indices) {
            if (credits[i] >= 0) out.getOrPut(sessions[i]) { HashMap() }.merge(dayOf(times[i]), credits[i], Long::plus)
        }
        return out
    }

    /** Puts back the time from before every session was recalculated; how many sessions had been. */
    fun restoreReadingTime(): Int {
        val db = writableDatabase
        val sessions = db.rawQuery("SELECT COUNT(DISTINCT session_id) FROM daily WHERE before_recalc_ms IS NOT NULL", emptyArray())
            .use { if (it.moveToFirst()) it.getInt(0) else 0 }
        db.execSQL("UPDATE daily SET active_ms = before_recalc_ms, before_recalc_ms = NULL WHERE before_recalc_ms IS NOT NULL")
        return sessions
    }

    override fun sessionSources(id: Long): Collection<String> {
        val out = ArrayList<String>()
        readableDatabase.rawQuery(
            "SELECT DISTINCT source_id FROM lines WHERE session_id = ? AND source_id != ''",
            arrayOf(id.toString())
        ).use { c ->
            while (c.moveToNext()) out.add(c.getString(0))
        }
        return out
    }

    override fun markSeen(game: String, sourceId: String, timestamp: Long): Boolean {
        val db = writableDatabase
        val seenBefore = db.rawQuery(
            "SELECT 1 FROM seen WHERE game = ? AND source_id = ?",
            arrayOf(game, sourceId)
        ).use { it.moveToFirst() }
        db.execSQL(
            "INSERT INTO seen(game, source_id, first_ts, count) VALUES(?, ?, ?, 1) " +
                "ON CONFLICT(game, source_id) DO UPDATE SET count = count + 1",
            arrayOf<Any>(game, sourceId, timestamp)
        )
        return seenBefore
    }

    fun hasSeen(game: String, sourceId: String): Boolean = readableDatabase.rawQuery(
        "SELECT 1 FROM seen WHERE game = ? AND source_id = ?",
        arrayOf(game, sourceId)
    ).use { it.moveToFirst() }

    // ---- Activity queries ----

    /** Totals for [game], or for every game when null. */
    fun totals(game: String? = null): ReadingCounters = sumDaily(
        if (game == null) null else "game = ?",
        if (game == null) emptyArray() else arrayOf(game)
    )

    /** Totals of one reading day, for [game] or for every game when null. */
    fun dayTotals(day: String, game: String? = null): ReadingCounters = if (game == null) {
        sumDaily("day = ?", arrayOf(day))
    } else {
        sumDaily("day = ? AND game = ?", arrayOf(day, game))
    }

    /** Totals per reading day, newest first, at most [limit] days. */
    fun dailyHistory(game: String? = null, limit: Int = 30): List<Pair<String, ReadingCounters>> {
        val where = if (game == null) "" else "WHERE game = ?"
        val args = if (game == null) emptyArray() else arrayOf(game)
        val out = ArrayList<Pair<String, ReadingCounters>>()
        readableDatabase.rawQuery(
            "SELECT day, $SUM_COLUMNS FROM daily $where GROUP BY day ORDER BY day DESC LIMIT $limit",
            args
        ).use { c -> while (c.moveToNext()) out.add(c.getString(0) to countersFrom(c, 1)) }
        return out
    }

    /** Every game that has activity or a known title, with its totals, most read first. */
    fun gameTotals(): List<GameTotals> {
        val out = ArrayList<GameTotals>()
        readableDatabase.rawQuery(
            """SELECT d.game, COALESCE(g.title, d.game), MAX(d.day), $SUM_COLUMNS
               FROM daily d LEFT JOIN games g ON g.game = d.game
               GROUP BY d.game ORDER BY SUM(d.chars) DESC""",
            emptyArray()
        ).use { c ->
            while (c.moveToNext()) {
                // Tidied as it is shown: a title kept before titles were tidied still has its file's tags.
                out.add(GameTotals(c.getString(0), org.readers.app.reader.TitleText.clean(c.getString(1)), countersFrom(c, 3), c.getString(2)))
            }
        }
        return out
    }

    /** Sessions of [game] (or all games), newest first, each with its totals. */
    fun sessions(game: String? = null): List<SessionRecord> {
        val where = if (game == null) "" else "WHERE s.game = ?"
        val args = if (game == null) emptyArray() else arrayOf(game)
        val out = ArrayList<SessionRecord>()
        readableDatabase.rawQuery(
            """SELECT s.id, s.game, s.started, s.last_activity, s.ended,
                      COALESCE(SUM(d.active_ms), 0), COALESCE(SUM(d.chars), 0),
                      COALESCE(SUM(d.unique_chars), 0), COALESCE(SUM(d.reread_chars), 0),
                      COALESCE(SUM(d.lines), 0), COALESCE(SUM(d.choice_chars), 0)
               FROM sessions s LEFT JOIN daily d ON d.session_id = s.id
               $where GROUP BY s.id ORDER BY s.id DESC""",
            args
        ).use { c -> while (c.moveToNext()) out.add(sessionFrom(c, countersFrom(c, 5))) }
        return out
    }

    /** What one session read on one day. */
    data class ReadingRecord(
        val session: Long,
        val day: String,
        val game: String,
        val started: Long,
        val lastActivity: Long,
        val characters: Long,
        val activeMs: Long,
    )

    /** What every session read on each of its days, the newest day first, then the newest session. */
    fun readingRecords(): List<ReadingRecord> {
        val out = ArrayList<ReadingRecord>()
        readableDatabase.rawQuery(
            """SELECT d.session_id, d.day, d.game, s.started, s.last_activity, d.chars, d.active_ms
               FROM daily d JOIN sessions s ON s.id = d.session_id
               ORDER BY d.day DESC, s.started DESC, s.id DESC""",
            emptyArray()
        ).use { c ->
            while (c.moveToNext()) {
                out.add(ReadingRecord(c.getLong(0), c.getString(1), c.getString(2), c.getLong(3), c.getLong(4), c.getLong(5), c.getLong(6)))
            }
        }
        return out
    }

    /**
     * Takes what those sessions read on those days out of the statistics; a session with no day
     * left goes with it. The backlog and the seen sources stay. What is taken out is kept for
     * [NativeLogic.keepDeletedMs]. Returns the number [restoreReading] puts it back by.
     */
    fun deleteReading(records: List<Pair<Long, String>>, now: Long): Long = inTransaction { db ->
        val deletion = db.rawQuery("SELECT COALESCE(MAX(deletion), 0) + 1 FROM deleted_reading", emptyArray())
            .use { if (it.moveToFirst()) it.getLong(0) else 1L }
        for ((session, day) in records) {
            db.execSQL(
                """INSERT INTO deleted_reading SELECT ?, ?, d.session_id, d.day, d.game, s.started, s.last_activity,
                       s.ended, d.active_ms, d.chars, d.unique_chars, d.reread_chars, d.lines, d.choice_chars,
                       d.raw_active_ms, d.before_recalc_ms FROM daily d JOIN sessions s ON s.id = d.session_id
                   WHERE d.session_id = ? AND d.day = ?""",
                arrayOf<Any>(deletion, now, session, day)
            )
            db.execSQL("DELETE FROM daily WHERE session_id = ? AND day = ?", arrayOf<Any>(session, day))
            db.execSQL(
                "DELETE FROM sessions WHERE id = ? AND NOT EXISTS (SELECT 1 FROM daily WHERE session_id = ?)",
                arrayOf<Any>(session, session)
            )
        }
        deletion
    }

    /** Puts back what one [deleteReading] took out, or everything that is still kept when null. */
    fun restoreReading(deletion: Long? = null) = inTransaction { db ->
        val which = if (deletion == null) "1" else "deletion = $deletion"
        db.execSQL(
            """INSERT OR IGNORE INTO sessions(id, game, started, last_activity, ended)
               SELECT session_id, game, started, last_activity, ended FROM deleted_reading WHERE $which"""
        )
        // A session that went on after its day was deleted has that day again: the two are added up.
        db.execSQL(
            """INSERT INTO daily(session_id, day, game, active_ms, chars, unique_chars, reread_chars, lines,
                   choice_chars, raw_active_ms, before_recalc_ms)
               SELECT session_id, day, game, active_ms, chars, unique_chars, reread_chars, lines, choice_chars,
                   raw_active_ms, before_recalc_ms FROM deleted_reading WHERE $which
               ON CONFLICT(session_id, day) DO UPDATE SET active_ms = active_ms + excluded.active_ms,
                   raw_active_ms = raw_active_ms + COALESCE(excluded.raw_active_ms, excluded.active_ms),
                   before_recalc_ms = before_recalc_ms + COALESCE(excluded.before_recalc_ms, excluded.active_ms),
                   chars = chars + excluded.chars, unique_chars = unique_chars + excluded.unique_chars,
                   reread_chars = reread_chars + excluded.reread_chars, lines = lines + excluded.lines,
                   choice_chars = choice_chars + excluded.choice_chars"""
        )
        db.execSQL("DELETE FROM deleted_reading WHERE $which")
    }

    /** The characters of everything deleted that can still be put back; older ones are forgotten. */
    fun deletedCharacters(now: Long): Long {
        writableDatabase.execSQL("DELETE FROM deleted_reading WHERE deleted_ts < ?", arrayOf<Any>(now - NativeLogic.keepDeletedMs()))
        return readableDatabase.rawQuery("SELECT COALESCE(SUM(chars), 0) FROM deleted_reading", emptyArray())
            .use { if (it.moveToFirst()) it.getLong(0) else 0L }
    }

    private fun <T> inTransaction(work: (SQLiteDatabase) -> T): T {
        val db = writableDatabase
        db.beginTransaction()
        try {
            return work(db).also { db.setTransactionSuccessful() }
        } finally {
            db.endTransaction()
        }
    }

    /** Removes one session and everything it contributed to the totals. */
    fun deleteSession(id: Long) {
        val db = writableDatabase
        db.beginTransaction()
        try {
            db.delete("daily", "session_id = ?", arrayOf(id.toString()))
            db.delete("sessions", "id = ?", arrayOf(id.toString()))
            db.setTransactionSuccessful()
        } finally {
            db.endTransaction()
        }
    }

    /**
     * Removes the sessions and daily totals of [game], or of every game when null. The backlog
     * and the seen sources stay, so passed text still counts as rereading afterwards.
     */
    fun clearActivity(game: String? = null) {
        val db = writableDatabase
        db.beginTransaction()
        try {
            if (game == null) {
                db.delete("daily", null, null)
                db.delete("sessions", null, null)
            } else {
                db.delete("daily", "game = ?", arrayOf(game))
                db.delete("sessions", "game = ?", arrayOf(game))
            }
            db.setTransactionSuccessful()
        } finally {
            db.endTransaction()
        }
    }

    // ---- Export ----

    /**
     * What has been read, by reading day and game, with the games' names: what this install
     * sends to the save sync service, whole each time ("days" and "games" of its record).
     */
    fun statsRecord(): JSONObject {
        val games = JSONObject()
        readableDatabase.rawQuery(
            "SELECT game, title FROM games WHERE game IN (SELECT DISTINCT game FROM daily)",
            emptyArray()
        ).use { c ->
            while (c.moveToNext()) games.put(c.getString(0), c.getString(1))
        }
        val days = JSONArray()
        readableDatabase.rawQuery(
            """SELECT day, game, SUM(active_ms), SUM(chars), SUM(unique_chars), SUM(reread_chars),
                      SUM(lines), SUM(choice_chars), COUNT(DISTINCT session_id)
               FROM daily GROUP BY day, game ORDER BY day, game""",
            emptyArray()
        ).use { c ->
            while (c.moveToNext()) {
                days.put(
                    JSONObject()
                        .put("day", c.getString(0))
                        .put("game", c.getString(1))
                        .put("active_ms", c.getLong(2))
                        .put("chars", c.getLong(3))
                        .put("unique_chars", c.getLong(4))
                        .put("reread_chars", c.getLong(5))
                        .put("lines", c.getLong(6))
                        .put("choice_chars", c.getLong(7))
                        .put("sessions", c.getLong(8))
                )
            }
        }
        return JSONObject().put("games", games).put("days", days)
    }

    /** Activity of every game: sessions with their per-day ledger, plus totals. */
    fun exportActivityJson(): JSONObject {
        val root = JSONObject()
        root.put("format", "azahar-reader.activity")
        root.put("version", 1)
        val titles = HashMap<String, String>()
        readableDatabase.rawQuery("SELECT game, title FROM games", emptyArray()).use { c ->
            while (c.moveToNext()) titles[c.getString(0)] = c.getString(1)
        }
        val ledger = HashMap<Long, JSONArray>()
        readableDatabase.rawQuery(
            "SELECT session_id, day, active_ms, chars, unique_chars, reread_chars, lines, " +
                "choice_chars FROM daily ORDER BY session_id, day",
            emptyArray()
        ).use { c ->
            while (c.moveToNext()) {
                ledger.getOrPut(c.getLong(0)) { JSONArray() }
                    .put(countersJson(countersFrom(c, 2)).put("day", c.getString(1)))
            }
        }
        val sessions = JSONArray()
        for (s in sessions().asReversed()) {
            sessions.put(
                countersJson(s.counters).apply {
                    put("id", s.id)
                    put("game", s.game)
                    put("title", titles[s.game] ?: s.game)
                    put("started", s.started)
                    put("lastActivity", s.lastActivity)
                    put("ended", s.ended ?: JSONObject.NULL)
                    put("days", ledger[s.id] ?: JSONArray())
                }
            )
        }
        root.put("sessions", sessions)
        val games = JSONArray()
        for (g in gameTotals()) {
            games.put(countersJson(g.counters).put("game", g.game).put("title", g.title))
        }
        root.put("games", games)
        root.put("total", countersJson(totals()))
        return root
    }

    /** One CSV row per session, oldest first. */
    fun exportSessionsCsv(): String = buildString {
        append(
            "session,game,title,started,last_activity,ended,active_seconds,characters," +
                "unique_characters,reread_characters,lines,choice_characters\n"
        )
        val titles = HashMap<String, String>()
        readableDatabase.rawQuery("SELECT game, title FROM games", emptyArray()).use { c ->
            while (c.moveToNext()) titles[c.getString(0)] = c.getString(1)
        }
        for (s in sessions().asReversed()) {
            val title = (titles[s.game] ?: s.game).replace("\"", "\"\"")
            append(s.id).append(',').append(s.game).append(",\"").append(title).append("\",")
            append(s.started).append(',').append(s.lastActivity).append(',')
            append(s.ended?.toString() ?: "").append(',')
            append(s.counters.activeMs / 1000).append(',').append(s.counters.characters).append(',')
            append(s.counters.uniqueCharacters).append(',')
            append(s.counters.rereadCharacters).append(',').append(s.counters.lines).append(',')
            append(s.counters.choiceCharacters).append('\n')
        }
    }

    private fun countersJson(c: ReadingCounters) = JSONObject().apply {
        put("activeMs", c.activeMs)
        put("characters", c.characters)
        put("uniqueCharacters", c.uniqueCharacters)
        put("rereadCharacters", c.rereadCharacters)
        put("lines", c.lines)
        put("choiceCharacters", c.choiceCharacters)
    }

    private fun sumDaily(where: String?, args: Array<String>): ReadingCounters =
        readableDatabase.rawQuery(
            "SELECT $SUM_COLUMNS FROM daily" + if (where == null) "" else " WHERE $where",
            args
        ).use { c -> if (c.moveToFirst()) countersFrom(c, 0) else ReadingCounters() }

    private fun countersFrom(c: Cursor, first: Int) = ReadingCounters(
        activeMs = c.getLong(first),
        characters = c.getLong(first + 1),
        uniqueCharacters = c.getLong(first + 2),
        rereadCharacters = c.getLong(first + 3),
        lines = c.getLong(first + 4),
        choiceCharacters = c.getLong(first + 5)
    )

    private fun sessionFrom(c: Cursor, counters: ReadingCounters) = SessionRecord(
        id = c.getLong(0),
        game = c.getString(1),
        started = c.getLong(2),
        lastActivity = c.getLong(3),
        ended = if (c.isNull(4)) null else c.getLong(4),
        counters = counters
    )

    companion object {
        const val DATABASE_NAME = "reader.db"

        /** The most words a record carries (the keeper takes records up to 4 MB). */
        const val RECORD_LOOKUPS = 20000

        /** How many lookups are remembered by their line, so that one line counts a word once. */
        const val COUNTED_LINES = 5000
        private const val VERSION = 5
        private const val SUM_COLUMNS =
            "COALESCE(SUM(active_ms), 0), COALESCE(SUM(chars), 0), " +
                "COALESCE(SUM(unique_chars), 0), COALESCE(SUM(reread_chars), 0), " +
                "COALESCE(SUM(lines), 0), COALESCE(SUM(choice_chars), 0)"
    }
}
