// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.ui.CrtNative
import io.github.sommepo.furoshiki.reader.ui.CrtSettings
import org.json.JSONArray
import java.util.Locale
import kotlin.math.abs
import kotlin.math.roundToInt

/**
 * The CRT filter's values in the layers of [PlaySettings]: for all consoles, one console or one game,
 * as [KEY], one line of text ("screen=2.000;strength=0.600"). A layer keeps only what differs from the
 * layers under it, so a console that changes the curvature still follows all consoles' strength. Under
 * every layer are the table's first values. The desktop has the same in home/src/crt_layers.cpp.
 */
object CrtLayers {
    const val KEY = "picture.screen"
    private const val SCREEN = "screen"

    /** Set once the values from before there were layers are in all consoles' layer. */
    private const val CARRIED_OVER = "reader_crt_layers_carried_over"

    /** The game this process plays: its console and its ID. Both empty: all consoles' values. */
    @Volatile
    var console = ""

    @Volatile
    var game = ""

    fun parse(text: String): Map<String, Float> = text.split(';').mapNotNull { pair ->
        val at = pair.indexOf('=')
        if (at <= 0) null else pair.substring(at + 1).trim().toFloatOrNull()?.let { pair.substring(0, at).trim() to it }
    }.toMap()

    fun join(values: Map<String, Float>): String =
        values.entries.joinToString(";") { (key, value) -> key + "=" + String.format(Locale.ROOT, "%.3f", value) }

    /** Every value on that layer: [first] with what each layer from all consoles' up to it has. */
    fun resolved(play: PlaySettings, first: Map<String, Float>, console: String = "", game: String = ""): Map<String, Float> {
        val lines = ArrayList<String>()
        lines.add(play.raw(KEY))
        if (console.isNotEmpty()) lines.add(play.raw(KEY, console))
        if (console.isNotEmpty() && game.isNotEmpty()) lines.add(play.raw(KEY, console, game))
        val out = LinkedHashMap(first)
        // A key the table does not have is a desktop's (the frame, HDR): left out here, kept in the file.
        for (line in lines) for ((key, value) in parse(line)) if (key in first) out[key] = value
        return out
    }

    /** What that layer shows where it has nothing of its own. */
    fun below(play: PlaySettings, first: Map<String, Float>, console: String, game: String): Map<String, Float> = when {
        console.isEmpty() -> first
        game.isEmpty() -> resolved(play, first)
        else -> resolved(play, first, console)
    }

    /** Keeps [values] in that layer as what differs from the layers under it. False when the file was not written. */
    fun store(play: PlaySettings, first: Map<String, Float>, values: Map<String, Float>, console: String, game: String): Boolean {
        val below = below(play, first, console, game)
        val own = LinkedHashMap<String, Float>()
        for ((key, value) in parse(play.raw(KEY, console, game))) if (key !in first) own[key] = value
        for ((key, value) in values) if (below[key].let { it == null || abs(it - value) > 0.0005f }) own[key] = value
        return play.set(KEY, join(own), console, game)
    }

    /**
     * The layer a change made over a game goes to: the game's when it has values of its own, else its
     * console's when that has, else all consoles' (both empty).
     */
    fun target(play: PlaySettings, console: String, game: String): Pair<String, String> = when {
        console.isNotEmpty() && game.isNotEmpty() && play.isSet(KEY, console, game) -> console to game
        console.isNotEmpty() && play.isSet(KEY, console) -> console to ""
        else -> "" to ""
    }

    /**
     * The settings row's word for every console at once: the screen's name where they all have the
     * same, else how many have the filter on, or how many games where only games do.
     */
    fun summary(play: PlaySettings, first: Map<String, Float>, consoles: List<String>, names: List<String>): String {
        fun screen(console: String, game: String = "") = (resolved(play, first, console, game)[SCREEN] ?: 0f).roundToInt()
        val screens = consoles.map { screen(it) }
        val on = screens.count { it != 0 }
        if (on == 0 && consoles.isNotEmpty()) {
            val games = play.games().count { (console, game) -> console in consoles && screen(console, game) != 0 }
            if (games > 0) return if (games == 1) "On · 1 game" else "On · $games games"
        }
        return when {
            screens.distinct().size <= 1 -> names.getOrElse(screens.firstOrNull() ?: screen("")) { "" }
            on == 1 -> "On · 1 console"
            else -> "On · $on consoles"
        }
    }

    // ---- With the app's own files and the table of its native side ----

    /** The table's first values. The native library has to be loaded. */
    fun first(): Map<String, Float> = table.associate { it.first to it.second }

    /** The names of the kinds of screen, by their number. */
    fun screens(): List<String> {
        val all = JSONArray(CrtNative.table())
        val one = (0 until all.length()).map { all.getJSONObject(it) }.first { it.getString("key") == SCREEN }.getJSONArray("choices")
        return List(one.length()) { one.getString(it) }
    }

    private val table: List<Pair<String, Float>> by lazy {
        val all = JSONArray(CrtNative.table())
        List(all.length()) { all.getJSONObject(it).let { one -> one.getString("key") to one.getDouble("first").toFloat() } }
    }

    /** The layers' file, the values from before there were layers in it. */
    fun settings(context: Context): PlaySettings = Places.playSettings(context).also { carryOver(context, it) }

    private fun carryOver(context: Context, play: PlaySettings) {
        val prefs = ReaderSettings.fresh(context)
        if (prefs.getBoolean(CARRIED_OVER, false)) return
        // Before the old values are read: a filter that was on then starts switched off.
        CrtSettings.switchOffOnce(context)
        val kept = CrtSettings.kept(context)
        val done = kept.isEmpty() || play.isSet(KEY) || store(play, first(), first() + parse(kept).filterKeys { it in first() }, "", "")
        if (done) prefs.edit().putBoolean(CARRIED_OVER, true).commit()
    }

    /** Every value for a game of [console], as text; the filter is off where the console has none. */
    fun values(context: Context, console: String = "", game: String = ""): String {
        val values = resolved(settings(context), first(), console, game)
        return join(if (console.isNotEmpty() && !NativeLogic.takesCrt(console)) values + (SCREEN to 0f) else values)
    }

    fun isOn(values: String): Boolean = (parse(values)[SCREEN] ?: 0f) >= 0.5f
}
