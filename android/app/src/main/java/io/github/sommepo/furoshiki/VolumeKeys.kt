// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.view.KeyEvent

/**
 * Handles device volume buttons during gameplay when *Volume buttons advance text* is enabled
 * (`ReaderSettings.volumeAdvance`, toggled via the game menu). Both volume up and volume down
 * behave like a tap-to-advance gesture: closing an open popup, or pressing the game's advance
 * button once. Key repeats are ignored and system volume changes are suppressed. When disabled,
 * volume keys pass through to the system.
 */
object VolumeKeys {
    enum class Act { NONE, CLOSE_POPUP, ADVANCE }

    fun isVolume(code: Int) = code == KeyEvent.KEYCODE_VOLUME_UP || code == KeyEvent.KEYCODE_VOLUME_DOWN

    /** Returns true when volume key events should be intercepted instead of passed to the system. */
    fun takes(code: Int, on: Boolean) = on && isVolume(code)

    /** Maps an intercepted volume key event to its in-game action. */
    fun act(action: Int, repeat: Int, popupOpen: Boolean): Act = when {
        action != KeyEvent.ACTION_DOWN || repeat > 0 -> Act.NONE
        popupOpen -> Act.CLOSE_POPUP
        else -> Act.ADVANCE
    }
}
