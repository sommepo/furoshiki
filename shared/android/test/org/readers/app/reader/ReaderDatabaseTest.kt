// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import android.database.sqlite.SQLiteDatabase
import androidx.test.core.app.ApplicationProvider
import org.readers.app.reader.model.RubySpan
import org.readers.app.reader.model.TextLine
import org.readers.app.reader.stats.ActivityTracker
import org.readers.app.reader.stats.LineAccounting
import org.readers.app.reader.stats.ReadingCounters
import org.readers.app.reader.store.ReaderDatabase
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

@RunWith(RobolectricTestRunner::class)
class ReaderDatabaseTest {
    private lateinit var db: ReaderDatabase
    private val game = "0004000000088A00"
    private val other = "0004000000055D00"

    @Before
    fun setUp() {
        // A null name gives an in-memory database: nothing outlives the test.
        db = ReaderDatabase(ApplicationProvider.getApplicationContext<Context>(), null)
    }

    @After
    fun tearDown() {
        db.close()
    }

    @Test
    fun aWordLookedUpAgainOnTheSameLineIsOneLookup() {
        val line = "道を見張れ、悪魔が来る"
        assertTrue(db.countLookupOnLine("悪魔", "あくま", game, line, 1000))
        // Again while the line is still there, and the line as OCR reads it again (spaces differ): not counted.
        assertFalse(db.countLookupOnLine("悪魔", "あくま", game, line, 2000))
        assertFalse(db.countLookupOnLine("悪魔", "あくま", game, " 道を見張れ、\n悪魔が来る ", 3000))
        assertEquals(1, db.lookups("悪魔", "あくま").count)
        // Another word of the line, the word on another line, and the line in another game: each counts.
        assertTrue(db.countLookupOnLine("道", "みち", game, line, 4000))
        assertTrue(db.countLookupOnLine("悪魔", "あくま", game, "悪魔だ", 5000))
        assertTrue(db.countLookupOnLine("悪魔", "あくま", other, line, 6000))
        assertEquals(3, db.lookups("悪魔", "あくま").count)
        assertEquals(1, db.lookups("道", "みち").count)
    }

    /** The desktop's test in shared/reader/desktop/tests/stats.cpp, with the tracker's beats as here. */
    @Test
    fun readingTimeIsRecalculatedAndPutBack() {
        val minute = 60_000L
        val day = { ms: Long -> "day-${ms / (24 * 60 * minute)}" }
        val tracker = ActivityTracker(db, game, day, 30 * minute)
        var now = 10 * 60 * minute
        var number = 0
        fun play(ms: Long) {
            val end = now + ms
            while (now < end) { now += 1000; tracker.onHeartbeat(now, true) }
        }
        fun read(count: Int) = repeat(count) {
            val text = String(CharArray(14) { (0x4E00 + number * 14 + it).toChar() }) // no text of another line
            val line = line(text, "id${number++}", now)
            db.insertLine(game, line, tracker.onLine(line, now))
            play(3000)
        }
        read(20)
        val stretch = now - 10 * 60 * minute
        play(4 * minute)
        read(10)
        tracker.flush()
        val session = tracker.currentSessionId!!
        val counted = db.totals(game).activeMs
        assertTrue(counted > stretch + 4 * minute)
        val done = db.recalculateReadingTime(30_000, only = session, dayOf = day)
        assertEquals(1, done.sessions)
        assertEquals(1, done.changed)
        assertEquals(counted, done.beforeMs)
        val kept = db.totals(game).activeMs
        assertEquals(kept, done.afterMs)
        assertTrue("$kept of $counted", kept in 80_000..120_000)
        // Again: nothing more goes. Time added later is added to the time as counted too.
        assertEquals(kept, db.recalculateReadingTime(30_000, dayOf = day).afterMs)
        read(2)
        tracker.flush()
        val more = db.totals(game).activeMs - kept
        assertTrue(more > 0)
        assertEquals(1, db.restoreReadingTime())
        // The correction made as the game stopped stays: only what every session had is undone.
        assertEquals(kept + more, db.totals(game).activeMs)
        assertEquals(0, db.restoreReadingTime())
        assertEquals(0, db.recalculateReadingTime(30_000, skip = session, dayOf = day).sessions)
    }

