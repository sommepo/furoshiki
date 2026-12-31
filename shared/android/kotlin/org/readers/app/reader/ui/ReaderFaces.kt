// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.graphics.Typeface
import androidx.core.graphics.ColorUtils

/** The app's own faces and theme for what the shared screens draw, set once as the process starts. */
object ReaderFaces {
    /** Names and sentences. */
    var text: (Context) -> Typeface = { Typeface.DEFAULT }

    /** Values, headings and buttons, in small spaced capitals. */
    var mono: (Context) -> Typeface = { Typeface.MONOSPACE }

    /** Titles and headings. */
    var display: (Context) -> Typeface = { Typeface.SANS_SERIF }

    /**
     * The app's colours for what is drawn on a display that shows no game (a second display's line,
     * trackpad and backlog), read again each time such a screen is made.
     */
    class Look(val ground: Int, val raised: Int, val ink: Int, val muted: Int, val accent: Int, val rule: Int) {
        /** The amber of paused statistics, as the desktop's companion has it: dark enough to read on a light ground. */
        val paused: Int get() = if (ColorUtils.calculateLuminance(ground) > .4) 0xFF7D5200.toInt() else 0xFFFBBF24.toInt()

        /** The ground of a row whose statistics are paused. */
        val pausedGround: Int get() = ColorUtils.compositeColors(ColorUtils.setAlphaComponent(paused, 26), ground)
    }

    var look: (Context) -> Look = {
        Look(ReaderStyle.PANEL_BACKGROUND, 0xFF18244D.toInt(), ReaderStyle.TEXT, ReaderStyle.TEXT_DIM, ReaderStyle.ACCENT, ReaderStyle.OUTLINE)
    }

    /** A context with the reader's theme, for a panel over a screen that has another. */
    var themed: (Context) -> Context = { it }
}
