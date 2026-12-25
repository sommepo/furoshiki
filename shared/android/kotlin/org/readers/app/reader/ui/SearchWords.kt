// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import org.json.JSONObject

/** Other words that a settings search knows a setting by (shared/settings/search_words.json, by the label in lower case). */
object SearchWords {
    private const val ASSET = "reader/search_words.json"

    @Volatile
    private var table: Map<String, String>? = null

    /** The file's text, for the app's own page; "{}" where it cannot be read. */
    fun json(context: Context): String =
        runCatching { context.assets.open(ASSET).bufferedReader().use { it.readText() } }.getOrDefault("{}")

    /** The other words of each of [labels], in one line. */
    fun of(context: Context, vararg labels: String): String {
        val words = table ?: runCatching {
            val file = JSONObject(json(context))
            file.keys().asSequence().associateWith { file.optString(it) }
        }.getOrDefault(emptyMap()).also { table = it }
        return labels.mapNotNull { words[it.lowercase()] }.joinToString(" ")
    }

    fun split(text: String): List<String> = text.lowercase().split(Regex("[^\\p{L}\\p{N}]+")).filter { it.isNotEmpty() }

    /** Whether each of the typed words begins a word of [text]. */
    fun matches(wanted: List<String>, text: String): Boolean {
        val words = split(text)
        return wanted.all { typed -> words.any { it.startsWith(typed) } }
    }
}
