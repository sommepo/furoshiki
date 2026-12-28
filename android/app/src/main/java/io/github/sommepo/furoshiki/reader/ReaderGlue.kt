// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.reader

import android.app.Activity
import android.content.Context
import android.os.Handler
import android.os.Looper
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.ViewGroup
import io.github.sommepo.furoshiki.GameNative
import io.github.sommepo.furoshiki.reader.cursor.HoverCursor
import io.github.sommepo.furoshiki.reader.screen.Area
import io.github.sommepo.furoshiki.reader.screen.ScreenGeometry
import io.github.sommepo.furoshiki.reader.ui.ReaderHost
import io.github.sommepo.furoshiki.reader.ui.ReaderOverlay
import io.github.sommepo.furoshiki.reader.ui.ScreenTextLayer
import io.github.sommepo.furoshiki.reader.ui.SecondScreen

/**
 * What ties the reading layer to GameActivity, as each reader app's file of this name ties it
 * to its emulator's activity. The surface shows the game alone, so the layer is up whenever
 * the game runs and is not paused.
 */
object ReaderGlue : ReaderNative.Frontend {
    private val main = Handler(Looper.getMainLooper())

    private var surface: SurfaceView? = null
    private var host: ReaderHost? = null
    private var overlay: ReaderOverlay? = null
    private var second: SecondScreen? = null
    private var mouse: GameMouse? = null
    private var activity: Activity? = null
    private var resumed = false
    private var inFront = false

    /** The app's keys for the second display, when it wants them there (GameActivity sets it before attach). */
    var lowerKeys: ((Context) -> View?)? = null

    /** On a console of two screens: the reader's icon in the lower screen's corner, the keys behind it (GameActivity). */
    var lowerCorner: ((Context) -> View?)? = null

    /** The game ended, or never started, by itself. GameActivity goes back to the page. */
    var stoppedByItself: (() -> Unit)? = null

    private const val WATCH_MS = 200L

    private val watch = object : Runnable {
        override fun run() {
            update()
            GameNative.sendCrt()
            main.postDelayed(this, WATCH_MS)
        }
    }

    fun attach(activity: Activity, surface: SurfaceView) {
        this.activity = activity
        this.surface = surface
        ReaderNative.appContext = activity.applicationContext
        ReaderNative.frontend = this
        GameNative // its library, before the first of ReaderNative's calls
        ReaderNative.attachOnce()
        HoverCursor.holdSticks = { held -> ReaderNative.holdSticks(held) }
        val secondScreen = SecondScreen(activity) { overlay?.refresh() }
        // One of the reader's own screens over the game (the backlog, the settings): the second display stays.
        lateinit var readerHost: ReaderHost
        readerHost = ReaderHost(
            activity,
            secondaryActive = { secondScreen.active },
            onLeaving = { covered = true },
            backlog = {
                if (secondScreen.active) {
                    if (secondScreen.backlogShown) secondScreen.setBacklog(null)
                    else secondScreen.setBacklog(ReaderSession.gameKey.takeIf { it.isNotEmpty() })
                } else {
                    readerHost.openBacklogScreen()
                }
            },
            // The page's Settings over the game, as the game menu's row opens it (HomeScreen).
            settings = { io.github.sommepo.furoshiki.HomeScreen.openFromGame(activity, io.github.sommepo.furoshiki.HomeScreen.OPEN_SETTINGS) },
        )
        secondScreen.host = readerHost
        secondScreen.touched = { refocus?.invoke() }
        // The app's keys along the foot of the second display (LowerKeys), where a game leaves it free.
        if (!Console.TWO_SCREENS) secondScreen.over = { context -> lowerKeys?.invoke(context) }
        if (Console.TWO_SCREENS) {
            secondScreen.under = { context -> lowerScreen(context) }
            // The lower screen is the game's: the keys wait behind the reader's icon in its corner.
            secondScreen.corner = { context -> lowerCorner?.invoke(context) }
            ScreenTextLayer.geometryOf = { secondary, width, height -> twoScreens(secondary, width, height) }
            surface.setOnTouchListener { _, event -> second?.active != true && fingerOnLower(event) }
        } else if (Console.KEY == "psvita" || Console.KEY == "switch" ||
            io.github.sommepo.furoshiki.Places.hasMouse(Console.KEY)
        ) {
            surface.setOnTouchListener { view, event -> fingerOnPicture(view, event) }
        }
        // A PC game is played with a mouse: the reader's cursor is that mouse too.
        if (io.github.sommepo.furoshiki.Places.hasMouse(Console.KEY)) {
            mouse = GameMouse(surface).also { HoverCursor.gameMouse = it }
        }
        val layer = ReaderOverlay(activity, readerHost, secondary = false)
        layer.gameSurface = surface
        layer.gameHasMouse = Console.KEY == "pc98"
        layer.visibility = View.GONE
        activity.addContentView(
            layer,
            ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
        )
        host = readerHost
        second = secondScreen
        overlay = layer
        layer.clearCorner(cornerEnd, cornerTop)
        main.post(watch)
    }

