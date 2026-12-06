// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import org.json.JSONArray
import org.json.JSONObject

/**
 * Portable JSON format for exporting and importing dictionary configuration across devices:
 * each dictionary by title in lookup order, along with enabled state, popup tab kind ("type"),
 * fold state ("fold"), custom display name, custom CSS, and Anki card category ("category").
 * Shared with desktop (home/src/dictionary_setup.*) so setups transfer between Android, Windows,
 * and Linux where the same dictionaries are installed. Omitted fields mean automatic (or none
 * for name and CSS). Scoped per-game names dictionaries are excluded and managed automatically.
 */
object DictionarySetup {
    /** One installed dictionary, in the lookup order. */
    data class Installed(val id: Long, val title: String, val revision: String, val enabled: Boolean, val names: Boolean)

    /** Per-dictionary overrides keyed by title; null fields mean automatic (or none). */
    data class Own(val kind: String? = null, val fold: String? = null, val name: String? = null, val css: String? = null, val category: String? = null)

    /** One installed dictionary as the file sets it. */
    data class Setting(val id: Long, val title: String, val enabled: Boolean, val own: Own)

    enum class Problem { NOT_A_SETUP, EMPTY, NONE_INSTALLED }

    /**
     * What a file does: every installed dictionary in its new [order] (those the file names in its
     * order, each other one just after the one it follows now, at the top when none does), the
     * [settings] of those it names, the [missing] titles, and how many it does not name ([left]).
     */
    data class Plan(
        val problem: Problem? = null,
        val order: List<Long> = emptyList(),
        val settings: List<Setting> = emptyList(),
        val missing: List<String> = emptyList(),
        val left: Int = 0,
    )

    private val FOLDS = setOf("open", "folded")

    fun write(list: List<Installed>, own: (String) -> Own, written: String): String {
        val dictionaries = JSONArray()
        for (one in list) {
            if (one.names) continue
            val set = own(one.title)
            dictionaries.put(JSONObject().apply {
                put("title", one.title)
                if (one.revision.isNotEmpty()) put("revision", one.revision)
                put("enabled", one.enabled)
                set.kind?.takeIf { it in DictionaryKinds.ALL }?.let { put("type", it) }
                set.fold?.takeIf { it in FOLDS }?.let { put("fold", it) }
                set.name?.takeIf { it.isNotEmpty() }?.let { put("name", it) }
                set.css?.takeIf { it.isNotEmpty() }?.let { put("css", it) }
                set.category?.takeIf { it in DictionaryCategories.ALL }?.let { put("category", it) }
            })
        }
        return JSONObject()
            .put("format", 1)
            .put("furoshiki", "dictionary-setup")
            .put("written", written)
            .put("dictionaries", dictionaries)
            .toString(1)
    }

    fun read(text: String, installed: List<Installed>): Plan {
        val root = runCatching { JSONObject(text) }.getOrNull()
        val array = root?.optJSONArray("dictionaries")
        if (root == null || root.optString("furoshiki") != "dictionary-setup" || array == null) return Plan(Problem.NOT_A_SETUP)
        // The file's dictionaries by title, the first of a title counting.
        val byTitle = LinkedHashMap<String, JSONObject>()
        for (i in 0 until array.length()) {
            val one = array.optJSONObject(i) ?: continue
            val title = one.optString("title")
            if (title.isNotEmpty() && title !in byTitle) byTitle[title] = one
        }
        if (byTitle.isEmpty()) return Plan(Problem.EMPTY)
        val named = HashMap<String, MutableList<Long>>()
        val after = HashMap<Long, MutableList<Long>>()
        val top = ArrayList<Long>()
        var last = -1L
        val settings = ArrayList<Setting>()
        val present = HashSet<String>()
        var left = 0
        for (one in installed) {
            val entry = if (one.names) null else byTitle[one.title]
            if (entry == null) {
                if (!one.names) left++
                (if (last < 0) top else after.getOrPut(last) { ArrayList() }).add(one.id)
                continue
            }
            present += one.title
            named.getOrPut(one.title) { ArrayList() } += one.id
            last = one.id
            fun pick(key: String, known: Collection<String>) = entry.optString(key).takeIf { it in known }
            settings += Setting(
                one.id, one.title, entry.optBoolean("enabled", true),
                Own(
                    kind = pick("type", DictionaryKinds.ALL),
                    fold = pick("fold", FOLDS),
                    name = entry.optString("name").takeIf { it.isNotEmpty() },
                    css = entry.optString("css").takeIf { it.isNotEmpty() },
                    category = pick("category", DictionaryCategories.ALL),
                )
            )
        }
        val order = ArrayList<Long>(top)
        val missing = ArrayList<String>()
        for (title in byTitle.keys) {
            val ids = named[title]
            if (ids == null) {
                missing += title
                continue
            }
            for (id in ids) {
                order += id
                after[id]?.let { order += it }
            }
        }
        if (settings.isEmpty()) return Plan(Problem.NONE_INSTALLED, missing = missing, left = left)
        return Plan(null, order, settings, missing, left)
    }

    /** The five settings' texts (title → value JSON objects) with [settings] put in. */
    data class Texts(val kinds: String?, val categories: String?, val folds: String?, val names: String?, val css: String?)

    fun applied(now: Texts, settings: List<Setting>): Texts {
        fun json(text: String?) = runCatching { JSONObject(text ?: "{}") }.getOrDefault(JSONObject())
        val kinds = json(now.kinds)
        val categories = json(now.categories)
        val folds = json(now.folds)
        val names = json(now.names)
        val css = json(now.css)
        for (one in settings) {
            fun JSONObject.set(value: String?) {
                if (value == null) remove(one.title) else put(one.title, value)
            }
            kinds.set(one.own.kind)
            categories.set(one.own.category)
            folds.set(one.own.fold)
            names.set(one.own.name)
            css.set(one.own.css)
        }
        return Texts(kinds.toString(), categories.toString(), folds.toString(), names.toString(), css.toString())
    }
}
