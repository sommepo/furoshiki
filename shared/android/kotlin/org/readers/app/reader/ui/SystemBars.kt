// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.view.View
import android.view.Window
import android.view.WindowInsets
import android.view.WindowInsetsController

/** Android's status and navigation bars, out of the way of a window that fills its display. */
object SystemBars {
    /** Hides them; a swipe from the edge shows them for a moment. */
    fun hide(window: Window?) {
        window?.insetsController?.let {
            it.hide(WindowInsets.Type.systemBars())
            it.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }

    /**
     * Keeps [view] beside the bars that stay all the same: Android listens first to the window with
     * the focus, and the one on a second display does not take it. Hidden bars take no room.
     */
    fun keepClear(view: View) = view.setOnApplyWindowInsetsListener { it, insets ->
        val bars = insets.getInsets(WindowInsets.Type.systemBars())
        if (it.paddingLeft != bars.left || it.paddingTop != bars.top || it.paddingRight != bars.right || it.paddingBottom != bars.bottom) {
            it.setPadding(bars.left, bars.top, bars.right, bars.bottom)
        }
        insets
    }
}
