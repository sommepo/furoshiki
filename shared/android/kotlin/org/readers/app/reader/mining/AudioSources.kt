// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.mining

/**
 * The lines of the "Audio sources" setting ([WordAudio.sourcesOf]) as a list to turn on and off
 * and to order. A source that is off is a line behind "#", which every version passes over; a
 * comment that is no source keeps its place and is not shown.
 */
class AudioSources private constructor(private val lines: MutableList<Line>) {
    data class Source(val address: String, val on: Boolean) {
        val builtIn: Boolean get() = address == WordAudio.JPOD
    }

    private class Line(val text: String, var source: Source?)

    val sources: List<Source> get() = lines.mapNotNull { it.source }

    private fun places() = lines.indices.filter { lines[it].source != null }

    fun turn(index: Int, on: Boolean) = set(index, sources[index].copy(on = on))

    fun set(index: Int, source: Source) {
        lines[places()[index]] = Line("", source)
    }

    fun add(address: String) {
        lines += Line("", Source(address.trim(), true))
    }

    fun remove(index: Int) {
        lines.removeAt(places()[index])
    }

    /** Moves a source one place up (-1) or down (1) among the sources. */
    fun move(index: Int, by: Int) {
        val places = places()
        val other = places.getOrNull(index + by) ?: return
        val at = places[index]
        val held = lines[at]
        lines[at] = lines[other]
        lines[other] = held
    }

    fun store(): String = lines.joinToString("\n") { line ->
        line.source?.let { if (it.on) it.address else "# ${it.address}" } ?: line.text
    }

    companion object {
        /** The setting's sources; JapanesePod101 is always listed, off where other sources replaced it. */
        fun of(setting: String): AudioSources {
            val lines = setting.lines().filter { it.isNotBlank() }.map { Line(it, read(it)) }.toMutableList()
            val list = AudioSources(lines)
            if (list.sources.none { it.builtIn }) lines += Line("", Source(WordAudio.JPOD, WordAudio.sourcesOf(setting) == listOf(WordAudio.JPOD)))
            return list
        }

        private fun read(line: String): Source? {
            val text = line.trim()
            if (!text.startsWith("#")) return Source(text, true)
            return off(text)?.let { Source(it, false) }
        }

        /** The source behind a "#", or null for a comment. */
        fun off(line: String): String? =
            line.trim().trimStart('#').trim().takeIf { it == WordAudio.JPOD || Regex("https?://\\S+").matches(it) }

        /** What a list calls a source: JapanesePod101, or its address's host. */
        fun name(address: String): String =
            if (address == WordAudio.JPOD) "JapanesePod101" else address.substringAfter("://").substringBefore('/')
    }
}
