// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.steam

import android.content.Context
import android.hardware.usb.UsbManager
import io.github.sommepo.furoshiki.reader.ReaderSettings
import org.json.JSONArray
import org.json.JSONObject

/**
 * The Steam Controller's pads as the user sets them (Settings › Controls, shown while one is
 * plugged in): the desktop's rows of the same names (its `steam` block), here kept with the
 * reader's settings, which the page and the game's process both read fresh. A game reads them as
 * the controller is attached ([tuning]).
 */
object SteamSettings {
    /** A row: its key (the desktop's), its name, and a number's range or a switch (no range). */
    class Row(val key: String, val label: String, val default: Double, val low: Double = 0.0, val high: Double = 0.0, val step: Double = 0.0) {
        val switch get() = high == 0.0
    }

    /** The desktop's rows (`home/src/home_window.cpp`, its Controls page): their names, ranges and steps. */
    val ROWS = listOf(
        Row("sensitivity", "Trackpad speed", 1.0, 0.2, 3.0, 0.1),
        Row("acceleration", "Trackpad acceleration", 1.0, 0.0, 2.0, 0.25),
        Row("scroll", "Scroll speed", 1.0, 0.2, 3.0, 0.1),
        Row("trackball", "Pointer rolls on", 1.0),
        Row("haptics", "Pad ticks", 1.0),
        Row("tick_strength", "Tick strength", 1.0, 0.0, 3.0, 0.25),
        Row("click_strength", "Click strength", 1.0, 0.0, 3.0, 0.25),
    )

    private const val PREFIX = "furoshiki_steam_"

    fun value(context: Context, row: Row): Double =
        ReaderSettings.fresh(context).getString(PREFIX + row.key, null)?.toDoubleOrNull()
            ?.let { if (row.switch) it else it.coerceIn(row.low, row.high) } ?: row.default

    fun set(context: Context, key: String, value: String) {
        val row = ROWS.firstOrNull { it.key == key } ?: return
        val number = value.toDoubleOrNull() ?: return
        val stored = if (row.switch) (if (number != 0.0) 1.0 else 0.0) else number.coerceIn(row.low, row.high)
        ReaderSettings.fresh(context).edit().putString(PREFIX + key, stored.toString()).commit()
        keptAt = 0L
    }

    /** Whether a Steam Controller (or its wireless receiver) is plugged in. */
    fun attached(context: Context): Boolean = runCatching {
        context.getSystemService(UsbManager::class.java)?.deviceList?.values
            ?.any { it.vendorId == SteamPad.VENDOR && it.productId in SteamPad.PRODUCTS } == true
    }.getOrDefault(false)

    /** `{attached, rows: [{key, label, switch, low, high, step, value}]}` for the Settings page. */
    fun json(context: Context): JSONObject {
        val rows = JSONArray()
        for (row in ROWS) {
            rows.put(
                JSONObject().put("key", row.key).put("label", row.label).put("switch", row.switch)
                    .put("low", row.low).put("high", row.high).put("step", row.step).put("value", value(context, row))
            )
        }
        return JSONObject().put("attached", attached(context)).put("rows", rows)
    }

    /** The values as last read, and when: the pad asks with every report, the settings are read once a second. */
    @Volatile private var kept: Map<String, Double> = emptyMap()
    @Volatile private var keptAt = 0L

    private fun values(context: Context): Map<String, Double> {
        val now = android.os.SystemClock.elapsedRealtime()
        if (kept.isEmpty() || now - keptAt > 1000) {
            kept = ROWS.associate { it.key to value(context, it) }
            keptAt = now
        }
        return kept
    }

    /**
     * [base] with the user's settings: the speed a multiple of its swipe, the haptics' strengths of
     * its ticks. Asked with every report of the pad, so the settings are read at most once a second.
     */
    fun tuning(context: Context, base: SteamPad.Tuning = SteamPad.Tuning()): SteamPad.Tuning {
        val values = values(context)
        fun of(key: String) = values[key] ?: 1.0
        return base.copy(
            swipePixels = base.swipePixels * of("sensitivity"),
            acceleration = of("acceleration"),
            scrollNotches = base.scrollNotches * of("scroll"),
            trackball = of("trackball") != 0.0,
            haptics = of("haptics") != 0.0,
            tickMicros = (base.tickMicros * of("tick_strength")).toInt(),
            clickMicros = (base.clickMicros * of("click_strength")).toInt(),
        )
    }
}
