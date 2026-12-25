// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.replaceText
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
     * Not on the page: the CRT filter has its own, the speed is for writing profiles, and which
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
        key == ANKI_DECK && value.isEmpty() -> "Same as Anki setup"
        key == ANKI_TAGS && value.isEmpty() -> "None"
        kind == CHOICE -> choiceLabels.getOrNull(choices.indexOf(value))?.takeIf { it.isNotEmpty() } ?: said(value)
        else -> value
    }

    fun toJson(): JSONObject = JSONObject().put("key", key).put("label", label).put("kind", kind)
        .put("low", low).put("high", high).put("step", step).put("choices", JSONArray(choices)).put("group", group)
        .put("labels", JSONArray(choices.map { shown(it) })).put("default", default)

    companion object {
        const val SWITCH = 0
        const val NUMBER = 1
        const val CHOICE = 2
        const val TEXT = 3
        const val FOLDER = 4

        const val ANKI_DECK = "anki.deck"
        const val ANKI_TAGS = "anki.tags"

        /**
         * The app's own settings of a console's or a game's cards: its deck, and the tags added to
         * Anki setup's. On every console's page and every game's; no core is handed them.
         */
        fun anki(groups: Map<String, String>): List<PlaySetting> = listOf(
            PlaySetting(ANKI_DECK, "Deck", TEXT, "", group = groups[ANKI_DECK].orEmpty()),
            PlaySetting(ANKI_TAGS, "Extra tags", TEXT, "", group = groups[ANKI_TAGS].orEmpty()),
        )

        // The renderer is shown where a core lists it (the old apps had it); the speed is the
        // menu over a game's Fast forward.
        private val NOT_SHOWN = setOf("picture.crt", "picture.screen", "emulation.speed")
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
         * Per-console default overrides for Android. Empty so every console defaults to its core's
         * native resolution (1×) unless explicitly raised in settings.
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
 * Resolve play settings in order of precedence: game, console, global, core default.
 * Console-specific keys skip the global layer. See home/src/play_settings.h.
 *
 * An object reads the file once and answers from that. Every write reads the file again under a
 * lock (one for the app's processes), makes its change on what the file holds now and writes
 * that: an object made earlier never writes its old copy over a later change.
 */
class PlaySettings(private val file: File) {
    enum class Layer { GAME, CONSOLE, ALL, DEFAULT }

    class Resolved(val value: String, val from: Layer)

    /** How the file was found when it was read. */
    enum class Found {
        /** No file, or an empty one: nothing set. */
        MISSING,
        READ,
        /** There, but it could not be read. It is never replaced. */
        UNREADABLE,
        /** Read, but its text is not a settings object. It is copied aside before it is replaced. */
        DAMAGED,
    }

    /** One setting to write: [value] empty takes it out of its layer. */
    class Change(val key: String, val value: String, val console: String = "", val game: String = "")

    private var root: JSONObject
    var found: Found
        private set

    init {
        val (read, how) = read()
        root = read
        found = how
    }

    private fun read(): Pair<JSONObject, Found> {
        val empty = { JSONObject().put("format", 1) }
        if (!file.exists()) return empty() to Found.MISSING
        val text = try {
            file.readText()
        } catch (_: java.io.IOException) {
            return empty() to Found.UNREADABLE
        }
        if (text.isBlank()) return empty() to Found.MISSING
        return try {
            JSONObject(text) to Found.READ
        } catch (_: org.json.JSONException) {
            empty() to Found.DAMAGED
        }
    }

    private fun layer(console: String, game: String, make: Boolean = false, from: JSONObject = root): JSONObject? {
        var at: JSONObject = from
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

    /** Every game with settings of its own: its console's key and its ID. */
    fun games(): List<Pair<String, String>> {
        val consoles = root.optJSONObject("games") ?: return emptyList()
        return consoles.keys().asSequence().toList().flatMap { console ->
            consoles.optJSONObject(console)?.keys()?.asSequence()?.map { console to it }?.toList().orEmpty()
        }
    }

    /** What any layer (all games, a console, a game) sets [key] to, each value once. */
    fun values(key: String): List<String> {
        val consoles = root.optJSONObject("consoles")?.keys()?.asSequence()?.toList().orEmpty()
        return (listOf(raw(key)) + consoles.map { raw(key, it) } + games().map { (console, game) -> raw(key, console, game) })
            .filter { it.isNotBlank() }.distinct()
    }

    /** What that layer alone holds for [key] (a game's codes and patches, the achievements' login). */
    fun raw(key: String, console: String = "", game: String = ""): String = layer(console, game)?.optString(key).orEmpty()

    /**
     * Sets it in that layer, or (an empty value) takes it out so the next layer shows. False when
     * the file was not written: this object then shows the change, and the file is as it was.
     */
    fun set(key: String, value: String, console: String = "", game: String = ""): Boolean =
        setAll(listOf(Change(key, value, console, game)))

    /** Several settings in one write: all of them are in the file afterwards, or none. */
    fun setAll(changes: List<Change>): Boolean = locked {
        val (latest, how) = read()
        val written = when {
            how == Found.UNREADABLE -> false
            how == Found.DAMAGED && !keepDamaged() -> false
            else -> {
                changes.forEach { apply(latest, it) }
                write(latest)
            }
        }
        if (written) {
            root = latest
            found = Found.READ
        } else {
            changes.forEach { apply(root, it) }
            found = how
        }
        written
    }

    private fun apply(to: JSONObject, change: Change) {
        if (change.value.isEmpty()) {
            layer(change.console, change.game, from = to)?.remove(change.key)
        } else {
            layer(change.console, change.game, make = true, from = to)?.put(change.key, change.value)
        }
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

    /** The damaged file copied beside itself, under a name no earlier copy has. */
    private fun keepDamaged(): Boolean {
        var copy = File(file.path + ".damaged")
        var n = 2
        while (copy.exists()) copy = File(file.path + ".damaged-" + n++)
        return runCatching { file.copyTo(copy) }.isSuccess
    }

    private fun write(whole: JSONObject): Boolean = file.replaceText(whole.toString(1))

    /**
     * Runs [block] with the settings file locked: within this process by [LOCK], between the
     * app's processes (the game plays in its own) by a lock on a file beside the settings.
     */
    private fun <T> locked(block: () -> T): T = synchronized(LOCK) {
        val channel = runCatching {
            file.parentFile?.mkdirs()
            java.io.RandomAccessFile(File(file.path + ".lock"), "rw").channel
        }.getOrNull()
        val lock = runCatching { channel?.lock() }.getOrNull()
        try {
            block()
        } finally {
            runCatching { lock?.release() }
            runCatching { channel?.close() }
        }
    }

    private companion object {
        val LOCK = Any()
    }
}
