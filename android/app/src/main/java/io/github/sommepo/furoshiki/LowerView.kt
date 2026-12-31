// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Context
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.Window
import android.view.WindowInsets
import android.view.WindowManager
import android.view.inputmethod.InputMethodManager
import android.webkit.JavascriptInterface
import android.webkit.RenderProcessGoneDetail
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.EditText
import android.widget.FrameLayout
import io.github.sommepo.furoshiki.reader.ui.PlaceContext
import io.github.sommepo.furoshiki.reader.ui.ReaderFaces
import io.github.sommepo.furoshiki.reader.ui.SheetPlace
import io.github.sommepo.furoshiki.reader.ui.SheetStack
import org.json.JSONObject

/** Tells the page in this view how much of it the keyboard covers (Front.keyboard), so that its lists and fields stay above. */
fun WebView.followKeyboard(call: (String) -> Unit) = setOnApplyWindowInsetsListener { view, insets ->
    call("window.Front && Front.keyboard && Front.keyboard(${insets.getInsets(WindowInsets.Type.ime()).bottom})")
    view.onApplyWindowInsets(insets)
}

/**
 * The second display's page (index.html#lower, below.js): a copy of what the first display's page
 * has for a finger, whose touches are told back to it. The same view is in the window over the
 * second display while Furoshiki is an ordinary app (HomeActivity.LowerPage) and in that display's own
 * home screen (LowerActivity), where it also shows the time, the apps and the device's keys while
 * another app is in front (away.js).
 */
