// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.view.KeyEvent
import org.json.JSONObject
import java.io.File

/**
 * One-time migration from the legacy standalone shortcut bindings file
 * (`files/action-keys.json`, mapping action names to Android key codes) into the unified
 * controller mapping ([ButtonMap] under Settings › Controls › Controller). After [migrate]
 * transfers existing bindings via [TO_MAP], the legacy file is removed.
 *
 * Also provides [name] for formatting Android key codes into display labels.
 */
object ActionKeys {
    /** Maps each legacy shortcut action name to its controller mapping action ID. */
    val TO_MAP = linkedMapOf(
        "pause" to "reader_pause_game",
        "stats" to "reader_pause_stats",
        "card" to "reader_sentence_card",
        "log" to "reader_backlog",
        "explain" to "reader_explain",
        "ocr_now" to "furoshiki_ocr_read",
        "panel" to "reader_toggle_panel",
        "next_choice" to "reader_next_choice",
        "fast" to "furoshiki_fast_forward",
        "guide" to "furoshiki_guide",
        "guide_done" to "furoshiki_guide_done",
        "quick_menu" to "reader_menu",
        "menu" to "furoshiki_game_menu",
    )

    private fun file(context: Context) = File(context.filesDir, "action-keys.json")

    /** The file's text as actions and their keys; what is no action of ours, or no key, is left out. */
    fun parse(text: String): Map<String, Int> {
        val kept = runCatching { JSONObject(text) }.getOrNull() ?: return emptyMap()
        return kept.keys().asSequence().filter { it in TO_MAP && kept.optInt(it, 0) > 0 }.associateWith { kept.getInt(it) }
    }

    /**
     * Copies legacy shortcut bindings from [assigned] into the global ("all consoles") layer of
     * [ButtonMap]. Legacy bindings previously took precedence over controller screen mappings, so
     * [ButtonMap.assign] overwrites any conflicting binding. Returns true if anything changed.
     */
    fun migrateInto(values: MutableMap<String, Any?>, assigned: Map<String, Int>): Boolean {
        var changed = false
        for ((old, key) in assigned) {
            val action = TO_MAP[old] ?: continue
            if (io.github.sommepo.furoshiki.reader.ButtonMap.assign(values, action, key, null)) changed = true
        }
        return changed
    }

    /** Runs [migrateInto] against reader preferences once and deletes the legacy file. */
    fun migrate(context: Context) {
        val file = file(context)
        if (!file.isFile) return
        runCatching {
            val assigned = parse(file.readText())
            if (assigned.isNotEmpty()) {
                val preferences = io.github.sommepo.furoshiki.reader.ReaderSettings.fresh(context)
                val values = io.github.sommepo.furoshiki.reader.ButtonMap.read(preferences)
                if (migrateInto(values, assigned)) io.github.sommepo.furoshiki.reader.ButtonMap.write(preferences, values)
            }
        }
        file.delete()
    }

    /** The buttons whose name is not Android's own with its prefix taken off. */
    private val NAMES = mapOf(
        KeyEvent.KEYCODE_BUTTON_THUMBL to "L3", KeyEvent.KEYCODE_BUTTON_THUMBR to "R3",
        KeyEvent.KEYCODE_BUTTON_START to "Start", KeyEvent.KEYCODE_BUTTON_SELECT to "Select",
        KeyEvent.KEYCODE_BUTTON_MODE to "Home",
        KeyEvent.KEYCODE_DPAD_UP to "D-pad up", KeyEvent.KEYCODE_DPAD_DOWN to "D-pad down",
        KeyEvent.KEYCODE_DPAD_LEFT to "D-pad left", KeyEvent.KEYCODE_DPAD_RIGHT to "D-pad right",
        KeyEvent.KEYCODE_DPAD_CENTER to "D-pad centre",
    )

    /**
     * Formats an Android key code for display (e.g. "R2", "L3", "D-pad up", "Start",
     * "Button 3", or a readable fallback like "Volume mute" or "F5").
     */
    fun name(key: Int): String = NAMES[key] ?: plainName(KeyEvent.keyCodeToString(key))

    /** Converts Android key names to display labels (e.g. "KEYCODE_BUTTON_R2" -> "R2"). */
    fun plainName(android: String): String {
        val name = android.removePrefix("KEYCODE_")
        val button = name.removePrefix("BUTTON_")
        return when {
            button != name && button.all { it.isDigit() } -> "Button $button"
            // Keep short labels and function keys uppercase as printed (e.g. A1, L1, R2, X, F5).
            button.length <= 2 || button.matches(Regex("[A-Z][0-9]{1,2}")) -> button
            else -> button.lowercase().replace('_', ' ').replaceFirstChar { it.uppercase() }
        }
    }
}
