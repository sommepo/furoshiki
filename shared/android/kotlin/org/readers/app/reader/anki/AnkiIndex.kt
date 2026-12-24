// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.anki

import java.io.File
import org.readers.app.reader.replaceText
import org.json.JSONObject

/**
 * What the deck cards go to holds, kept on this device: for each note, what is in the field
 * Anki tells notes apart by. The popup asks it whether a word is in Anki before it is drawn,
 * so the right box is there at once; Anki itself is asked afterwards, to confirm.
 *
 * It is filled by reading every note of the deck once (in pages), brought up to date with the
 * notes changed since ([REFRESH_AFTER_MS]), and read whole again now and then
 * ([REFILL_AFTER_MS]), which is how it learns of notes that were deleted. What Anki says about
 * a word in between goes into it too ([learn], [add]). It is kept in a file, so that it
 * answers from the start when the app starts again, also while Anki cannot be reached.
 *
 * The same as the desktop's (shared/reader/desktop/anki_index.*). Safe to use from several
 * threads.
 */
class AnkiIndex {
    /**
     * Which notes it holds: those of one Anki ([anki]: the transport and its address), in one
     * deck (or the whole collection when [scope] is null), by one field. Another source makes
     * it start over.
     */
    data class Source(val anki: String, val scope: String?, val field: String)

    enum class Answer {
        /** Not filled for this source yet: only Anki can tell. */
        NOT_READY,
        ABSENT,
        PRESENT,
    }

    data class Found(val answer: Answer, val notes: List<Long> = emptyList())

    /**
     * How well a word is known, by its notes' cards: [ABSENT] no note, [NEW] notes whose cards are not learnt yet, [WEAK]
     * learnt but not as well as [Grading.known] asks, [KNOWN] well known. [NOT_READY] while the
     * deck, or how well its notes are known, has not been read for this source and grading.
     */
    enum class Level { NOT_READY, ABSENT, NEW, WEAK, KNOWN }

    /**
     * Two searches in Anki's own syntax, within the deck and field of the [Source]: the notes
     * that are well known ([known]), and those that are learnt at least ([learnt]; null for
     * every note). Anki itself works out R, intervals and the rest (WordMarks.gradingOf).
     */
    data class Grading(val known: String, val learnt: String?)

    /** What it should do next: nothing, read what changed, or read everything. */
    enum class Due { NOTHING, REFRESH, FILL }

    private var held: Source? = null
    private var filledAt = 0L
    private var refreshedAt = 0L
    private val byValue = HashMap<String, MutableList<Long>>()
    private val valueOf = HashMap<Long, String>()
    private var graded: Pair<Source, Grading>? = null
    private var gradedAt = 0L
    private var regradeAsked = false
    private val knownNotes = HashSet<Long>()
    private val learntNotes = HashSet<Long>()

    @Synchronized
    fun find(source: Source, value: String): Found {
        if (held != source) return Found(Answer.NOT_READY)
        val notes = byValue[normal(value)]
        return if (notes.isNullOrEmpty()) Found(Answer.ABSENT) else Found(Answer.PRESENT, notes.toList())
    }

    /** Use the highest familiarity level among the notes for [value]. */
    @Synchronized
    fun levelOf(source: Source, grading: Grading, value: String): Level {
        if (held != source) return Level.NOT_READY
        val notes = byValue[normal(value)]
        if (notes.isNullOrEmpty()) return Level.ABSENT
        if (graded != source to grading) return Level.NOT_READY
        return when {
            notes.any { it in knownNotes } -> Level.KNOWN
            grading.learnt == null || notes.any { it in learntNotes } -> Level.WEAK
            else -> Level.NEW
        }
    }

    /**
     * How many notes are well known, weak and new by the last grading, or null before one: what
     * the settings show beside the rule.
     */
    @Synchronized
    fun counts(): IntArray? {
        val grading = graded?.second ?: return null
        val all = valueOf.keys
        val known = all.count { it in knownNotes }
        val weak = if (grading.learnt == null) all.size - known else all.count { it !in knownNotes && it in learntNotes }
        return intArrayOf(known, weak, all.size - known - weak)
    }

    /** Whether how well the notes are known is to be asked of Anki again (R falls day by day). */
    @Synchronized
    fun gradingIsDue(source: Source, grading: Grading, now: Long): Boolean =
        held == source && (regradeAsked || graded != source to grading || now - gradedAt >= REFRESH_AFTER_MS || now < gradedAt)

    /** Asks Anki again at the next chance, whatever the time. */
    @Synchronized
    fun regradeSoon() {
        regradeAsked = true
    }

