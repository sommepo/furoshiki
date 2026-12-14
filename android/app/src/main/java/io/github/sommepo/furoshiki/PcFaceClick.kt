// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.view.KeyEvent

/**
 * Turns controller face-button presses (A, B, X, Y) into left mouse clicks for PC engine cores
 * (System 4, BGI, etc.) so dialogue can be advanced easily on a controller. Each click is held
 * for at least [MIN_HOLD_MS] so engines that poll mouse buttons once per frame do not miss quick
 * taps. Popups, lookup mode, menus, chords, and user-bound shortcuts take precedence before events
 * reach this handler.
 */
class PcFaceClick(
    private val onLeft: (Boolean) -> Unit,
    private val nowMs: () -> Long,
    private val schedule: (Long, Runnable) -> Unit,
    private val cancel: (Runnable) -> Unit,
) {
    private val held = HashSet<Int>()
    private var holdUntilMs = 0L
    private val releaseTask = Runnable { finishIfReady() }

    /** True while the synthetic left mouse button is currently pressed. */
    var active: Boolean = false
        private set

    fun isHeld(code: Int): Boolean = code in held

    fun onButton(code: Int, down: Boolean) {
        if (down) {
            if (!held.add(code)) return
            cancel(releaseTask)
            holdUntilMs = nowMs() + MIN_HOLD_MS
            if (!active) {
                active = true
                onLeft(true)
            }
            return
        }
        if (!held.remove(code)) return
        if (held.isEmpty() && active) {
            val wait = holdUntilMs - nowMs()
            if (wait > 0L) {
                schedule(wait, releaseTask)
            } else {
                active = false
                onLeft(false)
            }
        }
    }

    /** A quick tap released while waiting on a chord: clicks for [MIN_HOLD_MS]. */
    fun tap() {
        cancel(releaseTask)
        holdUntilMs = nowMs() + MIN_HOLD_MS
        if (!active) {
            active = true
            onLeft(true)
        }
        if (held.isEmpty()) {
            schedule(MIN_HOLD_MS, releaseTask)
        }
    }

    /** Immediately releases any active face-button click (for pause, menus, or stop). */
    fun release() {
        cancel(releaseTask)
        held.clear()
        if (active) {
            active = false
            onLeft(false)
        }
    }

    private fun finishIfReady() {
        if (held.isEmpty() && active) {
            active = false
            onLeft(false)
        }
    }

    companion object {
        const val MIN_HOLD_MS = 80L

        /**
         * Default pointer position before any cursor or touch movement: near centre and non-zero
         * in libretro's signed pointer space so cores like OpenBGI update their cursor position on
         * the first click.
         */
        const val DEFAULT_X = 0.5f
        const val DEFAULT_Y = 0.501f

        fun isFaceButton(code: Int): Boolean =
            code == KeyEvent.KEYCODE_BUTTON_A || code == KeyEvent.KEYCODE_BUTTON_B ||
                code == KeyEvent.KEYCODE_BUTTON_X || code == KeyEvent.KEYCODE_BUTTON_Y

        /** Returns true when [code] on [consoleKey] should act as a left mouse click. */
        fun takes(consoleKey: String, code: Int): Boolean =
            Places.isPcEngine(consoleKey) && isFaceButton(code)
    }
}
