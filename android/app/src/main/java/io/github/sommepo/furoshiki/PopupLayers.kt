// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.PopupLayer
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.ui.PopupPage
import io.github.sommepo.furoshiki.reader.ui.PopupStyle
import org.json.JSONObject

/**
 * What the popup's editor sets, for all consoles, one console or one game. All consoles' style,
 * opacity and text size are the reader's own settings (Settings › Popup has them too); a console's
 * and a game's are in the layers of [PlaySettings]. What was changed on a style, its font and its
 * colours, is in the layers for all three, by the style's name ([CUSTOM]), so each style keeps its
 * own changes. The desktop keeps the same values in design files (home/src/popup_style.cpp).
 */
class PopupLayers(private val context: Context, private val play: PlaySettings, private val settings: ReaderSettings) {
    /** The style's name on that layer, resolved: never "auto". */
    fun style(console: String = "", game: String = ""): String = settings.themeOf(saved(console, game))

    /** The style as it is chosen there: a theme's name, "console" or "auto". */
    fun saved(console: String = "", game: String = ""): String =
        layered(THEME, console, game) ?: ReaderSettings.currentPopupTheme(settings.preferences.getString(ReaderSettings.KEY_POPUP_THEME, "kon")) ?: "kon"

    fun opacity(console: String = "", game: String = ""): Int =
        (layered(OPACITY, console, game)?.toIntOrNull() ?: settings.preferences.all[ReaderSettings.KEY_POPUP_OPACITY]?.toString()?.toIntOrNull()
            ?: ReaderSettings.POPUP_OPACITY_DEFAULT).coerceIn(0, 100)

    fun scale(console: String = "", game: String = ""): Int =
        (layered(SCALE, console, game)?.toIntOrNull() ?: settings.preferences.getInt(ReaderSettings.KEY_POPUP_SCALE, 100)).coerceIn(60, 200)

    /** What was changed on [style]: the nearest layer's that has changes to it, an empty one too. */
    fun custom(style: String, console: String = "", game: String = ""): JSONObject {
        for ((ofConsole, ofGame) in upward(console, game)) customs(ofConsole, ofGame).optJSONObject(style)?.let { return JSONObject(it.toString()) }
        return JSONObject()
    }

    private fun customs(console: String, game: String): JSONObject =
        runCatching { JSONObject(play.raw(CUSTOM, console, game).ifEmpty { "{}" }) }.getOrDefault(JSONObject())

    private fun layered(key: String, console: String, game: String): String? =
        upward(console, game).filter { it.first.isNotEmpty() }.firstNotNullOfOrNull { play.raw(key, it.first, it.second).ifEmpty { null } }

    fun hasOwn(console: String, game: String): Boolean = KEYS.any { play.isSet(it, console, game) }

    /** The layer the editor opens with over a game: the game's or its console's where that has settings of its own. */
    fun target(console: String, game: String): Pair<String, String> =
        upward(console, game).firstOrNull { it.first.isNotEmpty() && hasOwn(it.first, it.second) } ?: ("" to "")

    // ---- Changes: false when they were not kept ----

    fun setStyle(value: String, console: String, game: String): Boolean =
        if (console.isEmpty()) keep { putString(ReaderSettings.KEY_POPUP_THEME, value) } else play.set(THEME, value, console, game)

    fun setOpacity(value: Int, console: String, game: String): Boolean =
        if (console.isEmpty()) keep { putInt(ReaderSettings.KEY_POPUP_OPACITY, value) } else play.set(OPACITY, value.toString(), console, game)

    fun setScale(value: Int, console: String, game: String): Boolean =
        if (console.isEmpty()) keep { putInt(ReaderSettings.KEY_POPUP_SCALE, value) } else play.set(SCALE, value.toString(), console, game)

    private fun keep(change: android.content.SharedPreferences.Editor.() -> Unit): Boolean = settings.preferences.edit().apply(change).commit()

    /** Changes one of [FONT], [GROUND], [TEXT] and [HIGHLIGHT] on the style in use there; empty takes it back to the style's own. */
    fun setCustom(key: String, value: String, console: String, game: String): Boolean {
        val style = style(console, game)
        val values = custom(style, console, game)
        if (value.isEmpty()) values.remove(key) else values.put(key, value)
        // Text that the new background would hide goes back to the style's own.
        if (key == GROUND && !NativeLogic.popupTextFits(sheet(context, style), values.optString(GROUND), values.optString(TEXT))) values.remove(TEXT)
        return keepCustom(style, values, console, game)
    }

    /** The style there as it comes. For a console or a game that hides all consoles' changes to it. */
    fun reset(console: String, game: String): Boolean = keepCustom(style(console, game), JSONObject(), console, game)

    private fun keepCustom(style: String, values: JSONObject, console: String, game: String): Boolean {
        val all = customs(console, game)
        if (console.isEmpty() && values.length() == 0) all.remove(style) else all.put(style, values)
        val changes = arrayListOf(PlaySettings.Change(CUSTOM, if (all.length() == 0) "" else all.toString(), console, game))
        // The style with them: another one chosen for all consoles does not take the changes away.
        if (console.isNotEmpty()) changes += PlaySettings.Change(THEME, saved(console, game), console, game)
        return play.setAll(changes)
    }

    /** Takes a console's or a game's own settings out, so it follows the ones under it. */
    fun clear(console: String, game: String): Boolean = play.setAll(KEYS.map { PlaySettings.Change(it, "", console, game) })

