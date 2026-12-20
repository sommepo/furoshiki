// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.os.Handler
import android.os.Looper
import android.view.KeyEvent
import java.lang.ref.WeakReference
import kotlin.math.abs

/**
 * Handles controller input while a lookup popup is open. The popup is modal and consumes game
 * button events: left stick scrolls; west (□) mines a card with line audio and north (△) mines
 * without audio (matching the left/right order of the popup's add buttons); east (○) toggles
 * expanded entry details; L1/R1 switch tabs (words, grammar, kanji, names); south (✕) and Back
 * close the popup. Cursor toggle buttons are handled earlier by [ReaderInput].
 *
 * Tracks [padInUse] (whether the most recent input came from a controller rather than touch) to
 * toggle controller button hints inside the popup.
 */
object PopupKeys {
    private val layers = ArrayList<WeakReference<LookupLayer>>()
    private val main = Handler(Looper.getMainLooper())

    /** Every popup there is (the game's display and the second one): the open one answers. */
    fun add(layer: LookupLayer) {
        layers.removeAll { it.get() == null || it.get() === layer }
        layers.add(WeakReference(layer))
    }

    private fun open(): LookupLayer? = layers.mapNotNull { it.get() }.firstOrNull { it.isOpen }

    val isOpen: Boolean get() = open() != null

    /** Closes the open popup, as a tap beside it does: false when none was open. */
    fun close(): Boolean {
        val layer = open() ?: return false
        layer.close()
        return true
    }

    /** A controller's button or stick was the last input, not a finger on the screen. */
    @Volatile
    var padInUse = false
        private set

    /** The controller in the hand is another kind (PadNames): every popup's marks are named again. */
    fun namesChanged() {
        layers.mapNotNull { it.get() }.forEach { it.padNamesChanged() }
    }

    /** The input was a controller ([pad]) or a finger: every popup's marks follow. */
    fun inputFrom(pad: Boolean) {
        if (padInUse == pad) return
        padInUse = pad
        layers.mapNotNull { it.get() }.forEach { it.padChanged(pad) }
    }

    /**
     * Each key code of the controller and the console's button it presses in the game in play
     * (`ButtonMap`: south, east, west, north...), so that the popup's △ is the game's △. Empty:
     * Android's own (Y north, B east, A south).
     */
    @Volatile
    var buttons: Map<Int, String> = emptyMap()

    /** Maps an Android key code to the console's face-button position ("south", "east", "west", "north"). */
    fun faceButtonOf(code: Int): String? = buttons[code] ?: when (code) {
        KeyEvent.KEYCODE_BUTTON_Y -> "north"
        KeyEvent.KEYCODE_BUTTON_B -> "east"
        KeyEvent.KEYCODE_BUTTON_A -> "south"
        KeyEvent.KEYCODE_BUTTON_X -> "west"
        else -> null
    }.takeIf { buttons.isEmpty() }

    /** A button pressed or let go while a popup is open: true when it was the popup's (all are). */
    fun onKey(code: Int, down: Boolean): Boolean {
        val layer = open() ?: return false
        if (!down) return true
        if (code == KeyEvent.KEYCODE_BACK) {
            layer.close()
            org.readers.app.reader.cursor.ReadMode.exitPopup()
            return true
        }
        if (code == KeyEvent.KEYCODE_P) {
            layer.sayChosen() // a keyboard's: the controller's marks stay as they were
            return true
        }
        inputFrom(pad = true)
        when (faceButtonOf(code)) {
            "north" -> layer.mineWord(audio = false)
            "west" -> layer.mineWord(audio = true)
            "east" -> layer.toggleMore()
            "south" -> {
                layer.close()
                org.readers.app.reader.cursor.ReadMode.exitPopup()
            }
        }
        when (code) {
            KeyEvent.KEYCODE_BUTTON_THUMBL -> layer.sayChosen()
            KeyEvent.KEYCODE_BUTTON_L1 -> layer.tab(-1)
            KeyEvent.KEYCODE_BUTTON_R1 -> layer.tab(1)
            KeyEvent.KEYCODE_DPAD_LEFT -> layer.kanjiStep(-1)
            KeyEvent.KEYCODE_DPAD_RIGHT -> layer.kanjiStep(1)
            KeyEvent.KEYCODE_DPAD_DOWN -> layer.entry(1, (STEP * 4).toInt())
            KeyEvent.KEYCODE_DPAD_UP -> layer.entry(-1, (-STEP * 4).toInt())
        }
        return true
    }

    private var stick = 0f
    private val hatDown = BooleanArray(4)

    private val tick = object : Runnable {
        override fun run() {
            val layer = open()
            if (layer == null || abs(stick) < DEAD) {
                stick = 0f
                return
            }
            // Further over, faster: the square of how far the stick is pushed.
            layer.scrollBy((stick * abs(stick) * STEP).toInt())
            main.postDelayed(this, FRAME_MS)
        }
    }

    /** The left stick and hat d-pad while a popup is open: true when the popup took them. */
    fun onStick(y: Float, hatX: Float = 0f, hatY: Float = 0f): Boolean {
        if (open() == null) {
            hatDown.fill(false)
            return false
        }
        val hat = arrayOf(
            KeyEvent.KEYCODE_DPAD_LEFT to (hatX < -0.5f),
            KeyEvent.KEYCODE_DPAD_RIGHT to (hatX > 0.5f),
            KeyEvent.KEYCODE_DPAD_UP to (hatY < -0.5f),
            KeyEvent.KEYCODE_DPAD_DOWN to (hatY > 0.5f),
        )
        for (i in hat.indices) {
            val (code, down) = hat[i]
            if (down != hatDown[i]) {
                hatDown[i] = down
                if (down) onKey(code, true)
            }
        }
        val was = abs(stick) >= DEAD
        stick = y
        if (!was && abs(y) >= DEAD) main.post(tick)
        return true
    }

    private const val DEAD = 0.25f
    private const val STEP = 26f
    private const val FRAME_MS = 16L
}
