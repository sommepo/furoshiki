// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import java.io.File
import org.json.JSONArray
import org.json.JSONObject

/** A setting a core understands (cores/reader_core.h, reader_core_setting). */
class PlaySetting(
    val key: String,
    val label: String,
    val kind: Int,
    val default: String,
    val low: Double = 0.0,
    val high: Double = 0.0,
    val step: Double = 0.0,
    val choices: List<String> = emptyList(),
    /** Its group on a console's page ("Graphics": cores/setting_groups.json), or empty. */
    val group: String = "",
    /** What each of [choices] is called, where the core names them (its `choice_labels`); else made from the value. */
    val choiceLabels: List<String> = emptyList(),
) {
    /** One every console has; a console's own key begins with its console's. */
    val common get() = key.startsWith("picture.") || key.startsWith("sound.") || key.startsWith("emulation.")

    /**
     * Not on the page: the CRT picture has its own, the speed is for writing profiles, and which
     * way a core draws here is settled by what works on Android.
     */
    // A renderer is a choice only where the core names more than one.
    val hidden get() = key in NOT_SHOWN || kind == TEXT || kind == FOLDER || (key == "picture.renderer" && choices.size < 2)

    /**
     * A row of the Consoles page: not [hidden], and not a console's wide picture (`<console>.wide`),
     * which is Settings › Display › Widescreen's, one row for every console (Wide); it is handed to
     * the core all the same.
     */
    val onPage get() = !hidden && !key.endsWith(".wide")

    /**
     * The value as the page shows it, as the desktop says it (home/src/play_settings.cpp, Said): a
     * switch On or Off, the resolution with ×, the volume in percent, a choice by its name where the
     * core gives one, else its value without the underscore it is written with, capitalised
     * ("top_bottom" as "Top bottom"), never the raw word.
     */
    fun shown(value: String): String = when {
        kind == SWITCH -> if (value == "1") "On" else "Off"
        key == "picture.resolution" -> "$value×"
        key == "sound.volume" || key in PERCENT_KEYS -> "$value%"
        key == "nds.gap" -> if (value.toIntOrNull() == 0) "Off" else "$value px"
        key == "psvita.loading_delay" -> "$value ms"
        kind == CHOICE -> choiceLabels.getOrNull(choices.indexOf(value))?.takeIf { it.isNotEmpty() } ?: said(value)
        else -> value
    }

    fun toJson(): JSONObject = JSONObject().put("key", key).put("label", label).put("kind", kind)
        .put("low", low).put("high", high).put("step", step).put("choices", JSONArray(choices)).put("group", group)
        .put("labels", JSONArray(choices.map { shown(it) }))

    companion object {
        const val SWITCH = 0
        const val NUMBER = 1
        const val CHOICE = 2
        const val TEXT = 3
        const val FOLDER = 4

        // The renderer is shown where a core lists it (the old apps had it); the speed is the
        // menu over a game's Fast forward.
        private val NOT_SHOWN = setOf("picture.crt", "emulation.speed")
        private val PERCENT_KEYS = setOf(
            "ps2.cas_sharpness", "ps2.shade_brightness", "ps2.shade_contrast",
            "ps2.shade_saturation", "ps2.shade_gamma", "switch.fsr_sharpness", "switch.sample_shading",
        )

        /** A choice's own word as words, where the core gives it no name: "top_bottom" as "Top bottom". */
        fun said(value: String): String {
            val words = value.replace('_', ' ')
            return if (words.isNotEmpty() && words == words.lowercase()) words.replaceFirstChar { it.uppercase() } else words
        }

        /** What the common settings are called, where a core gives no label. */
        private val LABELS = mapOf(
            "picture.resolution" to "Internal resolution",
            "picture.aspect" to "Aspect ratio",
            // A renderer applies from the next game: the page says so when it is changed, not here.
            "picture.renderer" to "Renderer",
            "picture.vsync" to "Vertical sync",
            "picture.frame_limit" to "Limit frame rate",
            "sound.volume" to "Volume",
        )

        /**
         * Where this app starts a console elsewhere than its core does (GameActivity). None since
         * 2026-11-24: every console's resolution is 1× unless the user chose more (the 3DS was 3×).
         */
        private val DEFAULTS_HERE = emptyMap<String, Map<String, String>>()

        /**
         * The groups of a console's page from cores/setting_groups.json (assets front/): each
         * key's group, by `groups` in the page's order.
         */
        fun groups(table: JSONObject): Map<String, String> {
            val out = LinkedHashMap<String, String>()
            val list = table.optJSONArray("groups") ?: return out
            for (at in 0 until list.length()) {
                val group = list.getJSONObject(at)
                val keys = group.optJSONArray("keys") ?: continue
                for (one in 0 until keys.length()) out[keys.getString(one)] = group.getString("name")
            }
            return out
        }

        /** The settings in a core's description (GameNative.info), as this app has them. */
        fun list(console: String, info: JSONObject, groups: Map<String, String> = emptyMap()): List<PlaySetting> {
            val list = info.optJSONArray("settings") ?: return emptyList()
            return List(list.length()) { at ->
                val one = list.getJSONObject(at)
                val key = one.getString("key")
                val choices = one.optJSONArray("choices")
                PlaySetting(
                    // Here every setting is from the next game: the page says so once.
                    key, one.optString("label").removeSuffix(" (from the next game)").ifEmpty { LABELS[key] ?: key },
                    one.optInt("kind"),
                    DEFAULTS_HERE[console]?.get(key) ?: one.optString("default"), one.optDouble("low", 0.0),
                    one.optDouble("high", 0.0), one.optDouble("step", 0.0),
                    if (choices == null) emptyList() else List(choices.length()) { choices.getString(it) },
                    groups[key] ?: "",
                    one.optJSONArray("choice_labels")?.let { names -> List(names.length()) { names.optString(it) } } ?: emptyList(),
                )
            }
        }
    }
}