    /**
     * A style file's design (`PopupStyle`): its font and colours become all consoles' changes to its
     * style. Returns the file's stylesheet without the part that is made from them.
     */
    fun takeDesign(design: JSONObject, css: String): String {
        val style = ReaderSettings.currentPopupTheme(design.optString("base"))?.takeIf { it == "console" || it in ReaderSettings.POPUP_THEMES } ?: return css
        val given = design.optJSONObject("values") ?: return css
        val values = JSONObject()
        for (key in listOf(FONT, GROUND, TEXT, HIGHLIGHT)) given.optString("custom.$key").takeIf { it.isNotEmpty() }?.let {
            // The desktop writes a colour with its alpha, "#ffrrggbb".
            values.put(key, if (it.length == 9 && it[0] == '#') "#" + it.substring(3) else it)
        }
        if (!keepCustom(style, values, "", "")) return css
        val made = made(context, style, values)
        return if (made.isEmpty()) css else css.replace(made, "").trim()
    }

    companion object {
        const val THEME = "popup.theme"
        const val OPACITY = "popup.opacity"
        const val SCALE = "popup.scale"
        const val CUSTOM = "popup.custom"
        private val KEYS = listOf(THEME, OPACITY, SCALE, CUSTOM)

        const val FONT = "font"
        const val GROUND = "ground"
        const val TEXT = "text"
        const val HIGHLIGHT = "highlight"

        /** The app's font files by the family the rules name (shared/popup_rules); Gothic is the system's. */
        private val FILES = mapOf(
            "mincho" to ("Zen Old Mincho" to "ZenOldMincho-Regular.ttf"),
            "rounded" to ("M PLUS Rounded 1c" to "MPLUSRounded1c-Regular.ttf"),
            "zen-kaku" to ("Zen Kaku Gothic New" to "ZenKakuGothicNew-Medium.ttf"),
            "dot" to ("DotGothic16" to "DotGothic16-Regular.ttf"),
        )

        /** That layer and the ones under it, all consoles' last. */
        private fun upward(console: String, game: String): List<Pair<String, String>> = buildList {
            if (console.isNotEmpty() && game.isNotEmpty()) add(console to game)
            if (console.isNotEmpty()) add(console to "")
            add("" to "")
        }

        /** A style's stylesheet, which says what its colours are. */
        fun sheet(context: Context, style: String): String =
            if (style == "console") PopupPage.consoleCss(context) else PopupPage.themeCss(context, style)

        private fun made(context: Context, style: String, values: JSONObject): String =
            if (values.length() == 0) "" else NativeLogic.popupCustomCss(sheet(context, style), values.optString(FONT), values.optString(GROUND),
                values.optString(TEXT), values.optString(HIGHLIGHT))

        /** The stylesheet of the changes in [values] to [style], and the font it names. */
        fun css(context: Context, style: String, values: JSONObject): String {
            val made = made(context, style, values)
            val (family, file) = FILES[values.optString(FONT)] ?: return made
            return "@font-face { font-family: \"$family\"; src: url(\"file:///android_asset/front/fonts/$file\"); }\n$made"
        }

        /** What the editor offers for the style in use with [values] on it (OfferedJson), as JSON. */
        fun offered(context: Context, style: String, values: JSONObject): JSONObject = JSONObject(
            NativeLogic.popupOffered(sheet(context, style), values.optString(FONT), values.optString(GROUND), values.optString(TEXT),
                values.optString(HIGHLIGHT))
        )

        fun of(context: Context) = PopupLayers(context.applicationContext, Places.playSettings(context), ReaderSettings(context.applicationContext))

        // ---- What this process's popups are drawn with ----

        private class Held(private val context: Context, private val console: String, private val game: String) : PopupLayer {
            // Read when a popup first asks: every process of the app starts with one of these.
            private val layers by lazy { of(context) }
            override val theme by lazy { layers.layered(THEME, console, game) }
            override val opacity by lazy { layers.layered(OPACITY, console, game)?.toIntOrNull() }
            override val scale by lazy { layers.layered(SCALE, console, game)?.toIntOrNull() }
            private val sheets = HashMap<String, String>()

            // Asked at every lookup, and changed only by the editor: made once for each style.
            override fun css(style: String): String = synchronized(sheets) {
                sheets.getOrPut(style) { css(context, style, layers.custom(style, console, game)) }
            }
        }

        /** All consoles' changes to the style in use, for the style files ([PopupStyle]). */
        fun files(context: Context) = object : PopupStyle.Designs {
            override fun design(): JSONObject? {
                val layers = of(context)
                val style = layers.style()
                val values = layers.custom(style)
                if (values.length() == 0) return null
                val named = JSONObject()
                for (key in values.keys()) named.put("custom.$key", values.getString(key))
                return JSONObject().put("format", 1).put("kind", "reader-popup-design").put("name", "$style-mine").put("base", style).put("values", named)
            }

            override fun css(): String = of(context).let { made(context, it.style(), it.custom(it.style())) }

            override fun take(design: JSONObject, css: String): String = of(context).takeDesign(design, css).also { load(context) }
        }

        /** Reads the settings again, for the game this process plays or (both empty) for all consoles. */
        fun load(context: Context, console: String = "", game: String = "") {
            ReaderSettings.popupLayer = Held(context.applicationContext, console, game)
        }
    }
}
