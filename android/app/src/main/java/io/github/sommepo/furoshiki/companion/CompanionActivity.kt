// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.companion

import android.app.Activity
import android.app.ActivityOptions
import android.content.ComponentName
import android.content.Intent
import android.graphics.Color
import android.graphics.Typeface
import android.media.projection.MediaProjectionManager
import android.os.Bundle
import android.util.TypedValue
import android.view.Display
import android.view.Gravity
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import io.github.sommepo.furoshiki.HomeScreen
import io.github.sommepo.furoshiki.LowerKeys
import io.github.sommepo.furoshiki.R
import io.github.sommepo.furoshiki.ocr.OcrSetup
import io.github.sommepo.furoshiki.ocr.OcrSource
import io.github.sommepo.furoshiki.reader.ReaderSession
import io.github.sommepo.furoshiki.reader.cursor.HoverCursor
import io.github.sommepo.furoshiki.reader.screen.Area
import io.github.sommepo.furoshiki.reader.screen.ScreenGeometry
import io.github.sommepo.furoshiki.reader.ui.ReaderHost
import io.github.sommepo.furoshiki.reader.ui.ReaderOverlay
import io.github.sommepo.furoshiki.reader.ui.ScreenTextLayer

/**
 * Furoshiki as the companion of a game another app plays (GameNative, say): the game on the main
 * display, this on the second, where the line read by OCR of the screen stands large, a tap on a
 * word looks it up, and the keys below make a card, open the backlog, read again or set the text
 * area up. The reading session is the game's own as a console's would be: figures, backlog, cards,
 * the names, under the title's ID ([AppTitles]).
 *
 * Android asks the player to allow the capture each time; once it is allowed, the game is started
 * on the main display.
 *
 * Two ways of reading (the *Over game* key): the line large on this display, a tap on a word
 * looking it up here; or **over the game**, a see-through layer over the other app on the main
 * display (Android's *Display over other apps*) drawing the pointer, the words' marks and the
 * popup where the game shows its text, this display then the trackpad that moves the pointer, as
 * with a console's game on a handheld with two screens. Touches on the main display stay the game's.
 *
 * **On a device with one display** (a phone, a tablet) the companion starts on that display, and
 * over the game is the only way: the popup on the game's own screen, a tap on a word of the text
 * read looking it up (a small window over that text and over the open popup catches those taps,
 * every other touch is the game's), and a small button in the corner bringing this page back with
 * its keys. Android's *Display over other apps* is asked for before the capture.
 */
class CompanionActivity : Activity() {
    private lateinit var app: String
    private lateinit var appActivity: String
    private lateinit var gameId: String
    private lateinit var title: String
    private lateinit var status: TextView
    private lateinit var keys: FrameLayout
    private var ocr: OcrSource? = null
    private lateinit var stage: FrameLayout

    /** Over the game: the layer on the main display, while it is there. */
    private var above: ReaderOverlay? = null

    /** What the process had before: put back as the companion ends (a console's game comes after). */
    private val armedBefore = HoverCursor.armed
    private val geometryBefore = ScreenTextLayer.geometryOf
    private var setting = false
    /** This page is in front (between onStart and onStop). */
    private var pageInFront = false
    private var launched = false
    private var ended = false

    /**
     * What starts the title's game itself, where its app exported it (GameNative's *Frontend
     * Sync*, a Winlator shortcut: [FrontendExports]); null for a title added by hand, whose app
     * opens as it would from the launcher.
     */
    private var launch: FrontendExports.Launch? = null

    private val frames get() = ScreenCapture.frames

    /** A device with one display: the companion and the game share it. */
    private val oneScreen: Boolean by lazy {
        @Suppress("DEPRECATION")
        val id = if (android.os.Build.VERSION.SDK_INT >= 30) display?.displayId else windowManager.defaultDisplay.displayId
        (id ?: Display.DEFAULT_DISPLAY) == Display.DEFAULT_DISPLAY
    }

    /**
     * One display: windows that take the taps on the text read (and on the open popup), and on
     * the text panel, each following its place; and the button back here.
     */
    private class Catcher(val view: android.view.View, val params: WindowManager.LayoutParams, val area: (ReaderOverlay) -> Area?)

