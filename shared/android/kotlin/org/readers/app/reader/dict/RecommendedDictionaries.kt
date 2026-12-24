// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import java.io.File
import org.readers.app.reader.Net

/**
 * Default recommended dictionaries offered when no dictionaries are installed: a word dictionary
 * and a kanji dictionary, both licensed CC BY-SA 4.0. Downloaded in order by setup and the
 * Dictionaries screen and imported via [DictionaryImporter].
 * **The URLs and sizes are defined here and nowhere else.**
 */
object RecommendedDictionaries {
    data class Entry(
        /** As the screens call it. */
        val name: String,
        /** What it is for, in a word: "words", "kanji". */
        val kind: String,
        /** Where its newest Yomitan archive is; a release's "latest" address, which redirects. */
        val url: String,
        /** The file it is kept as while it is downloaded and imported. */
        val file: String,
        /** About how large the download is, for what is said before it starts. */
        val downloadBytes: Long,
        /** About how much free space the download and its import need together. */
        val spaceBytes: Long,
        /** How an installed dictionary's title begins when it is this one ("Jitendex.org [2025-06-01]"). */
        val titleStart: String,
    )

    private const val MB = 1024L * 1024

    val ALL = listOf(
        // Jitendex, by Stephen Kraus, from JMdict's data (EDRDG): CC BY-SA 4.0.
        Entry(
            name = "Jitendex", kind = "words",
            url = "https://github.com/stephenmk/stephenmk.github.io/releases/latest/download/jitendex-yomitan.zip",
            file = "jitendex-yomitan.zip", downloadBytes = 39 * MB, spaceBytes = 220 * MB, titleStart = "Jitendex",
        ),
        // KANJIDIC for Yomitan (yomidevs/jmdict-yomitan), from KANJIDIC2's data (EDRDG): CC BY-SA 4.0.
        Entry(
            name = "KANJIDIC", kind = "kanji",
            url = "https://github.com/yomidevs/jmdict-yomitan/releases/latest/download/KANJIDIC_english.zip",
            file = "KANJIDIC_english.zip", downloadBytes = 1 * MB, spaceBytes = 12 * MB, titleStart = "KANJIDIC",
        ),
    )

    /** Whether [entry] is among the installed dictionaries' [titles]: by how its title begins, whatever its date. */
    fun installed(entry: Entry, titles: Collection<String>): Boolean =
        titles.any { it.trim().startsWith(entry.titleStart, ignoreCase = true) }

    /** The recommended dictionaries not installed yet, in the order they are downloaded. */
    fun missing(titles: Collection<String>, all: List<Entry> = ALL): List<Entry> = all.filter { !installed(it, titles) }

    /** The download's size in round megabytes, at least 1 ("about 40 MB" is said from it). */
    fun megabytes(entries: List<Entry>): Int {
        val whole = entries.sumOf { it.downloadBytes }
        val exact = ((whole + MB / 2) / MB).toInt().coerceAtLeast(1)
        // To the nearest ten above ten: the files grow a little with each release.
        return if (exact > 10) (exact + 5) / 10 * 10 else exact
    }

    /** What downloads a file ([Net.download]'s arguments): the network on a device, something else in tests. */
    @Volatile
    var downloader: (url: String, to: File, keepGoing: () -> Boolean, progress: (Long, Long) -> Unit) -> Unit =
        { url, to, keepGoing, progress -> Net.download(url, to, keepGoing, progress = progress) }
}
