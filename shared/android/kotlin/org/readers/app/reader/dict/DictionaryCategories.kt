// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import org.json.JSONObject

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

    private val BILINGUAL_TITLE = Regex("jmdict|jitendex|ja-en|和英|english", RegexOption.IGNORE_CASE)
    private val MONOLINGUAL_TITLE = Regex("ja-ja|国語|大辞林|大辞泉|広辞苑|明鏡|新明解|辞苑|実用日本語表現辞典", RegexOption.IGNORE_CASE)

    /**
     * What [title] says the dictionary is, or null: never [EXCLUDE], and nothing for a grammar,
     * names or kanji dictionary by its title ([DictionaryKinds.ofTitle]).
     */
    fun ofTitle(title: String): String? = when {
        DictionaryKinds.ofTitle(title) != null -> null
        BILINGUAL_TITLE.containsMatchIn(title) -> BILINGUAL
        MONOLINGUAL_TITLE.containsMatchIn(title) -> MONOLINGUAL
        else -> null
    }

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
