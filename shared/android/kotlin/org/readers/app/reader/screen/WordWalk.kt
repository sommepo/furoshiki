// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.screen

import kotlin.math.abs

/**
 * Word-by-word controller navigation over on-screen text (d-pad reading mode).
 *
 * A word is the longest dictionary match starting at its first character, so the highlight matches
 * what the lookup popup defines. This object is pure geometry and string indexing, independent of
 * dictionaries and views.
 */
object WordWalk {
    /** A slice of a line's text by inclusive UTF-16 start and end offsets. */
    data class Span(val first: Int, val last: Int)

    /**
     * One word on screen, with its source text index, span and drawn bounds. [unknown] is true
     * for a word the shoulder buttons stop at ([isNew]), [common] for one the d-pad passes over
     * ([isCommon]).
     */
    data class Word(
        val text: Int,
        val span: Span,
        val place: Area?,
        val unknown: Boolean = false,
        val common: Boolean = false,
    )

    enum class Way { LEFT, RIGHT, UP, DOWN }

    private fun unitsAt(text: String, offset: Int): Int =
        if (offset + 1 < text.length && Character.isHighSurrogate(text[offset]) && Character.isLowSurrogate(text[offset + 1])) 2 else 1

    private fun readable(text: String, offset: Int): Boolean {
        val cp = Character.codePointAt(text, offset)
        return Character.isLetterOrDigit(cp)
    }

    private const val PARTICLES = "がはをにでともへの"
    private val TOGETHER = setOf(
        "には", "にも", "にて", "では", "でも", "です", "とは", "とも", "とか", "との",
        "のは", "のが", "のを", "のに", "ので", "のも", "への", "もの", "がち", "のみ",
    )

    private fun hiragana(character: Char): Boolean = character in '\u3041'..'\u309F'

    /**
     * Whether the two kana matched at [offset] are a particle and the start of the next word:
     * 命がかかっている is が and かかっている, though がか is a word too. Only after a noun's last
     * character (a letter that is no hiragana), only where the word after the particle ends at
     * least two characters further than the pair, and never for the pairs that are commonly read
     * together there. The desktop's `ParticleAlone` is the same.
     */
    private fun particleAlone(text: String, offset: Int, length: Int, match: (Int, Int) -> Int): Boolean {
        if (length != 2 || offset < 1 || offset + 2 >= text.length) return false
        val before = text[offset - 1]
        if (text[offset] !in PARTICLES || !hiragana(text[offset + 1]) || hiragana(before)) return false
        if (!before.isLetter() && !before.isLowSurrogate()) return false
        if (text.substring(offset, offset + 2) in TOGETHER) return false
        return match(offset + 1, 0) >= 3
    }

    private fun drawn(word: Word): Boolean = word.place != null && !word.place.isEmpty

    /**
     * Splits [text] from [from] into readable words using [match] (longest match length in UTF-16
     * units starting at an offset, or 0 for none, looking at no more than the second number of
     * units; 0 for as many as a lookup takes). A particle after a noun is a word of its own where
     * the longest match would take the start of the next word with it ([particleAlone]). Unmatched readable characters become single-char
     * spans; punctuation, whitespace, and symbols are skipped.
     */
    fun words(text: String, match: (Int, Int) -> Int, from: Int = 0): List<Span> {
        val out = ArrayList<Span>()
        var offset = from.coerceAtLeast(0)
        while (offset < text.length) {
            if (!readable(text, offset)) {
                offset += unitsAt(text, offset)
                continue
            }
            var length = match(offset, 0).coerceIn(0, text.length - offset)
            if (particleAlone(text, offset, length, match)) length = match(offset, 1).coerceIn(0, 1)
            if (length <= 0) length = unitsAt(text, offset)
            out.add(Span(offset, offset + length - 1))
            offset += length
        }
        return out
    }

    /**
     * True for a word the shoulder buttons stop at: one that is not in Anki ([notInAnki]) and is
     * not passed over as common. A word is common when its [rank] in the frequency dictionaries
     * is [skipRank] or lower (1 is the most common word). A word without a rank is never common,
     * and [skipRank] 0 passes no word over.
     */
    fun isNew(notInAnki: Boolean, rank: Long?, skipRank: Int): Boolean {
        if (!notInAnki) return false
        return !isCommon(rank, skipRank)
    }

    /**
     * True for a word the d-pad passes over: its [rank] in the frequency dictionaries is
     * [skipRank] or lower, whether it is in Anki or not. A word without a rank is never common,
     * and [skipRank] 0 passes no word over.
     */
    fun isCommon(rank: Long?, skipRank: Int): Boolean =
        skipRank > 0 && rank != null && rank >= 1 && rank <= skipRank

