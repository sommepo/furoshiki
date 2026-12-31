// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.reader

import android.app.Activity
import android.app.ActivityOptions
import android.app.Application
import android.content.Intent
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log

/**
 * The app's screens opened on [display] from [game], which stays in front on its own. They run in the
 * game's process, so their coming and going is heard of here: [shut] is told once the last is gone.
 */
class BelowScreens(private val game: Activity, private val display: Int, private val onShut: () -> Unit) : Application.ActivityLifecycleCallbacks {
    private val open = HashSet<Activity>()
    private val seen = HashSet<Activity>()
    private val main = Handler(Looper.getMainLooper())
    private var done = false

    /** One screen may lead to another, or be made anew: a moment without any is not the end. */
    private val check = Runnable { if (open.isEmpty()) shut() }

    fun open(screen: Intent): Boolean {
        game.application.registerActivityLifecycleCallbacks(this)
        main.postDelayed(check, NEVER_CAME_MS)
        return runCatching {
            game.startActivity(
                Intent(screen).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_MULTIPLE_TASK),
                ActivityOptions.makeBasic().setLaunchDisplayId(display).toBundle()
            )
        }.onFailure { Log.w("Furoshiki", "Display $display refused a screen: ${it.message}") }.isSuccess
    }

    fun shut() {
        if (done) return
        done = true
        main.removeCallbacks(check)
        game.application.unregisterActivityLifecycleCallbacks(this)
        for (left in open.toList()) left.finishAndRemoveTask()
        open.clear()
        onShut()
    }

    /** Lets go of screens that were left, not shut (Android's own Home on that display). */
    fun shutIfUnseen() {
        if (open.isNotEmpty() && seen.isEmpty()) shut()
    }

    override fun onActivityCreated(activity: Activity, state: Bundle?) {
        if (activity === game || activity.display?.displayId != display) return
        main.removeCallbacks(check)
        open += activity
    }

    override fun onActivityStarted(activity: Activity) {
        if (activity in open) seen += activity
    }

    override fun onActivityStopped(activity: Activity) {
        seen -= activity
    }

    override fun onActivityDestroyed(activity: Activity) {
        seen -= activity
        if (open.remove(activity) && open.isEmpty()) main.postDelayed(check, BETWEEN_MS)
    }

    override fun onActivityResumed(activity: Activity) {}
    override fun onActivityPaused(activity: Activity) {}
    override fun onActivitySaveInstanceState(activity: Activity, state: Bundle) {}

    private companion object {
        const val BETWEEN_MS = 250L
        const val NEVER_CAME_MS = 6000L
    }
}
