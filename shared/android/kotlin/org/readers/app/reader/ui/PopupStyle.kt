// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.SharedPreferences
import org.json.JSONObject
import org.readers.app.reader.ReaderSettings

/**
 * Serializes and imports portable popup style JSON files (matching desktop `home/src/popup_style.h`),
 * covering theme, unknown-word marking, lookup count display, custom CSS, and layout options:
 *   { "format": 1, "kind": "reader-popup-style", "theme": "yomitan-dark",
 *     "markUnknown": true, "lookups": "where", "css": "...",
 *     "look": { "opacity": 85, "radius": -1, "compact": 2, "hideTags": false, "portrait": "small" },
 *     "design": { "base": "yomitan-dark", "values": { "custom.ground": "#fffbf8f1" } } }
 * "design" is what the popup's editor changed on the style ([designs]); "css" has its stylesheet
 * too, for a program without the editor.
 */
object PopupStyle {
    private val THEMES = listOf(ReaderSettings.POPUP_THEME_AUTO, "console") + ReaderSettings.POPUP_THEMES
    private val LOOKUPS = listOf("count", "where", "off")

    /** The changes of an app's popup editor, in a style file and out of it. */
    interface Designs {
        /** The changes to the style in use as a style file has them; null without any. */
        fun design(): JSONObject?

        /** Their stylesheet, for a program that knows no designs. */
        fun css(): String

        /** Takes a file's design into the settings; returns [css] without the part made from it. */
        fun take(design: JSONObject, css: String): String
    }

    var designs: Designs? = null

    fun export(settings: ReaderSettings): JSONObject = JSONObject()
        .put("format", 1)
        .put("kind", "reader-popup-style")
        .put("theme", settings.popupTheme)
        .put("markUnknown", settings.popupMarkUnknown)
        .put("lookups", settings.popupLookups)
        .put("css", listOf(settings.preferences.getString(ReaderSettings.KEY_POPUP_CSS, "")!!, designs?.css().orEmpty()).filter { it.isNotEmpty() }.joinToString("\n"))
        // Since the looks' own settings: a reader from before them passes these by.
        .put("look", settings.popupLook)
        .apply { designs?.design()?.let { put("design", it) } }

    /** Takes [style] into the settings; what went wrong, or null. */
    fun import(style: JSONObject, preferences: SharedPreferences): String? {
        if (style.optString("kind") != "reader-popup-style" || style.optInt("format") != 1) {
            return "not a popup style file"
        }
        val css = style.optString("css")
        val design = style.optJSONObject("design")
        val ownCss = designs?.let { if (design != null) it.take(design, css) else css } ?: css
        preferences.edit().apply {
            ReaderSettings.currentPopupTheme(style.optString("theme")).takeIf { it in THEMES }?.let { putString(ReaderSettings.KEY_POPUP_THEME, it) }
            if (style.has("markUnknown")) putBoolean(ReaderSettings.KEY_POPUP_MARK_UNKNOWN, style.optBoolean("markUnknown", true))
            style.optString("lookups").takeIf { it in LOOKUPS }?.let { putString(ReaderSettings.KEY_POPUP_LOOKUPS, it) }
            putString(ReaderSettings.KEY_POPUP_CSS, ownCss)
            style.optJSONObject("look")?.let { look ->
                if (look.has("opacity")) putInt(ReaderSettings.KEY_POPUP_OPACITY, look.optInt("opacity").coerceIn(0, 100))
                if (look.has("radius")) putInt(ReaderSettings.KEY_POPUP_RADIUS, look.optInt("radius", -1).coerceIn(-1, 28))
                if (look.has("compact")) putInt(ReaderSettings.KEY_POPUP_COMPACT, look.optInt("compact").coerceIn(0, 9))
                if (look.has("width")) putInt(ReaderSettings.KEY_POPUP_WIDTH, look.optInt("width").coerceIn(0, 900))
                look.optString("glossary").takeIf { it == "full" || it == "compact" }?.let { putString(ReaderSettings.KEY_POPUP_GLOSSARY, it) }
                look.optString("pitch").takeIf { it in listOf("over", "graph", "text", "number", "all", "off") }
                    ?.let { putString(ReaderSettings.KEY_POPUP_PITCH, it) }
                if (look.has("hideTags")) putBoolean(ReaderSettings.KEY_POPUP_HIDE_TAGS, look.optBoolean("hideTags"))
                look.optString("portrait").takeIf { it in listOf("small", "large", "off") }?.let { putString(ReaderSettings.KEY_POPUP_PORTRAIT, it) }
            }
        }.apply()
        return null
    }
}