    private val catchers = ArrayList<Catcher>()
    private var button: android.view.View? = null
    private var waitingForLayer = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Asked to quit, or to make way for another game, with none running: nothing to do here.
        if (intent.getBooleanExtra(EXTRA_QUIT, false) || intent.hasExtra(EXTRA_NEXT_PATH)) {
            intent.getStringExtra(EXTRA_NEXT_PATH)?.let {
                HomeScreen.setNext(this, it, intent.getStringExtra(EXTRA_NEXT_CONSOLE).orEmpty(), intent.getStringExtra(EXTRA_NEXT_GAME).orEmpty())
            }
            HomeScreen.setPlaying(this, null)
            backToShelf()
            return
        }
        val path = intent.getStringExtra(EXTRA_PATH).orEmpty()
        val (named, activity) = AppTitles.appOf(path) ?: run {
            finish()
            return
        }
        app = named
        appActivity = activity
        gameId = intent.getStringExtra(EXTRA_GAME).orEmpty()
        title = intent.getStringExtra(EXTRA_TITLE).orEmpty().ifEmpty { gameId }
        launch = AppTitles.launchOf(this, gameId)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        ReaderSession.start(this, gameId, title)
        HomeScreen.setPlaying(this, path, AppTitles.CONSOLE, gameId)
        ReaderSession.media?.frameSource = { maxWidth, done -> frames.copy(maxWidth, done) }
        ReaderSession.media?.cleanFrameSource = { maxWidth, done -> copyClean(maxWidth, done) }

