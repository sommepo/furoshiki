// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import java.io.File
import org.readers.app.reader.Net

/**
 * The dictionaries offered to somebody without any: words, kanji and word frequency, all licensed
 * CC BY-SA 4.0. Each can be left out. Downloaded in order by setup and the Dictionaries screen and
 * imported via [DictionaryImporter]. The addresses and sizes are defined here and nowhere else.
 */
object RecommendedDictionaries {
    data class Entry(
        /** As the screens call it. */
        val name: String,
        /** What it is for: [WORDS], [KANJI] or [FREQUENCY]. */
        val kind: String,
        /** Where its newest Yomitan archive is; a release's "latest" address, which redirects. */
        val url: String,
        /** The file it is kept as while it is downloaded and imported. */
        val file: String,
        /** About how large the download is, for what is said before it starts. */
        val downloadBytes: Long,
        /** About how much free space the download and its import need together. */
        val spaceBytes: Long,
        /** How an installed dictionary's title begins when it is this one ("JMdict [2025-06-01]"). */
        val titleStart: String,
    )

    private const val MB = 1024L * 1024

    const val WORDS = "words"
    const val KANJI = "kanji"
    const val FREQUENCY = "frequency"

    val ALL = listOf(
        // JMdict for Yomitan (yomidevs/jmdict-yomitan), from JMdict's data (EDRDG): CC BY-SA 4.0.
        Entry(
            name = "JMdict", kind = WORDS,
            url = "https://github.com/yomidevs/jmdict-yomitan/releases/latest/download/JMdict_english.zip",
            file = "JMdict_english.zip", downloadBytes = 15 * MB, spaceBytes = 120 * MB, titleStart = "JMdict",
        ),
        // KANJIDIC for Yomitan (yomidevs/jmdict-yomitan), from KANJIDIC2's data (EDRDG): CC BY-SA 4.0.
        Entry(
            name = "KANJIDIC", kind = KANJI,
            url = "https://github.com/yomidevs/jmdict-yomitan/releases/latest/download/KANJIDIC_english.zip",
            file = "KANJIDIC_english.zip", downloadBytes = 1 * MB, spaceBytes = 12 * MB, titleStart = "KANJIDIC",
        ),
        // Jiten's global word frequency (jiten.moe): CC BY-SA 4.0.
        Entry(
            name = "Jiten", kind = FREQUENCY,
            url = "https://api.jiten.moe/api/frequency-list/download?downloadType=yomitan",
            file = "jiten_freq_global.zip", downloadBytes = 8 * MB, spaceBytes = 60 * MB, titleStart = "Jiten",
        ),
    )

    /** Whether [entry] is among the installed dictionaries' [titles]: by how its title begins, whatever its date. */
    fun installed(entry: Entry, titles: Collection<String>): Boolean = titles.any { title ->
        val said = title.trim()
        // Jitendex is a word dictionary: its name only begins like Jiten's.
        said.startsWith(entry.titleStart, ignoreCase = true) && (entry.kind == WORDS || !isJitendex(said))
    }

    private fun isJitendex(title: String) = title.trim().startsWith("Jitendex", ignoreCase = true)

    /** The recommended dictionaries not installed yet, in the order they are downloaded. */
    fun missing(titles: Collection<String>, all: List<Entry> = ALL): List<Entry> = all.filter { !installed(it, titles) }

    /** Those of [entries] chosen before the user says: all but a word dictionary beside an installed Jitendex. */
    fun chosenAtFirst(entries: List<Entry>, titles: Collection<String>): List<Entry> =
        entries.filter { it.kind != WORDS || titles.none(::isJitendex) }

    /** The download's size in megabytes, at least 1. */
    fun megabytes(entries: List<Entry>): Int = ((entries.sumOf { it.downloadBytes } + MB / 2) / MB).toInt().coerceAtLeast(1)

    /** What downloads a file ([Net.download]'s arguments): the network on a device, something else in tests. */
    @Volatile
    var downloader: (url: String, to: File, keepGoing: () -> Boolean, progress: (Long, Long) -> Unit) -> Unit =
        { url, to, keepGoing, progress -> Net.download(url, to, keepGoing, progress = progress) }
}
