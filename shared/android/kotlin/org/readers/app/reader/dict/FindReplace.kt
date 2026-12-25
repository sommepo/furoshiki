// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

/**
 * The lines of the "Text replacements" setting ([ScanText.parse]) as pairs to find and replace.
 * A pair is plain text unless it was written as a regular expression; both are stored as the same
 * `pattern => replacement` lines as before, so an older version still reads them. A line that is
 * no pair (a comment) keeps its place and is not shown.
 */
class FindReplace private constructor(private val lines: MutableList<Line>) {
    class Pair(val find: String, val replace: String, val pattern: Boolean) {
        /** False for a pattern that is no regular expression: it is passed over in lookups. */
        val works: Boolean get() = !pattern || runCatching { Regex(find) }.isSuccess
    }

    private class Line(val text: String, val pair: Pair?)

    val pairs: List<Pair> get() = lines.mapNotNull { it.pair }

    private fun place(index: Int): Int = lines.indices.filter { lines[it].pair != null }[index]

    fun add(pair: Pair) {
        lines += Line(write(pair), pair)
    }

    fun set(index: Int, pair: Pair) {
        lines[place(index)] = Line(write(pair), pair)
    }

    fun remove(index: Int) {
        lines.removeAt(place(index))
    }

    fun store(): String = lines.joinToString("\n") { it.text }

    companion object {
        fun of(setting: String): FindReplace =
            FindReplace(setting.lines().filter { it.isNotBlank() }.map { Line(it, read(it)) }.toMutableList())

        private fun read(line: String): Pair? {
            if (line.trimStart().startsWith("#")) return null
            val arrow = line.indexOf("=>")
            if (arrow < 0) return null
            val pattern = line.substring(0, arrow).trim()
            if (pattern.isEmpty()) return null
            val replacement = line.substring(arrow + 2).trim()
            val find = plain(pattern)
            // A replacement with a group ($1) belongs to a pattern, whatever the pattern looks like.
            val replace = replacement.replace("$$", "\u0000").takeIf { '$' !in it }?.replace('\u0000', '$')
            return if (find != null && replace != null) Pair(find, replace, false) else Pair(pattern, replacement, true)
        }

        private fun write(pair: Pair): String =
            if (pair.pattern) "${pair.find.trim()} => ${pair.replace.trim()}"
            else "${escape(pair.find)} => ${pair.replace.trim().replace("$", "$$")}"

        private const val SPECIAL = "\\^$.|?*+()[]{}#"

        /** [text] as a pattern that matches just that: white space and "=" by number, as a line is trimmed and split at "=>". */
        private fun escape(text: String): String = buildString {
            for (c in text) when {
                c.isWhitespace() || c == '=' -> append("\\x{").append(c.code.toString(16)).append('}')
                c in SPECIAL -> append('\\').append(c)
                else -> append(c)
            }
        }

        /** The text that [pattern] matches, where it matches one text only; null for a real pattern. */
        private fun plain(pattern: String): String? {
            val out = StringBuilder()
            var i = 0
            while (i < pattern.length) {
                val c = pattern[i]
                if (c != '\\') {
                    if (c in SPECIAL && c != '#') return null
                    out.append(c)
                    i++
                    continue
                }
                val next = pattern.getOrNull(i + 1) ?: return null
                if (next == 'x' && pattern.getOrNull(i + 2) == '{') {
                    val end = pattern.indexOf('}', i)
                    val code = if (end < 0) null else pattern.substring(i + 3, end).toIntOrNull(16)
                    out.append(code?.takeIf { it in 1..0xFFFF }?.toChar() ?: return null)
                    i = end + 1
                } else {
                    if (next.isLetterOrDigit()) return null
                    out.append(next)
                    i += 2
                }
            }
            return out.toString()
        }
    }
}