@SuppressLint("SetJavaScriptEnabled", "ViewConstructor")
class LowerView(
    context: Context,
    /** The activity that opens what is asked for here. */
    private val from: Activity,
    /** The page's process was ended by the system: it has to be made again. */
    private val gone: () -> Unit,
) : WebView(context) {
    private var loaded = false

    /** A field of the page has the cursor. */
    @Volatile
    private var pageTyping = false

    /** A field here has the cursor: this display keeps the keys until it is left. */
    val typing: Boolean get() = pageTyping || sheets.isOpen && sheets.findFocus() is EditText

    private val place = object : SheetPlace {
        override val sheets: SheetStack get() = this@LowerView.sheets
        // This window can have the focus at any time: Android gives it with the touch.
        override fun typing(on: Boolean) = Unit
    }

    /** What the app's own questions are asked with, to open over this page. */
    val sheetContext: Context = ReaderFaces.themed(PlaceContext(context, R.style.Theme_Reader, place))
    private val sheets: SheetStack = SheetStack(sheetContext)

    /** A key of the controller, by the page's name for it: true while a question here has them. */
    fun sheetKey(name: String): Boolean {
        if (!sheets.isOpen) return false
        val code = when (name) {
            "Enter" -> KeyEvent.KEYCODE_BUTTON_A
            "Escape" -> KeyEvent.KEYCODE_BUTTON_B
            "ArrowUp" -> KeyEvent.KEYCODE_DPAD_UP
            "ArrowDown" -> KeyEvent.KEYCODE_DPAD_DOWN
            "ArrowLeft" -> KeyEvent.KEYCODE_DPAD_LEFT
            "ArrowRight" -> KeyEvent.KEYCODE_DPAD_RIGHT
            else -> return true
        }
        sheets.key(KeyEvent(KeyEvent.ACTION_DOWN, code))
        sheets.key(KeyEvent(KeyEvent.ACTION_UP, code))
        return true
    }

    init {
        setBackgroundColor(android.graphics.Color.BLACK)
        // The page draws its own mark of what is in hand.
        defaultFocusHighlightEnabled = false
        settings.javaScriptEnabled = true
        settings.allowFileAccess = true
        settings.setSupportZoom(false)
        isVerticalScrollBarEnabled = false
        addJavascriptInterface(Bridge(), "FuroshikiHost")
        webViewClient = object : WebViewClient() {
            override fun onPageFinished(page: WebView, url: String) {
                loaded = true
                tell()
            }

            override fun onRenderProcessGone(page: WebView, detail: RenderProcessGoneDetail): Boolean {
                loaded = false
                gone()
                return true
            }
        }
        followKeyboard { evaluateJavascript(it, null) }
        loadUrl("file:///android_asset/front/index.html#lower")
    }

    /** Puts this page in its [window], whole: the keyboard comes over it, as over the first display's. */
    fun putIn(window: Window) {
        window.setDecorFitsSystemWindows(false)
        window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
        val whole = FrameLayout(context)
        whole.addView(this)
        whole.addView(sheets)
        window.setContentView(whole)
        CrtMenus.dress(this, bends = false)
    }

    /** Shows what the first display's page last sent, or this display's own page where [away]. */
    fun tell(away: Boolean = false) {
        if (!loaded) return
        val shown = if (lastShown.isEmpty()) "null" else JSONObject.quote(lastShown)
        evaluateJavascript("if (window.Lower) Lower.tell($shown, $away)", null)
    }

    /** The other apps or their icons changed. */
    fun appsChanged() {
        if (loaded) evaluateJavascript("if (window.Lower) Lower.status()", null)
    }

    /**
     * Whether a key pressed while this display has the keys is the shelf's: every one but those typed
     * here. Back is always the shelf's: it closes the list with the field, never this window.
     */
    fun isShelfs(event: KeyEvent): Boolean =
        !typing || event.keyCode == KeyEvent.KEYCODE_BACK || event.source and android.view.InputDevice.SOURCE_GAMEPAD == android.view.InputDevice.SOURCE_GAMEPAD

    /** What this page may ask of the app. What it shows of the library comes from the first display's page. */
    private inner class Bridge {
        /** What a finger did, for the first display's page (Front.remote). */
        @JavascriptInterface
        fun remote(what: String) = from.runOnUiThread { HomeActivity.front?.remote(what) }

        /** A field was taken up or left: the keyboard with it. */
        @JavascriptInterface
        fun typing(on: Boolean) = from.runOnUiThread {
            pageTyping = on
            val keyboard = context.getSystemService(InputMethodManager::class.java)
            if (on) {
                requestFocus()
                keyboard.showSoftInput(this@LowerView, 0)
            } else {
                keyboard.hideSoftInputFromWindow(windowToken, 0)
            }
        }

        // ---- With another app in front (away.js) ----

        @JavascriptInterface
        fun status(): String = Device.status(from).toString()

        @JavascriptInterface
        fun setVolume(level: Int) = Device.setVolume(from, level)

        @JavascriptInterface
        fun setBrightness(level: Int) = Device.setBrightness(from, level)

        /** The game held in play in this app, with its title; empty when there is none. */
        @JavascriptInterface
        fun playing(): String = HomeScreen.playing(from)?.takeIf { !HomeScreen.isCompanion(it) }
            ?.let { it.put("title", HomeScreen.titleOf(from, it.optString("path"), it.optString("console"), "Game")) }?.toString().orEmpty()

        @JavascriptInterface
        fun resume() = from.runOnUiThread { HomeScreen.gameInFront(from) }

        /** The library on the first display. */
        @JavascriptInterface
        fun home() = from.runOnUiThread { Displays.start(from, HomeScreen.home(), Displays.FIRST) }

        @JavascriptInterface
        fun apps(): String = AppList.of(from).toString()

        @JavascriptInterface
        fun openAppOn(name: String, activity: String, below: Boolean) =
            from.runOnUiThread { AppList.open(from, name, activity, below) }

        @JavascriptInterface
        fun pinApp(id: String, on: Boolean) = AppList.pin(from, id, on)

        @JavascriptInterface
        fun system(what: String) = from.runOnUiThread { Device.open(from, what) }

        /** A text of the page's own files (loadThemes and the like). */
        @JavascriptInterface
        fun asset(path: String): String = from.assets.open("front/$path").bufferedReader().use { it.readText() }
    }

    companion object {
        /** What the first display's page last sent: a page made later starts with it. */
        @Volatile
        var lastShown = ""

        /** Whether a joystick's motion is the shelf's rather than this page's. */
        fun isStick(event: MotionEvent): Boolean =
            event.source and android.view.InputDevice.SOURCE_CLASS_JOYSTICK != 0
    }
}
