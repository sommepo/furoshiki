// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.annotation.SuppressLint
import android.app.Activity
import android.app.ActivityOptions
import android.os.Bundle
import android.view.KeyEvent
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.webkit.JavascriptInterface
import android.webkit.WebView
import android.webkit.WebViewClient
import org.json.JSONObject

/**
 * Secondary display home activity (`SECONDARY_HOME`) when Furoshiki is the device launcher
 * ([HomeScreen]). Displays the selected title and controls while the shelf is active, or system
 * status (clock, battery, volume, brightness) and a shelf shortcut when another app is in front.
 * A game's trackpad or lower console screen overlays this activity during gameplay.
 *
 * Touching this display moves Android input focus here; controller events are forwarded back to
 * [HomeActivity] so both displays behave as one unified menu.
 */
class LowerActivity : Activity() {
    private lateinit var view: WebView
    private var loaded = false

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        view = WebView(this)
        view.setBackgroundColor(android.graphics.Color.BLACK)
        // Disable Android's default focus highlight overlay on key press (matches HomeActivity).
        view.defaultFocusHighlightEnabled = false
        view.settings.javaScriptEnabled = true
        view.settings.allowFileAccess = true
        view.isVerticalScrollBarEnabled = false
        view.addJavascriptInterface(Bridge(), "FuroshikiHost")
        view.webViewClient = object : WebViewClient() {
            override fun onPageFinished(page: WebView, url: String) {
                loaded = true
                tell()
            }

            // The page's process was ended by the system: the page is made again. Unanswered, the app ends too.
            override fun onRenderProcessGone(page: WebView, detail: android.webkit.RenderProcessGoneDetail): Boolean {
                loaded = false
                recreate()
                return true
            }
        }
        setContentView(view)
        view.loadUrl("file:///android_asset/front/index.html#lower")
        live = this
        // Notify HomeActivity that the lower display is ready so it switches to full-shelf layout.
        HomeActivity.front?.lowerCame()
    }

    override fun onResume() {
        super.onResume()
        window.insetsController?.let {
            it.hide(WindowInsets.Type.systemBars())
            it.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
        tell()
    }

    /**
     * Handles the Home key when this secondary display holds input focus, routing focus back to
     * the shelf on the primary display.
     */
    override fun onNewIntent(intent: android.content.Intent) {
        super.onNewIntent(intent)
        if (HomeActivity.front == null) {
            runCatching { startActivity(HomeScreen.home(), ActivityOptions.makeBasic().setLaunchDisplayId(0).toBundle()) }
        } else {
            HomeActivity.front?.remote("home")
        }
    }

    /**
     * Returns input focus to [HomeActivity] on the primary display shortly after this display is
     * tapped while the shelf is active, so controller and Home key input continue targeting the shelf.
     */
    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (!hasFocus || HomeActivity.front == null) return
        view.postDelayed({
            if (HomeActivity.front == null || !hasWindowFocus()) return@postDelayed
            runCatching {
                startActivity(
                    android.content.Intent(this, HomeActivity::class.java).setAction(HomeScreen.ACTION_FOCUS)
                        .addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK or android.content.Intent.FLAG_ACTIVITY_NO_ANIMATION),
                    ActivityOptions.makeBasic().setLaunchDisplayId(0).toBundle()
                )
            }
        }, 350)
    }

    override fun onDestroy() {
        if (live === this) live = null
        super.onDestroy()
    }

    /** Updates the lower WebView with the latest title payload and whether the shelf is in front. */
    fun tell() {
        if (!loaded) return
        val shown = if (lastShown.isEmpty()) "null" else JSONObject.quote(lastShown)
        view.evaluateJavascript("if (window.Lower) Lower.tell($shown, ${HomeActivity.front == null})", null)
    }

    // Forward key events to the active shelf on the primary display.
    override fun dispatchKeyEvent(event: KeyEvent): Boolean =
        HomeActivity.front?.dispatchKeyEvent(event) ?: super.dispatchKeyEvent(event)

    // Forward joystick motion events (sticks, triggers, hat d-pad) to the primary shelf so
    // touching the secondary display never traps controller navigation on the lower screen.
    override fun dispatchGenericMotionEvent(event: android.view.MotionEvent): Boolean {
        val joystick = event.source and android.view.InputDevice.SOURCE_CLASS_JOYSTICK != 0
        return (if (joystick) HomeActivity.front?.dispatchGenericMotionEvent(event) else null)
            ?: super.dispatchGenericMotionEvent(event)
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() = Unit

    private inner class Bridge {
        /** Forwards button taps from the lower WebView to the primary shelf. */
        @JavascriptInterface
        fun remote(what: String) = runOnUiThread { HomeActivity.front?.remote(what) }

        @JavascriptInterface
        fun status(): String = Device.status(this@LowerActivity).put("dim", Device.mayDim(this@LowerActivity)).toString()

        @JavascriptInterface
        fun volume(direction: Int): Int = Device.stepVolume(this@LowerActivity, direction)

        @JavascriptInterface
        fun brightness(direction: Int): Int = Device.stepBrightness(this@LowerActivity, direction)

        /** Brings the shelf to the front on the primary display. */
        @JavascriptInterface
        fun home() = runOnUiThread {
            runCatching { startActivity(HomeScreen.home(), ActivityOptions.makeBasic().setLaunchDisplayId(0).toBundle()) }
        }
    }

    companion object {
        /** Active instance on the secondary display, if running. */
        @Volatile
        var live: LowerActivity? = null

        /** Last JSON payload sent from HomeActivity for the lower display. */
        @Volatile
        var lastShown = ""
    }
}
