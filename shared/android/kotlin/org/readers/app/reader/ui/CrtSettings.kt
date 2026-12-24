// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.widget.AdapterView
import android.widget.ArrayAdapter
import android.widget.LinearLayout
import android.widget.SeekBar
import android.widget.Spinner
import android.widget.TextView
import org.json.JSONArray
import org.readers.app.R
import java.util.Locale
import kotlin.math.roundToInt

/**
 * The CRT filter's bridge to the native side (reader/core/crt_jni.h): the table of what can be
 * set, and the values, which the renderer reads there.
 */
object CrtNative {
    /**
     * The rows as JSON: key, name, kind ("slider", "choice" or "toggle"), low, high, step, first,
     * adjust (shown once Adjust is open), choices, and screens, the kinds of screen a row has an
     * effect with.
     */
    external fun table(): String

    /** Takes values as the kept text: "screen=2;strength=0.6". What it leaves out stays. */
    external fun apply(text: String)

    /** Every value, as the kept text. */
    external fun values(): String

    /** The settings kept before there were kinds of screen, as the ones of today. */
    external fun fromOld(text: String): String

    /** The shader's text and, after a line "//----", that of the glow's copies. */
    external fun shader(): String

    /**
     * The shader's eight vectors with [values] (as the kept text) for a source of [sourceWidth] by
     * [sourceHeight] drawn at [width] by [height] screen pixels; [lines] is the console's own, [menu]
     * for the app's own pages.
     */
    external fun pack(values: String, sourceWidth: Int, sourceHeight: Int, width: Int, height: Int, lines: Int, menu: Boolean): FloatArray

    /** How far the screen of [values] bends along each side: two numbers, 0 with the filter off. */
    external fun curve(values: String, menu: Boolean): FloatArray

    /** A number that changes whenever a value does. */
    external fun revision(): Int
}

/**
 * The CRT filter on Android: the game shown as a screen of its time would show it. Built from the
 * table the native side hands over: nothing here names a slider.
 */
object CrtSettings {
    /** The preference of the settings from before there were kinds of screen; read once, then left. */
    const val KEY = "reader_crt"

    /** The preference the values are kept in, as one line of text. */
    const val KEY_SCREEN = "reader_crt_screen"

    /** How far the screen bends the picture along each side; 0 while the filter is off. */
    @Volatile
    private var bend = floatArrayOf(0f, 0f)

    /** Set once the kept values were switched off ([switchOffOnce]). */
    const val KEY_SWITCHED_OFF = "reader_crt_switched_off_once"

    /**
     * Runs a one-time migration disabling the CRT filter so it defaults to off on first load
     * (including existing installs). Preserves all other saved CRT parameters so re-enabling
     * restores previous settings. Subsequent re-enables stay on. Returns true if the stored
     * preference was modified.
     */
    fun switchOffOnce(context: Context): Boolean {
        val prefs = org.readers.app.reader.ReaderSettings.fresh(context)
        if (prefs.getBoolean(KEY_SWITCHED_OFF, false)) return false
        val kept = prefs.getString(KEY, null)
        val off = kept?.let { off(it) }
        val edit = prefs.edit().putBoolean(KEY_SWITCHED_OFF, true)
        if (off != null && off != kept) edit.putString(KEY, off)
        edit.commit()
        return off != null && off != kept
    }

    /** [text] with "enabled" at 0 where it switches the picture on; else as it is. */
    internal fun off(text: String): String {
        var changed = false
        val pairs = text.split(';').map { pair ->
            val at = pair.indexOf('=')
            if (at > 0 && pair.substring(0, at) == "enabled" && (pair.substring(at + 1).toFloatOrNull() ?: 0f) >= 0.5f) {
                changed = true
                "enabled=0.000"
            } else {
                pair
            }
        }
        return if (changed) pairs.joinToString(";") else text
    }

    /**
     * Where the values for what is played come from, in an app that keeps them for each console and
     * game; null: the one line kept in [KEY_SCREEN].
     */
    @Volatile
    var source: ((Context) -> String)? = null

    /** Hands the kept values to the renderer. When a game starts, and after a change. */
    fun load(context: Context) {
        switchOffOnce(context)
        try {
            CrtNative.apply(source?.invoke(context) ?: kept(context))
            bend = CrtNative.curve(CrtNative.values(), false)
        } catch (_: UnsatisfiedLinkError) {
            // Without the native library (tests off the device) there is no picture to change.
        }
    }

    /** The kept values; the older settings are carried over the first time. */
    fun kept(context: Context): String {
        val prefs = org.readers.app.reader.ReaderSettings.fresh(context)
        prefs.getString(KEY_SCREEN, null)?.let { return it }
        val old = prefs.getString(KEY, null) ?: return ""
        return CrtNative.fromOld(old).also { prefs.edit().putString(KEY_SCREEN, it).commit() }
    }

    /** Keeps the renderer's values as they are now. */
    fun save(context: Context) {
        org.readers.app.reader.ReaderSettings.fresh(context).edit().putString(KEY_SCREEN, CrtNative.values()).commit()
        bend = CrtNative.curve(CrtNative.values(), false)
    }

