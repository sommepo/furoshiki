// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.os.Build
import android.provider.Settings
import android.view.KeyEvent
import io.github.sommepo.furoshiki.reader.ButtonMap
import io.github.sommepo.furoshiki.reader.ReaderSettings

/**
 * Normalizes face button key events to physical positions regardless of printed labels.
 * Android key codes represent positions (BUTTON_A south, B east, X west, Y north), which
 * Furoshiki's button map, popup, and cores expect. AYN handhelds in Nintendo controller style
 * (`temp_abxy_layout_mode` == 1) report their built-in buttons by Nintendo label instead
 * (south=B, east=A, west=Y, north=X); this swaps those events back to positional codes while
 * leaving external controllers unchanged.
 */
object FaceButtons {
    /** Whether this device's own controller sends its face buttons by their Nintendo letters. */
    fun nintendo(context: Context): Boolean =
        Build.MANUFACTURER.equals("AYN", ignoreCase = true) &&
            runCatching { Settings.System.getInt(context.contentResolver, "temp_abxy_layout_mode", 0) }.getOrDefault(0) == 1

    private val swap = mapOf(
        KeyEvent.KEYCODE_BUTTON_A to KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_B to KeyEvent.KEYCODE_BUTTON_A,
        KeyEvent.KEYCODE_BUTTON_X to KeyEvent.KEYCODE_BUTTON_Y, KeyEvent.KEYCODE_BUTTON_Y to KeyEvent.KEYCODE_BUTTON_X,
    )

    /** Remaps face buttons in [event] to positional key codes when [nintendo] mode is active on the built-in controller. */
    fun byPlace(event: KeyEvent, nintendo: Boolean): KeyEvent {
        if (!nintendo) return event
        val code = swap[event.keyCode] ?: return event
        val device = event.device ?: return event
        if (!builtIn(device)) return event
        return KeyEvent(event.downTime, event.eventTime, event.action, code, event.repeatCount, event.metaState,
            event.deviceId, event.scanCode, event.flags, event.source)
    }

    /**
     * Identifies the built-in AYN controller ("Odin Controller", vendor 0x2020).
     * Android reports it as an external USB device, so vendor ID and name are checked instead.
     */
    /** Tells the reader which controller names its buttons by Nintendo letters (the popup's marks, the hints). */
    fun install(context: Context) {
        val app = context.applicationContext
        io.github.sommepo.furoshiki.reader.ui.PadNames.builtInNintendo = { device -> builtIn(device) && nintendo(app) }
    }

    private fun builtIn(device: android.view.InputDevice): Boolean =
        !device.isVirtual && (device.vendorId == AYN_VENDOR || device.name.startsWith("Odin", ignoreCase = true))

    private const val AYN_VENDOR = 0x2020

    /**
     * One-time migration clearing an older manual A/B and X/Y swap on AYN devices in Nintendo mode,
     * since positional normalization now handles it automatically.
     */
    fun forgetHandSwap(context: Context) {
        if (!nintendo(context)) return
        val prefs = ReaderSettings.fresh(context)
        if (prefs.getBoolean(DONE, false)) return
        val swapped = mapOf("south" to "east", "east" to "south", "west" to "north", "north" to "west")
        val edit = prefs.edit().putBoolean(DONE, true)
        if (swapped.all { (button, input) -> prefs.getString(ButtonMap.PAD_PREFIX + button, null) == input }) {
            for (button in swapped.keys) edit.remove(ButtonMap.PAD_PREFIX + button)
        }
        edit.commit()
    }

    private const val DONE = "pad_face_by_place"

    /**
     * Configured face-button label style from Settings › Controls › Controller layout:
     * "auto" (matches the device: Nintendo on AYN in Nintendo mode, otherwise Xbox), "xbox",
     * "nintendo", or "playstation". Affects displayed labels only; actions remain positional.
     */
    fun layout(context: Context): String =
        ReaderSettings.fresh(context).getString(KEY_LAYOUT, null)?.takeIf { it in LAYOUTS } ?: "auto"

    fun setLayout(context: Context, layout: String) {
        if (layout in LAYOUTS) ReaderSettings.fresh(context).edit().putString(KEY_LAYOUT, layout).commit()
    }

    /** Returns the label style string for the controller screen ("" for Xbox/south-A layout). */
    fun letters(context: Context): String = when (val chosen = layout(context)) {
        "auto" -> if (nintendo(context)) "nintendo" else ""
        "xbox" -> ""
        else -> chosen
    }

    val LAYOUTS = listOf("auto", "xbox", "nintendo", "playstation")
    private const val KEY_LAYOUT = "furoshiki_pad_layout"
}
