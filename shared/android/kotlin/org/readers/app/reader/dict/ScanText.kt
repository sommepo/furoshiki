// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

/**
 * Text replacements made before a lookup (the setting "Text replacements", 2026-12-05): a line a
 * rule, `pattern => replacement`, the pattern a regular expression and the replacement what its
 * matches become ($1...$9 its groups, $0 the match, $$ a dollar sign; nothing after the arrow
 * takes the match out). For text a game hands over with something in the way of its words: a
 * space or a line break inside them, furigana written into the line, a letter said twice.
 *
 * The line itself is not changed: what is looked up is, and [Replaced.sourceLength] says how much
 * of the line a match of the changed text stands for, so the word marked in the line and the
 * word put on a card are the line's own. The same on the desktop (scan_text.cpp).
 */
object ScanText {
    class Rule(val pattern: Regex, val replacement: String)

    /** [text] after the rules, and for each character of it where what it stands for ends in the text before them. */
    class Replaced(val text: String, private val ends: IntArray) {
        /** How many characters of the text before the rules the first [length] of [text] stand for. */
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
                // What takes a match's place stands for all of the match.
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