    /** A database of an earlier version keeps its reading time and takes the columns added since. */
    @Test
    fun anEarlierDatabaseKeepsItsReadingTime() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        for ((version, missing) in listOf(3 to listOf("raw_active_ms", "before_recalc_ms"), 4 to listOf("before_recalc_ms"))) {
            val name = "earlier-$version.db"
            ReaderDatabase(context, name).use { it.writableDatabase }
            SQLiteDatabase.openDatabase(context.getDatabasePath(name).path, null, SQLiteDatabase.OPEN_READWRITE).use { old ->
                var table = old.rawQuery("SELECT sql FROM sqlite_master WHERE name = 'daily'", null).use { it.moveToFirst(); it.getString(0) }
                for (column in missing) table = table.replace(Regex("\\b$column INTEGER,\\s*"), "")
                old.execSQL("DROP TABLE daily")
                old.execSQL(table)
                old.execSQL("INSERT INTO daily (session_id, day, game, active_ms, chars) VALUES (1, '2026-12-01', '$game', 90000, 500)")
                val columns = old.rawQuery("SELECT * FROM daily", null).use { it.columnNames.toList() }
                assertTrue(missing.none { it in columns })
                old.version = version
            }
            ReaderDatabase(context, name).use { now ->
                assertEquals(90_000L, now.totals(game).activeMs)
                now.recalculateReadingTime(30_000, dayOf = { "2026-12-01" })
                now.restoreReadingTime()
                assertEquals(90_000L, now.totals(game).activeMs)
            }
            context.deleteDatabase(name)
        }
    }

    @Test
    fun theWordsLookedUpOftenAreEveryGamesTogether() {
        db.countLookup("悪魔", "あくま", game, 1000)
        db.countLookup("悪魔", "あくま", other, 2000)
        db.countLookup("悪魔", "あくま", other, 3000)
        db.countLookup("道", "みち", game, 4000)
        val often = db.oftenLookedUp(2, 10)
        assertEquals(listOf("悪魔"), often.map { it.expression })
        assertEquals("あくま", often[0].reading)
        assertEquals(3, often[0].count)
        assertEquals(1, db.oftenLookedUp(1, 1).size)
        assertEquals(listOf(other to 2, game to 1), db.lookupsByGame("悪魔", "あくま"))
    }

    @Test
    fun aWordLookedUpIsFoundAgainWhereALineStillHasIt() {
        val counted = LineAccounting(5, false, true, null)
        db.insertLine(game, line("もう食べた。", "a", 1000), counted)
        db.insertLine(other, line("疲れた。", "b", 1000), counted)
        db.countLookup("食べる", "たべる", game, 1000)
        assertEquals("食べ", db.placeOfWord("食べる", "たべる")!!.query)
        // Looked up later in a game that has no such line: the one that does.
        db.countLookup("食べる", "たべる", other, 2000)
        assertEquals(game, db.placeOfWord("食べる", "たべる")!!.game)
        db.insertLine(other, line("たべるよ。", "c", 3000), counted)
        assertEquals(other, db.placeOfWord("食べる", "たべる")!!.game)
        db.countLookup("猫", "ねこ", other, 10)
        assertNull(db.placeOfWord("猫", "ねこ"))
    }

    private fun line(text: String, id: String, ts: Long, speaker: String = "", channel: String = "dialogue") =
        TextLine(
            sequence = 0, frame = 0, audioPosition = -1, channel = channel, speaker = speaker,
            text = text, ruby = listOf(RubySpan(0, 1, "よみ")), sourceId = id,
            meta = mapOf("voice" to "2004"), timestamp = ts
        )

    @Test
    fun backlogKeepsLinesNewestFirstAndPages() {
        val ids = (1..5).map { i ->
            db.insertLine(game, line("行$i", "s$i", 1000L + i, speaker = "声"), LineAccounting(2, i == 5, true, null))
        }
        db.insertLine(other, line("別のゲーム", "x", 2000L), LineAccounting(5, false, true, null))

        val recent = db.recentLines(game, 3)
        assertEquals(listOf("行5", "行4", "行3"), recent.map { it.line.text })
        assertTrue(recent[0].reread)
        assertEquals("声", recent[0].line.speaker)
        assertEquals(listOf(RubySpan(0, 1, "よみ")), recent[0].line.ruby)
        assertEquals("2004", recent[0].line.meta["voice"])
        assertEquals(1005L, recent[0].line.timestamp)

        val older = db.recentLines(game, 10, beforeId = recent.last().id)
        assertEquals(listOf("行2", "行1"), older.map { it.line.text })
        assertEquals(ids[0], older.last().id)
        assertEquals(5, db.lineCount(game))
        assertEquals(1, db.lineCount(other))
    }

    @Test
    fun theLastLineReadIsTheNewestCountedOne() {
        assertNull(db.lastReadLine(game))
        // Read while the statistics were paused: in the backlog, and the only line there is.
        db.insertLine(game, line("一時停止中", "p0", 1), LineAccounting(5, false, false, null))
        assertEquals("一時停止中", db.lastReadLine(game)?.line?.text)
        val session = db.createSession(game, 2)
        db.insertLine(game, line("数えた行", "c", 2), LineAccounting(4, false, true, session))
        db.insertLine(game, line("止めて読んだ行", "p1", 3), LineAccounting(7, false, false, null))
        assertEquals("数えた行", db.lastReadLine(game)?.line?.text)
        assertEquals("止めて読んだ行", db.recentLines(game, 1).single().line.text)
    }

    @Test
    fun searchMatchesTextAndSpeakerLiterally() {
        db.insertLine(game, line("私の名前は　まだない…", "a", 1, speaker = "少年"), LineAccounting(9, false, true, null))
        db.insertLine(game, line("100%だ", "b", 2, speaker = "タロウ"), LineAccounting(5, false, true, null))
        db.insertLine(game, line("a_b", "c", 3), LineAccounting(3, false, true, null))
        assertEquals(listOf("私の名前は　まだない…"), db.searchLines(game, "名前", 10).map { it.line.text })
        assertEquals(listOf("100%だ"), db.searchLines(game, "タロウ", 10).map { it.line.text })
        // % and _ are ordinary characters in a search, not wildcards.
        assertEquals(listOf("100%だ"), db.searchLines(game, "%", 10).map { it.line.text })
        assertEquals(listOf("a_b"), db.searchLines(game, "_", 10).map { it.line.text })
        assertTrue(db.searchLines(game, "ない言葉", 10).isEmpty())
    }

    @Test
    fun seenSourcesArePerGame() {
        assertFalse(db.markSeen(game, "s1", 10))
        assertTrue(db.markSeen(game, "s1", 20))
        assertFalse(db.markSeen(other, "s1", 30))
        assertTrue(db.hasSeen(game, "s1"))
        assertFalse(db.hasSeen(game, "s2"))
    }

    @Test
    fun theRecordSentToTheSaveSyncServiceHasEveryReadingDayOfEveryGame() {
        assertEquals(0, db.statsRecord().getJSONArray("days").length())
        val s1 = db.createSession(game, 1000)
        val s2 = db.createSession(game, 5000)
        val s3 = db.createSession(other, 2000)
        db.addActivity(s1, game, "2026-10-01", ReadingCounters(60_000, 100, 80, 20, 5, 7), 1500)
        db.addActivity(s2, game, "2026-10-01", ReadingCounters(30_000, 50, 50, 0, 2, 0), 5800)
        db.addActivity(s2, game, "2026-10-02", ReadingCounters(10_000, 10, 10, 0, 1, 0), 5900)
        db.addActivity(s3, other, "2026-10-02", ReadingCounters(5_000, 4, 4, 0, 1, 0), 2100)
        db.setGameTitle(game, "真・女神転生IV")
        db.setGameTitle(Console.Test.UNKNOWN_GAME, "a game nothing was read of")

        val record = db.statsRecord()
        val days = record.getJSONArray("days")
        assertEquals(3, days.length())
        // By day, then by game; two sessions of a day are one entry that says so.
        val first = days.getJSONObject(0)
        assertEquals("2026-10-01", first.getString("day"))
        assertEquals(game, first.getString("game"))
        assertEquals(90_000L, first.getLong("active_ms"))
        assertEquals(150L, first.getLong("chars"))
        assertEquals(130L, first.getLong("unique_chars"))
        assertEquals(20L, first.getLong("reread_chars"))
        assertEquals(7L, first.getLong("lines"))
        assertEquals(7L, first.getLong("choice_chars"))
        assertEquals(2L, first.getLong("sessions"))
        assertEquals(listOf("2026-10-02", "2026-10-02"), (1..2).map { days.getJSONObject(it).getString("day") })
        assertEquals(setOf(game, other), (1..2).map { days.getJSONObject(it).getString("game") }.toSet())
        // The names of the games that were read, and of no other.
        val games = record.getJSONObject("games")
        assertEquals("真・女神転生IV", games.getString(game))
        assertEquals(1, games.length())

        // Cleared here, it is gone from the next record: the record is the whole of it.
        db.clearActivity(game)
        assertEquals(1, db.statsRecord().getJSONArray("days").length())
    }

    @Test
    fun whatWasCountedByTheOlderRuleIsCountedAgain() {
        val ts = 1_790_000_000_000L
        val day = org.readers.app.reader.stats.ReadingRules.readingDay(ts)
        val session = db.createSession(game, ts)
        // As the older rule counted them: every character that is not a space.
        db.insertLine(game, line("…君は旅人だ？", "a", ts), LineAccounting(7, false, true, session))
        db.insertLine(game, line("……！", "b", ts), LineAccounting(3, false, true, session))
        db.insertLine(game, line("道を、見張れ。", "c", ts), LineAccounting(7, true, true, session))
        db.insertLine(game, line("はい！", "d", ts, channel = "choice"), LineAccounting(3, false, true, session))
        db.addActivity(session, game, day, ReadingCounters(60_000, 17, 10, 7, 3, 3), ts)

        db.recountCharacters(db.writableDatabase)
        // 君は旅人だ 5, nothing, 道を見張れ 5 (reread), はい 2 (a choice); the line of signs is gone.
        assertEquals(ReadingCounters(60_000, 10, 5, 5, 2, 2), db.totals(game))
        // A second time changes nothing.
        db.recountCharacters(db.writableDatabase)
        assertEquals(ReadingCounters(60_000, 10, 5, 5, 2, 2), db.totals(game))
    }

    @Test
    fun activityAddsUpPerSessionDayAndGame() {
        val s1 = db.createSession(game, 1000)
        val s2 = db.createSession(other, 2000)
        db.addActivity(s1, game, "2026-10-01", ReadingCounters(60_000, 100, 80, 20, 5, 7), 1500)
        db.addActivity(s1, game, "2026-10-01", ReadingCounters(30_000, 50, 50, 0, 2, 0), 1800)
        db.addActivity(s1, game, "2026-10-02", ReadingCounters(10_000, 10, 10, 0, 1, 0), 1900)
        db.addActivity(s2, other, "2026-10-02", ReadingCounters(5_000, 4, 4, 0, 1, 0), 2100)

        assertEquals(ReadingCounters(100_000, 160, 140, 20, 8, 7), db.totals(game))
        assertEquals(ReadingCounters(105_000, 164, 144, 20, 9, 7), db.totals())
        assertEquals(ReadingCounters(90_000, 150, 130, 20, 7, 7), db.dayTotals("2026-10-01", game))
        assertEquals(ReadingCounters(15_000, 14, 14, 0, 2, 0), db.dayTotals("2026-10-02"))
        assertEquals(listOf("2026-10-02", "2026-10-01"), db.dailyHistory().map { it.first })
        assertEquals(listOf("2026-10-02", "2026-10-01"), db.dailyHistory(game).map { it.first })

        val sessions = db.sessions(game)
        assertEquals(1, sessions.size)
        assertEquals(1900L, sessions[0].lastActivity)
        assertEquals(160L, sessions[0].counters.characters)
        assertNull(sessions[0].ended)
        assertEquals(2, db.sessions().size)

        db.setGameTitle(game, "真・女神転生IV")
        val games = db.gameTotals()
        assertEquals(listOf(game, other), games.map { it.game })
        assertEquals("真・女神転生IV", games[0].title)
        assertEquals(other, games[1].title) // no title known: the id stands in
        // The last day read is in the totals, the same one the day by day list begins with.
        for (one in games) assertEquals(db.dailyHistory(one.game, 1).first().first, one.lastDay)
        db.addActivity(s1, game, "2026-10-05", ReadingCounters(1_000, 1, 1, 0, 1, 0), 2200)
        assertEquals("2026-10-05", db.gameTotals().first { it.game == game }.lastDay)
        assertTrue(db.gameTotals().none { it.game == "never read" })
    }

    @Test
    fun deletingASessionSubtractsExactlyItsShare() {
        val s1 = db.createSession(game, 1000)
        val s2 = db.createSession(game, 9000)
        db.addActivity(s1, game, "2026-10-01", ReadingCounters(60_000, 100, 100, 0, 5, 0), 1500)
        db.addActivity(s2, game, "2026-10-01", ReadingCounters(20_000, 30, 0, 30, 2, 0), 9500)
        db.markSeen(game, "kept", 1)
        db.insertLine(game, line("残る", "kept", 1), LineAccounting(2, false, true, s1))

        db.deleteSession(s1)
        assertEquals(ReadingCounters(20_000, 30, 0, 30, 2, 0), db.totals(game))
        assertEquals(listOf(s2), db.sessions(game).map { it.id })
        // Reading history is not activity: the backlog and seen sources stay.
        assertEquals(1, db.lineCount(game))
        assertTrue(db.hasSeen(game, "kept"))
    }

    @Test
    fun clearingActivityKeepsBacklogAndSeenSources() {
        val s1 = db.createSession(game, 1000)
        val s2 = db.createSession(other, 2000)
        db.addActivity(s1, game, "2026-10-01", ReadingCounters(60_000, 100, 100, 0, 5, 0), 1500)
        db.addActivity(s2, other, "2026-10-01", ReadingCounters(1_000, 1, 1, 0, 1, 0), 2500)
        db.markSeen(game, "a", 1)
        db.insertLine(game, line("あ", "a", 1), LineAccounting(1, false, true, s1))

        db.clearActivity(game)
        assertTrue(db.totals(game).isEmpty)
        assertTrue(db.sessions(game).isEmpty())
        assertEquals(1L, db.totals(other).characters)
        assertEquals(1, db.lineCount(game))
        assertTrue(db.hasSeen(game, "a"))

        db.clearActivity()
        assertTrue(db.totals().isEmpty)
        assertTrue(db.sessions().isEmpty())
    }

    @Test
    fun sessionsOpenCloseAndResume() {
        assertNull(db.openSession(game))
        val id = db.createSession(game, 1000)
        assertEquals(id, db.openSession(game)!!.id)
        db.closeSession(id, 5000)
        assertNull(db.openSession(game))
        assertEquals(5000L, db.sessions(game)[0].ended)
        // Closing twice keeps the first end time.
        db.closeSession(id, 9000)
        assertEquals(5000L, db.sessions(game)[0].ended)
    }

    @Test
    fun trackerAndDatabaseAgreeEndToEnd() {
        val tracker = ActivityTracker(db, game, dayOf = { "2026-10-01" })
        val t0 = 1_000_000L
        val first = line("…君は旅人だ？\n道を見張れ", "a", t0)
        val a1 = tracker.onLine(first, t0)
        db.insertLine(game, first, a1)
        for (i in 1..10) tracker.onHeartbeat(t0 + i * 1000L, reading = true)
        val again = tracker.onLine(first, t0 + 11_000)
        assertTrue(again.reread)
        assertFalse("shown again in the session: counted once", again.counted)
        tracker.flush()
        // The app is closed and opened within the session: the database knows what the
        // session counted, and the line is still not counted twice.
        val restarted = ActivityTracker(db, game, dayOf = { "2026-10-01" })
        assertFalse(restarted.onLine(first, t0 + 12_000).counted)
        restarted.flush()

        val totals = db.totals(game)
        assertEquals(10, totals.characters)
        assertEquals(10, totals.uniqueCharacters)
        assertEquals(0, totals.rereadCharacters)
        assertEquals(1, totals.lines)
        assertEquals(10_000, totals.activeMs)
        assertNotNull(db.openSession(game))
        assertEquals(a1.sessionId, db.openSession(game)!!.id)
        assertEquals("…君は旅人だ？\n道を見張れ", db.recentLines(game, 1)[0].line.text)
    }

    @Test
    fun exportsActivityAsJsonAndCsv() {
        val s1 = db.createSession(game, 1000)
        db.setGameTitle(game, "真・女神転生IV \"JP\"")
        db.addActivity(s1, game, "2026-10-01", ReadingCounters(60_000, 100, 80, 20, 5, 7), 1500)
        db.addActivity(s1, game, "2026-10-02", ReadingCounters(1_000, 3, 3, 0, 1, 0), 1900)
        db.closeSession(s1, 1900)

        val json = db.exportActivityJson()
        assertEquals("azahar-reader.activity", json.getString("format"))
        val session = json.getJSONArray("sessions").getJSONObject(0)
        assertEquals(103, session.getInt("characters"))
        assertEquals(1900, session.getInt("ended"))
        assertEquals(2, session.getJSONArray("days").length())
        assertEquals("2026-10-01", session.getJSONArray("days").getJSONObject(0).getString("day"))
        assertEquals(103, json.getJSONObject("total").getInt("characters"))
        assertEquals(61_000, json.getJSONArray("games").getJSONObject(0).getInt("activeMs"))

        val csv = db.exportSessionsCsv().trim().lines()
        assertEquals(2, csv.size)
        assertTrue(csv[0].startsWith("session,game,title,started"))
        assertEquals("$s1,$game,\"真・女神転生IV \"\"JP\"\"\",1000,1900,1900,61,103,83,20,6,7", csv[1])
    }

    @Test
    fun wordsLookedUpAreCountedPerGameAndAddedUp() {
        assertEquals(0, db.lookups("死ぬほど", "しぬほど").count)
        db.setGameTitle("SLPM-65550", "テスト")
        db.countLookup("死ぬほど", "しぬほど", "SLPM-66302", 2000)
        db.countLookup("死ぬほど", "しぬほど", "SLPM-65550", 1000)
        db.countLookup("死ぬほど", "しぬほど", "SLPM-65550", 3000)
        // Another reading is another word.
        db.countLookup("死ぬほど", "しぬほと", "SLPM-65550", 500)
        assertEquals(
            org.readers.app.reader.store.LookupHistory(3, 1000, "SLPM-65550", "テスト"),
            db.lookups("死ぬほど", "しぬほど")
        )
        assertEquals(1, db.lookups("死ぬほど", "しぬほと").count)
    }

    @Test
    fun aBacklogLineCountedByHandWithTheTrackerReadAgain() {
        // The tracker's own days, as in the app: toggleLineCounted works the line's day out so.
        val tracker = ActivityTracker(db, game)
        val t0 = 1_800_000_000_000L
        val first = line("こんにちは。", "a", t0)
        val second = line("さようなら。", "b", t0 + 1000)
        val id = db.insertLine(game, first, tracker.onLine(first, t0))
        db.insertLine(game, second, tracker.onLine(second, t0 + 1000))

        // Taken out while the tracker still holds it unsaved: saved first, then read again.
        tracker.flush()
        assertTrue(db.toggleLineCounted(id, false))
        tracker.reload(listOf(first.text))
        assertEquals(5, tracker.session!!.characters)
        assertFalse(db.hasSeen(game, "a"))
        tracker.flush()
        assertEquals(db.totals(game), tracker.session)
        assertFalse(db.toggleLineCounted(id, false))

        // Shown again in the same session, it counts again, as new text.
        val again = line("こんにちは。", "a", t0 + 2000)
        val accounting = tracker.onLine(again, t0 + 2000)
        assertTrue(accounting.counted)
        assertFalse(accounting.reread)
        db.insertLine(game, again, accounting)

        // Counted by hand after that: a reread, as its source was seen.
        tracker.flush()
        assertTrue(db.toggleLineCounted(id, true))
        tracker.reload()
        assertEquals(5, tracker.session!!.rereadCharacters)
        tracker.flush()
        assertEquals(db.totals(game), tracker.session)
        assertEquals(15, db.totals(game).characters)
    }

    @Test
    fun onlyALineThatRepeatsTheOneJustBeforeItIsADuplicate() {
        val t0 = 1_800_000_000_000L
        val session = db.createSession(game, t0)
        fun add(speaker: String, text: String, source: String, ts: Long, counted: Boolean) {
            val n = org.readers.app.reader.stats.ReadingRules.countCharacters(text)
            var reread = false
            if (counted) {
                reread = db.markSeen(game, source, ts)
                db.addActivity(
                    session, game, org.readers.app.reader.stats.ReadingRules.readingDay(ts),
                    ReadingCounters(
                        characters = n.toLong(),
                        uniqueCharacters = if (reread) 0 else n.toLong(),
                        rereadCharacters = if (reread) n.toLong() else 0,
                        lines = 1
                    ),
                    ts
                )
            }
            db.insertLine(game, line(text, source, ts, speaker = speaker), LineAccounting(n, reread, counted, if (counted) session else null))
        }
        add("", "はい", "1", t0, true)
        add("", "はい", "2", t0 + 1, true) // the hook sent it twice
        add("", "はい", "2", t0 + 2, false) // and a third time
        add("", "いいえ", "3", t0 + 3, true)
        add("", "はい", "4", t0 + 4, true) // said again later: stays
        add("彼", "いいえ", "5", t0 + 5, true) // another speaker: stays
        assertEquals(12, db.totals(game).characters)
        assertEquals(2, db.duplicateLineCount(game))

        assertEquals(2, db.clearDuplicateLines(game))
        assertEquals(4, db.lineCount(game))
        assertEquals(10, db.totals(game).characters)
        assertTrue(db.hasSeen(game, "1"))
        assertFalse(db.hasSeen(game, "2"))
        assertEquals(0, db.duplicateLineCount(game))
        assertEquals(0, db.clearDuplicateLines(game))
    }

    /** The desktop's tests in shared/reader/desktop/tests/stats.cpp. */
    @Test
    fun readingIsDeletedBySessionAndDayAndPutBack() {
        val night = db.createSession(game, 1000)
        db.addActivity(night, game, "2026-12-20", ReadingCounters(60_000, 100, 80, 20, 5, 3), 2000)
        db.addActivity(night, game, "2026-12-21", ReadingCounters(30_000, 40, 40, 0, 2, 0), 3000)
        db.closeSession(night, 3000)
        val day = db.createSession(game, 5000)
        db.addActivity(day, game, "2026-12-21", ReadingCounters(10_000, 7, 7, 0, 1, 0), 6000)
        val before = db.totals()
        assertEquals(listOf(day to 7L, night to 40L, night to 100L), db.readingRecords().map { it.session to it.characters })

        val month = 30L * 24 * 60 * 60 * 1000
        val one = db.deleteReading(listOf(night to "2026-12-20"), 1000)
        assertEquals(47, db.totals().characters)
        val two = db.deleteReading(listOf(night to "2026-12-21", day to "2026-12-21"), 1000)
        assertTrue(one != two)
        assertEquals(0, db.totals().characters)
        assertTrue(db.readingRecords().isEmpty())
        assertEquals(147, db.deletedCharacters(1000))

        db.restoreReading(two)
        assertEquals(47, db.totals().characters)
        db.restoreReading()
        assertEquals(before, db.totals())
        assertEquals(0, db.deletedCharacters(1000))

        // Read on after its day was deleted: the two are added up. Forgotten after thirty days.
        val again = db.deleteReading(listOf(day to "2026-12-21"), 1000)
        db.addActivity(day, game, "2026-12-21", ReadingCounters(5000, 3, 3, 0, 1, 0), 7000)
        assertEquals(43 + 100, db.readingRecords().sumOf { it.characters }.toInt())
        db.restoreReading(again)
        assertEquals(150, db.totals().characters)
        db.deleteReading(listOf(day to "2026-12-21"), 1000)
        assertEquals(10, db.deletedCharacters(1000 + month))
        assertEquals(0, db.deletedCharacters(1001 + month))
    }
}
