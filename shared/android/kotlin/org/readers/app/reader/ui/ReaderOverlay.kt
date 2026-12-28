// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.annotation.SuppressLint
import android.content.Context
import android.content.SharedPreferences
import android.content.res.ColorStateList
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.SystemClock
import android.util.TypedValue
import android.view.Gravity
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.ImageButton
import android.widget.LinearLayout
import android.widget.PopupMenu
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import org.readers.app.R
import org.readers.app.reader.PresentedLine
import org.readers.app.reader.ProfileStatus
import org.readers.app.reader.ReaderCatalog
import org.readers.app.reader.ReaderSession
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.cursor.HoverCursor
import org.readers.app.reader.cursor.ReadMode
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.anki.AnkiIndex
import org.readers.app.reader.screen.WordWalk
import org.readers.app.reader.mining.Miner
import org.readers.app.reader.model.ScreenLayout
import org.readers.app.reader.screen.Area
import org.readers.app.reader.screen.PlacedText
import org.readers.app.reader.stats.ReadingCounters
import org.readers.app.reader.stats.SessionSummary
import org.readers.app.reader.store.LookedUpWord

/**
 * The reader's in-game layer for one display: the invisible layer that makes the game's own
 * text something to tap, the text panel with the current line for when that is not possible,
 * the dictionary popup and, on the game's display, a small line about the reading session in
 * the top right corner. It fills its parent and lets touches outside its own surfaces through
 * to the game.
 *
 * While the cursor's button is held ([HoverCursor]), the second display is dimmed and is a
 * trackpad (without one, the game's display is, undimmed), and the overlay of the game's
 * display draws the cursor and looks up the word it rests on.
 */
