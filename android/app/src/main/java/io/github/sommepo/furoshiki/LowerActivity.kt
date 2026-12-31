// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.view.KeyEvent
import android.view.MotionEvent
import io.github.sommepo.furoshiki.reader.ui.SystemBars

/**
 * The second display's home (`SECONDARY_HOME`) when Furoshiki is the device's home app
 * ([HomeScreen]): the same page as the window over that display otherwise ([LowerView]). While the
 * library is in front on the first display it is that page's other half; while another app is, it has
 * the time, the game held, the apps and the device's keys. A game puts its own page over it.
 *
 * Touching this display moves Android's input focus here; a controller's events are passed on to
 * [HomeActivity], and the focus is given back, so that both displays act as one.
 */
class LowerActivity : Activity() {
    lateinit var view: LowerView
        private set

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        view = LowerView(this, this) { recreate() }
        view.putIn(window)
        live = this
        // The library's page is now the first display's half.
        HomeActivity.front?.lowerCame()
    }

    override fun onStart() {
        super.onStart()
        view.onResume()
    }

    // A game's page covers this one: it draws nothing meanwhile.
    override fun onStop() {
        view.onPause()
        super.onStop()
    }

    override fun onResume() {
        super.onResume()
        SystemBars.hide(window)
        tell()
    }

    /** The Home key while this display has the focus: the library's on the first display. */
    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        val shelf = HomeActivity.front
        if (shelf == null) Displays.start(this, HomeScreen.home(), Displays.FIRST) else shelf.remote("home")
    }

    /**
     * Gives the input focus back to the first display shortly after a touch here, so that the
     * controller and the Home key go on working what is in front there: the library, which is left
     * as it is, or another app. A field being typed in keeps it.
     */
    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) giveKeysBack()
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        val taken = super.dispatchTouchEvent(event)
        if (event.actionMasked == MotionEvent.ACTION_UP) giveKeysBack()
        return taken
    }

    private val keysBack = Runnable {
        if (!hasWindowFocus() || view.typing) return@Runnable
        val target = if (HomeActivity.front != null) Intent(this, HomeActivity::class.java).setAction(HomeScreen.ACTION_FOCUS)
        else Intent(this, KeysActivity::class.java)
        Displays.start(this, target.addFlags(Intent.FLAG_ACTIVITY_NO_ANIMATION), Displays.FIRST)
    }

    private fun giveKeysBack() {
        view.removeCallbacks(keysBack)
        view.postDelayed(keysBack, 350)
    }

    override fun onDestroy() {
        if (live === this) live = null
        super.onDestroy()
    }

    /** The other apps' icons were drawn. */
    fun appsChanged() = runOnUiThread { view.appsChanged() }

    private val telling = Runnable { view.tell(away = HomeActivity.front == null) }

    /**
     * Shows what the library's page last sent, or this display's own page while something else is in
     * front. That is waited for a moment: the library leaves the front and comes back in one go when
     * it is given the focus.
     */
    fun tell() {
        view.removeCallbacks(telling)
        if (HomeActivity.front == null) view.postDelayed(telling, 250) else telling.run()
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean =
        (if (view.isShelfs(event)) HomeActivity.front?.dispatchKeyEvent(event) else null) ?: super.dispatchKeyEvent(event)

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean =
        (if (LowerView.isStick(event)) HomeActivity.front?.dispatchGenericMotionEvent(event) else null)
            ?: super.dispatchGenericMotionEvent(event)

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() = Unit

    companion object {
        /** Active instance on the secondary display, if running. */
        @Volatile
        var live: LowerActivity? = null
    }
}

/** Shows nothing and ends at once: the first display has the keys again, with what was in front there still in front. */
class KeysActivity : io.github.sommepo.furoshiki.companion.FocusActivity()