    /**
     * Initial word index when a line appears: the first new word ([isNew]), else the first word
     * that is not common ([isCommon]), else the first word, restricted to [text] when
     * non-negative. Returns -1 if there is no word.
     */
    fun landing(words: List<Word>, text: Int = -1): Int {
        var first = -1
        var plain = -1
        for (i in words.indices) {
            if (text >= 0 && words[i].text != text) continue
            if (words[i].unknown) return i
            if (first < 0) first = i
            if (plain < 0 && !words[i].common) plain = i
        }
        return if (plain >= 0) plain else first
    }

    /**
     * Next ([by] = 1) or previous ([by] = -1) drawn word that is not common; when every drawn
     * word that way is common, the next drawn word, so the d-pad never stops while there is a
     * word that way. Returns [at] if none exists.
     */
    fun step(words: List<Word>, at: Int, by: Int): Int {
        if (by == 0) return at
        var any = at
        var i = at + by
        while (i in words.indices) {
            if (drawn(words[i])) {
                if (!words[i].common) return i
                if (any == at) any = i
            }
            i += by
        }
        return any
    }

    /** Next or previous drawn word that is new ([isNew]); returns [at] if none exists. */
    fun stepUnknown(words: List<Word>, at: Int, by: Int): Int {
        if (by == 0) return at
        var i = at + by
        while (i in words.indices) {
            if (drawn(words[i]) && words[i].unknown) return i
            i += by
        }
        return at
    }

    /**
     * Nearest drawn word on the adjacent line/column in direction [way], one that is not common
     * when that line has one; returns [at] if none.
     */
    fun nearest(words: List<Word>, at: Int, way: Way): Int {
        if (at !in words.indices || !drawn(words[at])) return at
        val from = words[at].place!!
        val across = way == Way.LEFT || way == Way.RIGHT
        val back = way == Way.LEFT || way == Way.UP
        val fromCenterX = (from.left + from.right) / 2f
        val fromCenterY = (from.top + from.bottom) / 2f

        fun along(to: Area): Float {
            val by = if (across) (to.left + to.right) / 2f - fromCenterX else (to.top + to.bottom) / 2f - fromCenterY
            return if (back) -by else by
        }

        val thick = if (across) from.width else from.height

        fun aside(to: Area): Float {
            val middle = if (across) fromCenterY else fromCenterX
            val low = if (across) to.top else to.left
            val high = if (across) to.bottom else to.right
            return when {
                middle < low -> low - middle
                middle > high -> middle - high
                else -> 0f
            }
        }

        var nearestLine = -1f
        for (i in words.indices) {
            if (i == at || !drawn(words[i])) continue
            val far = along(words[i].place!!)
            if (far > thick * 0.5f && (nearestLine < 0f || far < nearestLine)) {
                nearestLine = far
            }
        }
        if (nearestLine < 0f) return at

        // The closest across in that line, first among its words that are not common.
        fun closest(skipCommon: Boolean): Int {
            var best = at
            var bestAside = 0f
            var bestFar = 0f
            for (i in words.indices) {
                if (i == at || !drawn(words[i]) || (skipCommon && words[i].common)) continue
                val far = along(words[i].place!!)
                if (far <= thick * 0.5f || far > nearestLine + thick * 0.5f) continue
                val off = aside(words[i].place!!)
                if (best == at || off < bestAside || (off == bestAside && far < bestFar)) {
                    best = i
                    bestAside = off
                    bestFar = far
                }
            }
            return best
        }
        val best = closest(skipCommon = true)
        return if (best != at) best else closest(skipCommon = false)
    }

    /** Moves from [at] in direction [way], swapping axes for [vertical] text. */
    fun move(words: List<Word>, at: Int, way: Way, vertical: Boolean): Int {
        val before = if (vertical) Way.UP else Way.LEFT
        val next = if (vertical) Way.DOWN else Way.RIGHT
        if (way == before || way == next) {
            return step(words, at, if (way == next) 1 else -1)
        }
        return nearest(words, at, way)
    }

    /**
     * Expands ([by] > 0) or shrinks ([by] < 0) [span] by one character at its end, staying within
     * one character, [longest] UTF-16 units, the end of [text], and not crossing line breaks.
     */
    fun resized(text: String, span: Span, by: Int, longest: Int): Span {
        if (span.first !in text.indices || span.last < span.first) return span
        if (by > 0) {
            // A line break is passed over with the character after it: a word may go on on the next row.
            var next = span.last + 1
            while (next < text.length && (text[next] == '\n' || text[next] == '\r')) next++
            if (next >= text.length) return span
            val last = next + unitsAt(text, next) - 1
            return if (last - span.first + 1 > longest) span else Span(span.first, last)
        }
        if (by < 0) {
            var last = span.last - 1
            if (last > span.first && Character.isLowSurrogate(text[span.last]) && Character.isHighSurrogate(text[last])) {
                last--
            }
            if (last >= span.first && !(last == span.first && unitsAt(text, span.first) == 2)) {
                return Span(span.first, last)
            }
        }
        return span
    }
}
