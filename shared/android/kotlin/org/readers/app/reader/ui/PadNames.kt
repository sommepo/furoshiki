// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.view.InputDevice
import android.view.KeyEvent
import org.json.JSONObject
import org.readers.app.reader.NativeLogic
import org.readers.app.reader.ReaderSettings

/**
 * What the buttons of the controller in the hand are called, for the popup's key marks and the
 * lookup mode's hints. Android numbers the face buttons by place (BUTTON_Y is the top one on any
 * pad), so the letter written on each comes from the pad's kind: its maker, or the layout chosen
 * in Settings › Controls › Controller layout. The names are the desktop's (home/src/pad_names.cpp).
 * Over a game they may be the console's instead ([overGame]); menus and Settings have [current].
 */
object PadNames {
    const val XBOX = 0
    const val PLAYSTATION = 1
    const val NINTENDO = 2

    data class Names(
        val family: Int,
        val south: String, val east: String, val west: String, val north: String,
        val l1: String, val r1: String, val l2: String, val r2: String,
        val l3: String = "L3", val r3: String = "R3", val start: String = "Start",
    ) {
        /** A place's name: "north", "east", "south", "west". */
        fun at(place: String): String = when (place) {
            "north" -> north
            "east" -> east
            "south" -> south
            "west" -> west
            else -> ""
        }
    }

    fun ofFamily(family: Int): Names = when (family) {
        PLAYSTATION -> Names(PLAYSTATION, "✕", "○", "□", "△", "L1", "R1", "L2", "R2")
        // By place: the Nintendo layout has B at the bottom and A on the right.
        NINTENDO -> Names(NINTENDO, "B", "A", "Y", "X", "L", "R", "ZL", "ZR")
        else -> Names(XBOX, "A", "B", "X", "Y", "LB", "RB", "LT", "RT")
    }

    const val SONY = 0x054c
    const val NINTENDO_VENDOR = 0x057e

    /** A controller's kind by its maker's USB id and its name. */
    fun familyOf(vendor: Int, name: String): Int = when {
        // 8BitDo pads say they are other makers' pads; theirs have the Xbox letters unless in Switch mode.
        name.contains("8BitDo", ignoreCase = true) -> if (vendor == NINTENDO_VENDOR) NINTENDO else XBOX
        vendor == SONY -> PLAYSTATION
        vendor == NINTENDO_VENDOR -> NINTENDO
        listOf("DualSense", "DualShock", "PlayStation", "PS4", "PS5").any { name.contains(it, ignoreCase = true) } -> PLAYSTATION
        listOf("Pro Controller", "Joy-Con").any { name.contains(it, ignoreCase = true) } -> NINTENDO
        else -> XBOX
    }

    /** Set by the app: a device whose own controller is in Nintendo style (an AYN handheld in that mode). */
    @Volatile
    var builtInNintendo: (InputDevice) -> Boolean = { false }

    /** The kind of the controller last used; the Xbox letters until one is. */
    @Volatile
    var used = XBOX
        private set

    /** The device last looked at: its kind is not worked out again at each press. */
    @Volatile
    private var lastDevice = Int.MIN_VALUE

    /** A controller's button or stick was used: its kind is the one named from now on. */
    fun usedBy(device: InputDevice?) {
        if (device == null || device.isVirtual || device.id == lastDevice) return
        lastDevice = device.id
        val family = if (builtInNintendo(device)) NINTENDO else familyOf(device.vendorId, device.name.orEmpty())
        if (family == used) return
        used = family
        PopupKeys.namesChanged()
    }

    /** For the tests: the kind used, without a device. */
    fun use(family: Int) {
        lastDevice = Int.MIN_VALUE
        if (family == used) return
        used = family
        PopupKeys.namesChanged()
    }

    const val KEY_LAYOUT = "furoshiki_pad_layout"

    /** The layout chosen in Settings, or the kind of the controller in the hand ("auto"). */
    fun current(context: Context): Names = ofFamily(
        when (ReaderSettings.fresh(context).getString(KEY_LAYOUT, null)) {
            "xbox" -> XBOX
            "playstation" -> PLAYSTATION
            "nintendo" -> NINTENDO
            else -> used
        }
    )