/**
 * Settings for playing, as the desktop program's (home/docs/one-program.md, "Settings", and
 * home/src/play_settings.h): one file of the same form, each setting looked up in layers and the
 * first that has it winning: this game, this console, all consoles, the core's own default. A
 * console's own setting is never taken from all consoles' layer. The page writes the file and
 * GameActivity reads it as a game starts, so no process keeps an old copy.
 */
class PlaySettings(private val file: File) {
    enum class Layer { GAME, CONSOLE, ALL, DEFAULT }

    class Resolved(val value: String, val from: Layer)

    private val root: JSONObject = try {
        JSONObject(file.readText())
    } catch (_: Exception) {
        JSONObject().put("format", 1)
    }

    private fun layer(console: String, game: String, make: Boolean = false): JSONObject? {
        var at: JSONObject = root
        val path = when {
            game.isNotEmpty() -> listOf("games", console, game)
            console.isNotEmpty() -> listOf("consoles", console)
            else -> listOf("all")
        }
        for (name in path) {
            at = at.optJSONObject(name) ?: if (make) JSONObject().also { at.put(name, it) } else return null
        }
        return at
    }

    fun isSet(key: String, console: String = "", game: String = ""): Boolean =
        layer(console, game)?.optString(key).orEmpty().isNotEmpty()

    fun value(setting: PlaySetting, console: String, game: String = ""): Resolved {
        fun of(console: String, game: String) = layer(console, game)?.optString(setting.key).orEmpty()
        if (game.isNotEmpty()) of(console, game).takeIf { it.isNotEmpty() }?.let { return Resolved(it, Layer.GAME) }
        if (console.isNotEmpty()) of(console, "").takeIf { it.isNotEmpty() }?.let { return Resolved(it, Layer.CONSOLE) }
        if (setting.common || console.isEmpty()) of("", "").takeIf { it.isNotEmpty() }?.let { return Resolved(it, Layer.ALL) }
        return Resolved(setting.default, Layer.DEFAULT)
    }

    /** What that layer alone holds for [key] (a game's codes and patches, the achievements' login). */
    fun raw(key: String, console: String = "", game: String = ""): String = layer(console, game)?.optString(key).orEmpty()

    /** Sets it in that layer, or (an empty value) takes it out so the next layer shows. */
    fun set(key: String, value: String, console: String = "", game: String = "") {
        if (value.isEmpty()) {
            layer(console, game)?.remove(key)
        } else {
            layer(console, game, make = true)?.put(key, value)
        }
        save()
    }

    /**
     * What a core is to be handed for a game. Only what was set: a core's defaults are its own,
     * and on Android some are not those it lists (cores/libretro/libretro_core.h).
     */
    fun valuesFor(console: String, game: String, settings: List<PlaySetting>): List<Pair<String, String>> =
        settings.filter { !it.hidden }.mapNotNull { setting ->
            value(setting, console, game).takeIf { it.from != Layer.DEFAULT }?.let { setting.key to it.value }
        }

    /** A layer as the page shows it, each setting with what it comes to there. */
    fun page(settings: List<PlaySetting>, console: String, game: String = ""): JSONArray {
        val out = JSONArray()
        for (setting in settings) {
            val here = isSet(setting.key, console, game)
            val resolved = value(setting, console, game)
            val shown = setting.shown(resolved.value)
            out.put(
                setting.toJson().put("value", resolved.value).put("shown", shown).put("set", here).put(
                    "from",
                    when {
                        here -> ""
                        resolved.from == Layer.CONSOLE -> "Console setting"
                        resolved.from == Layer.ALL -> "All consoles"
                        console.isEmpty() -> "Per console"
                        else -> "Default"
                    },
                )
            )
        }
        return out
    }

    private fun save() {
        val partial = File(file.path + ".new")
        partial.writeText(root.toString(1))
        partial.renameTo(file)
    }
}