@SuppressLint("ViewConstructor")
class ReaderOverlay(
    context: Context,
    private val host: Host,
    /** True for the overlay on the second display of a device with two: the trackpad. */
    private val secondary: Boolean
) : FrameLayout(context),
    ReaderSession.Listener,
    SharedPreferences.OnSharedPreferenceChangeListener,
    HoverCursor.Surface,
    ReadMode.Host {

    /** What the overlay needs from the screen that owns it. */
    interface Host {
        fun openBacklog()
        fun openStatistics()
        fun openSettings()
        fun openDictionaries()
        fun openAnkiSetup()

        /**
         * A card could not be made because Anki is not set up: [message] says why. Shows it with a
         * way to open Anki setup and answers true; false where the screen cannot (a toast is shown).
         */
        fun offerAnkiSetup(message: String): Boolean = false

        /** The text panel's own settings (its menu's last row): the settings, where an app has no page for them. */
        fun openPanelSettings() = openSettings()

        /** Opens the per-game card audio mode selector for the active game. */
        fun chooseCardAudio()

        /** What the running game's profile offers to do in the game (reader.action). */
        fun gameActions(): List<String> = emptyList()

        /** Prompts to pick one of [gameActions] and executes it. */
        fun chooseGameAction() {}

        /** Touch play: the player goes on, as with the advance button (○). */
        fun goOn() = ReaderSession.pressAdvance()

        /** Touch play: picks answer [answer] of the choice on screen; false when it cannot. */
        fun pickAnswer(answer: Int): Boolean = ReaderSession.pickAnswer(answer)

        /** True when a second screen is showing the game, so its overlay should hold the panel. */
        fun hasSecondaryScreen(): Boolean
    }

    private var settings = ReaderSettings(context)
    private val miner = Miner(context)

    private val panel = LinearLayout(context)
    private val speakerView = TextView(context)
    private val textScroll = MaxHeightScrollView(context)
    private val textView = ReaderTextView(context)
    private val choicesView = ReaderTextView(context)
    private val handle = ImageButton(context)

    /** The panel's buttons: for a finger on the second display, larger than over the game. */
    private val buttonDp = if (secondary) 56f else 40f
    private val sessionView = StatsLineView(context)

    /** Two bars: the statistics are paused. */
    private val pauseIcon = object : android.graphics.drawable.Drawable() {
        private val paint = android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG).apply {
            color = ReaderStyle.ACCENT
            setShadowLayer(dp(2f).toFloat(), 0f, 0f, ReaderStyle.SESSION_SHADOW)
        }

        override fun draw(canvas: Canvas) {
            val box = bounds
            val bar = box.width() * 0.3f
            val top = box.top + box.height() * 0.1f
            val bottom = box.bottom - box.height() * 0.1f
            canvas.drawRect(box.left + box.width() * 0.12f, top, box.left + box.width() * 0.12f + bar, bottom, paint)
            canvas.drawRect(box.right - box.width() * 0.12f - bar, top, box.right - box.width() * 0.12f, bottom, paint)
        }

        override fun setAlpha(alpha: Int) {
            paint.alpha = alpha
        }

        override fun setColorFilter(filter: android.graphics.ColorFilter?) {
            paint.colorFilter = filter
        }

        @Deprecated("Deprecated in Java")
        override fun getOpacity(): Int = android.graphics.PixelFormat.TRANSLUCENT
    }

    /** On the second display: what the display is for, and that the cursor has it. */
    private val padHint = TextView(context)
    private val screenText = ScreenTextLayer(context, secondary)
    private val lookups = LookupLayer(context, { message -> host.offerAnkiSetup(message) }) { host.openDictionaries() }

    private var shown: PresentedLine? = null
    private var shownChoices: PresentedLine? = null
    private var userHidden = false

    /** The shown line has been tappable in the game's own picture, on whichever screen. */
    private var shownPlaced = false

    /** Until then (uptime), a line the game should place is given time to be placed. */
    private var placementDue = 0L

    /** The open popup was asked from the game's own picture rather than from the panel. */
    private var lookupInGame = false

    /** What the reading session holds so far, once something was counted. */
    private var session: ReadingCounters? = null

    /** The view the game is drawn in on this screen. */
    var gameSurface: View?
        get() = screenText.surface
        set(value) {
            screenText.surface = value
        }

    /** The game has a mouse: a tap beside a text's words is its click, unless it puts a popup away. */
    var gameHasMouse = false

    /**
     * Where the app draws something of its own over the game that takes touches (its settings
     * button), in this view's coordinates: no touch there is taken for the game's text or touch
     * play.
     */
    var appControlsAt: (Float, Float) -> Boolean
        get() = screenText.passThroughAt
        set(value) {
            screenText.passThroughAt = value
        }

    /** Told whether a game is being played by touch now (Play by touch on, its script says how). */
    var onTouchPlaying: (Boolean) -> Unit = {}
    private var touchPlaying = false

    /** The few buttons a game played by touch still needs (its script's "buttons" line). */
    private val touchButtons by lazy {
        TouchButtons(context) { code, down -> ReaderSession.holdButton(code, down) }
    }

    /** A game with a profile runs: its buttons may be shown. */
    private var gameRunning = false

    init {
        layoutParams = LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT)
        buildScreenText()
        lookups.holdOpen = { cursorOnPopupOrItsWord() }
        buildSessionView()
        if (secondary) buildPadHint()
        buildPanel()
        buildHandle()
        lookups.passThrough = panel
        lookups.passThroughAt = { x, y -> screenText.isTextBox(x, y) }
        lookups.onClosed = { lookupInGame = false }
        buildTouchButtons()
        addView(lookups)
        applySettings()
    }

    // ---- Construction ----

    private fun buildScreenText() {
        screenText.listener = object : ScreenTextLayer.Listener {
            override fun onCharacterTap(text: PlacedText, character: PlacedText.Glyph) =
                lookUpInGame(text, character)

            override fun onBoxTap(text: PlacedText) {
                lookups.close()
            }

            // Touch play: with a popup open a tap only closes it, as everywhere else.
            override fun onPictureTap() {
                if (lookups.isOpen) lookups.close() else host.goOn()
            }

            override fun onAnswerTap(text: PlacedText, answer: Int) {
                if (lookups.isOpen) {
                    lookups.close()
                } else if (!host.pickAnswer(answer)) {
                    Toast.makeText(context, R.string.reader_touch_pick_unknown, Toast.LENGTH_LONG).show()
                }
            }
        }
        addView(screenText, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
    }

    /**
     * Over the whole screen, the d-pad at the left edge and the face buttons at the right, half
     * way down: where a game's picture seldom has its text. Between them a touch is the game's.
     */
    private fun buildTouchButtons() {
        if (secondary) return
        addView(touchButtons, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
    }

    private fun showTouchButtons() {
        if (secondary) return
        val playing = settings.touchPlay && gameRunning &&
            ReaderCatalog.touch(context, ReaderSession.gameKey).isNotEmpty()
        if (playing != touchPlaying) {
            touchPlaying = playing
            onTouchPlaying(playing)
        }
        // Show all touch buttons when on-screen controls are enabled, respecting "Hide on-screen
        // controls" even for touch-play games. Never shown on dual-screen devices.
        touchButtons.show(if (!settings.twoScreens && touchButtonsAlways && (playing || ReaderSession.isActive)) TouchButtons.ALL else emptyList())
    }

    /** The controller's buttons over every game: an app with no on-screen controller of its own. */
    var touchButtonsAlways = false
        set(value) {
            field = value
            showTouchButtons()
        }

    /** The touch play buttons shown, for tests. */
    val touchButtonNames: List<String> get() = if (secondary) emptyList() else touchButtons.names

    /** The session line: text only, and no touch stops at it. */
    private fun buildSessionView() {
        sessionView.apply {
            setTextColor(ReaderStyle.SESSION_TEXT)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f)
            setShadowLayer(dp(2f).toFloat(), 0f, 0f, ReaderStyle.SESSION_SHADOW)
            includeFontPadding = false
            maxLines = 1
            compoundDrawablePadding = dp(4f)
            visibility = GONE
        }
        pauseIcon.setBounds(0, 0, dp(11f), dp(11f))
        addView(
            sessionView,
            // The view keeps room for its slip's shadow round it.
            LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.TOP or Gravity.END).apply {
                setMargins(0, 0, dp(2f), 0)
            }
        )
    }

    /**
     * The second display says what it is when it becomes the trackpad, for a moment. Without
     * a game's text to point at it is black.
     */
    private fun buildPadHint() {
        padHint.apply {
            id = R.id.reader_pad_hint
            setTextColor(ReaderStyle.PAD_HINT)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
            includeFontPadding = false
            gravity = Gravity.CENTER
        }
        addView(padHint, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.CENTER))
    }

    private val fadePadHint = Runnable { padHint.animate().alpha(0f).setDuration(PAD_HINT_FADE_MS).start() }

    private fun showPadHint(@Suppress("UNUSED_PARAMETER") remind: Boolean) {
        if (!secondary) return
        padHint.animate().cancel()
        removeCallbacks(fadePadHint)
        if (cursorOn && isSecondDisplay()) {
            padHint.setText(R.string.reader_pad_active)
            padHint.setTextColor(ReaderStyle.PAD_HINT_ACTIVE)
            padHint.alpha = 1f
            // A trackpad that is there all the time says so once and is then only itself.
            if (HoverCursor.always) postDelayed(fadePadHint, PAD_HINT_MS)
            return
        }
        // Without text to point at the display is dark and says nothing: there is no button
        // to tell of, the trackpad comes by itself.
        padHint.text = ""
        padHint.alpha = 0f
    }

    private fun buildPanel() {
        panel.orientation = LinearLayout.VERTICAL
        panel.isClickable = true // the panel itself never passes taps to the game
        val pad = dp(8f)
        panel.setPadding(pad + dp(4f), pad / 2, pad, pad)

        val header = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        speakerView.apply {
            setTextColor(ReaderStyle.ACCENT)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
            maxLines = 1
            includeFontPadding = false
        }
        header.addView(speakerView, LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f))
        if (secondary) {
            header.addView(button(R.drawable.ic_reader_backlog, R.string.reader_backlog) { host.openBacklog() })
            header.addView(button(R.drawable.ic_reader_card, R.string.reader_mine_sentence) { mineSentence(it) })
            header.addView(button(R.drawable.ic_reader_x_more_vert, R.string.reader_more) { showMenu(it) })
            header.addView(button(R.drawable.ic_reader_down, R.string.reader_hide_panel) { setUserHidden(true) })
            header.addView(
                button(R.drawable.ic_reader_next, R.string.reader_advance) { ReaderSession.pressAdvance() }
                    .apply { imageTintList = ColorStateList.valueOf(ReaderStyle.ACCENT) }
            )
        } else {
            // Over the game the line stands alone: its speaker above it, its actions behind one key.
            speakerView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
            speakerView.letterSpacing = .12f
            speakerView.setPadding(0, 0, 0, dp(4f))
        }
        panel.addView(header)

        textView.setTextColor(ReaderStyle.TEXT)
        textView.wordHighlightColor = ReaderStyle.HIGHLIGHT
        textView.setLineSpacing(0f, 1.1f)
        textView.onCharacterTap = { offset, bounds ->
            shown?.let { lookupInPanel(textView, it, offset, bounds) }
        }
        textView.onLongPress = { copyLine() }
        val column = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }
        column.addView(textView)

        choicesView.setTextColor(ReaderStyle.ACCENT)
        choicesView.wordHighlightColor = ReaderStyle.HIGHLIGHT
        choicesView.setPadding(0, dp(6f), 0, 0)
        choicesView.visibility = GONE
        choicesView.onCharacterTap = { offset, bounds ->
            shownChoices?.let { lookupInPanel(choicesView, it, offset, bounds) }
        }
        column.addView(choicesView)

        textScroll.addView(column, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
        if (secondary) {
            panel.addView(textScroll, LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
        } else {
            val body = LinearLayout(context).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = Gravity.BOTTOM
            }
            body.addView(textScroll, LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f))
            val more = button(R.drawable.ic_reader_x_more_vert, R.string.reader_more) { showPanelMenu(it) }.apply {
                background = GradientDrawable().apply {
                    setColor(ReaderStyle.PANEL_BACKGROUND)
                    setStroke(dp(1f), (ReaderStyle.TEXT and 0x00FFFFFF) or 0x4D000000)
                    cornerRadius = dp(8f).toFloat()
                }
            }
            body.addView(more, LinearLayout.LayoutParams(dp(buttonDp), dp(buttonDp)).apply { marginStart = dp(12f) })
            panel.addView(body, LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
        }

        panel.visibility = GONE
        addView(panel, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
    }

    /**
     * A lookup in the game's own text: the popup goes right next to the word, above or below
     * its row (over the text's other rows if need be).
     * [quiet] when it was not asked for by hand (see [LookupLayer.lookup]).
     */
    private fun lookUpInGame(text: PlacedText, character: PlacedText.Glyph, quiet: Boolean = false, maxLength: Int = Int.MAX_VALUE,
                             countAfter: Long = LookupLayer.COUNT_AFTER_MS) {
        lookupInGame = true
        lookups.lookup(
            screenText.targetFor(text.presented),
            text.presented,
            character.offset,
            LookupLayer.Anchor(
                Area(text.rows.left, character.drawn.top, text.rows.right, character.drawn.bottom),
                character.drawn.left
            ),
            quiet,
            maxLength,
            countAfter
        )
    }

    /** A lookup from the panel: the popup goes right next to the tapped word, above or below its row. */
    private fun lookupInPanel(
        view: ReaderTextView,
        presented: PresentedLine,
        offset: Int,
        bounds: Rect,
        quiet: Boolean = false
    ) {
        lookupInGame = false
        val area = LookupLayer.areaOf(view, lookups)
        val row = Area(area.left, area.top + bounds.top, area.right, area.top + bounds.bottom)
        lookups.lookup(view, presented, offset, LookupLayer.Anchor(row, area.left + bounds.left), quiet)
    }

    private fun buildHandle() {
        handle.setImageResource(R.drawable.ic_reader_open_book)
        handle.imageTintList = ColorStateList.valueOf(ReaderStyle.TEXT)
        handle.background = GradientDrawable().apply {
            setColor(0x99000000.toInt())
            cornerRadius = dp(20f).toFloat()
        }
        handle.contentDescription = context.getString(R.string.reader_show_panel)
        handle.setOnClickListener { setUserHidden(false) }
        handle.visibility = GONE
        addView(handle, LayoutParams(dp(buttonDp), dp(buttonDp)))
    }

    private fun button(icon: Int, description: Int, action: (View) -> Unit) = ImageButton(context).apply {
        setImageResource(icon)
        imageTintList = ColorStateList.valueOf(ReaderStyle.TEXT)
        setBackgroundColor(Color.TRANSPARENT)
        contentDescription = context.getString(description)
        val inset = dp(if (secondary) 14f else 8f)
        setPadding(inset, inset, inset, inset)
        layoutParams = LinearLayout.LayoutParams(dp(buttonDp), dp(buttonDp))
        setOnClickListener(action)
    }

    // ---- Lifecycle ----

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        ReaderSession.addListener(this)
        HoverCursor.attach(this)
        if (!secondary) ReadMode.attach(this)
        if (!secondary && width > 0) HoverCursor.setBounds(width, height)
        settings.preferences.registerOnSharedPreferenceChangeListener(this)
        session = ReaderSession.sessionActivity
        applySettings()
        ReaderSession.current?.let { showLine(it) }
        ReaderSession.currentChoices?.let { showChoices(it) }
        screenText.refresh()
        HoverCursor.refresh()
    }

    override fun onDetachedFromWindow() {
        removeCallbacks(placementCheck)
        removeCallbacks(hoverLookup)
        removeCallbacks(readLookup)
        removeCallbacks(fadePadHint)
        HoverCursor.detach(this)
        if (!secondary) ReadMode.detach(this)
        cursorOn = false
        ReaderSession.removeListener(this)
        settings.preferences.unregisterOnSharedPreferenceChangeListener(this)
        super.onDetachedFromWindow()
    }

    override fun onSharedPreferenceChanged(prefs: SharedPreferences?, key: String?) {
        // No key: the preferences were cleared, which changes all of them.
        if (key == null || key.startsWith("reader_")) {
            applySettings()
            ReaderSession.onSettingsChanged()
        }
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        applySizes()
        if (!secondary) HoverCursor.setBounds(w, h)
        if (cursorOn && secondary) trackpad = screenText.screenAreas(ScreenLayout.SCREEN_PAD)
        HoverCursor.refresh()
    }

    /** Call when the second screen appears or goes away. */
    fun refresh() {
        applySettings()
        HoverCursor.refresh()
    }

    // ---- ReaderSession.Listener ----

    override fun onLine(presented: PresentedLine) {
        if (!gameRunning) {
            gameRunning = true
            showTouchButtons()
        }
        if (presented.line.isChoice) {
            showChoices(presented)
        } else {
            lookups.close()
            showLine(presented)
        }
    }

    override fun onScreenTextChanged() {
        screenText.refresh()
        val line = shown
        if (line != null && !shownPlaced && ReaderSession.placementOf(line) != null) {
            shownPlaced = true
            updateVisibility()
        }
        val placed = screenText.texts.map { it.presented.backlogId }
        val fresh = placed.any { it !in placedLines }
        placedLines = placed
        if (cursorOn && !secondary) {
            homeCursor()
            if (!cursorHome && fresh) {
                // The cursor stayed where it was and a new text came under it: nobody pointed
                // at what is there now.
                pointed = false
                restX = HoverCursor.x
                restY = HoverCursor.y
                removeCallbacks(hoverLookup)
                hovered = null
                resting = null
            }
            hover()
        }
        if (ReadMode.active && !secondary) {
            rebuildReadWords(fresh)
        }
    }

    /** Settings that touch the session changed: reload cross-process preferences and refresh. */
    override fun onActivityChanged() {
        applySettings()
        showSession()
        HoverCursor.refresh()
        if (!secondary) invalidate()
    }

    override fun onFiguresSaved() = showSession()

    override fun onSessionActivity(counters: ReadingCounters?) {
        session = counters
        showSession()
    }

    /**
     * Keeps the session line clear of an app's button in the top right corner: `end` pixels are
     * left free at the right, and the line is set `top` pixels down to stand level with it. Zero
     * for both puts it back in the corner.
     */
    fun clearCorner(end: Int, top: Int) {
        val params = sessionView.layoutParams as? LayoutParams ?: return
        val right = dp(2f) + end
        if (params.rightMargin == right && params.topMargin == top) return
        params.setMargins(0, top, right, 0)
        sessionView.layoutParams = params
    }

    /** The session or reading-day stats in the top right corner of the main screen. */
    private fun showSession() {
        val byDay = settings.statsScope == "day"
        val counters = if (byDay) ReaderSession.todayActivity else session
        val line = settings.sessionHud && counters != null
        // Paused statistics show as a small mark in the corner, with or without the line.
        val paused = settings.statsPaused
        val wanted = !secondary && (line || paused)
        val mark = paused && !secondary
        if (mark != pauseShown) {
            pauseShown = mark
            sessionView.setCompoundDrawables(if (mark) pauseIcon else null, null, null, null)
            sessionView.contentDescription =
                if (mark) context.getString(R.string.reader_stats_paused_icon) else null
        }
        sessionView.paused = mark
        // The line in the popup look chosen for it ("popup": the popup's own), as the desktop draws it;
        // set in Michroma where the app bundles it.
        val look = settings.statsStyle.let { if (it == "popup") settings.popupTheme else it }
        if (look != SessionFace.theme) {
            SessionFace.theme = look
            SessionFace.colours = PopupPage.themeColours(context, look)
        }
        sessionView.colours = SessionFace.colours
        sessionView.face = sessionFace
        sessionView.textScale = settings.statsScale
        if (wanted) {
            val text = if (line) {
                val dailyGoal = if (settings.statsGoal) settings.dailyGoal else 0
                val todayChars = if (byDay) -1L else (ReaderSession.todayActivity?.characters ?: counters!!.characters)
                SessionSummary.format(counters!!, dailyGoal = dailyGoal, todayCharacters = todayChars)
            } else ""
            if (sessionView.text.toString() != text) sessionView.text = text
        }
        sessionView.visibility = if (wanted) VISIBLE else GONE
    }

    /**
     * Furoshiki's Michroma for the session line; null in an app without it. Read once a process,
     * outside the view's fields: the line is first shown while the view is still being made.
     */
    private val sessionFace: Typeface? get() = SessionFace.of(context)

    /** True while the mark for paused statistics is in the corner (for tests too). */
    var pauseShown = false
        private set

    override fun onProfileStatus(status: ProfileStatus) {
        gameRunning = status.loaded && status.error.isEmpty()
        showTouchButtons()
        // A game with text to point at has begun, or ended: the second display's trackpad
        // comes and goes with it.
        HoverCursor.refresh()
        if (!holdsPanel() || shown != null) return
        val message = when {
            status.error.isNotEmpty() -> context.getString(R.string.reader_profile_error, status.error)
            !status.loaded -> context.getString(R.string.reader_no_profile, status.titleId)
            else -> return
        }
        Toast.makeText(context, message, Toast.LENGTH_LONG).show()
    }

    override fun onCommand(command: ReaderSession.Command) {
        when (command) {
            ReaderSession.Command.TOGGLE_PANEL ->
                if (holdsPanel() && shown != null) setUserHidden(!userHidden)
            // These work with or without a panel; one overlay answers, the main screen's.
            ReaderSession.Command.SENTENCE_CARD -> if (!secondary) mineSentence(panel)
            ReaderSession.Command.BACKLOG -> if (!secondary) host.openBacklog()
            // Whichever overlay has the popup open answers (a button put on these).
            ReaderSession.Command.WORD_CARD -> lookups.mineWord()
            ReaderSession.Command.CLOSE_POPUP -> lookups.close()
            ReaderSession.Command.CARD_UNDONE -> lookups.cardUndone()
        }
    }

    // ---- Presentation ----

    /** True when this overlay, rather than the one on the other screen, shows the panel. */
    private fun holdsPanel(): Boolean {
        if (!settings.panelEnabled) return false
        return when (settings.panelDisplay) {
            ReaderSettings.DISPLAY_PRIMARY -> !secondary
            ReaderSettings.DISPLAY_SECONDARY -> secondary == host.hasSecondaryScreen()
            else -> secondary == host.hasSecondaryScreen()
        }
    }

    /**
     * False while the line is better read in the game's own picture: its text can be tapped
     * there (on either screen), or the game is about to say where it is.
     */
    private fun panelNeeded(): Boolean {
        val line = shown ?: return false
        // A line read from the picture (an app's OCR) stays on a second display, where it is read
        // and looked up: the picture's own text is the game's, not as clear as a typed line. Text of
        // the lower screen is on that display itself, where the panel would cover it.
        if (secondary && line.line.isFromPicture && !line.line.isFromLowerScreen) return true
        if (!settings.panelAutoHide || !settings.screenText) return true
        if (line.line.window.isEmpty()) return true // this game does not say where text is
        if (shownPlaced) return false
        return SystemClock.uptimeMillis() >= placementDue
    }

    private val placementCheck = Runnable { updateVisibility() }

    private fun applySettings() {
        settings = ReaderSettings(context)
        screenText.active = settings.screenText
        // The second display of a device with two is the trackpad, never played on.
        screenText.touchPlay = settings.touchPlay && !secondary
        screenText.touchMode = { ReaderCatalog.touch(context, ReaderSession.gameKey) }
        screenText.besideWordsIsGames = { gameHasMouse && !lookups.isOpen }
        showTouchButtons()
        screenText.outline = settings.screenTextOutline
        screenText.markStyle = settings.wordMark
        ReaderTextView.markStyle = settings.wordMark
        screenText.markColour = settings.wordMarkColour
        ReaderTextView.markColour = settings.wordMarkColour
        val top = settings.panelPosition == ReaderSettings.POSITION_TOP
        val edge = if (top) Gravity.TOP else Gravity.BOTTOM
        (panel.layoutParams as LayoutParams).apply {
            gravity = edge or Gravity.CENTER_HORIZONTAL
            // Over the game: a band across the whole edge. On a second display: a card.
            val margin = if (secondary) dp(6f) else 0
            setMargins(margin, margin, margin, margin)
        }
        (handle.layoutParams as LayoutParams).apply {
            gravity = edge or Gravity.END
            val margin = dp(10f)
            setMargins(margin, margin, margin, margin)
        }
        panel.background = GradientDrawable().apply {
            val alpha = settings.panelOpacityPercent * 255 / 100
            setColor((ReaderStyle.PANEL_BACKGROUND and 0x00FFFFFF) or (alpha shl 24))
            cornerRadius = if (secondary) dp(10f).toFloat() else 0f
        }
        if (!secondary) panel.setPadding(dp(28f), dp(12f), dp(12f), dp(12f))
        textView.setTextSize(TypedValue.COMPLEX_UNIT_SP, settings.fontSizeSp.toFloat())
        choicesView.setTextSize(TypedValue.COMPLEX_UNIT_SP, settings.fontSizeSp * 0.85f)
        applySizes()
        // The same line again, with its choices and where it was scrolled to.
        val choices = shownChoices
        val scrolled = textScroll.scrollY
        shown?.let { showLine(it) }
        choices?.let { showChoices(it) }
        if (scrolled > 0) textScroll.post { textScroll.scrollTo(0, scrolled) }
        updateVisibility()
        showSession()
        showPadHint(remind = true)
        cursorFrame = settings.cursorFrame
        hoverDelay = settings.hoverDelayMs.toLong()
        cursorHome = settings.cursorHome
        if (cursorOn) invalidate()
    }

    private fun applySizes() {
        if (height == 0) return
        // The cap is for the whole panel: take off the button row (over the game, the speaker's) and the panel's padding.
        val chrome = (if (secondary) dp(buttonDp) else dp(22f)) + panel.paddingTop + panel.paddingBottom
        // On the second display, the trackpad's, the line is the thing to read there and the app's
        // keys have a strip of their own below: it may take more than over a game.
        val percent = if (secondary) maxOf(settings.panelHeightPercent, SECOND_PANEL_PERCENT) else settings.panelHeightPercent
        textScroll.maxHeight = (height * percent / 100 - chrome).coerceAtLeast(dp(40f))
    }

    private fun updateVisibility() {
        val active = holdsPanel() && shown != null && panelNeeded()
        panel.visibility = if (active && !userHidden) VISIBLE else GONE
        if (panel.visibility != VISIBLE) closePanelMenu()
        handle.visibility = if (active && userHidden) VISIBLE else GONE
        // A popup asked from the panel goes with the panel; one asked from the game's own
        // text stays.
        if ((!active || userHidden) && !lookupInGame) lookups.close()
    }

    private fun setUserHidden(hidden: Boolean) {
        userHidden = hidden
        updateVisibility()
    }

    private fun showLine(presented: PresentedLine) {
        if (shown?.backlogId != presented.backlogId) {
            shownPlaced = ReaderSession.placementOf(presented) != null
            placementDue = SystemClock.uptimeMillis() + PLACEMENT_GRACE_MS
            removeCallbacks(placementCheck)
            if (!shownPlaced) postDelayed(placementCheck, PLACEMENT_GRACE_MS + 20)
        }
        shown = presented
        shownChoices = null
        choicesView.visibility = GONE
        val line = presented.line
        speakerView.text = line.speaker
        textView.setTextColor(
            if (settings.rereadColour && presented.accounting.reread) ReaderStyle.TEXT_REREAD else ReaderStyle.TEXT
        )
        // Large on a second display that has nothing else to show: the line is read there.
        val size = if (secondary && line.isFromPicture) settings.fontSizeSp * FROM_PICTURE_SCALE else settings.fontSizeSp.toFloat()
        textView.setTextSize(TypedValue.COMPLEX_UNIT_SP, size)
        textView.setLine(line.text, line.ruby, settings.showFurigana)
        textScroll.scrollTo(0, 0)
        updateVisibility()
    }

    private fun showChoices(presented: PresentedLine) {
        if (!settings.showChoices) return
        shownChoices = presented
        choicesView.setLine(presented.line.text, presented.line.ruby, settings.showFurigana)
        choicesView.visibility = VISIBLE
        if (shown == null) {
            // Choices can come before any dialogue; the panel still needs something to hold.
            shown = presented
            speakerView.text = ""
            textView.setLine("", emptyList(), false)
        }
        updateVisibility()
    }

    // ---- The cursor ----

    /** Whether the cursor was in use when this overlay last heard of it. */
    private var cursorOn = false

    /** Where on this overlay a finger moves the cursor. */
    internal var trackpad: List<Area> = emptyList()
        private set

    // The finger on the trackpad.
    private var padPointer = -1
    private var padArea: Area? = null
    private var padLifted = false
    /** A second finger came down on the trackpad during this touch: a right click when it is a tap. */
    private var padTwoFingers = false
    private var padMoved = false
    private var padX = 0f
    private var padY = 0f
    private var padDownX = 0f
    private var padDownY = 0f
    private var padDownTime = 0L
    private var padCursorX = 0f
    private var padCursorY = 0f

    /** A click of the cursor is being passed to the views: it is not a touch on the trackpad. */
    private var clicking = false

    /** When the player last moved the cursor or clicked with it (see [drawCursor]). */
    private var cursorMoved = 0L

    /** How long the cursor rests on a word before it is looked up (the setting, [ReaderSettings.hoverDelayMs]). */
    private var hoverDelay = ReaderSettings.HOVER_DELAY_DEFAULT.toLong()

    /** Where the cursor stood as a new text came under it: it points at that text once it leaves here. */
    private var restX = Float.NaN
    private var restY = Float.NaN
    private val redraw = Runnable { invalidate() }

    /** The shape of the second display's trackpad. */
    private val padShape = Path()
    private val padRect = RectF()

    // How the cursor behaves over text (settings, see ReaderSettings).
    private var cursorFrame = true
    private var cursorHome = true

    /** The cursor is being put somewhere by the reader, not moved by the player. */
    private var placing = false

    /**
     * What the cursor rests on is something the player pointed at. Not so for a cursor that
     * was left where it was while a new line came, or that was just switched on again: what
     * happens to be under it is only looked up once the cursor has been moved.
     */
    private var pointed = true

    /** The lines whose text is placed in the game's picture, to notice a new one. */
    private var placedLines: List<Long> = emptyList()

    /** What the cursor is over, and what is looked up once it has rested there. */
    private sealed class Hover(val key: Any) {
        class InGame(val text: PlacedText, val character: PlacedText.Glyph) :
            Hover(text.presented.backlogId to character.offset)

        class InPanel(val view: ReaderTextView, val presented: PresentedLine, val offset: Int) :
            Hover(Triple(view, presented.backlogId, offset))
    }

    private var hovered: Any? = null
    private var resting: Hover? = null
    private val hoverLookup = Runnable {
        val target = resting
        if (cursorOn && target != null) {
            // Quietly: a cursor resting on a comma is no reason to say that a comma is no word.
            when (target) {
                is Hover.InGame -> lookUpInGame(target.text, target.character, quiet = true)

                is Hover.InPanel -> lookupInPanel(
                    target.view,
                    target.presented,
                    target.offset,
                    target.view.boundsOf(target.offset),
                    quiet = true
                )
            }
        }
    }

    /**
     * Where on this layer a touch is the reader's: the text placed in the game's picture and the
     * open popup, in its pixels; null when there is none. A layer over another app, which lets
     * every other touch through to it, catches touches there alone (an app's companion, one screen).
     */
    fun readerArea(): Area? {
        var area: Area? = null
        for (text in screenText.texts) area = area?.union(text.rows) ?: text.rows
        lookups.popupArea()?.let { popup ->
            val shifted = Area(popup.left + lookups.left, popup.top + lookups.top, popup.right + lookups.left, popup.bottom + lookups.top)
            area = area?.union(shifted) ?: shifted
        }
        return area
    }

    /**
     * True while this layer draws over the game's own picture: the cursor while it is shown, the
     * popup and its word's mark. What reads the game from a capture of the screen that holds this
     * layer (an app's companion, its OCR) waits meanwhile, so as not to read the reader's own marks.
     */
    val drawsOverGame: Boolean
        get() = !secondary && (lookups.isOpen || cursorDrawn)

    private val cursorDrawn: Boolean
        get() = cursorOn && !HoverCursor.hidden && (!HoverCursor.always || SystemClock.uptimeMillis() - cursorMoved < CURSOR_IDLE_MS)

    /** Whether the popup is open now. */
    val popupOpen: Boolean get() = lookups.isOpen

    /**
     * Where this layer keeps text of its own over the game for as long as it is shown (the text
     * panel), in its own pixels. A capture of the screen that holds this layer has that text in
     * it: what reads such a capture blanks these areas first, so it never reads the panel's line
     * back as the game's.
     */
    /**
     * Over the game, the text panel's place while it is shown (or its handle's while it is put
     * away): a layer that does not take every touch (an app's companion) passes these on to it.
     */
    fun panelArea(): Area? {
        if (secondary) return null
        val shown = when {
            panel.visibility == VISIBLE && panel.width > 0 -> LookupLayer.areaOf(panel, this)
            handle.visibility == VISIBLE && handle.width > 0 -> LookupLayer.areaOf(handle, this)
            else -> null
        }
        val list = panelMenu?.takeIf { it.width > 0 }?.let { LookupLayer.areaOf(it, this) }
        return if (shown != null && list != null) shown.union(list) else shown ?: list
    }

    fun keptAreas(): List<Area> =
        if (secondary || panel.visibility != VISIBLE || panel.width <= 0) emptyList()
        else listOf(LookupLayer.areaOf(panel, this))

    /**
     * Where this layer draws over the game now, in its own pixels: the popup, the word's mark and
     * the cursor. What reads the game from a capture of the screen leaves these parts out, so it can
     * go on looking while the popup is open and see the game move on under it (an app's companion).
     */
    fun drawnAreas(): List<Area> {
        if (secondary) return emptyList()
        val out = ArrayList<Area>()
        lookups.popupArea()?.let { popup ->
            out += Area(popup.left + lookups.left, popup.top + lookups.top, popup.right + lookups.left, popup.bottom + lookups.top)
        }
        val pad = dp(6f).toFloat()
        for (mark in screenText.marks) out += Area(mark.left - pad, mark.top - pad, mark.right + pad, mark.bottom + pad)
        if (cursorDrawn) {
            val reach = dp(28f).toFloat()
            out += Area(HoverCursor.x - reach, HoverCursor.y - reach, HoverCursor.x + reach, HoverCursor.y + reach)
        }
        return out
    }

    private val touchSlop = ViewConfiguration.get(context).scaledTouchSlop
    private val dimPaint = Paint().apply { color = ReaderStyle.TRACKPAD_DIM }
    private val padPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val cursorPaint = Paint(Paint.ANTI_ALIAS_FLAG)

    override fun hasTrackpad(): Boolean = screenText.screenAreas(ScreenLayout.SCREEN_PAD).isNotEmpty()

    /**
     * A second display that is the trackpad and nothing else (ScreenGeometry.padOnly): not one
     * that shows a screen of the console, as the 3DS's lower screen, which is the game's.
     */
    override fun isSecondDisplay(): Boolean = secondary && screenText.showsOnlyPad()

    override fun onCursorChanged() {
        val on = HoverCursor.active
        if (on != cursorOn) {
            cursorOn = on
            if (on) {
                screenText.refresh()
                trackpad = when {
                    !HoverCursor.everywhere -> screenText.screenAreas(ScreenLayout.SCREEN_PAD)
                    secondary -> emptyList()
                    else -> listOf(Area(0f, 0f, width.toFloat(), height.toFloat()))
                }
                // Put at the start of the text it points at nothing yet; left where it was,
                // it has not been pointed anywhere this time.
                pointed = cursorHome
                if (!secondary) homeCursor()
                restX = HoverCursor.x
                restY = HoverCursor.y
            } else {
                trackpad = emptyList()
                removeCallbacks(hoverLookup)
                hovered = null
                resting = null
            }
            showPadHint(remind = false)
            invalidate()
        } else if (on && !placing && !pointed && (HoverCursor.x != restX || HoverCursor.y != restY)) {
            // Mark the cursor as actively pointed only after its coordinates actually change;
            // redundant position updates (such as returning from backlog) must not auto-open a
            // popup on the next line.
            pointed = true
            hovered = null
        }
        // Only the main screen shows where the cursor is.
        if (on && !secondary) {
            if (!placing) cursorMoved = SystemClock.uptimeMillis()
            invalidate()
            hover()
            HoverCursor.gameMouse?.moveTo(HoverCursor.x, HoverCursor.y)
        }
    }

    override fun onCursorHidden() {
        if (!secondary) invalidate()
    }

    override fun onCursorClick() {
        if (secondary || !cursorOn) return
        cursorMoved = SystemClock.uptimeMillis()
        HoverCursor.gameMouse?.let { mouse ->
            if (!ownsPoint(HoverCursor.x, HoverCursor.y)) {
                clickGame(mouse, right = false)
                return
            }
        }
        // A tap at the cursor, for whichever of the reader's views is there: a word, the
        // popup's box, or nothing, which closes the popup as a tap beside it would.
        val now = SystemClock.uptimeMillis()
        val down = MotionEvent.obtain(now, now, MotionEvent.ACTION_DOWN, HoverCursor.x, HoverCursor.y, 0)
        val up = MotionEvent.obtain(now, now + 40, MotionEvent.ACTION_UP, HoverCursor.x, HoverCursor.y, 0)
        clicking = true
        try {
            super.dispatchTouchEvent(down)
            super.dispatchTouchEvent(up)
        } finally {
            clicking = false
            down.recycle()
            up.recycle()
        }
    }

    override fun onCursorRightClick() {
        if (secondary || !cursorOn) return
        val mouse = HoverCursor.gameMouse ?: return
        cursorMoved = SystemClock.uptimeMillis()
        clickGame(mouse, right = true)
    }

    /** True where a tap is this layer's own: on the open popup, or on the text panel's lines. */
    private fun ownsPoint(x: Float, y: Float): Boolean {
        if (lookups.isOpen && lookups.popupContains(x - lookups.left, y - lookups.top)) return true
        return panel.visibility == VISIBLE && LookupLayer.areaOf(panel, this).contains(x, y)
    }

    /**
     * A click of the game's mouse where the cursor is: the button is held for a few frames, as a
     * game reads its buttons once a frame and misses a press shorter than that. An open popup
     * closes, as the game goes on under it.
     */
    private fun clickGame(mouse: HoverCursor.GameMouse, right: Boolean) {
        if (lookups.isOpen) lookups.close()
        val x = HoverCursor.x
        val y = HoverCursor.y
        mouse.button(right, true, x, y)
        postDelayed({ mouse.button(right, false, x, y) }, MOUSE_PRESS_MS)
    }

    /**
     * A new text has the cursor at its start, just before the first character, so that the way
     * to a word is always the same. Within one text the cursor stays where it was left. As a
     * setting it stays where it was left throughout, and only starts out in the middle of the
     * game's picture.
     */
    private fun homeCursor() {
        // A game's mouse stays where it was put, as a mouse does.
        val text = if (cursorHome && HoverCursor.gameMouse == null) screenText.texts.firstOrNull() else null
        placing = true
        try {
            if (text != null) {
                val line = text.presented.backlogId
                if (HoverCursor.homedFor == line) return
                val first = text.characters.first()
                HoverCursor.home(first.touch.left - 1f, (first.drawn.top + first.drawn.bottom) / 2f, line)
            } else if (HoverCursor.homedFor == null) {
                val screen = screenText.screenAreas(ScreenLayout.SCREEN_GAME).firstOrNull()
                    ?: Area(0f, 0f, width.toFloat(), height.toFloat())
                HoverCursor.home((screen.left + screen.right) / 2f, (screen.top + screen.bottom) / 2f, NO_LINE)
            }
        } finally {
            placing = false
        }
    }

    /**
     * Looks up the word after the pointer rests, unless it is the open popup's (its own word,
     * a word under it, the gap between them: [keptByPopup]).
     */
    private fun hover() {
        val x = HoverCursor.x
        val y = HoverCursor.y
        val target = under(x, y)
        val kept = keptByPopup(x, y, target)
        lookups.cursorMoved(kept)
        if (!pointed || lookups.isAsking || kept || ReadMode.active) {
            cancelHover()
            return
        }
        if (target?.key == hovered) return
        hovered = target?.key
        resting = target
        removeCallbacks(hoverLookup)
        if (target != null) postDelayed(hoverLookup, hoverDelay)
    }

    /** True while the cursor at ([x], [y]), over [target], is the open popup's ([PlacedText.keptByPopup]). */
    private fun keptByPopup(x: Float, y: Float, target: Hover?): Boolean {
        if (!cursorOn) return false
        val popup = lookups.popupArea() ?: return false
        if (popup.contains(x, y)) return true
        val row = lookups.wordRow ?: return false
        return when (target) {
            is Hover.InGame -> PlacedText.keptByPopup(
                x, y, target.character.drawn,
                lookups.isAbout(target.text.presented, target.character.offset), popup, row
            )

            is Hover.InPanel -> {
                val area = LookupLayer.areaOf(target.view, this)
                val bounds = target.view.boundsOf(target.offset)
                val drawn = Area(area.left + bounds.left, area.top + bounds.top, area.left + bounds.right, area.top + bounds.bottom)
                PlacedText.keptByPopup(x, y, drawn, lookups.isAbout(target.presented, target.offset), popup, row)
            }

            null -> PlacedText.keptByPopup(x, y, null, false, popup, row)
        }
    }

    /** True while the cursor is on the open popup, on the word the popup is about, or on what else is the popup's. */
    private fun cursorOnPopupOrItsWord(): Boolean = keptByPopup(HoverCursor.x, HoverCursor.y, under(HoverCursor.x, HoverCursor.y))

    private fun under(x: Float, y: Float): Hover? {
        screenText.characterAt(x, y)?.let { return Hover.InGame(it.text, it.character) }
        if (panel.visibility != VISIBLE) return null
        for ((view, line) in listOf(textView to shown, choicesView to shownChoices)) {
            if (line == null || view.visibility != VISIBLE) continue
            val area = LookupLayer.areaOf(view, this)
            if (!area.contains(x, y)) continue
            val offset = view.characterAt(x - area.left, y - area.top)
            if (offset >= 0) return Hover.InPanel(view, line, offset)
        }
        return null
    }

    private fun cancelHover() {
        removeCallbacks(hoverLookup)
        hovered = null
        resting = null
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        if (event.actionMasked == MotionEvent.ACTION_DOWN) cancelHover()
        if (clicking) return super.dispatchTouchEvent(event)
        if (event.actionMasked == MotionEvent.ACTION_DOWN) {
            // The line's panel and an open popup on the trackpad's display are tapped as themselves:
            // a word of the line looked up there, the popup's buttons pressed; the rest is the pad.
            val reader = panel.visibility == VISIBLE && LookupLayer.areaOf(panel, this).contains(event.x, event.y) ||
                lookups.popupContains(event.x - lookups.left, event.y - lookups.top)
            padArea = if (HoverCursor.active && !reader) trackpad.firstOrNull { it.contains(event.x, event.y) } else null
            padPointer = -1
            if (padArea != null) {
                // The whole gesture is the trackpad's, to its end: nothing of it is the game's.
                padPointer = event.getPointerId(0)
                padLifted = false
                padTwoFingers = false
                padMoved = false
                padX = event.x
                padY = event.y
                padDownX = padX
                padDownY = padY
                padDownTime = event.eventTime
                padCursorX = HoverCursor.x
                padCursorY = HoverCursor.y
                if (secondary) invalidate()
                return true
            }
        } else if (padPointer != -1) {
            onTrackpad(event)
            if (secondary) invalidate()
            return true
        }
        return super.dispatchTouchEvent(event)
    }

    private fun onTrackpad(event: MotionEvent) {
        when (event.actionMasked) {
            MotionEvent.ACTION_MOVE -> {
                val index = event.findPointerIndex(padPointer)
                if (index < 0 || padLifted) return
                val x = event.getX(index)
                val y = event.getY(index)
                if (kotlin.math.abs(x - padDownX) > touchSlop || kotlin.math.abs(y - padDownY) > touchSlop) {
                    padMoved = true
                }
                // The cursor follows from the first pixel: a small correction is a small stroke.
                if (HoverCursor.active) {
                    val gain = trackpadGain()
                    HoverCursor.moveBy((x - padX) * gain, (y - padY) * gain)
                }
                padX = x
                padY = y
            }

            MotionEvent.ACTION_POINTER_DOWN -> padTwoFingers = true

            MotionEvent.ACTION_POINTER_UP ->
                if (event.getPointerId(event.actionIndex) == padPointer) padLifted = true

            MotionEvent.ACTION_UP -> {
                if (padTwoFingers) {
                    if (!padMoved && event.eventTime - padDownTime < TAP_MS && HoverCursor.active) {
                        HoverCursor.moveBy(padCursorX - HoverCursor.x, padCursorY - HoverCursor.y)
                        HoverCursor.rightClick()
                    }
                } else if (!padMoved && !padLifted && event.eventTime - padDownTime < TAP_MS && HoverCursor.active) {
                    // A tap: what the finger wobbled meanwhile is taken back, so that the click
                    // lands where the cursor was put.
                    HoverCursor.moveBy(padCursorX - HoverCursor.x, padCursorY - HoverCursor.y)
                    HoverCursor.click()
                }
                padPointer = -1
            }

            MotionEvent.ACTION_CANCEL -> padPointer = -1
        }
    }

    /**
     * How far the cursor goes for a pixel of finger: a stroke across the trackpad takes it
     * across the game's display. Where the game's display itself is the trackpad, one for one.
     */
    private fun trackpadGain(): Float {
        val speed = HoverCursor.speedPercent / 100f
        val area = padArea
        if (HoverCursor.everywhere || area == null || area.width <= 0f || HoverCursor.width <= 0) return speed
        return HoverCursor.width / area.width * speed
    }

    override fun dispatchDraw(canvas: Canvas) {
        // The trackpad's look lies under the reader's own views, the cursor above them.
        if (cursorOn && !HoverCursor.everywhere && trackpad.isNotEmpty()) {
            // A trackpad that shows a screen of the game is dimmed, not drawn over.
            val bare = isSecondDisplay()
            for (area in trackpad) {
                if (bare) {
                    drawPad(canvas, area)
                } else {
                    canvas.drawRect(area.left, area.top, area.right, area.bottom, dimPaint)
                }
            }
        }
        super.dispatchDraw(canvas)
        if (cursorOn && !HoverCursor.hidden && !secondary) {
            // A cursor that is there all the time is shown while it is being used, and for a
            // while after: left alone it would lie on the game's picture for hours.
            val idle = SystemClock.uptimeMillis() - cursorMoved
            if (!HoverCursor.always || idle < CURSOR_IDLE_MS) {
                drawCursor(canvas, HoverCursor.x, HoverCursor.y)
                if (HoverCursor.always) {
                    removeCallbacks(redraw)
                    postDelayed(redraw, CURSOR_IDLE_MS - idle + 20)
                }
            }
        }
        if (ReadMode.active && !secondary) {
            drawReadMode(canvas)
        }
    }

    /**
     * The second display while it is the trackpad. It is black otherwise, so there is nothing
     * to dim: it lights up a little instead, with an edge.
     */
    private fun drawPad(canvas: Canvas, area: Area) {
        val inset = dp(10f).toFloat()
        val corner = dp(22f).toFloat()
        padRect.set(area.left + inset, area.top + inset, area.right - inset, area.bottom - inset)
        if (padRect.width() <= 0f || padRect.height() <= 0f) return
        // The console's own ground, as the word popup has it ([ConsoleLook]), under a veil: it
        // is a surface for a thumb beside the game, not a second picture.
        // (made anew each time: one that has drawn before draws fainter, its paint being left
        // as its last stroke had it)
        val ground = ConsoleLook.ground(resources.displayMetrics.density)
        padShape.rewind()
        padShape.addRoundRect(padRect, corner, corner, Path.Direction.CW)
        canvas.save()
        canvas.clipPath(padShape)
        ground.setBounds(padRect.left.toInt(), padRect.top.toInt(), padRect.right.toInt(), padRect.bottom.toInt())
        ground.draw(canvas)
        padPaint.style = Paint.Style.FILL
        padPaint.color = ReaderStyle.PAD_VEIL
        canvas.drawRect(padRect, padPaint)
        // Where the finger is: the console's pointer, as on the game.
        if (padPointer != -1 && !padLifted) {
            ConsoleLook.drawPointer(canvas, cursorPaint, padX, padY, maxOf(dp(44f).toFloat(), height / 9f))
        }
        canvas.restore()
        padPaint.style = Paint.Style.STROKE
        padPaint.strokeWidth = dp(1.5f).toFloat()
        padPaint.color = ReaderStyle.PAD_EDGE
        canvas.drawRoundRect(padRect, corner, corner, padPaint)
    }

    /**
     * On a character of the game's text the cursor is a frame around that character: it shows
     * which one a lookup would start at and covers none of it. Anywhere else it is the
     * console's pointer ([ConsoleLook]); as a setting, it is that everywhere.
     */
    private fun drawCursor(canvas: Canvas, x: Float, y: Float) {
        val edge = dp(1f).toFloat().coerceAtLeast(1f)
        val line = dp(2f).toFloat()
        cursorPaint.style = Paint.Style.STROKE
        val cell = if (cursorFrame) screenText.characterAt(x, y)?.character?.drawn else null
        if (cell != null) {
            val room = dp(1f).toFloat()
            val corner = dp(3f).toFloat()
            for (pass in 0..1) {
                cursorPaint.color = if (pass == 0) ReaderStyle.CURSOR_EDGE else ReaderStyle.CURSOR
                cursorPaint.strokeWidth = if (pass == 0) line + 2 * edge else line
                canvas.drawRoundRect(
                    cell.left - room,
                    cell.top - room,
                    cell.right + room,
                    cell.bottom + room,
                    corner,
                    corner,
                    cursorPaint
                )
            }
            return
        }
        // The console's pointer, as the desktop app's: seen from a sofa as well as from a desk.
        ConsoleLook.drawPointer(canvas, cursorPaint, x, y, maxOf(dp(30f).toFloat(), height / 20f))
    }

    // ---- Controller reading mode (WordWalk / ReadMode) ----

    private val readWorker = java.util.concurrent.Executors.newSingleThreadExecutor { r ->
        Thread(r, "ReadWordWalk").apply { isDaemon = true }
    }
    @Volatile
    private var readBuildToken = 0 // raised on the main thread; the worker gives up an older one
    @Volatile
    private var readSplitToken = 0 // the same for splitAfterResized
    /** What the frequency dictionaries said about the spellings met since Lookup mode began. */
    private val readMetas = java.util.concurrent.ConcurrentHashMap<String, org.readers.app.reader.dict.DictionaryLookup.Metas>()
    private var readTexts: List<PlacedText> = emptyList()
    private var readWords: List<WordWalk.Word> = emptyList()
    private var readIndex = -1
    private var readResizedSpan: WordWalk.Span? = null

    /** The cursor waits where it was put for a new line: nobody has moved it since. */
    private var readLanded = false

    private val readLookup = Runnable {
        if (!ReadMode.active || ReadMode.choicesUp()) return@Runnable
        refreshReadTexts()
        val word = readWords.getOrNull(readIndex) ?: return@Runnable
        val text = readTexts.getOrNull(word.text) ?: return@Runnable
        val span = readResizedSpan ?: word.span
        val glyph = text.characters.firstOrNull { it.offset >= span.first } ?: return@Runnable
        lookUpInGame(text, glyph, quiet = true, maxLength = span.last - span.first + 1,
            countAfter = if (readLanded) LookupLayer.COUNT_ON_USE else LookupLayer.COUNT_STEPPED_AFTER_MS)
    }

    override fun hasReadableText(): Boolean = screenText.texts.isNotEmpty()

    /**
     * Where the texts lookup mode walks are drawn now. The game's picture may have moved since
     * they were taken (the screen turned while the game was in the background), and a popup placed
     * by the old places covers the line. A tap places them again first; so does every step here.
     * The words stay as they are: the same lines, only placed again.
     */
    private fun refreshReadTexts() {
        screenText.refresh()
        val now = screenText.texts
        if (now.size == readTexts.size && now.indices.all { now[it].presented === readTexts[it].presented }) {
            readTexts = now
        }
    }

    /** Whether lookup mode was on at its last change: going into the popup and out is no new start. */
    private var readModeWasOn = false

    override fun onReadInput() {
        if (!secondary) postInvalidateOnAnimation()
    }

    override fun onReadModeChanged() {
        if (secondary) return
        // The popup's tab marks: L2 and R2 in lookup mode, L1 and R1 outside it.
        lookups.padNamesChanged()
        val started = ReadMode.active && !readModeWasOn
        readModeWasOn = ReadMode.active
        if (ReadMode.inPopup) lookups.countLookup()
        if (ReadMode.active) {
            // Only a new start lands on the line's first word; into the popup and back keeps the word in hand.
            if (started) {
                cancelHover()
                readMetas.clear() // a dictionary may have been switched since
                rebuildReadWords(resetPosition = true)
            }
        } else {
            removeCallbacks(readLookup)
            readWords = emptyList()
            readTexts = emptyList()
            readIndex = -1
            readResizedSpan = null
            lookups.close()
        }
        invalidate()
    }

    override fun onReadKey(key: ReadMode.Key): Boolean {
        if (secondary || !ReadMode.active) return false
        readLanded = false
        when (key) {
            ReadMode.Key.LEFT, ReadMode.Key.RIGHT, ReadMode.Key.UP, ReadMode.Key.DOWN -> {
                if (readWords.isEmpty()) return false
                val current = readWords.getOrNull(readIndex)
                val vertical = current?.let { readTexts.getOrNull(it.text)?.vertical } ?: false
                val way = when (key) {
                    ReadMode.Key.LEFT -> WordWalk.Way.LEFT
                    ReadMode.Key.RIGHT -> WordWalk.Way.RIGHT
                    ReadMode.Key.UP -> WordWalk.Way.UP
                    else -> WordWalk.Way.DOWN
                }
                val next = if (readIndex < 0) WordWalk.landing(readWords) else WordWalk.move(readWords, readIndex, way, vertical)
                selectReadWord(next)
                return true
            }
            ReadMode.Key.UNKNOWN_PREV, ReadMode.Key.UNKNOWN_NEXT -> {
                val by = if (key == ReadMode.Key.UNKNOWN_NEXT) 1 else -1
                if (lookups.part(by)) return true // an inflected word's parts, while they are open
                if (readWords.isEmpty()) return false
                val next = if (readIndex < 0) WordWalk.landing(readWords) else WordWalk.stepUnknown(readWords, readIndex, by)
                selectReadWord(next)
                return true
            }
            ReadMode.Key.ENTRY_PREV, ReadMode.Key.ENTRY_NEXT -> {
                val by = if (key == ReadMode.Key.ENTRY_NEXT) 1 else -1
                lookups.entry(by, by * ENTRY_SCROLL)
                return true
            }
            ReadMode.Key.SHORTER, ReadMode.Key.LONGER, ReadMode.Key.START_BEFORE, ReadMode.Key.START_AFTER -> {
                val word = readWords.getOrNull(readIndex) ?: return false
                val line = readTexts.getOrNull(word.text)?.presented?.line ?: return false
                // In a choice a word grows no further than the end of its answer.
                val text = line.text.substring(0, org.readers.app.reader.dict.ScanText.lookupEnd(line, word.span.first))
                val currentSpan = readResizedSpan ?: word.span
                val resized = when (key) {
                    ReadMode.Key.START_BEFORE -> WordWalk.startMoved(text, currentSpan, -1, 16)
                        // Nor does it begin in the answer before.
                        .takeIf { org.readers.app.reader.dict.ScanText.lookupEnd(line, it.first) == text.length } ?: currentSpan
                    ReadMode.Key.START_AFTER -> WordWalk.startMoved(text, currentSpan, 1, 16)
                    else -> WordWalk.resized(text, currentSpan, if (key == ReadMode.Key.LONGER) 1 else -1, 16)
                }
                if (resized != currentSpan) {
                    readResizedSpan = resized
                    scheduleReadLookup()
                    splitAfterResized(word.text, resized)
                    invalidate()
                }
                return true
            }
            ReadMode.Key.TAB_PREV -> { lookups.tab(-1); return true }
            ReadMode.Key.TAB_NEXT -> { lookups.tab(1); return true }
            ReadMode.Key.MINE_AUDIO -> { lookups.mineWord(audio = true); return true }
            ReadMode.Key.MINE_NO_AUDIO -> { lookups.mineWord(audio = false); return true }
            ReadMode.Key.TOGGLE_MORE -> { lookups.more(down = true); return true }
        }
    }

    override fun onReadScroll(dy: Int) {
        if (!secondary && ReadMode.active && lookups.isOpen) {
            lookups.scrollBy(dy)
        }
    }

    private fun selectReadWord(index: Int) {
        if (index !in readWords.indices || index == readIndex) return
        readIndex = index
        readResizedSpan = null
        scheduleReadLookup()
        invalidate()
    }

    private fun scheduleReadLookup() {
        removeCallbacks(readLookup)
        post(readLookup) // Coalesce steps in one event loop without a pointer dwell.
    }

    /** The words of [placed], text [index] on screen, from [from] on, up to [until]. On the worker. */
    private fun readWordsOf(
        index: Int, placed: PlacedText, from: Int, store: DictionaryStore, game: String,
        knownNow: (PresentedLine, org.readers.app.reader.dict.LookupResult, IntRange?) -> Miner.Known,
        ignored: Set<String>, until: Int = placed.presented.line.text.length, keepGoing: () -> Boolean
    ): List<WordWalk.Word> = store.lookup.lineWords(placed.presented.line.let { it.copy(text = it.text.substring(0, until)) }, from, game, readMetas, keepGoing).map { word ->
        val span = WordWalk.Span(word.first, word.last)
        val head = word.head
        // Not in Anki, or with the reviews threshold on, not reviewed that often.
        val known = head?.let { knownNow(placed.presented, it, span.first..span.last) }
        val notInAnki = known != null && LookedUpWord(head.expression, head.reading, 0).key !in ignored &&
            (known.answer == AnkiIndex.Answer.ABSENT || known.answer == AnkiIndex.Answer.PRESENT && known.reviewed == false)
        val rank = head?.let { org.readers.app.reader.dict.DictionaryLookup.shownRank(it.frequencies) }
        WordWalk.Word(
            index, span, placed.marks(span.first..span.last).firstOrNull(),
            WordWalk.isNew(notInAnki, rank, ReadMode.skipRank), WordWalk.isCommon(rank, ReadMode.stepSkipRank)
        )
    }

    /**
     * After the word at [span] of text [index] was resized by hand: the words after it are found
     * again from its new end, and what lies between it and the last whole word before it is
     * divided again. The others stay.
     */
    private fun splitAfterResized(index: Int, span: WordWalk.Span) {
        val build = readBuildToken
        val token = ++readSplitToken
        val placed = readTexts.getOrNull(index) ?: return
        val words = readWords
        val store = DictionaryStore.get(context)
        val game = ReaderSession.gameKey
        readWorker.execute {
            val wanted = { build == readBuildToken && token == readSplitToken }
            if (!wanted()) return@execute
            val ignored = ReaderSettings(context).ignoredWords
            val after = readWordsOf(index, placed, span.last + 1, store, game, miner.knownNow(), ignored, keepGoing = wanted)
            val kept = words.filter { it.text == index && it.span.last < span.first }
            val from = (kept.lastOrNull()?.span?.last ?: -1) + 1
            val before = if ((from until span.first).none { Character.isLetterOrDigit(placed.presented.line.text.codePointAt(it)) }) emptyList()
            else readWordsOf(index, placed, from, store, game, miner.knownNow(), ignored, span.first, wanted)
            val resized = WordWalk.Word(index, span, placed.marks(span.first..span.last).firstOrNull())
            post {
                if (!wanted() || !ReadMode.active) return@post
                // The cursor may have gone on to a word that is divided another way now.
                val held = readWords.getOrNull(readIndex) ?: return@post
                val shown = readResizedSpan ?: held.span
                readWords = words.filter { it.text < index } + kept + before + resized + after + words.filter { it.text > index }
                readIndex = if (readResizedSpan == span) readWords.indexOf(resized)
                else readWords.indexOfFirst { it.text == held.text && held.span.first in it.span.first..it.span.last }
                    .takeIf { it >= 0 } ?: readWords.indexOf(resized)
                readResizedSpan = null
                if (readWords[readIndex].span != shown) scheduleReadLookup()
                invalidate()
            }
        }
    }

    private fun rebuildReadWords(resetPosition: Boolean) {
        // The picture may have moved since the texts were last placed, as before a tap.
        screenText.refresh()
        val texts = screenText.texts.toList()
        val token = ++readBuildToken
        if (texts.isEmpty()) {
            readTexts = emptyList()
            readWords = emptyList()
            readIndex = -1
            readResizedSpan = null
            invalidate()
            return
        }
        val prevWord = if (!resetPosition) readWords.getOrNull(readIndex) else null
        val prevId = prevWord?.let { readTexts.getOrNull(it.text)?.presented?.backlogId }
        val prevOffset = prevWord?.span?.first ?: -1
        val store = DictionaryStore.get(context)
        val game = ReaderSession.gameKey
        readWorker.execute {
            if (readMetas.size > MAX_READ_METAS) readMetas.clear()
            val built = ArrayList<WordWalk.Word>()
            val knownNow = miner.knownNow()
            val ignored = ReaderSettings(context).ignoredWords
            for ((ti, placed) in texts.withIndex()) {
                built += readWordsOf(ti, placed, 0, store, game, knownNow, ignored) { token == readBuildToken }
                if (token != readBuildToken) return@execute
            }
            post {
                if (token != readBuildToken || !ReadMode.active) return@post
                readTexts = texts
                readWords = built
                readResizedSpan = null
                val kept = if (prevId != null && prevOffset >= 0) {
                    built.indexOfFirst { texts.getOrNull(it.text)?.presented?.backlogId == prevId && it.span.first == prevOffset }
                } else -1
                if (kept < 0) readLanded = true
                readIndex = if (kept >= 0) kept else WordWalk.landing(built)
                if (readIndex in built.indices && !ReadMode.choicesUp()) {
                    scheduleReadLookup()
                }
                invalidate()
            }
        }
    }

    private val readHudBg = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = 0xCC141820.toInt() }
    private val readHudText = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = 0xFFF2ECE0.toInt()
        textSize = dp(11f).toFloat()
        letterSpacing = 0.12f
        isFakeBoldText = true
    }

    private val inputLine = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; color = 0x96C4C9D1.toInt() }
    private val inputFill = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = 0xFFF4F4F2.toInt() }
    private val inputBox = RectF()

    /**
     * A small controller at (left, top), each held button filled: the shoulders and triggers along
     * its top, the d-pad and the face buttons at its sides, Select, Home and Start between them, the
     * sticks below with a dot where each leans (ReadMode.Input). Drawn in units of 132 by 74, as the
     * desktop's.
     */
    private fun drawPadInput(canvas: Canvas, left: Float, top: Float) {
        val unit = dp(1f).toFloat()
        val keys = ReadMode.Input.keys
        val tenths = ReadMode.Input.tenths
        fun held(code: Int) = code in keys
        inputLine.strokeWidth = unit
        inputBox.set(left, top, left + 132 * unit, top + 74 * unit)
        canvas.drawRoundRect(inputBox, 12 * unit, 12 * unit, readHudBg)
        fun part(x: Float, y: Float, w: Float, h: Float, on: Boolean, radius: Float) {
            inputBox.set(left + x * unit, top + y * unit, left + (x + w) * unit, top + (y + h) * unit)
            if (on) canvas.drawRoundRect(inputBox, radius * unit, radius * unit, inputFill)
            else {
                inputBox.inset(unit / 2, unit / 2)
                canvas.drawRoundRect(inputBox, radius * unit, radius * unit, inputLine)
            }
        }
        fun trigger(x: Float, code: Int, tenth: Int) {
            val amount = if (held(code)) 1f else (tenth / 10f).coerceIn(0f, 1f)
            part(x, 7f, 9f, 9f, false, 2f)
            if (amount > 0f) part(x, 7f + 9f * (1 - amount), 9f, 9f * amount, true, 2f)
        }
        trigger(10f, KeyEvent.KEYCODE_BUTTON_L2, tenths[4])
        part(22f, 9f, 24f, 7f, held(KeyEvent.KEYCODE_BUTTON_L1), 3f)
        part(86f, 9f, 24f, 7f, held(KeyEvent.KEYCODE_BUTTON_R1), 3f)
        trigger(113f, KeyEvent.KEYCODE_BUTTON_R2, tenths[5])
        part(24.5f, 25f, 7f, 8f, held(KeyEvent.KEYCODE_DPAD_UP), 1.5f)
        part(24.5f, 39f, 7f, 8f, held(KeyEvent.KEYCODE_DPAD_DOWN), 1.5f)
        part(17f, 32.5f, 8f, 7f, held(KeyEvent.KEYCODE_DPAD_LEFT), 1.5f)
        part(31f, 32.5f, 8f, 7f, held(KeyEvent.KEYCODE_DPAD_RIGHT), 1.5f)
        // The face buttons by place: A the bottom, B the right, X the left, Y the top.
        part(99.5f, 39.5f, 9f, 9f, held(KeyEvent.KEYCODE_BUTTON_A), 4.5f)
        part(107.5f, 31.5f, 9f, 9f, held(KeyEvent.KEYCODE_BUTTON_B), 4.5f)
        part(91.5f, 31.5f, 9f, 9f, held(KeyEvent.KEYCODE_BUTTON_X), 4.5f)
        part(99.5f, 23.5f, 9f, 9f, held(KeyEvent.KEYCODE_BUTTON_Y), 4.5f)
        part(51f, 31f, 9f, 5f, held(KeyEvent.KEYCODE_BUTTON_SELECT), 2.5f)
        part(62f, 29f, 8f, 8f, held(KeyEvent.KEYCODE_BUTTON_MODE), 4f)
        part(72f, 31f, 9f, 5f, held(KeyEvent.KEYCODE_BUTTON_START), 2.5f)
        fun stick(cx: Float, cy: Float, x: Int, y: Int, code: Int) {
            part(cx - 9, cy - 9, 18f, 18f, held(code), 9f)
            val dotX = left + (cx + x / 10f * 5.5f) * unit
            val dotY = top + (cy + y / 10f * 5.5f) * unit
            canvas.drawCircle(dotX, dotY, 3 * unit, if (held(code)) readHudBg else inputFill)
        }
        stick(48f, 57f, tenths[0], tenths[1], KeyEvent.KEYCODE_BUTTON_THUMBL)
        stick(84f, 57f, tenths[2], tenths[3], KeyEvent.KEYCODE_BUTTON_THUMBR)
    }

    private fun drawReadMode(canvas: Canvas) {
        val choices = ReadMode.choicesUp()
        // Highlight the currently focused word.
        if (!choices) {
            val word = readWords.getOrNull(readIndex)
            val placed = word?.let { readTexts.getOrNull(it.text) }
            if (word != null && placed != null) {
                val span = readResizedSpan ?: word.span
                val marks = placed.marks(span.first..span.last)
                val edge = dp(1.5f).toFloat().coerceAtLeast(1f)
                val line = dp(2.5f).toFloat()
                val pad = dp(2f).toFloat()
                val corner = dp(4f).toFloat()
                cursorPaint.style = Paint.Style.STROKE
                for (rect in marks) {
                    for (pass in 0..1) {
                        cursorPaint.color = if (pass == 0) ReaderStyle.CURSOR_EDGE else ReaderStyle.CURSOR
                        cursorPaint.strokeWidth = if (pass == 0) line + 2 * edge else line
                        canvas.drawRoundRect(
                            rect.left - pad, rect.top - pad, rect.right + pad, rect.bottom + pad,
                            corner, corner, cursorPaint,
                        )
                    }
                }
            }
        }
        // Top-left status badge.
        if (ReadMode.showMark) {
            val label = if (choices) "GAME · CHOICE" else if (ReadMode.inPopup) "LOOKUP MODE · POPUP" else "LOOKUP MODE"
            val tw = readHudText.measureText(label)
            val padX = dp(10f).toFloat()
            val padY = dp(6f).toFloat()
            val fm = readHudText.fontMetrics
            val boxH = (fm.descent - fm.ascent) + padY * 2
            val left = dp(12f).toFloat()
            val top = dp(12f).toFloat()
            canvas.drawRoundRect(left, top, left + tw + padX * 2, top + boxH, dp(4f).toFloat(), dp(4f).toFloat(), readHudBg)
            canvas.drawText(label, left + padX, top + padY - fm.ascent, readHudText)
        }
        if (ReadMode.showInput) {
            val fm = readHudText.fontMetrics
            val markBottom = dp(12f) + (fm.descent - fm.ascent) + dp(6f) * 2
            drawPadInput(canvas, dp(12f).toFloat(), if (ReadMode.showMark) markBottom + dp(6f) else dp(12f).toFloat())
        }
        // Bottom controller hints.
        if (ReadMode.showHints && !choices) {
            val names = PadNames.overGame(context)
            val close = names.at(PadNames.placeOf("south"))
            // The button that steps into the popup and out: R3, or L3 where R3 turns lookup mode on.
            val into = if (ReadMode.intoPopupButton == android.view.KeyEvent.KEYCODE_BUTTON_THUMBL) names.l3 else names.r3
            val hint = if (ReadMode.inPopup) "D-PAD ENTRY  ·  ${names.l1}/${names.r1} TAB  ·  $into BACK TO TEXT  ·  $close CLOSE"
            else "D-PAD WORD  ·  ${names.l1}/${names.r1} NEXT NEW WORD  ·  ${names.l2}/${names.r2} TAB  ·  STICKS RESIZE/SCROLL  ·  $into POPUP"
            val tw = readHudText.measureText(hint)
            val padX = dp(12f).toFloat()
            val padY = dp(6f).toFloat()
            val fm = readHudText.fontMetrics
            val boxH = (fm.descent - fm.ascent) + padY * 2
            val left = ((width - (tw + padX * 2)) / 2f).coerceAtLeast(dp(8f).toFloat())
            val top = height - boxH - dp(10f).toFloat()
            canvas.drawRoundRect(left, top, (left + tw + padX * 2).coerceAtMost(width - dp(8f).toFloat()), top + boxH, dp(4f).toFloat(), dp(4f).toFloat(), readHudBg)
            canvas.drawText(hint, left + padX, top + padY - fm.ascent, readHudText)
        }
    }

    // ---- Cards ----

    private var mining = false

    private fun mineSentence(@Suppress("UNUSED_PARAMETER") source: View) {
        val presented = shown ?: return
        if (mining) return // one card per press, also when a button is held or bounces
        mining = true
        miner.mine(presented, null, null, lookups.audioQuestion) { outcome ->
            mining = false
            LookupLayer.report(context, outcome) { message -> host.offerAnkiSetup(message) }
        }
    }

    // ---- Menu ----

    private fun copyLine() {
        val line = shown?.line ?: return
        ReaderSession.copyToClipboard(line.text)
        Toast.makeText(context, R.string.reader_line_copied, Toast.LENGTH_SHORT).show()
    }

    /**
     * The panel's own menu (its ⋮): what is about the panel alone. The rest (statistics, the
     * stats, dictionaries, Anki, this game's card audio) is in the menus over the game.
     */
    /** The list of the line's actions over the game, while it is open. */
    private var panelMenu: LinearLayout? = null

    /**
     * The actions of the line over the game, behind its one key: a list drawn in this layer next
     * to the key (a window of its own would not be placed inside the screen over another app).
     * The key again, a pick, or the panel going away closes it.
     */
    private fun showPanelMenu(anchor: View) {
        if (closePanelMenu()) return
        val mono = ReaderFaces.mono(context) ?: Typeface.MONOSPACE
        val list = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            isClickable = true
            setPadding(0, dp(6f), 0, dp(6f))
            background = GradientDrawable().apply {
                setColor(ReaderStyle.PANEL_BACKGROUND)
                setStroke(dp(1f), ReaderStyle.OUTLINE)
                cornerRadius = dp(8f).toFloat()
            }
        }
        fun item(label: Int, last: Boolean = false, action: () -> Unit) {
            if (last) list.addView(View(context).apply { setBackgroundColor(ReaderStyle.OUTLINE) },
                LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, dp(1f)).apply { setMargins(dp(18f), dp(6f), dp(18f), dp(6f)) })
            list.addView(TextView(context).apply {
                text = context.getString(label).uppercase()
                typeface = mono
                letterSpacing = .14f
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
                setTextColor(if (last) ReaderStyle.TEXT_DIM else ReaderStyle.TEXT)
                setPadding(dp(18f), dp(11f), dp(18f), dp(11f))
                setOnClickListener {
                    closePanelMenu()
                    action()
                }
            }, LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
        }
        item(R.string.reader_backlog) { host.openBacklog() }
        item(R.string.reader_hide_panel) { setUserHidden(true) }
        item(R.string.reader_advance) { ReaderSession.pressAdvance() }
        item(R.string.reader_copy_line) { copyLine() }
        item(R.string.reader_panel_settings, last = true) { host.openPanelSettings() }
        // As wide as its longest entry; placed once laid out, above the key (below it at the top).
        list.measure(MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED), MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED))
        list.visibility = INVISIBLE
        addView(list, LayoutParams(list.measuredWidth, LayoutParams.WRAP_CONTENT, Gravity.TOP or Gravity.START))
        panelMenu = list
        list.post {
            if (panelMenu !== list) return@post
            val key = LookupLayer.areaOf(anchor, this)
            val gap = dp(8f)
            val above = key.top - gap - list.height
            val top = if (above >= 0) above else key.bottom + gap
            list.x = (key.right - list.width).coerceIn(0f, maxOf(0f, (width - list.width).toFloat()))
            list.y = top.coerceIn(0f, maxOf(0f, (height - list.height).toFloat()))
            list.visibility = VISIBLE
        }
    }

    /** Closes the list of the line's actions; true when it was open. */
    private fun closePanelMenu(): Boolean {
        val list = panelMenu ?: return false
        panelMenu = null
        removeView(list)
        return true
    }

    private fun showMenu(anchor: View) {
        val said = listOf<Pair<Int, () -> Unit>>(
            R.string.reader_copy_line to { copyLine() },
            R.string.reader_panel_hide to { settings.preferences.edit().putBoolean(ReaderSettings.KEY_PANEL_ENABLED, false).apply() },
            R.string.reader_panel_settings to { host.openPanelSettings() },
        )
        val activity = runCatching { SheetBuilder.activityOf(context) }.getOrNull()
        if (activity != null) {
            val sheet = ReaderSheet(activity, context.getString(R.string.reader_section_text_panel))
            for ((name, act) in said) sheet.row(context.getString(name)) { act() }
            sheet.show()
            return
        }
        // On a second display the panel's window is no activity's: a menu at the button.
        val menu = PopupMenu(context, anchor)
        for ((name, act) in said) menu.menu.add(name).setOnMenuItemClickListener { act(); true }
        menu.show()
    }

    private fun dp(value: Float): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics).toInt()

    private companion object {
        /** Spellings kept while Lookup mode is on, a few megabytes. */
        private const val MAX_READ_METAS = 6000
        /** How far a push of the left stick scrolls a popup whose page has no entries to go between. */
        private const val ENTRY_SCROLL = 104

        /** How much larger a line read from the picture is drawn on a second display. */
        private const val FROM_PICTURE_SCALE = 1.4f

        /** At least this much of the second display may be the line's panel (applySizes). */
        private const val SECOND_PANEL_PERCENT = 55

        /** How long a line may take to be placed in the game's picture before the panel shows
         * it instead. The game reports the place within a frame or two of the text. */
        const val PLACEMENT_GRACE_MS = 400L

        /** A touch on the trackpad that ends sooner than this without moving is a click. */
        const val TAP_MS = 300L
        /** How long a click holds the game mouse's button: several frames at 60 a second. */
        const val MOUSE_PRESS_MS = 100L

        /** "No line": the cursor was put in the middle of the screen, there being no text. */
        const val NO_LINE = -1L

        /** How long the second display says how the cursor is called up, and how fast it goes. */
        /** How long a cursor that is there all the time stays in the picture once left alone. */
        const val CURSOR_IDLE_MS = 4000L

        const val PAD_HINT_MS = 6000L
        const val PAD_HINT_FADE_MS = 800L
    }

    /** A ScrollView that grows with its content up to [maxHeight]. */
    private class MaxHeightScrollView(context: Context) : ScrollView(context) {
        var maxHeight: Int = Int.MAX_VALUE
            set(value) {
                if (field != value) {
                    field = value
                    requestLayout()
                }
            }

        override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
            super.onMeasure(
                widthMeasureSpec,
                MeasureSpec.makeMeasureSpec(maxHeight.coerceAtMost(1 shl 29), MeasureSpec.AT_MOST)
            )
        }
    }
}

/** The session line's face and the popup's colours for it, worked out once a process (ReaderOverlay.showSession). */
private object SessionFace {
    private var tried = false
    private var face: Typeface? = null
    var theme: String? = null
    var colours: StatsLineView.Colours? = null

    fun of(context: android.content.Context): Typeface? {
        if (!tried) {
            tried = true
            face = runCatching { Typeface.createFromAsset(context.assets, "front/fonts/Michroma-Regular.ttf") }.getOrNull()
        }
        return face
    }
}
