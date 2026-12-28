// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import org.json.JSONObject
import org.readers.app.reader.NativeLogic

/**
 * Configured Anki card categories for dictionaries, keyed by title: [MONOLINGUAL] or [BILINGUAL]
 * (used by {monolingual-definition} and {bilingual-definition} to pick the first matching
 * dictionary), [EXCLUDE] (omitted from general card glossaries except explicit
 * {single-glossary-...}), or [NONE]. Dictionaries without an explicit category fall back to
 * title heuristics ([ofTitle]). Stored as a title-to-category JSON object in
 * reader_dictionary_categories, matching desktop ReaderSettings::DictionaryCategories and
 * CardBuilder::CategoryOf.
 */
object DictionaryCategories {
    const val MONOLINGUAL = "monolingual"
    const val BILINGUAL = "bilingual"
    const val EXCLUDE = "exclude"
    const val NONE = "none"
    val ALL = listOf(NONE, MONOLINGUAL, BILINGUAL, EXCLUDE)

    /**
     * What [title] says the dictionary is, or null: never [EXCLUDE], and nothing for a grammar,
     * names or kanji dictionary by its title ([DictionaryKinds.ofTitle]).
     */
    fun ofTitle(title: String): String? = NativeLogic.categoryOfTitle(title).ifEmpty { null }

    /** Resolves the card category for [title]: explicit override in [chosen] ([NONE] yields null), else title heuristic (null for scoped names dictionaries). */
    fun of(title: String, chosen: Map<String, String>, scoped: Boolean = false): String? =
        if (title in chosen) chosen[title].takeIf { it != NONE } else if (scoped) null else ofTitle(title)

    /** The setting's text as a map; categories it does not know are left out. */
    fun parse(text: String?): Map<String, String> {
        if (text.isNullOrBlank()) return emptyMap()
        val json = runCatching { JSONObject(text) }.getOrNull() ?: return emptyMap()
        val out = HashMap<String, String>()
        for (key in json.keys()) json.optString(key).takeIf { it in ALL }?.let { out[key] = it }
        return out
    }

    /** [chosen] with [title]'s category set ([category] null: none), as the setting's text. */
    fun with(chosen: Map<String, String>, title: String, category: String?): String {
        val out = JSONObject()
        for ((key, value) in chosen) if (key != title) out.put(key, value)
        if (category != null && category in ALL) out.put(title, category)
        return out.toString()
    }
}