        val density = resources.displayMetrics.density
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.BLACK)
        }
        status = TextView(this).apply {
            setTextColor(0xFF8A93B5.toInt())
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            typeface = Typeface.MONOSPACE
            letterSpacing = .12f
            gravity = Gravity.CENTER_VERTICAL
            val pad = (16 * density).toInt()
            setPadding(pad, (10 * density).toInt(), pad, (6 * density).toInt())
        }
        root.addView(status, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        // The line and its lookups (the panel holds the line large), or the trackpad over the game.
        stage = FrameLayout(this)
        root.addView(stage, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        // OCR's lines are what is pointed at here, a game script or not; the main display's layer
        // is the whole captured screen, as the places of the text read are fractions of it.
        HoverCursor.armed = { ReaderSession.isActive }
        ScreenTextLayer.geometryOf = { secondary, width, height ->
            // One display: no trackpad, the game's screen is tapped.
            if (secondary) (if (oneScreen) null else ScreenGeometry.padOnly(width, height))
            else ScreenGeometry.fromPicture(intArrayOf(width, height, 0, 0, width, height))
        }
        keys = FrameLayout(this)
        root.addView(keys, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        setContentView(root)

        // Screen capture includes Furoshiki's own overlay; exclude drawn areas (popup, word
        // highlight, cursor) from change detection so advancing text is still detected while
        // a popup is open, allowing the popup to close before reading the new line.
        // One display: not while this page is in front, where the capture is this page, not the game.
        ocr = OcrSource(this, frames, gameId, R.string.ocr_off_here_companion) { frames.capturing && !setting && !ended && !(oneScreen && pageInFront) }.also { source ->
            source.drawn = {
                val layer = above
                val width = layer?.width ?: 0
                val height = layer?.height ?: 0
                if (layer == null || width <= 0 || height <= 0) emptyList()
                else layer.drawnAreas().map { android.graphics.RectF(it.left / width, it.top / height, it.right / width, it.bottom / height) }
            }
            source.kept = {
                val layer = above
                val width = layer?.width ?: 0
                val height = layer?.height ?: 0
                if (layer == null || width <= 0 || height <= 0 || layer.visibility != android.view.View.VISIBLE) emptyList()
                else layer.keptAreas().map { android.graphics.RectF(it.left / width, it.top / height, it.right / width, it.bottom / height) } +
                    listOfNotNull(button?.takeIf { it.visibility == android.view.View.VISIBLE && it.isAttachedToWindow }?.let { view ->
                        val place = IntArray(2).also { view.getLocationOnScreen(it) }
                        android.graphics.RectF(place[0].toFloat() / width, place[1].toFloat() / height, (place[0] + view.width).toFloat() / width, (place[1] + view.height).toFloat() / height)
                    })
            }
            source.onChanged = { if (above?.popupOpen == true) ReaderSession.dispatch(ReaderSession.Command.CLOSE_POPUP) }
        }
        frames.onChanged = { capturing ->
            showKeys()
            say()
            if (capturing) {
                ocr?.start()
                if (!launched) startGame()
            }
        }
        val saved = getSharedPreferences("game", MODE_PRIVATE)
        over = oneScreen || saved.getBoolean(KEY_OVER, true)
        // Independent toggle for displaying the OCR text panel on the bottom screen.
        line = !oneScreen && saved.getBoolean(KEY_LINE, !over)
        applyWay()
        say()
        showKeys()
        when {
            frames.capturing -> frames.onChanged?.invoke(true)
            // One display: the layer over the game first, as there is nowhere else to read.
            oneScreen && !android.provider.Settings.canDrawOverlays(this) -> askLayer()
            else -> askCapture()
        }
    }

    private fun askLayer() {
        waitingForLayer = true
        Toast.makeText(this, R.string.companion_allow_over, Toast.LENGTH_LONG).show()
        runCatching {
            startActivity(Intent(android.provider.Settings.ACTION_MANAGE_OVERLAY_PERMISSION, android.net.Uri.parse("package:$packageName")))
        }
    }

    // ---- Over the game, or the line below ----

    private var over = false

    /**
     * Toggles displaying the OCR text panel on the secondary display independently of *Show over
     * game*. When both are off, OCR still runs in the background to track reading stats.
     */
    private var line = false

    /** One of the reader's own screens (the backlog...) opened here: the game is given the keys back after. */
    private var ownScreen = false

    /** Builds this display's overlay, and the main display's layer when reading over the game. */
    private fun applyWay() {
        if (over && !android.provider.Settings.canDrawOverlays(this)) over = false
        closeBacklog()
        stage.removeAllViews()
        removeAbove()
        // The line on this display when its switch is on; else the main display's layer holds the
        // panel (and hides it while the text read has its places), this one the trackpad alone. With
        // one display this page, when it is in front, shows the line as the second display would.
        val host = ReaderHost(this, { line }, onLeaving = { ownScreen = true }, backlog = { showBacklog(true) })
        stage.addView(
            ReaderOverlay(this, if (oneScreen) ReaderHost(this, { true }) else host, secondary = true),
            FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
        )
        if (over) {
            addAbove(host)
            if (oneScreen) addTouches()
        }
        HoverCursor.refresh()
    }

    /**
     * The screen for a card's picture: the capture has Furoshiki's own windows over the game in
     * it (the popup, the text marks, the button), so they are taken out of sight until a frame
     * without them has been captured, and shown again at once.
     */
    private fun copyClean(maxWidth: Int, done: (android.graphics.Bitmap?) -> Unit) {
        val shown = listOfNotNull(above, button).filter { it.isAttachedToWindow && it.alpha > 0f }
        if (shown.isEmpty()) {
            frames.copy(maxWidth, done)
            return
        }
        val alphas = shown.map { it.alpha }
        for (view in shown) view.alpha = 0f
        stage.postDelayed({
            frames.copy(maxWidth) { bitmap ->
                shown.forEachIndexed { i, view -> if (view.alpha == 0f) view.alpha = alphas[i] }
                done(bitmap)
            }
        }, CLEAN_FRAME_MS)
    }

    private fun addAbove(host: ReaderHost) {
        val display = getSystemService(android.hardware.display.DisplayManager::class.java).getDisplay(Display.DEFAULT_DISPLAY) ?: return
        val type = WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
        val windowContext = createDisplayContext(display).createWindowContext(type, null)
        val context = android.view.ContextThemeWrapper(windowContext, R.style.Theme_Furoshiki_Game)
        val layer = ReaderOverlay(context, host, secondary = false)
        val params = WindowManager.LayoutParams(
            WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT, type,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE or
                WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN or WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
            android.graphics.PixelFormat.TRANSLUCENT
        )
        params.title = "Furoshiki over the game"
        runCatching { windowContext.getSystemService(WindowManager::class.java).addView(layer, params) }
            .onSuccess { above = layer }
            .onFailure { Toast.makeText(this, R.string.companion_overlay_failed, Toast.LENGTH_LONG).show() }
    }

    private fun removeAbove() {
        stage.removeCallbacks(followText)
        for (view in catchers.map { it.view } + listOfNotNull(button)) {
            runCatching { (view.context.getSystemService(WINDOW_SERVICE) as WindowManager).removeView(view) }
        }
        catchers.clear()
        button = null
        val layer = above ?: return
        above = null
        runCatching { (layer.context.getSystemService(WINDOW_SERVICE) as WindowManager).removeView(layer) }
    }

    /**
     * One display: a window over the text read and the open popup that hands its touches to the
     * layer (where they look a word up, or press the popup's buttons), and the button back here.
     */
    private fun addTouches() {
        val layer = above ?: return
        val manager = layer.context.getSystemService(WINDOW_SERVICE) as WindowManager
        val type = WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
        addCatcher(manager, layer, "Furoshiki: the text read", closesPopup = true) { it.readerArea() }
        addCatcher(manager, layer, "Furoshiki: the text panel", closesPopup = false) { it.panelArea() }
        // The button back to the companion's page and its keys: the Furoshiki mark on a small
        // square, on the left edge until it is dragged elsewhere (a game's own buttons are often
        // in the top corners). Where it was left is kept for the next game.
        val density = resources.displayMetrics.density
        val size = (44 * density).toInt()
        val back = android.widget.ImageView(layer.context).apply {
            setImageResource(R.drawable.ic_furoshiki_mark)
            imageTintList = android.content.res.ColorStateList.valueOf(0xFFECE5D3.toInt())
            scaleType = android.widget.ImageView.ScaleType.FIT_CENTER
            val pad = (3 * density).toInt()
            setPadding(pad, pad, pad, pad)
            background = android.graphics.drawable.GradientDrawable().apply {
                cornerRadius = 8 * density
                setColor(0xE6101A3A.toInt())
                setStroke((1 * density).toInt().coerceAtLeast(1), 0x66ECE5D3)
            }
            contentDescription = getString(R.string.companion_back_to_page)
        }
        val kept = getSharedPreferences("game", MODE_PRIVATE)
        val screen = resources.displayMetrics
        val at = WindowManager.LayoutParams(
            size, size, type,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL or
                WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
            android.graphics.PixelFormat.TRANSLUCENT
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            x = kept.getInt(KEY_BUTTON_X, (6 * density).toInt()).coerceIn(0, (screen.widthPixels - size).coerceAtLeast(0))
            y = kept.getInt(KEY_BUTTON_Y, (screen.heightPixels * .3f).toInt()).coerceIn(0, (screen.heightPixels - size).coerceAtLeast(0))
            title = "Furoshiki: back to the companion"
        }
        // A tap opens the page; a drag moves the button, and it stays where it is let go.
        val slop = android.view.ViewConfiguration.get(this).scaledTouchSlop
        var downX = 0f
        var downY = 0f
        var fromX = 0
        var fromY = 0
        var dragged = false
        back.setOnTouchListener { view, event ->
            when (event.actionMasked) {
                android.view.MotionEvent.ACTION_DOWN -> {
                    downX = event.rawX
                    downY = event.rawY
                    fromX = at.x
                    fromY = at.y
                    dragged = false
                    view.alpha = .75f
                }
                android.view.MotionEvent.ACTION_MOVE -> {
                    val dx = event.rawX - downX
                    val dy = event.rawY - downY
                    if (!dragged && dx * dx + dy * dy > slop * slop) dragged = true
                    if (dragged) {
                        at.x = (fromX + dx).toInt().coerceIn(0, (screen.widthPixels - size).coerceAtLeast(0))
                        at.y = (fromY + dy).toInt().coerceIn(0, (screen.heightPixels - size).coerceAtLeast(0))
                        runCatching { manager.updateViewLayout(view, at) }
                    }
                }
                android.view.MotionEvent.ACTION_UP -> {
                    view.alpha = 1f
                    if (dragged) kept.edit().putInt(KEY_BUTTON_X, at.x).putInt(KEY_BUTTON_Y, at.y).apply()
                    else comeBack()
                }
                android.view.MotionEvent.ACTION_CANCEL -> view.alpha = 1f
            }
            true
        }
        runCatching { manager.addView(back, at) }.onSuccess { button = back }
        stage.post(followText)
    }

    /**
     * A window over what [area] gives that hands its touches to the layer (where they look a word
     * up, or press the popup's or the panel's keys); the game has every touch elsewhere.
     * [closesPopup]: a touch outside it closes the popup, as a tap off the popup would.
     */
    private fun addCatcher(manager: WindowManager, layer: ReaderOverlay, title: String, closesPopup: Boolean, area: (ReaderOverlay) -> Area?) {
        val type = WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
        lateinit var params: WindowManager.LayoutParams
        val taps = object : android.view.View(layer.context) {
            override fun dispatchTouchEvent(event: android.view.MotionEvent): Boolean {
                val target = above ?: return false
                if (event.actionMasked == android.view.MotionEvent.ACTION_OUTSIDE) {
                    if (closesPopup && target.readerArea() != null) ReaderSession.dispatch(ReaderSession.Command.CLOSE_POPUP)
                    return true
                }
                val moved = android.view.MotionEvent.obtain(event)
                moved.offsetLocation(params.x.toFloat(), params.y.toFloat())
                target.dispatchTouchEvent(moved)
                moved.recycle()
                return true
            }
        }
        params = WindowManager.LayoutParams(
            1, 1, type,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL or
                WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE or
                (if (closesPopup) WindowManager.LayoutParams.FLAG_WATCH_OUTSIDE_TOUCH else 0) or
                WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN or WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
            android.graphics.PixelFormat.TRANSLUCENT
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            this.title = title
        }
        runCatching { manager.addView(taps, params) }.onSuccess { catchers.add(Catcher(taps, params, area)) }
    }

    /** The catching windows follow the text read, the popup and the panel, a few times a second. */
    private val followText = object : Runnable {
        override fun run() {
            val layer = above ?: return
            for (catcher in catchers) follow(layer, catcher)
            stage.postDelayed(this, FOLLOW_MS)
        }
    }

    private fun follow(layer: ReaderOverlay, catcher: Catcher) {
        run {
            val taps = catcher.view
            val params = catcher.params
            val area = catcher.area(layer)
            val touchable = area != null && !area.isEmpty
            val flags = if (touchable) params.flags and WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE.inv()
            else params.flags or WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
            val x = area?.left?.toInt() ?: 0
            val y = area?.top?.toInt() ?: 0
            val w = area?.width?.toInt()?.coerceAtLeast(1) ?: 1
            val h = area?.height?.toInt()?.coerceAtLeast(1) ?: 1
            if (flags != params.flags || x != params.x || y != params.y || w != params.width || h != params.height) {
                params.flags = flags
                params.x = x
                params.y = y
                params.width = w
                params.height = h
                runCatching { (taps.context.getSystemService(WINDOW_SERVICE) as WindowManager).updateViewLayout(taps, params) }
            }
        }
    }

    /** One display: this page, with the line and its keys, in front of the game. */
    private fun comeBack() {
        startActivity(
            Intent(this, CompanionActivity::class.java)
                .putExtra(EXTRA_PAGE, true)
                .addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT or Intent.FLAG_ACTIVITY_NEW_TASK)
        )
    }

    /** The *Over game* key: changes the way, asking Android first for the layer over other apps. */
    private fun toggleWay() {
        if (!over && !android.provider.Settings.canDrawOverlays(this)) {
            Toast.makeText(this, R.string.companion_allow_over, Toast.LENGTH_LONG).show()
            runCatching {
                startActivity(Intent(android.provider.Settings.ACTION_MANAGE_OVERLAY_PERMISSION, android.net.Uri.parse("package:$packageName")))
            }
            return
        }
        over = !over
        getSharedPreferences("game", MODE_PRIVATE).edit().putBoolean(KEY_OVER, over).apply()
        applyWay()
        showKeys()
    }

    // ---- The backlog, in this window ----

    private var backlog: android.view.View? = null
    private var backlogView: io.github.sommepo.furoshiki.reader.ui.BacklogView? = null

    /**
     * Shows the backlog inline over this window's trackpad area. Launching a separate Activity on
     * the second display would steal input focus from the game, causing apps like GameNative to
     * pause or become unresponsive. Tapping *Close* or the backlog key dismisses it.
     */
    private fun showBacklog(shown: Boolean) {
        if (!shown) {
            closeBacklog()
            showKeys()
            return
        }
        if (backlog != null) return
        val themed = android.view.ContextThemeWrapper(this, R.style.Theme_Reader)
        val view = io.github.sommepo.furoshiki.reader.ui.BacklogView(themed, gameId, searchable = false) {}
        val density = resources.displayMetrics.density
        val sheet = LinearLayout(themed).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(com.google.android.material.color.MaterialColors.getColor(themed, com.google.android.material.R.attr.colorSurface, Color.BLACK))
            isClickable = true
        }
        val close = TextView(themed).apply {
            text = getString(R.string.companion_backlog_close).uppercase()
            setTextColor(0xFFECE5D3.toInt())
            typeface = Typeface.MONOSPACE
            letterSpacing = .12f
            gravity = Gravity.CENTER
            val pad = (12 * density).toInt()
            setPadding(pad, pad, pad, pad)
            setOnClickListener { showBacklog(false) }
        }
        sheet.addView(close, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        sheet.addView(view, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        stage.addView(sheet, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        backlog = sheet
        backlogView = view
        showKeys()
    }

    private fun closeBacklog() {
        backlogView?.release()
        backlogView = null
        backlog?.let { stage.removeView(it) }
        backlog = null
    }

    /** The *Line* key: the line read on this display, or not. */
    private fun toggleLine() {
        line = !line
        getSharedPreferences("game", MODE_PRIVATE).edit().putBoolean(KEY_LINE, line).apply()
        applyWay()
        showKeys()
    }

    /**
     * Marks this window non-focusable once the game is running so touches on the second display
     * (trackpad or keys) do not steal focus or gamepad input from the game on the main display.
     * Otherwise external games (such as GameNative) pause on focus loss and require relaunching.
     */
    private fun leaveFocusToGame() {
        if (oneScreen) return
        window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
    }

    override fun onStart() {
        super.onStart()
        pageInFront = true
        ReaderSession.setReading(true)
        // One display: this page in front, the layer over the game stands aside until it is back.
        // Two displays: this page back from under another screen, the layer over the game with it.
        if (oneScreen) showAbove(false) else if (!ended) showAbove(true)
    }

    private fun showAbove(shown: Boolean) {
        val visibility = if (shown) android.view.View.VISIBLE else android.view.View.GONE
        for (view in listOfNotNull(above, button) + catchers.map { it.view }) view.visibility = visibility
        if (!shown) ReaderSession.dispatch(ReaderSession.Command.CLOSE_POPUP)
    }

    override fun onStop() {
        pageInFront = false
        // One display: the game in front is what is being read, the layer over it shown again.
        // Two displays: another screen of the app over this page (a settings page on the lower
        // display): the layer over the game and its pointer stand aside until this page is back.
        if (!oneScreen) { ReaderSession.setReading(false); showAbove(false) } else if (!ended) showAbove(true)
        super.onStop()
    }

    override fun onResume() {
        super.onResume()
        ocr?.reload()
        if (launched && !oneScreen) {
            leaveFocusToGame()
            // Back from the settings or the statistics, which took the keys: the game is given them
            // back (the backlog is shown here, in this window, so as not to take them at all).
            if (ownScreen) {
                ownScreen = false
                frontGame()
            }
        }
        if (waitingForLayer && android.provider.Settings.canDrawOverlays(this)) {
            // One display, back from Android's page with the layer allowed: now the capture.
            waitingForLayer = false
            over = true
            applyWay()
            showKeys()
            if (!frames.capturing) askCapture()
            return
        }
        // Back from Android's page for the layer over other apps: over the game, now it is allowed.
        if (!over && android.provider.Settings.canDrawOverlays(this) && getSharedPreferences("game", MODE_PRIVATE).getBoolean(KEY_OVER, true) && above == null && stage.childCount > 0) {
            over = true
            applyWay()
            showKeys()
        }
    }

    /**
     * Keeps a single companion session active (`singleTask`). Re-selecting the active title brings
     * its game to the front; launching another title or choosing *Quit game* ends this session
     * first and returns to the shelf so the next game launches cleanly after this process exits.
     */
    override fun onNewIntent(next: Intent) {
        super.onNewIntent(next)
        // The button over the game asked for this page: it stays in front.
        if (next.getBooleanExtra(EXTRA_PAGE, false)) return
        val quit = next.getBooleanExtra(EXTRA_QUIT, false)
        val nextPath = next.getStringExtra(EXTRA_NEXT_PATH) ?: next.getStringExtra(EXTRA_PATH)?.takeIf { it != intent.getStringExtra(EXTRA_PATH) }
        if (!quit && nextPath == null) {
            // The same title: its game in front again, or the question about the screen asked again
            // where it was turned down.
            when {
                launched -> frontGame()
                !frames.capturing -> if (oneScreen && !android.provider.Settings.canDrawOverlays(this)) askLayer() else askCapture()
            }
            return
        }
        if (nextPath != null) {
            val console = next.getStringExtra(EXTRA_NEXT_CONSOLE) ?: AppTitles.CONSOLE
            val game = next.getStringExtra(EXTRA_NEXT_GAME) ?: next.getStringExtra(EXTRA_GAME).orEmpty()
            HomeScreen.setNext(this, nextPath, console, game)
        }
        end()
        backToShelf()
    }

    /** This process gone and the shelf in front, which starts the next game where one was asked for. */
    private fun backToShelf() {
        runCatching {
            startActivity(
                Intent(this, io.github.sommepo.furoshiki.HomeActivity::class.java)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_REORDER_TO_FRONT),
                ActivityOptions.makeBasic().setLaunchDisplayId(Display.DEFAULT_DISPLAY).toBundle()
            )
        }
        finishAndRemoveTask()
        window.decorView.postDelayed({ android.os.Process.killProcess(android.os.Process.myPid()) }, 300)
    }

    override fun onDestroy() {
        end()
        super.onDestroy()
    }

    private fun end() {
        if (ended) return
        ended = true
        frames.onChanged = null
        removeAbove()
        HoverCursor.armed = armedBefore
        ScreenTextLayer.geometryOf = geometryBefore
        closeBacklog()
        HoverCursor.refresh()
        ocr?.stop()
        ScreenCapture.stop(this)
        ReaderSession.stop()
        HomeScreen.setPlaying(this, null)
    }

    // ---- The capture and the game ----

    private fun askCapture() {
        val manager = getSystemService(MediaProjectionManager::class.java)
        // The whole screen, never one app: Android 14 offers to share a single app, which would be
        // chosen before the game's app is even open, and OCR would then see nothing of the game.
        val ask = if (android.os.Build.VERSION.SDK_INT >= 34) {
            manager.createScreenCaptureIntent(android.media.projection.MediaProjectionConfig.createConfigForDefaultDisplay())
        } else {
            manager.createScreenCaptureIntent()
        }
        runCatching { startActivityForResult(ask, ASK_CAPTURE) }
            .onFailure { Toast.makeText(this, getString(R.string.companion_no_capture), Toast.LENGTH_LONG).show() }
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        @Suppress("DEPRECATION")
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != ASK_CAPTURE) return
        if (resultCode == RESULT_OK && data != null) {
            ScreenCapture.start(this, resultCode, data)
        } else {
            say()
            showKeys()
        }
    }

    /**
     * Restores focus to the game on the main display shortly after this window gains focus.
     * Android routes gamepad input to the last-touched display, so without refocusing, controller
     * presses (such as B) would act on this companion screen instead of the game.
     */
    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (!hasFocus || !launched || oneScreen || ended) return
        window.decorView.postDelayed({ if (hasWindowFocus() && !ended) frontGame() }, 350)
    }

    /** A controller's buttons are the game's, never this page's (no B closing it meanwhile). */
    override fun dispatchKeyEvent(event: android.view.KeyEvent): Boolean {
        val pad = event.source and (android.view.InputDevice.SOURCE_GAMEPAD or android.view.InputDevice.SOURCE_JOYSTICK) != 0
        if (!oneScreen && (pad || android.view.KeyEvent.isGamepadButton(event.keyCode))) {
            if (event.action == android.view.KeyEvent.ACTION_DOWN && event.repeatCount == 0 && launched) frontGame()
            return true
        }
        return super.dispatchKeyEvent(event)
    }

    /** The game's app to the front of the main display again, as it is (no new start). */
    private fun frontGame() {
        val intent = Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
            .setComponent(ComponentName(app, appActivity))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_NO_ANIMATION)
        runCatching { startActivity(intent, ActivityOptions.makeBasic().setLaunchDisplayId(Display.DEFAULT_DISPLAY).toBundle()) }
    }

    /**
     * The game's app on the main display, in front there: the game itself where its title says
     * what starts it ([launch]), otherwise the app as from the launcher (its own library, where
     * the player picks the game).
     */
    private fun startGame() {
        launched = true
        leaveFocusToGame()
        val options = ActivityOptions.makeBasic().setLaunchDisplayId(Display.DEFAULT_DISPLAY)
        val direct = launch?.let { intentOf(it) }
        if (direct != null) {
            val started = runCatching { startActivity(direct, options.toBundle()) }
            if (started.isSuccess) {
                android.util.Log.i("Furoshiki", "Companion: started ${direct.component?.flattenToShortString()} ${direct.action} itself")
                return
            }
            // An app that no longer takes it (moved, updated away): its library, as by hand.
            android.util.Log.w("Furoshiki", "Companion: the game's own start was refused (${started.exceptionOrNull()?.message}); its app instead")
        }
        val intent = Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
            .setComponent(ComponentName(app, appActivity))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED)
        runCatching { startActivity(intent, options.toBundle()) }
            .onFailure { Toast.makeText(this, getString(R.string.companion_no_app, app), Toast.LENGTH_LONG).show() }
    }

    /** The intent [one] says starts its game (an int extra stays an int: GameNative reads `app_id` so). */
    private fun intentOf(one: FrontendExports.Launch): Intent {
        val intent = Intent().setComponent(ComponentName(one.app, one.activity))
        one.action?.let { intent.action = it }
        for ((key, value) in one.ints) intent.putExtra(key, value)
        for ((key, value) in one.strings) intent.putExtra(key, value)
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
        if (one.clearTask) intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TASK)
        return intent
    }

    // ---- What the display says and its keys ----

    private fun say() {
        val what = when {
            frames.capturing -> ""
            else -> getString(R.string.companion_allow)
        }
        status.text = (if (what.isEmpty()) title else "$title · $what").uppercase()
    }

    private fun showKeys() {
        keys.removeAllViews()
        val list = if (frames.capturing) listOf(
            LowerKeys.Key(getString(R.string.companion_key_over), { over }) { toggleWay() }.takeIf { !oneScreen },
            LowerKeys.Key(getString(R.string.lower_key_line), { line }) { toggleLine() }.takeIf { !oneScreen },
            LowerKeys.Key(getString(R.string.lower_key_read)) { ocr?.readNow() },
            // "Set text area" while the game still has the first guess of where its text is (the lower third).
            LowerKeys.Key(getString(if (ocr?.areaSet == false) R.string.companion_key_area_unset else R.string.companion_key_area)) { setUpArea() },
            LowerKeys.Key(
                getString(R.string.lower_key_stats), { io.github.sommepo.furoshiki.reader.ReaderSettings(this).statsPaused },
                getString(R.string.lower_key_stats_on)
            ) { ReaderSession.toggleStatsPaused() },
            LowerKeys.Key(getString(R.string.lower_key_log), { backlog != null }) { showBacklog(backlog == null) },
            // A game started by itself is not started again (GameNative would be asked to launch
            // it a second time): its app is brought to the front.
            LowerKeys.Key(getString(R.string.companion_key_game)) { if (launched && launch != null) frontGame() else startGame() },
            LowerKeys.Key(getString(R.string.companion_key_end)) { finish() },
        ).filterNotNull() else listOf(
            LowerKeys.Key(getString(R.string.companion_key_allow)) { if (oneScreen && !android.provider.Settings.canDrawOverlays(this)) askLayer() else askCapture() },
            LowerKeys.Key(getString(R.string.companion_key_end)) { finish() },
        )
        keys.addView(LowerKeys.view(this, list))
    }

    /** The text area drawn over the screen as it stands (the same setup as over a console's game). */
    private fun setUpArea() {
        val source = ocr ?: return
        if (setting || frames.width <= 0) return
        setting = true
        frames.copy(frames.width) { bitmap ->
            if (bitmap == null || ended) {
                setting = false
                return@copy
            }
            val whole = android.graphics.Rect(0, 0, bitmap.width, bitmap.height)
            OcrSetup(
                this, bitmap, whole, source.game,
                read = { areas -> source.read(bitmap, whole, areas) },
                onSave = {
                    source.setGame(it)
                    showKeys()
                },
                onClosed = {
                    setting = false
                    // The box took the keys: the game has them again.
                    if (!oneScreen) frontGame()
                },
            ).show()
        }
    }

    companion object {
        const val EXTRA_PATH = "path"
        const val EXTRA_GAME = "game"
        const val EXTRA_TITLE = "title"
        /** Quit the title in play (the shelf's *Quit game*). */
        const val EXTRA_QUIT = "quit"
        /** From the button over the game (one display): this page in front, the game left as it is. */
        private const val EXTRA_PAGE = "page"
        /** Another game asked for while this one plays: started once this one has ended. */
        const val EXTRA_NEXT_PATH = "next_path"
        const val EXTRA_NEXT_CONSOLE = "next_console"
        const val EXTRA_NEXT_GAME = "next_game"
        private const val ASK_CAPTURE = 41
        private const val KEY_OVER = "companion_over"
        private const val KEY_BUTTON_X = "companion_button_x"
        private const val KEY_BUTTON_Y = "companion_button_y"
        private const val KEY_LINE = "companion_line"
        private const val FOLLOW_MS = 200L
        /** From hiding the windows over the game to a captured frame without them, on a slow phone. */
        private const val CLEAN_FRAME_MS = 160L
    }
}
