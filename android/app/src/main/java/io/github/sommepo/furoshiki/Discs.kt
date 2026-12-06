// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import java.io.File

/**
 * Groups multi-disc games into a single library entry. Disc files share the same folder and base
 * name differing only by "(Disc N)" (Redump naming). The library lists the first disc, passes the
 * remaining discs to the core on startup for disc switching, and remembers the last active disc.
 */
object Discs {
    private val DISC = Regex("""\s*\((?:Disc|Disk|CD)\s*(\d+)(?:\s+of\s+\d+)?\)""", RegexOption.IGNORE_CASE)

    /** Returns the disc number parsed from the filename, or null for single-disc games. */
    fun number(name: String): Int? = DISC.find(name)?.groupValues?.get(1)?.toIntOrNull()

    /** Returns the lowercase path without the disc suffix, matching all discs of the same game. */
    fun groupKey(path: String): String {
        val file = File(path)
        return File(file.parentFile, DISC.replace(file.name, "")).path.lowercase()
    }

    /** Removes the " (Disc N)" suffix from a title. */
    fun withoutDisc(title: String): String = DISC.replace(title, "").trim()

    /**
     * Returns all sibling disc files belonging to the same game as [path], sorted by disc number.
     * Returns only [path] for single-disc games.
     */
    fun of(path: String): List<String> {
        val file = File(path)
        if (number(file.name) == null) return listOf(path)
        val key = groupKey(path)
        val ext = file.extension.lowercase()
        val found = file.parentFile?.listFiles().orEmpty()
            .filter { it.isFile && it.extension.lowercase() == ext && number(it.name) != null && groupKey(it.path) == key }
            .sortedBy { number(it.name) }
            .map { it.path }
        return if (path in found) found else listOf(path) + found
    }
}
