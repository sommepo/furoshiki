// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.view.KeyEvent

/**
 * The device's volume buttons while a game plays and *Volume buttons advance text* is on (the
 * game menu, a two-finger tap; `ReaderSettings.volumeAdvance`; the maintainer, 2026-11-30: "use volume button to
 * proceed to next line, similar to tap to proceed"). Up and down do the same: what a tap on the
 * game's picture does in a game played by touch. With the popup open it closes; else the game's
 * advance button is pressed once. A held button does it once, not again as the key repeats, and
 * the volume does not change. Off, the buttons are the system's.
 */
object VolumeKeys {
    enum class Act { NONE, CLOSE_POPUP, ADVANCE }

    fun isVolume(code: Int) = code == KeyEvent.KEYCODE_VOLUME_UP || code == KeyEvent.KEYCODE_VOLUME_DOWN

    /** Whether the key is taken from the system: every press and release of a volume button while on. */
    fun takes(code: Int, on: Boolean) = on && isVolume(code)

    /** What a volume button's event does in the game, once [takes] has said it is ours. */
    fun act(action: Int, repeat: Int, popupOpen: Boolean): Act = when {
        action != KeyEvent.ACTION_DOWN || repeat > 0 -> Act.NONE
        popupOpen -> Act.CLOSE_POPUP
        else -> Act.ADVANCE
    }
}