    /**
     * Asks Anki which notes of [source] are well known and which learnt ([grading]), ids only:
     * two searches, however large the deck. Nothing happens before the deck was read. Throws
     * [AnkiException] (also for a search Anki does not take, such as prop:r without FSRS).
     */
    fun grade(client: AnkiClient, source: Source, grading: Grading, now: Long) {
        if (synchronized(this) { held != source }) return
        val base = AnkiSearch.hasField(source.scope, source.field)
        val known = client.findNotesWhere(base + " (" + grading.known + ")")
        val learnt = grading.learnt?.let { client.findNotesWhere("$base ($it)") }.orEmpty()
        synchronized(this) {
            if (held != source) return
            graded = source to grading
            gradedAt = now
            regradeAsked = false
            knownNotes.clear()
            knownNotes.addAll(known)
            learntNotes.clear()
            learntNotes.addAll(learnt)
        }
    }

    private var reviewedSource: Source? = null
    private var reviewedMin = 0
    private var reviewedAt = 0L
    private val reviewedNotes = HashSet<Long>()

    /**
     * Asks Anki which notes of [source] have a card reviewed at least [min] times (Anki's
     * `prop:reps`), ids only: one search, however large the deck. Lookup mode takes a word whose
     * notes are not among them as one still to learn. Throws [AnkiException].
     */
    fun review(client: AnkiClient, source: Source, min: Int, now: Long) {
        if (min <= 0) return
        val ids = client.findNotesWhere(AnkiSearch.hasField(source.scope, source.field) + " prop:reps>=$min")
        synchronized(this) {
            reviewedSource = source
            reviewedMin = min
            reviewedAt = now
            reviewedNotes.clear()
            reviewedNotes.addAll(ids)
        }
    }

    /** Whether [review] is to be asked again: another source or count, or a while since. */
    @Synchronized
    fun reviewIsDue(source: Source, min: Int, now: Long): Boolean =
        min > 0 && (reviewedSource != source || reviewedMin != min || now - reviewedAt >= REFRESH_AFTER_MS || now < reviewedAt)

    /** Whether one of [notes] has a card reviewed [min] times; null before Anki was asked. */
    @Synchronized
    fun reviewed(source: Source, min: Int, notes: List<Long>): Boolean? =
        if (min <= 0 || reviewedSource != source || reviewedMin != min) null else notes.any { it in reviewedNotes }

    @Synchronized
    fun whatIsDue(source: Source, now: Long): Due = when {
        held != source || now - filledAt >= REFILL_AFTER_MS || now < filledAt -> Due.FILL
        now - refreshedAt >= REFRESH_AFTER_MS -> Due.REFRESH
        else -> Due.NOTHING
    }

    /**
     * Reads every note of [source] from Anki and holds those instead of what it held. Stops
     * early, keeping what it held, when [cancelled] says so. Throws [AnkiException].
     */
    fun fill(client: AnkiClient, source: Source, now: Long, cancelled: () -> Boolean = { false }) {
        val ids = client.findNotesWhere(AnkiSearch.hasField(source.scope, source.field))
        val values = read(client, ids, source.field, cancelled) ?: return
        synchronized(this) {
            held = source
            filledAt = now
            refreshedAt = now
            byValue.clear()
            valueOf.clear()
            for ((id, value) in values) put(id, value)
        }
    }

    /**
     * Reads the notes changed in the last day (Anki's "edited:1") and holds them as they are
     * now. A source it is not filled for is filled instead. Throws [AnkiException].
     */
    fun refresh(client: AnkiClient, source: Source, now: Long, cancelled: () -> Boolean = { false }) {
        if (synchronized(this) { held != source }) {
            fill(client, source, now, cancelled)
            return
        }
        val ids = client.findNotesWhere(AnkiSearch.hasField(source.scope, source.field) + " edited:1")
        val values = read(client, ids, source.field, cancelled) ?: return
        synchronized(this) {
            if (held != source) return
            refreshedAt = now
            for ((id, value) in values) put(id, value)
        }
    }

    /** What Anki said it has for [value]: no notes, or these. */
    @Synchronized
    fun learn(source: Source, value: String, notes: List<Long>) {
        if (held != source) return
        val key = normal(value)
        // Notes that Anki no longer gives for this value were deleted or changed.
        byValue[key]?.toList()?.forEach { if (it !in notes) drop(it) }
        for (id in notes) put(id, key)
    }

    /** A note that was just added with [value]. */
    @Synchronized
    fun add(source: Source, value: String, note: Long) {
        if (held == source) put(note, normal(value))
    }

