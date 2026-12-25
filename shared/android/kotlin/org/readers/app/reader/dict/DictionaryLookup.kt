// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import org.json.JSONArray
import org.json.JSONObject
import org.readers.app.reader.NativeLogic
import org.readers.app.reader.model.TextLine
import java.util.concurrent.ConcurrentHashMap

/** How common a term is according to one frequency dictionary. */
data class Frequency(
    val dictionary: String,
    val display: String,
    val value: Double?,
    val rankBased: Boolean
)

/** Pitch accent of one reading: the mora after which the pitch drops (0 = none). */
data class PitchAccent(val dictionary: String, val reading: String, val positions: List<Int>)

/** One headword found at the looked-up position, with everything the dictionaries say about it. */
data class LookupResult(
    val expression: String,
    val reading: String,
    /** The part of the scanned text this headword covers. */
    val matchedText: String,
    /** Inflections undone to reach the headword, outermost first. */
    val reasons: List<String>,
    /** Dictionary entries, most preferred dictionary first. */
    val entries: List<TermEntry>,
    val frequencies: List<Frequency>,
    val pitches: List<PitchAccent>,
    /** How many of [entries], from the first, were chosen for the card (CardBuilder.pick); 0: none. */
    val picked: Int = 0
) {
    /** The reading to show: empty readings mean the expression is already kana. */
    val displayReading: String get() = if (reading.isEmpty() || reading == expression) "" else reading
}

/**
 * A word of a line as lookup mode steps through it: its first and last UTF-16 unit, and what the
 * dictionaries have for it (null: nothing).
 */
data class LineWord(val first: Int, val last: Int, val head: LookupResult?)

/**
 * Finds the dictionary words that start at the beginning of a piece of text: the longest
 * stretch first, each stretch tried as written, in the other kana script and deinflected.
 */