    /** Where the app's own button over the game is (the menu's): the reader's layer leaves taps there to it. */
    fun setAppControls(at: (Float, Float) -> Boolean) {
        overlay?.appControlsAt = at
    }

    private var cornerEnd = 0
    private var cornerTop = 0

    /**
     * The app's button in the top right corner takes `end` pixels from the right and stands
     * `top` pixels down (0, 0 when it is not shown): the session line keeps out of its way.
     */
    fun clearCorner(end: Int, top: Int) {
        cornerEnd = end
        cornerTop = top
        overlay?.clearCorner(end, top)
    }

    /** The layer's sizes and settings read again: the device's font or display size has changed. */
    fun refresh() {
        overlay?.refresh()
    }

    /** Whether the on-screen buttons are wanted, as the reader's settings have it now. */
    fun wantsTouchButtons(): Boolean = activity?.let { ReaderSettings(it).touchButtons } ?: false

    /**
     * The on-screen buttons on or off from the game itself (its menu or a shortcut), kept as the
     * setting (Settings › Controls) and shown or taken away at once.
     */
    fun setTouchButtons(on: Boolean) {
        activity?.let { ReaderSettings(it).touchButtons = on }
        overlay?.touchButtonsAlways = wantsTouchButtons()
    }

    fun onResume() {
        resumed = true
        covered = false
        update()
    }

    fun onPause() {
        resumed = false
        update()
    }

    fun onKey(event: KeyEvent): Boolean = ReaderInput.onKey(event)

    fun onMotion(event: MotionEvent): Boolean = ReaderInput.onMotion(event)

    /** The reader's host of the game in play: what the app's Quick menu opens through (GameActivity). */
    val readerHost: ReaderHost? get() = host

    /** True when the second display is active (dual-screen devices like the Thor). */
    val hasSecondScreen: Boolean get() = second?.active == true

    /** True while the live backlog is shown on the second display. */
    val lowerBacklogShown: Boolean get() = second?.backlogShown == true

    /** Shows or hides the live backlog on the second display (no-op on single-screen devices). */
    fun setLowerBacklog(shown: Boolean) {
        val sec = second ?: return
        if (!sec.active) return
        sec.setBacklog(if (shown) ReaderSession.gameKey.takeIf { it.isNotEmpty() } else null)
    }

    /** The reader's own menu (*More settings*); [onClosed] once it is shut, whatever was chosen. */
    fun showMenu(onClosed: () -> Unit = {}) {
        val anchor = overlay
        val readerHost = host
        if (anchor == null || readerHost == null) onClosed() else readerHost.showMenu(anchor, onClosed)
    }

    /** Gives the keys back to the game's display after a touch on the second one (GameActivity). */
    var refocus: (() -> Unit)? = null

    /**
     * True while a reader screen (such as backlog or settings) covers the game activity. Keeps
     * the second display's trackpad and keys active even though the game itself is not in front.
     */
    private var covered = false

    /** True while the game is paused for reading or behind the game menu, keeping the reader active. */
    var held = false
        set(value) {
            field = value
            ReaderSession.pausedForReading = value
            update()
        }

    /**
     * True while Furoshiki's own menu (the Game menu, the Quick menu, a setting over the game) is
     * open: the reader stays shown, but no reading time is counted.
     */
    var menuOpen = false
        set(value) {
            if (field == value) return
            field = value
            ReaderSession.setReading(inFront && !value)
        }

    private fun update() {
        // Keep the reader and second display active while paused for reading, since the emulator
        // core reports not-in-game when paused.
        val front = resumed && ReaderSession.isActive && (ReaderNative.inGame() || held)
        val keepSecond = front || (covered && ReaderSession.isActive && activity?.isFinishing == false)
        if (front == inFront) {
            if (keepSecond) second?.start() else second?.stop()
            return
        }
        inFront = front
        overlay?.visibility = if (front) View.VISIBLE else View.GONE
        // Back from the settings: the on-screen buttons as they are set now.
        activity?.let { overlay?.touchButtonsAlways = ReaderSettings(it).touchButtons }
        ReaderSession.setReading(front && !menuOpen)
        if (!front) HoverCursor.cancel()
        if (keepSecond) second?.start() else second?.stop()
    }

    // ---- A console with two screens ----

    /** The lower screen's surface while the second display has it (OCR's copies), or null. */
    val lowerSurface: SurfaceView? get() = lowerView?.takeIf { second?.active == true && it.isAttachedToWindow }
    private var lowerView: SurfaceView? = null

    /** The lower screen on the second display, the game's touch screen as on one display. */
    private fun lowerScreen(context: Context): View {
        val view = SurfaceView(context)
        lowerView = view
        view.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(holder: SurfaceHolder) = Unit

            override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
                GameNative.setSecondSurface(holder.surface, width, height)
            }

