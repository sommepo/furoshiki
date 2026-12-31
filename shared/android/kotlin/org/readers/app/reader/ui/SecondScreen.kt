// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.app.Activity
import android.app.Presentation
import android.content.Context
import android.content.SharedPreferences
import android.graphics.Color
import android.hardware.display.DisplayManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Display
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import com.google.android.material.color.MaterialColors
import org.readers.app.R
import org.readers.app.reader.ReaderLog as Log
import org.readers.app.reader.ReaderSettings

/**
 * The reader's use of a second display. The console has one screen, so on a device with two
 * displays the other one has nothing to show: while a game runs, the reader makes it the
 * trackpad for its cursor and the place for its panel. With one display, or with this switched
 * off, there is no such screen and the game's own display does both.
 *
 * The window on the second display does not take the focus, so the controller keeps talking to
 * the game; where Android leaves the focus on that display all the same, it passes the controller on ([carries]).
 */
class SecondScreen(
    private val activity: Activity,
    /** Called when the second screen appeared or went away. */
    private val onChanged: () -> Unit
) : DisplayManager.DisplayListener, SharedPreferences.OnSharedPreferenceChangeListener {

    private val displays = activity.getSystemService(Context.DISPLAY_SERVICE) as DisplayManager
    private val settings = ReaderSettings(activity)
    private var pad: Pad? = null
    private var started = false
    private var backlogGame: String? = null
    private var curtain: Pair<String, String>? = null

    /** The backlog there came or went: an app's key for it says so. */
    var backlogChanged: () -> Unit = {}

    /** What is drawn there opens its menus and panels with this context ([SheetPlace]); null without such a display. */
    val place: Context? get() = pad?.here

    /** The display in use, or null while there is none. */
    val displayId: Int? get() = pad?.display?.displayId

    /** A menu or panel is open there; the game's display has the controller, and hands it its keys ([key]). */
    val sheetOpen: Boolean get() = pad?.sheets?.isOpen == true

    /** A key of the controller for the menu or panel open there; false while there is none. */
    fun key(event: android.view.KeyEvent): Boolean = pad?.sheets?.key(event) == true

    /**
     * Something to say while no game is to be seen ([title] and [state], as "Loading"), over all of
     * that display; null once there is one, which it fades into.
     */
    fun setCurtain(title: String?, state: String = "") {
        val next = title?.let { it to state }
        if (curtain == next) return
        curtain = next
        pad?.showCurtain(next)
    }

    /** What the overlay on the second display needs; set before [start]. */
    var host: ReaderOverlay.Host? = null

    /** What lies under the overlay there: a console's lower screen, in an app that shows it. */
    var under: ((Context) -> View)? = null

    /** What lies over the overlay there, along its foot: an app's own keys. Null from it: nothing. */
    var over: ((Context) -> View?)? = null

    /**
     * What lies over the whole of that display, above the reader's overlay, where [under] is a
     * console's lower screen: an app's own controls in a corner (they take only their own taps).
     */
    var corner: ((Context) -> View?)? = null

    /**
     * A finger came down on that display, or was lifted from it. Android gives the keys to the display touched last, which
     * is not the game's: the app takes them back here (else the controller works nothing).
     */
    var touched: (() -> Unit)? = null

    /** The keys that a window with the focus there (something is typed in it) must not keep: the controller's. */
    var padKeys: ((android.view.KeyEvent) -> Boolean)? = null

    /** The same for its sticks. */
    var padMotion: ((android.view.MotionEvent) -> Boolean)? = null

    /**
     * Android keeps the focus on this display although the game asked for it (newer versions do, while a
     * window of the app's is here): then this window has it, and all the controller sends is the game's.
     */
    var carries = false
        set(value) {
            if (field == value) return
            field = value
            pad?.focusable()
        }

    /** True while the second display is the reader's. */
    val active: Boolean get() = pad != null

    /** True while the live backlog is shown on the second display (dual-screen exclusive). */
    val backlogShown: Boolean get() = pad != null && backlogGame != null

    /** Shows or hides the live backlog on the second display: over the line, with part of the trackpad left. */
    fun setBacklog(game: String?) {
        val next = game?.takeIf { it.isNotEmpty() }
        if (backlogGame == next) return
        backlogGame = next
        pad?.showBacklog(next)
        backlogChanged()
    }

    fun start() {
        if (started) return
        started = true
        displays.registerDisplayListener(this, Handler(Looper.getMainLooper()))
        settings.preferences.registerOnSharedPreferenceChangeListener(this)
        update()
    }

    private val handler = Handler(Looper.getMainLooper())
    private val again = Runnable { if (pad == null) update() }

    /** How many times in a row Android has not let this window on the display. */
    private var refused = 0

    fun stop() {
        if (!started) return
        started = false
        refused = 0
        handler.removeCallbacks(again)
        displays.unregisterDisplayListener(this)
        settings.preferences.unregisterOnSharedPreferenceChangeListener(this)
        release()
    }

    override fun onDisplayAdded(displayId: Int) = update()

    override fun onDisplayRemoved(displayId: Int) = update()

    override fun onDisplayChanged(displayId: Int) = update()

    override fun onSharedPreferenceChanged(prefs: SharedPreferences?, key: String?) {
        if (key == null || key == ReaderSettings.KEY_SECOND_SCREEN) update()
    }

    /** The display to use: one that is not the game's, is switched on and can take a window. */
    private fun choose(): Display? {
        if (!settings.secondScreen) return null
        return ReaderSettings.secondDisplayOf(activity, activity.display?.displayId)
    }

    private fun update() {
        if (!started || activity.isFinishing || activity.isDestroyed) return
        val wanted = choose()
        val current = pad
        // Recreate the secondary presentation window if the system dismissed it (for example,
        // after a display configuration change while paused).
        if (current?.display?.displayId == wanted?.displayId && current?.isShowing != false) return
        release(notify = false)
        val host = host
        if (wanted != null && host != null) {
            try {
                pad = Pad(wanted, host).also { made ->
                    made.setOnDismissListener {
                        // Not one this class let go of (release() forgets it first): the system's.
                        if (pad === made) Handler(Looper.getMainLooper()).postDelayed({ if (pad === made) update() }, 300)
                    }
                    made.show()
                    made.focusable()
                    backlogGame?.let { made.showBacklog(it, glide = false) }
                    curtain?.let { made.showCurtain(it) }
                }
                refused = 0
            } catch (e: WindowManager.InvalidDisplayException) {
                // The display went away meanwhile, and the listener hears of it. Or the page of the
                // screen before this one is still there: newer Androids take one such window at a time.
                if (refused == 0) Log.warning("[Reader] The second display could not be used: ${e.message}")
                pad = null
                if (refused++ < REFUSED_MOST) handler.postDelayed(again, REFUSED_WAIT_MS)
            } catch (e: WindowManager.BadTokenException) {
                Log.warning("[Reader] The second display could not be used: ${e.message}")
                pad = null
            }
        }
        onChanged()
    }

    private fun release(notify: Boolean = true) {
        val current = pad ?: return
        pad = null
        try {
            current.showBacklog(null, glide = false)
            current.sheets.clear()
            current.dismiss()
        } catch (_: Exception) {
            // Its display is gone, and the window with it.
        }
        if (notify) onChanged()
    }

    /** The window on the second display, with the reader's overlay for that display. */
    private inner class Pad(display: Display, private val host: ReaderOverlay.Host) : Presentation(activity, display), SheetPlace {

        /** The context of all that is drawn here: the app's colours, and menus that open in this window. */
        val here: Context = ReaderFaces.themed(PlaceContext(context, R.style.Theme_Reader, this))
        override val sheets = SheetStack(here)

        private val stage = FrameLayout(here)
        private val root = FrameLayout(here)
        private val overlay = ReaderOverlay(here, host, secondary = true, overGame = under != null)
        private val backlogSlot = FrameLayout(here).apply { visibility = View.GONE }
        private var backlogView: BacklogView? = null
        private var backlogFor: String? = null
        private var curtainView: View? = null

        /** Whether the app has buttons over the corners of this display. */
        private var cornered = false
        private var typed = false

        override fun dispatchTouchEvent(event: android.view.MotionEvent): Boolean {
            if (event.actionMasked == android.view.MotionEvent.ACTION_DOWN && typed) {
                // A touch beside what is typed in ends the typing.
                val field = currentFocus
                val at = android.graphics.Rect()
                if (field == null || !field.getGlobalVisibleRect(at) || !at.contains(event.x.toInt(), event.y.toInt())) typing(false)
            }
            if (event.actionMasked == android.view.MotionEvent.ACTION_DOWN || event.actionMasked == android.view.MotionEvent.ACTION_UP) overlay.stir()
            val taken = super.dispatchTouchEvent(event)
            // Android gives the keys to this display as a finger lands on it, not as it lifts: a
            // stroke on the trackpad would keep the controller from the game to its end.
            when (event.actionMasked) {
                android.view.MotionEvent.ACTION_DOWN, android.view.MotionEvent.ACTION_UP,
                android.view.MotionEvent.ACTION_CANCEL -> if (!typed) touched?.invoke()
            }
            return taken
        }

        override fun dispatchKeyEvent(event: android.view.KeyEvent): Boolean {
            if (carries && !typed) return padKeys?.invoke(event) == true
            if (ReaderSettings.hasPadSource(event.source) && padKeys?.invoke(event) == true) return true
            if (typed && event.keyCode == android.view.KeyEvent.KEYCODE_BACK) {
                if (event.action == android.view.KeyEvent.ACTION_UP) typing(false)
                return true
            }
            return super.dispatchKeyEvent(event)
        }

        override fun dispatchGenericMotionEvent(event: android.view.MotionEvent): Boolean =
            carries && event.isFromSource(android.view.InputDevice.SOURCE_JOYSTICK) && padMotion?.invoke(event) == true ||
                super.dispatchGenericMotionEvent(event)

        fun focusable() {
            val window = window ?: return
            if (typed || carries) window.clearFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
            else window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
        }

        override fun typing(on: Boolean) {
            if (typed == on) return
            typed = on
            val window = window ?: return
            if (on) {
                focusable()
            } else {
                val field = currentFocus
                window.insetsController?.hide(android.view.WindowInsets.Type.ime())
                focusable()
                field?.clearFocus()
                touched?.invoke()
            }
        }

        override fun onWindowFocusChanged(hasFocus: Boolean) {
            super.onWindowFocusChanged(hasFocus)
            SystemBars.hide(window)
            if (hasFocus && typed) currentFocus?.let {
                (activity.getSystemService(Context.INPUT_METHOD_SERVICE) as? android.view.inputmethod.InputMethodManager)?.showSoftInput(it, 0)
            }
        }

        fun showBacklog(game: String?, glide: Boolean = true) {
            val slot = backlogSlot
            if (game == null) {
                val leaving = backlogView ?: return
                typing(false)
                backlogView = null
                backlogFor = null
                leaving.release()
                overlay.coverHeight = 0
                fun gone() {
                    slot.removeView(leaving)
                    if (backlogView == null) slot.visibility = View.GONE
                }
                if (glide) Motion.slideOut(leaving, slot.height.toFloat(), fade = false) { gone() } else gone()
                return
            }
            if (backlogFor == game && backlogView != null) return
            backlogView?.let { it.release(); slot.removeView(it) }
            val whole = under != null
            val view = BacklogView(
                here, game, live = true, textScale = if (whole) 1.15f else .9f, offerAnkiSetup = { host.offerAnkiSetup(it) }, popupOver = stage,
            ) { host.openDictionaries() }.apply {
                setBackgroundColor(MaterialColors.getColor(here, com.google.android.material.R.attr.colorSurface, Color.BLACK))
                isClickable = true
                if (cornered) keepCornersClear()
            }
            slot.addView(view, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            slot.visibility = View.VISIBLE
            backlogView = view
            backlogFor = game
            fun place() {
                if (backlogView !== view) return
                // Where the display is the reader's, the trackpad keeps the upper part of it.
                val tall = if (whole) stage.height else overlay.roomForBacklog()
                slot.layoutParams = slot.layoutParams.apply { height = tall }
                if (!whole) overlay.coverHeight = tall
                if (glide) Motion.slideIn(view, tall.toFloat(), fade = false)
            }
            if (stage.height > 0) place() else stage.post { place() }
        }

        fun showCurtain(said: Pair<String, String>?) {
            val before = curtainView
            if (said == null) {
                curtainView = null
                before?.let { Motion.fadeOut(it) { root.removeView(it) } }
                return
            }
            before?.let { root.removeView(it) }
            val look = ReaderFaces.look(here)
            val density = here.resources.displayMetrics.density
            val view = android.widget.LinearLayout(here).apply {
                orientation = android.widget.LinearLayout.VERTICAL
                gravity = android.view.Gravity.CENTER
                isClickable = true
                setBackgroundColor(look.ground)
                val side = (32 * density).toInt()
                setPadding(side, side, side, side)
                addView(android.widget.TextView(context).apply {
                    text = said.first
                    typeface = ReaderFaces.display(context)
                    textSize = 22f
                    maxLines = 3
                    ellipsize = android.text.TextUtils.TruncateAt.END
                    gravity = android.view.Gravity.CENTER
                    setTextColor(look.ink)
                })
                addView(android.widget.TextView(context).apply {
                    text = said.second.uppercase()
                    typeface = ReaderFaces.mono(context)
                    textSize = 13f
                    letterSpacing = .14f
                    gravity = android.view.Gravity.CENTER
                    setTextColor(look.muted)
                    setPadding(0, (14 * density).toInt(), 0, 0)
                })
            }
            // Under the menus, over everything else.
            root.addView(view, root.indexOfChild(sheets), FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            curtainView = view
            if (before == null && root.isLaidOut) Motion.fadeIn(view)
        }

        override fun onStop() {
            showBacklog(null, glide = false)
            super.onStop()
        }

        override fun onCreate(savedInstanceState: Bundle?) {
            super.onCreate(savedInstanceState)
            window?.setFlags(
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL
            )
            // The trackpad and the line above, the app's keys (if any) below them: the keys take
            // their own strip, so that nothing of the line is drawn under them.
            val column = android.widget.LinearLayout(here).apply { orientation = android.widget.LinearLayout.VERTICAL }
            root.setBackgroundColor(if (under != null) Color.BLACK else ReaderFaces.look(here).ground)
            val all = { FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT) }
            under?.let { stage.addView(it(here), all()) }
            // The controller is the game's: with its first key Android would mark something here as in hand.
            overlay.descendantFocusability = ViewGroup.FOCUS_BLOCK_DESCENDANTS
            stage.addView(overlay, all())
            overlay.onUncover = { setBacklog(null) }
            stage.addView(backlogSlot, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, android.view.Gravity.BOTTOM))
            corner?.invoke(here)?.let {
                cornered = true
                stage.addView(it, all())
            }
            column.addView(stage, android.widget.LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
            over?.invoke(here)?.let {
                (it as? ViewGroup)?.descendantFocusability = ViewGroup.FOCUS_BLOCK_DESCENDANTS
                column.addView(it, android.widget.LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
            }
            root.addView(column, all())
            overlay.covered = { sheets.isOpen || curtainView != null }
            if (under == null) overlay.dims = root
            root.addView(sheets, all())
            setContentView(root)
            SystemBars.keepClear(root)
        }

        override fun onStart() {
            super.onStart()
            SystemBars.hide(window)
        }
    }

    companion object {
        /** How much of the display above the keys the backlog takes, where the rest is the trackpad ([ReaderOverlay.roomForBacklog]). */
        const val BACKLOG_PERCENT = 58

        /** A window on the second display that Android refused, as another is still there, is tried again this soon and this often. */
        const val REFUSED_WAIT_MS = 60L
        const val REFUSED_MOST = 80
    }
}
