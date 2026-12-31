// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.ActivityOptions
import android.content.Context
import android.content.Intent
import android.view.Display
import io.github.sommepo.furoshiki.reader.ReaderSettings

/** Starting a screen on the display it is meant for, on a device with two. */
object Displays {
    const val FIRST = Display.DEFAULT_DISPLAY

    /** The second display's number, or null on a device with one. */
    fun second(context: Context): Int? = ReaderSettings.secondDisplayOf(context, FIRST)?.displayId

    /** Starts [intent] on [display]; false where Android refuses it. */
    fun start(context: Context, intent: Intent, display: Int): Boolean = runCatching {
        context.startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK), ActivityOptions.makeBasic().setLaunchDisplayId(display).toBundle())
    }.isSuccess
}
