// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import org.readers.app.reader.model.TextLine

/**
 * Regex text replacements applied before dictionary lookup (the "Text replacements" setting):
 * one rule per line in the form `pattern => replacement` ($1..$9 capture groups, $0 full match,
 * $$ literal dollar sign; an empty replacement deletes matches). Handles game text quirks that
 * break word boundaries, such as embedded spaces, line breaks, inline furigana, or doubled letters.
 *
 * The original line is preserved: replacements apply only to lookup text, and
 * [Replaced.sourceLength] maps matched lengths back to the original text so on-screen highlights
 * and mined cards reference the original line. Matches desktop scan_text.cpp.
 */
object ScanText {
    class Rule(val pattern: Regex, val replacement: String)

    /** Transformed [text] along with end-offset mapping back into the original string. */
    class Replaced(val text: String, private val ends: IntArray) {
        /** Returns how many characters of the original text correspond to the first [length] characters of [text]. */
        fun sourceLength(length: Int): Int = if (length <= 0 || ends.isEmpty()) 0 else ends[minOf(length, ends.size) - 1]
    }

    /** The rules of the setting's lines; a line that is no rule, or whose pattern is not one, is passed over. */
    fun parse(setting: String): List<Rule> = setting.lines().mapNotNull { line ->
        if (line.isBlank() || line.trimStart().startsWith("#")) return@mapNotNull null
        val arrow = line.indexOf("=>")
        if (arrow < 0) return@mapNotNull null
        val pattern = line.substring(0, arrow).trim()
        if (pattern.isEmpty()) return@mapNotNull null
        runCatching { Rule(Regex(pattern), line.substring(arrow + 2).trim()) }.getOrNull()
    }

    fun apply(text: String, rules: List<Rule>): Replaced {
        var current = text
        var ends = IntArray(text.length) { it + 1 }
        for (rule in rules) {
            val out = StringBuilder()
            val next = ArrayList<Int>(current.length)
            var at = 0
            for (match in rule.pattern.findAll(current)) {
                if (match.range.isEmpty()) continue // a pattern that matches nothing changes nothing
                for (i in at until match.range.first) {
                    out.append(current[i])
                    next.add(ends[i])
                }
                // Map every character of the replacement back to the end of the matched span.
                val put = expand(rule.replacement, match)
                out.append(put)
                repeat(put.length) { next.add(ends[match.range.last]) }
                at = match.range.last + 1
            }
            for (i in at until current.length) {
                out.append(current[i])
                next.add(ends[i])
            }
            current = out.toString()
            ends = IntArray(next.size) { next[it] }
        }
        return Replaced(current, ends)
    }

    private val breaks = Rule(Regex("\\r?\\n"), "")

    /**
     * What a lookup scans from a place in a line: the text without its line breaks, so a word the
     * game wraps onto the next row is found whole, then the rules. The ends map back to the line,
     * breaks included. Matches desktop ScanText::ForLookup.
     */
    fun forLookup(text: String, rules: List<Rule>): Replaced = apply(text, listOf(breaks) + rules)

    /**
     * Where a lookup that starts at [offset] in [line] has to stop: the end of the answer it is in
     * for a choice or a menu, whose rows are separate texts, and the end of the text for all else.
     */
    fun lookupEnd(line: TextLine, offset: Int): Int {
        if (!line.isChoice) return line.text.length
        val end = line.text.indexOfAny(charArrayOf('\n', '\r'), offset)
        return if (end < 0) line.text.length else end
    }

    /**
     * What a lookup scans from [offset] in [line], up to [lookupEnd], and no more than [longest]
     * characters of the line. Matches desktop ScanText::ForLookup.
     */
    fun forLookup(line: TextLine, offset: Int, rules: List<Rule>, longest: Int = Int.MAX_VALUE): Replaced {
        val length = minOf(lookupEnd(line, offset) - offset, longest)
        return forLookup(line.text.substring(offset, offset + length), rules)
    }

    private fun expand(replacement: String, match: MatchResult): String {
        if (replacement.indexOf('$') < 0) return replacement
        val out = StringBuilder()
        var i = 0
        while (i < replacement.length) {
            val c = replacement[i]
            if (c == '$' && i + 1 < replacement.length) {
                val n = replacement[i + 1]
                if (n == '$') {
                    out.append('$'); i += 2; continue
                }
                if (n.isDigit()) {
                    out.append(match.groupValues.getOrNull(n - '0').orEmpty()); i += 2; continue
                }
            }
            out.append(c)
            i++
        }
        return out.toString()
    }
}