class DictionaryLookup(
    private val database: DictionaryDatabase,
    private val deinflector: Deinflector = Deinflector()
) {
    /**
     * Whether, among words of the same length and inflections, the more common comes first (by
     * [orderRank]) before the dictionaries' order is asked. On; the tests turn it off.
     */
    var sortByFrequency = true

    private class Candidate(val sourceLength: Int, val deinflection: Deinflection)

    /**
     * Looks up the words starting at the first character of [text]. Returns at most
     * [maxResults] headwords, best first. [game] is the running game's ID: dictionaries scoped
     * to it are used, and their entries come first among words of the same length; other
     * scoped dictionaries are not.
     */
    fun lookup(text: String, maxResults: Int = 24, game: String = "", readFirst: Int = Int.MAX_VALUE): List<LookupResult> =
        lookup(text, maxResults, game, readFirst, null)

    /** With what [kept] holds for a spelling (lineWords). */
    private fun lookup(text: String, maxResults: Int, game: String, readFirst: Int, kept: ConcurrentHashMap<String, Metas>?): List<LookupResult> {
        val scan = scannable(text)
        if (scan.isEmpty()) return emptyList()

        // Every (prefix, deinflection) pair, keyed by the term to look for.
        // In the order first met, so that results do not depend on hashing.
        val byTerm = LinkedHashMap<String, MutableList<Candidate>>()
        var length = scan.length
        while (length > 0) {
            if (Character.isHighSurrogate(scan[length - 1])) {
                length--
                continue
            }
            val source = scan.substring(0, length)
            val following = scan.substring(length, minOf(length + 2, scan.length))
            for (variant in variants(source)) {
                for (deinflection in deinflector.deinflect(variant, following)) {
                    byTerm.getOrPut(deinflection.term) { ArrayList() }
                        .add(Candidate(length, deinflection))
                }
            }
            length--
        }

        val clock = steps
        var at = System.nanoTime()
        fun step(index: Int) {
            if (clock == null) return
            val now = System.nanoTime()
            clock[index] += now - at
            at = now
        }
        step(0)
        val rows = database.findTerms(byTerm.keys, game, withGlossaries = false)
        step(1)
        clock?.let { it[6] += rows.size.toLong() }
        if (rows.isEmpty()) return emptyList()

        // A headword is one expression + reading. Keep, per headword, the best way it matched.
        class Headword(val expression: String, val reading: String) {
            var sourceLength = 0
            var reasons: List<String> = emptyList()
            var validated = false
            val entries = ArrayList<TermEntry>()
        }
        val headwords = LinkedHashMap<String, Headword>()
        for (row in rows) {
            val wordClass = WordClass.parse(row.rules)
            var best: Candidate? = null
            var bestValidated = false
            for (key in arrayOf(row.expression, row.reading)) {
                if (key.isEmpty()) continue
                for (candidate in byTerm[key] ?: continue) {
                    val required = candidate.deinflection.conditions
                    val exact = required == 0
                    val classMatches = exact || (required and wordClass) != 0
                    // A dictionary without word classes cannot confirm an inflection itself;
                    // such rows are only kept when another dictionary confirms the headword.
                    val acceptable = classMatches || wordClass == 0
                    if (!acceptable) continue
                    val better = best == null ||
                        (classMatches && !bestValidated) ||
                        (classMatches == bestValidated && isBetter(candidate, best))
                    if (better) {
                        best = candidate
                        bestValidated = classMatches
                    }
                }
            }
            val chosen = best ?: continue
            val key = row.expression + "\u0000" + row.reading
            val headword = headwords.getOrPut(key) { Headword(row.expression, row.reading) }
            headword.entries.add(row)
            if (bestValidated) {
                val improves = !headword.validated ||
                    chosen.sourceLength > headword.sourceLength ||
                    (
                        chosen.sourceLength == headword.sourceLength &&
                            chosen.deinflection.reasons.size < headword.reasons.size
                        )
                if (improves) {
                    headword.sourceLength = chosen.sourceLength
                    headword.reasons = chosen.deinflection.reasons
                }
                headword.validated = true
            } else if (!headword.validated && chosen.sourceLength > headword.sourceLength) {
                headword.sourceLength = chosen.sourceLength
                headword.reasons = chosen.deinflection.reasons
            }
        }

        val confirmed = headwords.values.filter { it.validated }
        if (confirmed.isEmpty()) return emptyList()
        // The frequency dictionaries are read for every headword before they are ordered: of
        // two words of the same length, the more common comes first (今日 as きょう before こんにち).
        step(2)
        val metas = metasOf(confirmed.mapTo(LinkedHashSet()) { it.expression }, kept)
        val ranks = if (sortByFrequency) {
            confirmed.associateWith { h ->
                metas.getValue(h.expression).let { orderRank(frequencies(it.rows, h.reading), it.lists) }
            }
        } else {
            emptyMap()
        }
        val ordered = confirmed.sortedWith(
            compareByDescending<Headword> { it.sourceLength }
                // A name in the running game before any other word of its length.
                .thenByDescending { h -> h.entries.any { it.scoped } }
                .thenBy { it.reasons.size }
                // The more common word first; one no frequency dictionary lists after those listed.
                .thenBy { h -> ranks[h] ?: Double.MAX_VALUE }
                .thenBy { h -> h.entries.minOf { it.priority } }
                .thenByDescending { h -> h.entries.maxOf { it.score } }
                .thenBy { it.expression }
        ).take(maxResults)
        step(3)
        // [readFirst]: only the first headwords' definitions now, the others' by complete().
        val read = database.withGlossaries(ordered.take(readFirst).flatMap { it.entries }.distinctBy { it.id })
            .associateBy { it.id }
        step(4)
        return ordered.map { h ->
            val meta = metas.getValue(h.expression)
            LookupResult(
                expression = h.expression,
                reading = h.reading,
                matchedText = text.substring(0, h.sourceLength.coerceAtMost(text.length)),
                reasons = h.reasons,
                // A list of its own: fillIn() puts the definitions read later in place.
                entries = h.entries.map { read[it.id] ?: it }.sortedWith(
                    compareByDescending<TermEntry> { it.scoped }.thenBy { it.priority }.thenByDescending { it.score }
                ).toMutableList(),
                frequencies = frequencies(meta.rows, h.reading),
                pitches = pitches(meta.all, h.reading.ifEmpty { h.expression })
            )
        }.also { step(5) }
    }

    /** What the frequency and pitch dictionaries say about one spelling. */
    class Metas internal constructor(
        internal val all: List<TermMeta>,
        internal val rows: List<FrequencyRow>,
        /** How many rank-based dictionaries rank it, whichever of its readings. */
        internal val lists: Int
    )

    /** [Metas] of each of [expressions]: from [kept] where they are there, else read and put there. */
    private fun metasOf(expressions: Set<String>, kept: ConcurrentHashMap<String, Metas>?): Map<String, Metas> {
        val out = HashMap<String, Metas>()
        val missing = expressions.filter { expression -> kept?.get(expression)?.also { out[expression] = it } == null }
        val read = database.findMeta(missing).groupBy { it.expression }
        for (expression in missing) {
            val all = read[expression].orEmpty()
            val rows = frequencyRows(all)
            val metas = Metas(all, rows, rows.map { it.frequency }.filter(::isRank).distinctBy { it.dictionary }.size)
            out[expression] = metas
            kept?.put(expression, metas)
        }
        return out
    }

    /** Words found in a line, each with its place and length there. */
    private class InLine(val offset: Int, val length: Int, val result: LookupResult)

    /** Adds what a lookup at [offset] found, without the words of the same length that are there already. */
    private fun addFound(found: MutableList<InLine>, offset: Int, scanned: ScanText.Replaced, results: List<LookupResult>) {
        val had = found.filter { it.offset == offset }
        for (result in results) {
            val length = scanned.sourceLength(result.matchedText.length)
            if (had.none { it.length == length && it.result.expression == result.expression && it.result.reading == result.reading }) {
                found.add(InLine(offset, length, result))
            }
        }
    }

    /** The same as the shared rules take it: six [numbers] a word, and [words], its headword and reading. */
    private class Matches(found: List<InLine>) {
        val numbers = LongArray(found.size * 6)
        val words: String

        init {
            val names = StringBuilder()
            found.forEachIndexed { i, word ->
                val result = word.result
                numbers[6 * i] = word.offset.toLong()
                numbers[6 * i + 1] = word.length.toLong()
                numbers[6 * i + 2] = shownRank(result.frequencies) ?: 0L
                numbers[6 * i + 3] = kanaRank(result.frequencies) ?: 0L
                numbers[6 * i + 4] = result.reasons.size.toLong()
                numbers[6 * i + 5] = (if (result.entries.any { it.score > 0 }) 1L else 0L) or (if (result.entries.any { it.scoped }) 2L else 0L)
                names.append(result.expression).append('\u001F').append(result.reading.ifEmpty { result.expression }).append('\u001F')
            }
            words = names.toString()
        }
    }

    /** The text of [line] for the tokenizer: no word goes from one answer of a choice into the next. */
    private fun readable(line: TextLine): String = if (line.isChoice) line.text.replace('\n', ' ') else line.text

    /**
     * The words that start at [offset] in [line], as a popup lists them: a lookup's, but those first
     * that fit the rest of the line, as the tokenizer reads it (shared/reader/lookup/word_split.h,
     * OrderMatches): 居る before 板 for いた after 住んで. [scanned] is ScanText.forLookup of that place.
     * [longest]: a length chosen by hand, whose words come first. DictionaryLookup::LookupInLine on
     * the desktop.
     */
    fun lookupInLine(
        line: TextLine, offset: Int, scanned: ScanText.Replaced, longest: Int = Int.MAX_VALUE, maxResults: Int = 24,
        game: String = "", readFirst: Int = Int.MAX_VALUE
    ): List<LookupResult> {
        fun find(text: String) = lookup(text, maxResults = Int.MAX_VALUE, game = game, readFirst = 0, kept = null)
        val found = ArrayList<InLine>()
        addFound(found, offset, scanned, find(scanned.text))
        if (found.isEmpty()) return emptyList()
        val text = readable(line)
        val left = Matches(found).let { NativeLogic.placesLeft(text, offset, it.numbers, it.words) }
        for (i in left.indices step 2) {
            if (left[i] != offset || left[i + 1] == 0) continue
            var units = 0
            while (units < scanned.text.length && scanned.sourceLength(units + 1) <= left[i + 1]) units++
            addFound(found, offset, scanned, find(scanned.text.substring(0, units)))
        }
        val matches = Matches(found)
        val ordered = NativeLogic.orderMatches(text, matches.numbers, matches.words).map { found[it] }
        val (chosen, others) = ordered.partition { longest == Int.MAX_VALUE || it.length >= longest }
        val out = (chosen + others).take(maxResults).map { it.result }
        out.take(readFirst).let { fillIn(it, readRest(it)) }
        return out
    }

    /**
     * The words of [line] from [from] on, in order: the likeliest way to divide it, by every word
     * that is found at each of its characters (shared/reader/lookup/word_split.h). A word may go on
     * over a line break, but not into another answer (ScanText.forLookup). A character that no word
     * covers is a word of its own, unless there is nothing in it to read: a space, a line break,
     * punctuation, a symbol. Empty when [keepGoing] says that the line is no longer wanted. Off the
     * main thread. DictionaryLookup::LineWords on the desktop.
     *
     * The characters are looked up side by side. [kept] holds what the frequency dictionaries say
     * about the spellings met, for the next line: the short words are the same in every line. It
     * is the caller's to empty, since a dictionary may be switched in another process.
     */
    fun lineWords(
        line: TextLine, from: Int = 0, game: String = "", kept: ConcurrentHashMap<String, Metas> = ConcurrentHashMap(),
        keepGoing: () -> Boolean = { true }
    ): List<LineWord> {
        val text = readable(line)
        val letters = BooleanArray(text.length)
        for (offset in from.coerceAtLeast(0) until text.length) letters[offset] = Character.isLetterOrDigit(text.codePointAt(offset))
        val found = ArrayList<InLine>()
        if (database.hasEnabledDictionaries()) {
            // [places]: offsets, each with a length or 0.
            fun lookUp(places: List<Pair<Int, Int>>) {
                val results = places.filter { letters[it.first] }.parallelStream().map { (offset, length) ->
                    if (!keepGoing()) return@map null
                    val scanned = ScanText.forLookup(line, offset, emptyList(), if (length > 0) length else Int.MAX_VALUE)
                    Triple(offset, scanned, lookup(scanned.text, maxResults = Int.MAX_VALUE, game = game, readFirst = 0, kept = kept))
                }.collect(java.util.stream.Collectors.toList())
                for ((offset, scanned, words) in results.filterNotNull()) addFound(found, offset, scanned, words)
            }
            lookUp(NativeLogic.placesToLookUp(text, from).map { it to 0 })
            if (!keepGoing()) return emptyList()
            val left = Matches(found).let { NativeLogic.placesLeft(text, from, it.numbers, it.words) }
            lookUp(List(left.size / 2) { left[2 * it] to left[2 * it + 1] })
        }
        if (!keepGoing()) return emptyList()
        val matches = Matches(found)
        // Of the words that cover a stretch, the first that a popup lists.
        val first = HashMap<Pair<Int, Int>, LookupResult>()
        for (index in NativeLogic.orderMatches(text, matches.numbers, matches.words)) {
            found[index].let { first.putIfAbsent(it.offset to it.length, it.result) }
        }
        val spans = NativeLogic.splitWords(text, letters, from, matches.numbers, matches.words, tokens = true)
        val out = List(spans.size / 2) { i ->
            val start = spans[2 * i]
            val last = spans[2 * i + 1]
            LineWord(start, last, first[start to last - start + 1])
        }
        val heads = out.mapNotNull { it.head }
        fillIn(heads, readRest(heads))
        return out
    }

    /**
     * The definitions of [results] (of a lookup made with readFirst) not read yet, in one call,
     * by entry id, off the main thread. The popup shows the first headwords first and these
     * straight after (a hover with many dictionaries read about a hundred definitions before
     * showing anything); fillIn() puts them in place.
     */
    fun readRest(results: List<LookupResult>): Map<Long, TermEntry> {
        val unread = results.flatMap { it.entries }.filter { it.glossaryJson.isEmpty() }.distinctBy { it.id }
        if (unread.isEmpty()) return emptyMap()
        return database.withGlossaries(unread).associateBy { it.id }
    }

    /**
     * Puts [read] (readRest) into [results] themselves, on the thread that shows them: the
     * popup and the card keep each result by identity.
     */
    fun fillIn(results: List<LookupResult>, read: Map<Long, TermEntry>) {
        for (result in results) {
            val entries = result.entries as? MutableList<TermEntry> ?: continue
            for (i in entries.indices) if (entries[i].glossaryJson.isEmpty()) read[entries[i].id]?.let { entries[i] = it }
        }
    }

    /** Whether some of [result]'s definitions are still to be read (complete()). */
    fun unread(result: LookupResult): Boolean = result.entries.any { it.glossaryJson.isEmpty() }

    private fun isRank(frequency: Frequency): Boolean = frequency.rankBased && (frequency.value ?: 0.0) > 0

    /**
     * The rank that orders the words of one length: the harmonic mean over the [lists] that rank
     * the spelling, each with its smallest figure for this reading. A list that ranks other
     * readings of the spelling and not this one counts as an endlessly large figure, so a reading
     * that it leaves out comes after the readings it has. The same rule is in the desktop's
     * dictionary.cpp (OrderRank); shared/testdata/reading_order.json has the cases.
     */
    private fun orderRank(frequencies: List<Frequency>, lists: Int): Double? {
        val smallest = frequencies.filter(::isRank).groupBy { it.dictionary }.values.map { of -> of.minOf { it.value!! } }
        if (smallest.isEmpty()) return null
        return lists / smallest.sumOf { 1.0 / it }
    }

    /**
     * For measuring (the app's DictionaryTest): when set, each lookup adds the nanoseconds of its
     * steps (the candidates, the rows found, the ranking, the frequencies, the definitions, the
     * results made) and, at [6], the rows found.
     */
    @Volatile
    var steps: LongArray? = null

    private fun isBetter(a: Candidate, b: Candidate): Boolean {
        if (a.sourceLength != b.sourceLength) return a.sourceLength > b.sourceLength
        return a.deinflection.reasons.size < b.deinflection.reasons.size
    }

    /** The leading part of [text] worth scanning: up to the first break, at most a few words. */
    private fun scannable(text: String): String {
        var end = 0
        while (end < text.length && end < MAX_SCAN_LENGTH) {
            val cp = text.codePointAt(end)
            if (!JapaneseText.isTermChar(cp) && cp != '々'.code && cp != '〇'.code &&
                cp != '・'.code && cp != '～'.code && cp != '〜'.code
            ) {
                break
            }
            end += Character.charCount(cp)
        }
        return text.substring(0, end)
    }

    /** [source] as written plus the spellings a dictionary may use for it. */
    private fun variants(source: String): Set<String> {
        val out = LinkedHashSet<String>()
        out.add(source)
        out.add(JapaneseText.katakanaToHiragana(source))
        val ascii = JapaneseText.fullWidthToAscii(source)
        out.add(ascii)
        if (ascii.any { it in 'A'..'Z' }) out.add(ascii.lowercase())
        for (other in JapaneseText.otherSpellings(source)) {
            out.add(other)
            out.add(JapaneseText.katakanaToHiragana(other))
        }
        return out
    }

    /** A frequency row, read once for all readings of its spelling; [reading] in hiragana, empty for every reading. */
    internal class FrequencyRow(val reading: String, val frequency: Frequency)

    /** The figures for one reading of the spelling that [rows] are for. */
    private fun frequencies(rows: List<FrequencyRow>, reading: String): List<Frequency> {
        val wanted = JapaneseText.katakanaToHiragana(reading)
        return rows.filter { wanted.isEmpty() || it.reading.isEmpty() || it.reading == wanted }.map { it.frequency }
    }

    private fun frequencyRows(meta: List<TermMeta>): List<FrequencyRow> {
        val out = ArrayList<FrequencyRow>()
        for (m in meta) {
            if (m.mode != "freq") continue
            val data = FrequencyData.of(m.data) ?: continue
            val forReading = if (data.reading.isEmpty()) "" else JapaneseText.katakanaToHiragana(data.reading)
            out.add(FrequencyRow(forReading, Frequency(m.dictionary, data.display, data.number, m.frequencyMode != "occurrence-based")))
        }
        return out
    }

    private fun pitches(meta: List<TermMeta>, reading: String): List<PitchAccent> {
        val out = ArrayList<PitchAccent>()
        val wanted = JapaneseText.katakanaToHiragana(reading)
        for (m in meta) {
            if (m.mode != "pitch") continue
            val value = FrequencyData.parse(m.data) as? JSONObject ?: continue
            val forReading = value.optString("reading")
            if (JapaneseText.katakanaToHiragana(forReading) != wanted) continue
            val list = value.optJSONArray("pitches") ?: continue
            val positions = ArrayList<Int>()
            for (i in 0 until list.length()) {
                when (val position = list.optJSONObject(i)?.opt("position")) {
                    is Number -> positions.add(position.toInt())
                    // Yomitan's other form: high and low by mora ("LHHL").
                    is String -> patternPosition(position)?.let(positions::add)
                }
            }
            if (positions.isNotEmpty()) out.add(PitchAccent(m.dictionary, forReading, positions))
        }
        return out
    }

    /** Where a pattern of high and low morae ("LHHL") falls: after which mora, 0 for none. */
    private fun patternPosition(pattern: String): Int? {
        if (pattern.isEmpty() || pattern.any { it != 'H' && it != 'L' }) return null
        for (i in 0 until pattern.length - 1) if (pattern[i] == 'H' && pattern[i + 1] == 'L') return i + 1
        return 0
    }

    companion object {
        /** Longest stretch of text tried as one word. */
        const val MAX_SCAN_LENGTH = 20

        /**
         * A single rank for sorting cards by frequency: the harmonic mean of the term's ranks in
         * rank-based frequency dictionaries, or null when there is none.
         */
        fun harmonicRank(frequencies: List<Frequency>): Long? {
            val ranks = frequencies.filter { it.rankBased }.mapNotNull { it.value }.filter { it > 0 }
            if (ranks.isEmpty()) return null
            return Math.round(ranks.size / ranks.sumOf { 1.0 / it })
        }

        /**
         * The rank the popup shows for a term: each rank-based dictionary's smallest figure for it
         * (a list may rank a term once per form or reading), then the harmonic mean across those
         * dictionaries. Lookup mode compares this with its frequency limits.
         */
        fun shownRank(frequencies: List<Frequency>): Long? {
            val smallest = frequencies.filter { it.rankBased && it.value != null && it.value > 0 }
                .groupBy { it.dictionary }
                .map { (_, ranks) -> ranks.minOf { it.value!! } }
            if (smallest.isEmpty()) return null
            return maxOf(1L, Math.round(smallest.size / smallest.sumOf { 1.0 / it }))
        }

        /** The same from only the figures that a list marks as those of the word written in kana (㋕). */
        fun kanaRank(frequencies: List<Frequency>): Long? = shownRank(frequencies.filter { '㋕' in it.display })

        /** For a dictionary cross-reference link (`whole == true`), keeps only exact matches when any exist. */
        fun filterWholeMatch(results: List<LookupResult>, text: String): List<LookupResult> =
            results.filter { it.matchedText == text || it.expression == text || it.reading == text }.ifEmpty { results }
    }
}