    /** The note [note] is no longer in Anki. Other notes of the same word stay. */
    @Synchronized
    fun remove(note: Long) = drop(note)

    /** Keeps what it holds in [file]. False when that failed, or when it holds nothing yet. */
    fun save(file: File): Boolean {
        // A lookup on the main thread waits for this lock: only copies are made under it.
        val values: Map<Long, String>
        val root = synchronized(this) {
            val source = held ?: return false
            values = HashMap(valueOf)
            JSONObject()
                .put("version", FILE_VERSION)
                .put("anki", source.anki)
                .put("scope", source.scope ?: JSONObject.NULL)
                .put("field", source.field)
                .put("filled_at", filledAt)
                .put("refreshed_at", refreshedAt)
                .apply {
                    val (gradedSource, grading) = graded ?: return@apply
                    if (gradedSource != source) return@apply
                    put("grading", JSONObject()
                        .put("known", grading.known)
                        .put("learnt", grading.learnt ?: JSONObject.NULL)
                        .put("at", gradedAt)
                        .put("known_notes", org.json.JSONArray(knownNotes.toList()))
                        .put("learnt_notes", org.json.JSONArray(learntNotes.toList())))
                }
        }
        val notes = JSONObject()
        for ((id, value) in values) notes.put(id.toString(), value)
        return file.replaceText(root.put("notes", notes).toString())
    }

    /** Reads back what [save] kept. False when that failed; a file of another form is left. */
    fun load(file: File): Boolean {
        val root = runCatching { JSONObject(file.readText()) }.getOrNull() ?: return false
        if (root.optInt("version") != FILE_VERSION) return false
        val notes = root.optJSONObject("notes") ?: return false
        synchronized(this) {
            held = Source(
                root.optString("anki"),
                if (root.isNull("scope")) null else root.optString("scope"),
                root.optString("field")
            )
            filledAt = root.optLong("filled_at")
            refreshedAt = root.optLong("refreshed_at")
            byValue.clear()
            valueOf.clear()
            for (id in notes.keys()) put(id.toLong(), notes.optString(id))
            graded = null
            knownNotes.clear()
            learntNotes.clear()
            root.optJSONObject("grading")?.let { grading ->
                graded = held!! to Grading(grading.optString("known"),
                    if (grading.isNull("learnt")) null else grading.optString("learnt"))
                gradedAt = grading.optLong("at")
                grading.optJSONArray("known_notes")?.let { for (i in 0 until it.length()) knownNotes.add(it.optLong(i)) }
                grading.optJSONArray("learnt_notes")?.let { for (i in 0 until it.length()) learntNotes.add(it.optLong(i)) }
            }
        }
        return true
    }

    @get:Synchronized
    val size: Int get() = valueOf.size

    private fun put(id: Long, value: String) {
        drop(id)
        valueOf[id] = value
        val notes = byValue.getOrPut(value) { ArrayList() }
        if (id !in notes) notes.add(id)
    }

    private fun drop(id: Long) {
        val old = valueOf.remove(id) ?: return
        val notes = byValue[old] ?: return
        notes.remove(id)
        if (notes.isEmpty()) byValue.remove(old)
    }

    /** The values of [field] of [ids], read a page at a time; null when called off. */
    private fun read(client: AnkiClient, ids: List<Long>, field: String, cancelled: () -> Boolean): Map<Long, String>? {
        val out = HashMap<Long, String>()
        // Notes with long definitions can make a page too large to read; then half as many are
        // asked for, down to one.
        var size = PAGE_SIZE
        var at = 0
        while (at < ids.size) {
            if (cancelled()) return null
            val page = ids.subList(at, minOf(at + size, ids.size))
            val values = try {
                client.fieldOf(page, field)
            } catch (e: AnkiReplyTooLargeException) {
                if (size == 1) throw e
                size /= 2
                continue
            }
            for ((id, value) in values) out[id] = normal(value)
            at += page.size
        }
        return out
    }

    companion object {
        const val PAGE_SIZE = 200
        const val REFRESH_AFTER_MS = 3 * 60 * 1000L
        const val REFILL_AFTER_MS = 30 * 60 * 1000L
        private const val FILE_VERSION = 1
        private val MARKUP = Regex("<[^>]*>")

        /** A field's value as it is compared: without markup, spaces at its ends or case. */
        fun normal(value: String): String = value.replace(MARKUP, "")
            .replace("&nbsp;", " ").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&")
            .trim().lowercase()
    }
}