            override fun surfaceDestroyed(holder: SurfaceHolder) {
                GameNative.setSecondSurface(null, 0, 0)
            }
        })
        view.setOnTouchListener { _, event -> fingerOnLower(event) }
        return view
    }

    /** What a display shows: both screens on one, or the lower one on a display of its own. */
    private fun twoScreens(secondary: Boolean, width: Int, height: Int): ScreenGeometry? {
        val rects = try {
            GameNative.screenRects()
        } catch (_: UnsatisfiedLinkError) {
            null
        } ?: return null
        fun area(at: Int): List<Area> = listOfNotNull(
            Area(
                rects[at].toFloat(), rects[at + 1].toFloat(),
                (rects[at] + rects[at + 2]).toFloat(), (rects[at + 1] + rects[at + 3]).toFloat()
            ).takeUnless { it.isEmpty }
        )
        val upper = area(0)
        val lower = area(4)
        return when {
            secondary -> ScreenGeometry(width, height, game = emptyList(), pad = lower, lower = lower)
            second?.active == true -> ScreenGeometry(width, height, game = upper, pad = emptyList())
            else -> ScreenGeometry(width, height, game = upper, pad = lower, lower = lower)
        }
    }

    /** A finger on the lower screen is the game's: true when this one is, from its landing on. */
    private fun fingerOnLower(event: MotionEvent): Boolean {
        val rects = GameNative.screenRects() ?: return false
        return finger(event, 1, rects[4], rects[5], rects[6], rects[7])
    }

    /** Presses or releases the PC engine game's left mouse button from a controller face button. */
    fun setPadMouseClick(down: Boolean) {
        mouse?.padClick(down)
    }

    /**
     * The game's mouse, moved by the reader's cursor (the trackpad, a controller's pad or stick).
     * The cursor's place on the overlay is the same on the game's surface, which fills the same
     * window; it is handed to the core as a place on the game's picture.
     */
    private class GameMouse(private val view: View) : HoverCursor.GameMouse {
        private var lastX = io.github.sommepo.furoshiki.PcFaceClick.DEFAULT_X
        private var lastY = io.github.sommepo.furoshiki.PcFaceClick.DEFAULT_Y
        private var left = false
        private var padLeft = false
        private var right = false

        override fun moveTo(x: Float, y: Float) {
            if (updatePoint(x, y)) send()
        }

        override fun button(right: Boolean, down: Boolean, x: Float, y: Float) {
            if (right) this.right = down else left = down
            if (updatePoint(x, y)) send()
        }

        fun remember(nx: Float, ny: Float) {
            lastX = nx.coerceIn(0f, 1f)
            lastY = ny.coerceIn(0f, 1f)
        }

        fun padClick(down: Boolean) {
            padLeft = down
            send()
        }

        private fun updatePoint(x: Float, y: Float): Boolean {
            val rect = ReaderNative.pictureRect(view.width, view.height) ?: return false
            val width = rect[4] - rect[2]
            val height = rect[5] - rect[3]
            if (width <= 0 || height <= 0) return false
            lastX = ((x - rect[2]) / width).coerceIn(0f, 1f)
            lastY = ((y - rect[3]) / height).coerceIn(0f, 1f)
            return true
        }

        private fun send() {
            GameNative.mouse(lastX, lastY, left || padLeft, right)
        }
    }

    /** A console with one screen that is its touch screen. */
    private fun fingerOnPicture(view: View, event: MotionEvent): Boolean {
        val rect = ReaderNative.pictureRect(view.width, view.height) ?: return false
        return finger(event, 0, rect[2], rect[3], rect[4] - rect[2], rect[5] - rect[3])
    }

    private fun finger(event: MotionEvent, screen: Int, left: Int, top: Int, width: Int, height: Int): Boolean {
        if (width <= 0 || height <= 0) return false
        val x = (event.x - left) / width
        val y = (event.y - top) / height
        val nx = x.coerceIn(0f, 1f)
        val ny = y.coerceIn(0f, 1f)
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                if (x !in 0f..1f || y !in 0f..1f) return false
                if (screen == 0) mouse?.remember(nx, ny)
                GameNative.pointer(screen, x, y, true)
            }
            MotionEvent.ACTION_MOVE -> {
                if (screen == 0) mouse?.remember(nx, ny)
                GameNative.pointer(screen, nx, ny, true)
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                if (screen == 0) mouse?.remember(nx, ny)
                GameNative.pointer(screen, nx, ny, false)
            }
        }
        return true
    }

    // ---- ReaderNative.Frontend (main thread) ----

    override fun onGameStarted(gameId: String, title: String) {
        val context = activity ?: return
        ReaderSession.start(context, gameId, title)
        surface?.let { ReaderHost.provideFrames(it) }
        // A touch device has no other buttons: every game shows them, read or not.
        overlay?.touchButtonsAlways = ReaderSettings(context).touchButtons
        inFront = false
        update()
    }

    override fun onGameStopped() {
        HoverCursor.gameMouse = null
        mouse = null
        ReaderSession.stop()
        update()
        stoppedByItself?.invoke()
    }

    override fun onMenu(what: String) = Unit
}
