// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Activity
import android.app.ActivityOptions
import android.content.Intent
import android.hardware.display.DisplayManager
import android.view.Display

/**
 * Started from the second display's own launcher, an app's task is put on that display, with the
 * first showing the launcher. The shelf and the game belong on the first: they move there themselves.
 */
object DisplayMove {
    /** Asked while Android still starts the activity, both starts are dropped and nothing is shown. */
    private const val AFTER_MS = 600L

    /** Whether [activity] is on another display than the first, which is on and could have it. */
    fun astray(activity: Activity): Boolean {
        val here = activity.display?.displayId ?: return false
        if (here == Display.DEFAULT_DISPLAY) return false
        val main = activity.getSystemService(DisplayManager::class.java).getDisplay(Display.DEFAULT_DISPLAY)
        return main != null && main.state == Display.STATE_ON
    }

    /**
     * Moves [activity]'s task to the first display when it is [astray], once its window is shown.
     * True when it will be asked to: it is resumed there again. [still] is asked first whether that
     * is still wanted, and [there] called when it turns out to be there already (Android can say the
     * old display at first).
     */
    fun toFirst(activity: Activity, still: () -> Boolean = { true }, there: () -> Unit = {}): Boolean {
        if (!astray(activity)) return false
        activity.window.decorView.postDelayed({
            if (activity.isFinishing || activity.isDestroyed || !still()) return@postDelayed
            if (!astray(activity)) return@postDelayed there()
            runCatching {
                activity.startActivity(
                    Intent().setComponent(activity.componentName).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
                    ActivityOptions.makeBasic().setLaunchDisplayId(Display.DEFAULT_DISPLAY).toBundle()
                )
            }
        }, AFTER_MS)
        return true
    }
}