    /** Whose marks a game shows: [MARKS_CONSOLE] or [MARKS_CONTROLLER], which is so until one is chosen. */
    const val KEY_MARKS = "reader_pad_marks"
    const val MARKS_CONSOLE = "console"
    const val MARKS_CONTROLLER = "controller"

    /** What the marks over the game in play go by. */
    private class Game(val console: String, val moved: Array<String>) {
        @Volatile var last: Pair<Names, Names>? = null
    }

    @Volatile
    private var game: Game? = null

    /**
     * The game's console and its button map, where games show the console's marks; a null [console] for
     * the controller's. Set with the settings (ReaderSession). [moved]: button, the input that presses it.
     */
    fun setGame(console: String?, moved: Map<String, String> = emptyMap()) {
        game = console?.let { Game(it, moved.flatMap { (button, input) -> listOf(button, input) }.toTypedArray()) }
        PopupKeys.namesChanged()
    }

    /** The names over the game: the console's marks where that is chosen, else [current] (shared/controllers/game_marks.h). */
    fun overGame(context: Context): Names {
        val own = current(context)
        val playing = game ?: return own
        playing.last?.let { (of, names) -> if (of == own) return names }
        return onConsole(own, playing.console, playing.moved).also { playing.last = own to it }
    }

    /** [own] with the marks that [console]'s buttons have. */
    fun onConsole(own: Names, console: String, moved: Array<String> = emptyArray()): Names {
        val places = arrayOf("south", "east", "west", "north", "l1", "r1", "l2", "r2", "l3", "r3", "start")
        val marks = arrayOf(own.south, own.east, own.west, own.north, own.l1, own.r1, own.l2, own.r2, own.l3, own.r3, own.start)
        val on = NativeLogic.marksInGame(console, places, marks, moved)
        return Names(own.family, on[0], on[1], on[2], on[3], on[4], on[5], on[6], on[7], on[8], on[9], on[10])
    }

    /** The names of the controller that is connected, before any of its buttons was used. */
    fun connected(context: Context): Names {
        if (ReaderSettings.fresh(context).getString(KEY_LAYOUT, null) in setOf("xbox", "playstation", "nintendo")) return current(context)
        val device = InputDevice.getDeviceIds().asSequence().mapNotNull { InputDevice.getDevice(it) }.firstOrNull {
            !it.isVirtual && it.sources and InputDevice.SOURCE_GAMEPAD == InputDevice.SOURCE_GAMEPAD
        } ?: return current(context)
        return ofFamily(if (builtInNintendo(device)) NINTENDO else familyOf(device.vendorId, device.name.orEmpty()))
    }

    /**
     * The place of the button that does what the popup has at [action] ("north": the card
     * without audio). The game's button map may move the popup's actions to other buttons.
     */
    fun placeOf(action: String): String {
        val places = mapOf(
            KeyEvent.KEYCODE_BUTTON_Y to "north", KeyEvent.KEYCODE_BUTTON_B to "east",
            KeyEvent.KEYCODE_BUTTON_A to "south", KeyEvent.KEYCODE_BUTTON_X to "west",
        )
        return places.entries.firstOrNull { PopupKeys.faceButtonOf(it.key) == action }?.value ?: action
    }

    /** The popup's marks ("keys" of its model): the card buttons, more, say, and the tabs' L and R. */
    fun popupKeys(names: Names, reading: Boolean): JSONObject = JSONObject()
        .put("add", names.at(placeOf("north")))
        .put("addAudio", names.at(placeOf("west")))
        .put("more", names.at(placeOf("east")))
        .put("say", names.l3)
        .put("pick", names.start)
        // Between the parts of an inflected word, while they are open.
        .put("partLeft", names.l1)
        .put("partRight", names.r1)
        // In lookup mode L1 and R1 step to the next new word, and L2 and R2 change the tab.
        .put("left", if (reading) names.l2 else names.l1)
        .put("right", if (reading) names.r2 else names.r1)
}