    /**
     * Where on the screen a place of the picture is seen once the glass has bent it: [point]
     * holds x and y, each 0 to 1 from the picture's top left corner, and is changed in place.
     * As reader/core/crt.cpp's ToScreen.
     */
    fun toScreen(point: FloatArray) = toScreen(point, bend)

    internal fun toScreen(point: FloatArray, by: FloatArray) {
        if (by[0] <= 0f && by[1] <= 0f) return
        val x = point[0]
        val y = point[1]
        val bent = FloatArray(2)
        repeat(6) {
            bent[0] = point[0]
            bent[1] = point[1]
            fromScreen(bent, by)
            point[0] += x - bent[0]
            point[1] += y - bent[1]
        }
    }

    /** The other way: what of the picture a place on the screen shows. */
    fun fromScreen(point: FloatArray, by: FloatArray) {
        val cx = point[0] * 2f - 1f
        val cy = point[1] * 2f - 1f
        point[0] = cx * (1f + by[0] * cy * cy) * 0.5f + 0.5f
        point[1] = cy * (1f + by[1] * cx * cx) * 0.5f + 0.5f
    }
}

/** The CRT filter's page of an app that has none of its own: every row of the table. */
class CrtSettingsActivity : ReaderScreen() {
    override val titleRes = R.string.reader_crt

    private class Row(
        val key: String,
        val name: String,
        val low: Float,
        val high: Float,
        val step: Float,
        val choices: List<String>,
        val screens: Set<Int>
    )

    private val refreshers = ArrayList<(Map<String, Float>) -> Unit>()
    private var quiet = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        toolbar.setTitle(R.string.reader_crt)
        val column = scrollingColumn()
        val table = try {
            CrtSettings.load(applicationContext)
            JSONArray(CrtNative.table())
        } catch (_: UnsatisfiedLinkError) {
            column.addView(note(getString(R.string.reader_crt_unavailable)))
            return
        }
        for (at in 0 until table.length()) {
            val one = table.getJSONObject(at)
            val choices = one.getJSONArray("choices")
            val screens = one.getJSONArray("screens")
            val row = Row(
                one.getString("key"), one.getString("name"), one.getDouble("low").toFloat(), one.getDouble("high").toFloat(),
                one.getDouble("step").toFloat(), List(choices.length()) { choices.getString(it) },
                List(screens.length()) { screens.getInt(it) }.toSet()
            )
            val view = labelled(row.name, if (row.choices.isEmpty()) slider(row) else choice(row))
            refreshers.add { now -> view.visibility = if ((now["screen"] ?: 0f).roundToInt() in row.screens) View.VISIBLE else View.GONE }
            column.addView(view)
        }
        refresh()
    }

    private fun refresh() {
        quiet = true
        val now = CrtNative.values().split(';').mapNotNull { pair ->
            val at = pair.indexOf('=')
            if (at <= 0) null else pair.substring(at + 1).toFloatOrNull()?.let { pair.substring(0, at) to it }
        }.toMap()
        for (each in refreshers) each(now)
        quiet = false
    }

    private fun set(key: String, value: Float) {
        if (quiet) return
        CrtNative.apply(key + "=" + String.format(Locale.ROOT, "%.3f", value))
        CrtSettings.save(applicationContext)
        refresh()
    }

    private fun slider(row: Row): View {
        val steps = ((row.high - row.low) / row.step).roundToInt()
        val number = TextView(this).apply {
            textSize = 14f
            gravity = Gravity.END
            minWidth = dp(44f)
        }
        val bar = SeekBar(this).apply {
            max = steps
            keyProgressIncrement = 1
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(bar: SeekBar, progress: Int, fromUser: Boolean) {
                    val value = row.low + row.step * progress
                    number.text = String.format(Locale.ROOT, "%.2f", value)
                    if (fromUser) set(row.key, value)
                }

                override fun onStartTrackingTouch(bar: SeekBar) = Unit
                override fun onStopTrackingTouch(bar: SeekBar) = Unit
            })
        }
        refreshers.add { now ->
            bar.progress = (((now[row.key] ?: row.low) - row.low) / row.step).roundToInt()
        }
        return LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            addView(bar, LinearLayout.LayoutParams(0, WRAP, 1f))
            addView(number, LinearLayout.LayoutParams(WRAP, WRAP))
        }
    }

    private fun choice(row: Row): View = Spinner(this).apply {
        adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, row.choices)
        onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent: AdapterView<*>?, view: View?, position: Int, id: Long) {
                set(row.key, row.low + position)
            }

            override fun onNothingSelected(parent: AdapterView<*>?) = Unit
        }
        refreshers.add { now -> setSelection(((now[row.key] ?: row.low) - row.low).roundToInt()) }
    }

    private fun labelled(name: String, control: View): View = LinearLayout(this).apply {
        orientation = LinearLayout.VERTICAL
        setPadding(0, dp(8f), 0, dp(4f))
        addView(body(name, 16f))
        addView(control, LinearLayout.LayoutParams(MATCH, WRAP))
    }
}
