// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.stats

import org.readers.app.reader.NativeLogic
import org.readers.app.reader.model.TextLine

/**
 * Turns presented lines and elapsed time into reading activity for one game.
 *
 * Counting rules:
 *  - narrative characters exclude whitespace; choices are counted separately;
 *  - only Japanese characters count (kana and kanji), not punctuation, symbols or Latin text;
 *  - a line shown again within the same session (the same source, or the same text as one of
 *    the last lines) is the same reading and is not counted again;
 *  - a source presented again in a later session is rereading, not unique text;
 *  - active time accrues only while reading is visible, not manually paused and within the idle
 *    timeout of the last reading activity; one heartbeat credits at most five seconds;
 *  - a break shorter than four hours continues the session, a longer one closes it at its last
 *    activity;
 *  - days begin at 04:01 local time.
 *
 * Not thread-safe: call from one thread.
 */
class ActivityTracker(
    private val store: ActivityStore,
    private val game: String,
    private val dayOf: (Long) -> String = { ReadingRules.readingDay(it) },
    var idleTimeoutMs: Long = ReadingRules.DEFAULT_IDLE_TIMEOUT_MS
) {
    private companion object {
        /** How many of the last counted texts a new line is compared with. */
        const val RECENT_TEXTS = 40
    }

    /** While true nothing is counted: neither characters nor time. */
    var paused: Boolean = false

    private var sessionId: Long? = null
    private var lastActivity: Long = 0 // last reading activity credited to the session
    private var lastHeartbeat: Long = 0
    private var hasNarrative = false
    private var lineCharacters = 0 // new characters of the line now shown

    /**
     * How long after the last activity the line now shown still counts as being read (the shared
     * stats/reading_time.h, LineLimit): the idle timeout, or longer for a long line.
     */
    private fun idleLimit(): Long = NativeLogic.lineLimit(lineCharacters, idleTimeoutMs)

    // What this session has counted: its sources, and the text of its last lines (a game may
    // give the same words another source when it shows them again).
    private val countedSources = HashSet<String>()
    private val recentTexts = ArrayDeque<String>()

    // Unsaved contributions, keyed by reading day.
    private val pending = LinkedHashMap<String, ReadingCounters>()

    /** The session currently being added to, if any. */
    val currentSessionId: Long? get() = sessionId

    /** Unsaved contributions accumulated for [day] (not yet flushed to the store). */
    fun pendingFor(day: String): ReadingCounters = pending[day] ?: ReadingCounters()

    /**
     * What the session being added to holds, saved or not; null before the first counted line.
     * A session continued after a restart starts from what it had.
     */
    var session: ReadingCounters? = null
        private set

    /** Counts a newly presented line. Call once per presentation, never for restored text. */
    fun onLine(line: TextLine, now: Long): LineAccounting {
        val characters = ReadingRules.countCharacters(line.text)
        if (paused || characters == 0) {
            return LineAccounting(characters, reread = false, counted = false, sessionId = null)
        }
        // Coming back from a pause in reading: time before this line is not reading time.
        val resuming = sessionId == null || now - lastActivity > idleLimit()
        val id = ensureSession(now)
        val fresh = if (line.isChoice) characters else
            ReadingRules.countCharacters(ReadingRules.withoutOverlap(line.text, recentTexts))
        lineCharacters = fresh
        if (isRepeat(line) || fresh == 0) {
            // Shown again (a menu closed over it, a save loaded, the game repeating itself):
            // the reader is still there, and nothing new was read.
            lastActivity = now
            if (resuming || lastHeartbeat == 0L) lastHeartbeat = now
            return LineAccounting(characters, reread = true, counted = false, sessionId = null)
        }
        val reread = store.markSeen(game, line.sourceId, now)
        val delta = if (line.isChoice) {
            ReadingCounters(choiceCharacters = characters.toLong())
        } else {
            hasNarrative = true
            ReadingCounters(
                characters = fresh.toLong(),
                uniqueCharacters = if (reread) 0 else fresh.toLong(),
                rereadCharacters = if (reread) fresh.toLong() else 0,
                lines = 1
            )
        }
        add(now, delta)
        lastActivity = now
        if (resuming || lastHeartbeat == 0L) lastHeartbeat = now
        return LineAccounting(fresh, reread, counted = true, sessionId = id)
    }

    /** True when [line] was counted in this session already; notes it when it was not. */
    private fun isRepeat(line: TextLine): Boolean {
        val text = line.text.trim()
        val known = (line.sourceId.isNotEmpty() && line.sourceId in countedSources) || text in recentTexts
        if (line.sourceId.isNotEmpty()) countedSources.add(line.sourceId)
        if (!known) {
            recentTexts.addLast(text)
            if (recentTexts.size > RECENT_TEXTS) recentTexts.removeFirst()
        }
        return known
    }

    /** Records an active reading interaction (lookup, line advance, scroll) to extend the idle timer. */
    fun onInteraction(now: Long) {
        if (paused || sessionId == null) return
        if (now - lastActivity <= idleLimit()) lastActivity = now
    }

    /**
     * Credits active time up to [now]. [reading] is false while emulation is paused, hidden or
     * a non-reading screen (settings, backlog) is in front.
     */
    fun onHeartbeat(now: Long, reading: Boolean) {
        val previous = lastHeartbeat
        lastHeartbeat = now
        if (paused || !reading || !hasNarrative || sessionId == null || previous == 0L) return
        if (now <= previous || now - lastActivity > idleLimit()) return
        if (now - lastActivity > ReadingRules.SESSION_GAP_MS) return
        val credit = minOf(now - previous, ReadingRules.MAX_HEARTBEAT_MS)
        add(now, ReadingCounters(activeMs = credit))
    }

    /** Writes unsaved contributions. Call regularly and whenever reading stops. */
    fun flush() {
        val id = sessionId ?: return
        // Each day goes as it is written: were the next one to fail, the first is not added twice.
        val days = pending.entries.iterator()
        while (days.hasNext()) {
            val (day, delta) = days.next()
            store.addActivity(id, game, day, delta, lastActivity)
            days.remove()
        }
    }

    /** Clears in-memory state for the active session, such as after session deletion or reset. */
    fun reset() {
        pending.clear()
        countedSources.clear()
        recentTexts.clear()
        sessionId = null
        session = null
        hasNarrative = false
        lastActivity = 0
        lineCharacters = 0
        lastHeartbeat = 0
    }

    /**
     * Reads the open session's figures and counted sources from the store again, after lines were
     * counted or taken out by hand there (a backlog line, repeated lines removed). Call [flush]
     * before changing the store. [takenBack] are the texts of lines taken out, which can be
     * counted again.
     */
    fun reload(takenBack: Collection<String> = emptyList()) {
        flush()
        for (text in takenBack) recentTexts.remove(text.trim())
        val id = sessionId ?: return
        countedSources.clear()
        countedSources.addAll(store.sessionSources(id))
        session = store.sessionCounters(id)
    }

    private fun add(now: Long, delta: ReadingCounters) {
        val day = dayOf(now)
        pending[day] = (pending[day] ?: ReadingCounters()) + delta
        session = (session ?: ReadingCounters()) + delta
    }

    private fun ensureSession(now: Long): Long {
        sessionId?.let { id ->
            if (now - lastActivity < ReadingRules.SESSION_GAP_MS) return id
            flush()
            store.closeSession(id, lastActivity)
            sessionId = null
        }
        val open = store.openSession(game)
        val id = if (open != null && now - open.lastActivity < ReadingRules.SESSION_GAP_MS) {
            open.id
        } else {
            if (open != null) store.closeSession(open.id, open.lastActivity)
            store.createSession(game, now)
        }
        sessionId = id
        countedSources.clear()
        countedSources.addAll(store.sessionSources(id))
        recentTexts.clear()
        session = store.sessionCounters(id)
        lastActivity = now
        return id
    }
}
