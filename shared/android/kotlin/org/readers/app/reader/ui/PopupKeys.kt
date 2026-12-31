// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.os.Handler
import android.os.Looper
import android.view.KeyEvent
import org.readers.app.reader.cursor.ReadMode
import java.lang.ref.WeakReference
import kotlin.math.abs

/**
 * Handles controller input while a lookup popup is open. The popup is modal and consumes game
 * button events, except one opened by touch on a second display ([LookupLayer.takesPad]), which
 * leaves the controller with the game. In a modal popup the left stick scrolls; west (□) mines a
 * card with line audio and north (△) mines without audio (matching the left/right order of the popup's add buttons); east (○) toggles
 * expanded entry details (held: an inflected word's parts), or looks up the word the right stick has gone to inside a meaning;
 * Start chooses the definition for the card; L1/R1 go between those parts while they are open, else switch tabs (words, grammar, kanji, names);
 * south (✕) collapses what was opened, goes back from a word looked up inside, then closes the popup, as Back does at once. Cursor toggle buttons are handled earlier by [ReaderInput].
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

    /** The open popup has the controller ([LookupLayer.hasPad]); false when none is open. */
    val takesPad: Boolean get() = open()?.hasPad == true

    /** Closes the open popup, as a tap beside it does: false when none was open. */
    fun close(): Boolean {
        val layer = open() ?: return false
        layer.close()
        return true
    }

    /**
     * South: collapses what was opened last in the open popup's entry, else goes back from a word
     * looked up inside, else closes the popup. False when none is open, and the button is the game's.
     */
    fun back(): Boolean {
        val layer = open() ?: return false
        if (!layer.collapse() && !layer.backInside()) {
            layer.close()
            ReadMode.exitPopup()
        }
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

    /** Lookup mode went into the popup ([inside]), or back to the text: the popup is outlined in the one. */
    fun insideChanged(inside: Boolean) {
        layers.mapNotNull { it.get() }.forEach { it.insideChanged(inside) }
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
        if (!down) {
            if (faceButtonOf(code) == "east") layer.more(down = false)
            return true
        }
        if (code == KeyEvent.KEYCODE_BACK) {
            layer.close()
            ReadMode.exitPopup()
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
            "east" -> layer.more(down = true)
            "south" -> back()
        }
        when (code) {
            KeyEvent.KEYCODE_BUTTON_THUMBL -> layer.sayChosen()
            KeyEvent.KEYCODE_BUTTON_THUMBR -> layer.copyChosen()
            KeyEvent.KEYCODE_BUTTON_START -> layer.pick()
            KeyEvent.KEYCODE_BUTTON_L1 -> if (!layer.part(-1)) layer.tab(-1)
            KeyEvent.KEYCODE_BUTTON_R1 -> if (!layer.part(1)) layer.tab(1)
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
            if (layer == null || !takesPad || abs(stick) < DEAD) {
                stick = 0f
                return
            }
            // Further over, faster: the square of how far the stick is pushed.
            layer.scrollBy((stick * abs(stick) * STEP).toInt())
            main.postDelayed(this, FRAME_MS)
        }
    }

    /**
     * The sticks and hat d-pad while a popup is open: true when the popup took them. The left stick
     * ([y]) scrolls, the right one ([rightX], [rightY]) goes from word to word of the meanings.
     */
    fun onStick(y: Float, hatX: Float = 0f, hatY: Float = 0f, rightX: Float = 0f, rightY: Float = 0f): Boolean {
        val layer = open()
        if (layer == null || !takesPad) {
            hatDown.fill(false)
            return false
        }
        layer.stick(rightX, rightY)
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
