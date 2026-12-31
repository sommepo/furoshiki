// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.annotation.SuppressLint
import android.content.Context
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.widget.FrameLayout
import android.widget.Toast
import java.io.File
import java.util.IdentityHashMap
import java.util.concurrent.Executors
import org.readers.app.R
import org.readers.app.reader.PresentedLine
import org.readers.app.reader.ReaderLog
import org.readers.app.reader.ReaderSession
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.anki.AnkiIndex
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.dict.LookupResult
import org.readers.app.reader.mining.ClipPlayer
import org.readers.app.reader.anki.CardBuilder
import org.readers.app.reader.mining.Miner
import org.readers.app.reader.screen.Area

/**
 * Dictionary lookups over some text: runs the lookup for a tapped character, shows the popup
 * beside the text, marks the matched word and makes cards from the results.
 *
 * It fills its parent. While the popup is closed nothing here takes touches; while it is open a
 * transparent scrim catches taps outside the popup, so closing never clicks what lies beneath.
 *
 * It also puts the question a card may have before it is made (does it get its line's audio?),
 * for the cards made from the popup and for those made elsewhere on the same screen.
 */
@SuppressLint("ViewConstructor")
class LookupLayer(
    context: Context,
    /**
     * Shows why a card could not be made with a way to open Anki setup (a game's screen: ReaderHost);
     * true when it did. Without one, or when it says false, the message is a toast.
     */
    private val onAnkiSetup: ((String) -> Boolean)? = null,
    private val onOpenDictionaries: () -> Unit,
) : FrameLayout(context) {

    /** What shows the text a lookup was made in, and can mark the word that was found. */
    interface Target {
        fun setHighlight(range: IntRange?)
    }

    /**
     * Where the popup belongs, in this layer's coordinates: above or below [keepClear] (the
     * text the word is in, which the popup must not cover), starting near [nearX] (the word).
     */
    class Anchor(val keepClear: Area, val nearX: Float)

    /** The line and position the open popup belongs to. Cards are made from these even when the
     * game has moved on since. */
    private class Pinned(
        val presented: PresentedLine,
        val offset: Int,
        val target: Target,
        val word: LookupResult,
        /** How long the game's own word is, where the popup shows a word looked up inside it. */
        val rootLength: Int = -1,
        /** What was looked up where the settings' rules changed the line's text (ScanText). */
        val replaced: org.readers.app.reader.dict.ScanText.Replaced? = null,
        /** How much of the line the lookup was to take at most: a step back to it takes no more. */
        val maxLength: Int = Int.MAX_VALUE
    ) {
        /** How much of the line a match of [length] characters stands for. */
        fun lineLength(length: Int): Int = replaced?.sourceLength(length) ?: length

        /** Its word was counted as looked up ([countLookup]). */
        var counted = false
    }

    /** The result whose plus asked about a card's audio: its question comes up over it. */
    private var askingResult: LookupResult? = null


    /** A popup up this long counts its word as looked up. */
    private val countLater = Runnable { countLookup() }

    /**
     * A view beneath this layer that keeps taking touches while the popup is open: the text the
     * popup belongs to, so another word can be looked up with one tap.
     */
    var passThrough: View? = null

    /** The same for places that are not a view: the game's own text boxes. */
    var passThroughAt: ((x: Float, y: Float) -> Boolean)? = null

    /** Called when the popup goes away, however that came about. */
    var onClosed: (() -> Unit)? = null

    @SuppressLint("ClickableViewAccessibility")
    private val scrim = object : View(context) {
        override fun onTouchEvent(event: MotionEvent): Boolean {
            val through = passThrough
            if (through != null && through.visibility == VISIBLE &&
                event.x >= through.left && event.x < through.right &&
                event.y >= through.top && event.y < through.bottom
            ) {
                return false
            }
            if (passThroughAt?.invoke(event.x, event.y) == true) return false
            if (event.actionMasked == MotionEvent.ACTION_UP) close()
            return true
        }
    }
    private val popup = LookupPopupView(context)
    private val miner = Miner(context)
    private val settings = ReaderSettings(context)
    private var pinned: Pinned? = null

    /** The word the open popup is about: its line and where in the line it is. */
    private var wordLine: PresentedLine? = null
    private var wordRange: IntRange = IntRange.EMPTY

    /**
     * Asked when the popup's time is up: true keeps it open for another while (the cursor is
     * resting on it or on its word).
     */
    var holdOpen: (() -> Boolean)? = null

    /**
     * The popup may take all the room beside its anchor, not the share of the screen the settings
     * give it: for a layer that is a pane of its own (Furochibi's 辞書), not laid over the text.
     */
    var fillRoom = false

    /**
     * Whether a name of the running game is drawn as its card (picture, full name, part) in the
     * popup. Off in an app that shows who a name is in a place of its own (Furochibi's pane),
     * where the popup then keeps the card's words as plain lines.
     */
    var nameCards = true

    /**
     * The game whose names dictionaries the lookups use, for an app with no game session of its
     * own (Furochibi: the title of the line looked up). Null: the running game's.
     */
    var game: (() -> String)? = null

    /** The popup goes away by itself when it has been left alone for the time in the settings. */
    private val autoHide = Runnable {
        if (!isOpen) return@Runnable
        val held = holdOpen?.invoke() == true
        if (held) cursorInside = true
        if (isAsking || held) keepOpen() else close()
    }

    /** The cursor left the word and the popup and did not come back in time. */
    private val exitHide = Runnable {
        exitPending = false
        if (isOpen && !isAsking) close()
    }
    private var exitPending = false
    private var cursorInside = false

    /** Somebody is using the popup: its time starts over. */
    fun keepOpen() {
        removeCallbacks(autoHide)
        val seconds = settings.popupAutoHideSeconds
        if (isOpen && seconds > 0) postDelayed(autoHide, seconds * 1000L)
    }

    /** True when the open popup is about the character at [offset] of [presented]. */
    fun isAbout(presented: PresentedLine, offset: Int): Boolean =
        isOpen && wordLine?.backlogId == presented.backlogId && offset in wordRange

    /**
     * The cursor moved. [inside]: it is on the popup or on the popup's word. Outside, the
     * popup goes away after a moment (long enough to cross from the word to the popup) when
     * the settings say so.
     */
    fun cursorMoved(inside: Boolean) {
        if (!isOpen) return
        if (inside) {
            cursorInside = true
            removeCallbacks(exitHide)
            exitPending = false
            keepOpen()
            return
        }
        if (cursorInside) {
            // Just left: its time counts from now, not from when it was last renewed.
            cursorInside = false
            keepOpen()
        }
        if (settings.popupHideOnCursorExit && !exitPending && !isAsking) {
            exitPending = true
            postDelayed(exitHide, EXIT_GRACE_MS)
        }
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        // A finger on the popup (reading on, scrolling) is somebody using it.
        if (isOpen && popupContains(event.x, event.y)) keepOpen()
        // A finger is the input now: the popup shows no controller's buttons.
        if (event.actionMasked == MotionEvent.ACTION_DOWN && event.getToolType(0) == MotionEvent.TOOL_TYPE_FINGER) {
            PopupKeys.inputFrom(pad = false)
        }
        return super.dispatchTouchEvent(event)
    }

    /** Counts what the popup has shown: answers about an earlier content are dropped. */
    private var token = 0

    /**
     * Counts lookups: only the latest one's result is shown, and one that is no longer the
     * latest when its turn on the worker comes is not made (read there).
     */
    @Volatile
    private var asked = 0
    private var anchor: Anchor? = null

    /** The notes Anki has for the words of the open popup, as far as it has answered. */
    private val notes = IdentityHashMap<LookupResult, List<Long>>()

    /**
     * The words whose cards are on their way to Anki ([wordKey]), shown as in the deck meanwhile;
     * true once their note was asked for, which then opens as soon as Anki has it.
     */
    private val sending = HashMap<String, Boolean>()

    private fun wordKey(result: LookupResult) = result.expression + "\u0000" + result.reading

    /** A card that waits to hear whether it gets its line's audio. */
    private class Asked(val clip: File, val answer: (keep: Boolean?) -> Unit)

    /** The cards that wait, the one the question is shown for first. */
    private val asking = ArrayDeque<Asked>()
    private val player = ClipPlayer()
    private val prompt = AudioPromptView(context)

    /** While the question is up, a tap beside it calls the card off and reaches nothing else. */
    @SuppressLint("ClickableViewAccessibility")
    private val promptScrim = object : View(context) {
        override fun onTouchEvent(event: MotionEvent): Boolean {
            if (event.actionMasked == MotionEvent.ACTION_UP) answer(null)
            return true
        }
    }

    /** The question for a word's card: it comes up over that word's plus. */
    private fun wordQuestion(result: LookupResult) = Miner.AudioQuestion { clip, answer ->
        askingWord = true
        askingResult = result
        audioQuestion.ask(clip, answer)
        askingWord = false
    }
    private var askingWord = false

    /** The question stands in the popup page (not in its own view). */
    private var askingOnPage = false

    /**
     * For cards made on this screen: asks here whether a card gets its line's audio. A card of
     * the whole line has no plus to stand over.
     */
    val audioQuestion = Miner.AudioQuestion { clip, answer ->
        if (!askingWord) askingResult = null
        asking.addLast(Asked(clip, answer))
        if (asking.size == 1) showQuestion()
    }

    /** True while a card's question about its audio is up. */
    val isAsking: Boolean get() = asking.isNotEmpty()

    val isOpen: Boolean get() = popup.visibility == VISIBLE

    /**
     * Whether the popup has the controller while it is open ([PopupKeys]). False for one opened by
     * touch on a second display: the buttons stay with the game on the first.
     */
    var takesPad = true

    /** [takesPad], or Lookup mode went into the popup. */
    val hasPad: Boolean get() = takesPad || org.readers.app.reader.cursor.ReadMode.inPopup

    /** True where the open popup is, in this layer's coordinates. */
    fun popupContains(x: Float, y: Float): Boolean =
        isOpen && x >= popup.left && x < popup.right && y >= popup.top && y < popup.bottom

    /** The open popup's place in this layer, or null while none is open. */
    fun popupArea(): Area? =
        if (isOpen) Area(popup.left.toFloat(), popup.top.toFloat(), popup.right.toFloat(), popup.bottom.toFloat()) else null

    /** The row of the word the open popup is about, in this layer, or null while none is open. */
    val wordRow: Area? get() = if (isOpen) anchor?.keepClear else null

    init {
        PopupKeys.add(this) // a controller works the popup while it is open
        layoutParams = LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT)
        scrim.visibility = GONE
        addView(scrim, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))

        popup.visibility = GONE
        popup.onOpenDictionaries = {
            close()
            onOpenDictionaries()
        }
        popup.onAdd = { result, audio, chosen -> mine(result, audio, chosen) }
        popup.onLayoutChanged = { if (isOpen) position() }
        popup.onShowNotes = { result -> showNotes(result) }
        // What a box offers can change after the popup was placed, and its size with it.
        popup.addOnLayoutChangeListener { _, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom ->
            if (isOpen && (right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop)) {
                post { if (isOpen) position() }
            }
        }
        addView(popup, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))

        promptScrim.visibility = GONE
        addView(promptScrim, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
        prompt.visibility = GONE
        prompt.onListen = { listen() }
        prompt.onKeep = { answer(true) }
        prompt.onDrop = { answer(false) }
        // The same question in the popup page, where it draws the popup.
        popup.onListen = { listen() }
        popup.onSay = { index, result -> say(index, result) }
        popup.onLookInside = { text, whole -> lookInside(text, whole) }
        popup.onBack = { to -> back(to) }
        popup.onKeep = { answer(true) }
        popup.onDrop = { answer(false) }
        popup.onCopy = { copy(it) }
        popup.onOpenAddress = { openAddress(it) }
        addView(prompt, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))
    }

    override fun onDetachedFromWindow() {
        // Nobody is left to answer: the cards that wait are not made.
        while (asking.isNotEmpty()) answer(null)
        removeCallbacks(autoHide)
        removeCallbacks(exitHide)
        super.onDetachedFromWindow()
    }

    /**
     * The popup is on a display that shows no game: there is no picture to leave in sight, so it
     * may be taller than the setting for the one over the game says, nothing shows through it, and its
     * card buttons are as big as a thumb wants them.
     */
    var ownDisplay = false
        set(value) {
            field = value
            popup.thumbs = value
        }

    /**
     * Puts the popup beside its anchor: above the text if it fits there, else below, else on
     * the side with more room and only as tall as that room. It is as wide as it may be for words
     * found, and only as tall as its content.
     */
    private fun position() {
        val anchor = anchor ?: return
        if (width == 0 || height == 0) return
        val margin = dp(6f)
        // As wide as set, else the page's default (wider than the classic popup's: a dictionary's
        // own layout wants room), never wider than the screen.
        val most = settings.popupWidth.takeIf { it > 0 }?.toFloat() ?: if (popup.isPage) PAGE_WIDTH_DP else MAX_WIDTH_DP
        val widest = (width - 2 * margin).coerceAtMost(dp(most)).coerceAtLeast(dp(120f))
        val above = (anchor.keepClear.top - 2 * margin).toInt()
        val below = (height - anchor.keepClear.bottom - 2 * margin).toInt()
        fun measure(tallest: Int) {
            popup.maxWidth = widest
            popup.maxHeight = tallest.coerceAtLeast(dp(56f))
            popup.measure(
                MeasureSpec.makeMeasureSpec(widest, MeasureSpec.AT_MOST),
                MeasureSpec.makeMeasureSpec(popup.maxHeight, MeasureSpec.AT_MOST)
            )
        }
        // As tall as the entry in hand (the default), else as the content up to the height set;
        // never so short that the definition's first lines are out of sight.
        val toEntry = settings.popupFitEntry && popup.isPage
        popup.fitEntry = toEntry && !fillRoom
        val share = maxOf(if (ownDisplay) OWN_DISPLAY_PERCENT else 0, if (toEntry) ReaderSettings.POPUP_FIT_LIMIT_PERCENT else settings.popupHeightPercent)
        measure(if (fillRoom) maxOf(above, below) else minOf(maxOf(height * share / 100, popup.needHeight), maxOf(above, below)))
        val goesAbove = popup.measuredHeight <= above || above >= below
        popup.anchorAbove = goesAbove
        val room = if (goesAbove) above else below
        if (popup.measuredHeight > room) measure(room)

        val params = popup.layoutParams as LayoutParams
        val newGravity = Gravity.TOP or Gravity.START
        val newLeft = (anchor.nearX.toInt() - dp(10f))
            .coerceIn(margin, maxOf(margin, width - margin - popup.measuredWidth))
        val newTop = if (goesAbove) {
            (anchor.keepClear.top.toInt() - margin - popup.measuredHeight).coerceAtLeast(margin)
        } else {
            (anchor.keepClear.bottom.toInt() + margin).coerceAtMost(maxOf(margin, height - margin - popup.measuredHeight))
        }
        if (params.gravity != newGravity || params.width != LayoutParams.WRAP_CONTENT ||
            params.height != LayoutParams.WRAP_CONTENT || params.leftMargin != newLeft ||
            params.topMargin != newTop || params.rightMargin != 0 || params.bottomMargin != 0
        ) {
            params.gravity = newGravity
            params.width = LayoutParams.WRAP_CONTENT
            params.height = LayoutParams.WRAP_CONTENT
            params.leftMargin = newLeft
            params.topMargin = newTop
            params.rightMargin = 0
            params.bottomMargin = 0
            popup.layoutParams = params
        }
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        post {
            position()
            placeQuestion()
        }
    }

    // ---- The question about a card's audio ----

    private fun showQuestion() {
        // A word's card asked from a popup the page draws: the question in the popup, in its
        // look, in the place of that word's buttons.
        askingOnPage = askingResult?.takeIf { isOpen }?.let { popup.askOnPage(it) } == true
        if (askingOnPage) return
        prompt.prepare(settings.popupScale)
        promptScrim.visibility = VISIBLE
        prompt.visibility = VISIBLE
        placeQuestion()
    }

    /**
     * Beside the popup the card was asked from, on the side away from the text the popup
     * belongs to, with its right edge at the popup's; over the popup's own edge where there is
     * no room beside it. In the middle when there is no popup.
     */
    private fun placeQuestion() {
        if (prompt.visibility != VISIBLE || width == 0 || height == 0) return
        val margin = dp(6f)
        prompt.measure(
            MeasureSpec.makeMeasureSpec((width - 2 * margin).coerceAtLeast(0), MeasureSpec.AT_MOST),
            MeasureSpec.makeMeasureSpec((height - 2 * margin).coerceAtLeast(0), MeasureSpec.AT_MOST)
        )
        val wide = prompt.measuredWidth
        val tall = prompt.measuredHeight
        var left = (width - wide) / 2
        var top = (height - tall) / 2
        val text = anchor?.keepClear
        val plus = askingResult?.takeIf { isOpen }?.let { popup.addBoxOf(it) }
        if (plus != null) {
            // Over the plus that asked for the card, on the popup itself: no gap to cross,
            // nothing of the game's text on the way.
            left = popup.left + plus.left - prompt.paddingLeft
            top = popup.top + plus.centerY() - tall / 2
        } else if (isOpen && popup.width > 0) {
            left = popup.right - wide
            top = if (text == null || popup.top < text.top) {
                (popup.top - margin - tall).takeIf { it >= margin } ?: popup.top
            } else {
                (popup.bottom + margin).takeIf { it + tall <= height - margin } ?: (popup.bottom - tall)
            }
        }
        val params = prompt.layoutParams as LayoutParams
        params.gravity = Gravity.TOP or Gravity.START
        params.leftMargin = left.coerceIn(margin, maxOf(margin, width - margin - wide))
        params.topMargin = top.coerceIn(margin, maxOf(margin, height - margin - tall))
        params.rightMargin = 0
        params.bottomMargin = 0
        prompt.layoutParams = params
    }

    /** Plays the clip the question is about, or stops it. */
    private fun listen() {
        val asked = asking.firstOrNull() ?: return
        val playing = { on: Boolean ->
            prompt.setPlaying(on)
            if (askingOnPage) popup.askPlaying(on)
        }
        if (player.isPlaying) {
            player.stop()
            playing(false)
        } else {
            playing(true)
            player.play(asked.clip) { playing(false) }
        }
    }

    /** Answers the question that is up: with the audio, without it, or (null) no card. */
    private fun answer(keep: Boolean?) {
        val asked = asking.removeFirstOrNull() ?: return
        player.stop()
        if (askingOnPage) {
            askingOnPage = false
            popup.askDone()
        }
        if (asking.isEmpty()) {
            prompt.visibility = GONE
            promptScrim.visibility = GONE
        } else {
            showQuestion()
        }
        asked.answer(keep)
    }

    // ---- Lookups ----

    /**
     * Looks up the word starting at [offset] of [presented]'s text, shown in [target], and
     * shows what was found at [beside]. A [quiet] lookup that finds no word opens nothing, and
     * closes a popup that is open (the cursor went from its word to something else): for
     * lookups nobody asked for by hand, such as under a cursor passing over punctuation.
     */
    fun lookup(target: Target, presented: PresentedLine, offset: Int, beside: Anchor, quiet: Boolean = false, maxLength: Int = Int.MAX_VALUE,
               countAfter: Long = COUNT_AFTER_MS) {
        look(target, presented, offset, beside, quiet, null, 0, maxLength = maxLength, countAfter = countAfter)
    }

    /** Fetches the word's recording away from the lookups' thread, and hands it to the popup's page to play. */
    private fun say(index: Int, result: LookupResult) {
        val request = token
        val sources = org.readers.app.reader.mining.WordAudio.sourcesOf(settings.wordAudioSources, settings.wordAudioLocal)
        val cache = java.io.File(context.cacheDir, "word-audio")
        voices.execute {
            val bytes = runCatching {
                org.readers.app.reader.mining.WordAudio.recording(result.expression, result.reading, sources, cache)
            }.getOrNull()
            val address = bytes?.let {
                "data:" + org.readers.app.reader.mining.WordAudio.typeOf(it) + ";base64," +
                    android.util.Base64.encodeToString(it, android.util.Base64.NO_WRAP)
            }.orEmpty()
            post { if (request == token) popup.said(index, address) }
        }
    }

    /** A word looked up inside the popup: what was looked up to show it (null: the game's line). */
    private class Step(val word: String, val text: String?, val whole: Boolean = false)

    /** The words that led to the one in the popup, the game's own first. */
    private val trail = ArrayList<Step>()
    private var scanRulesText = ""
    private var scanRules: List<org.readers.app.reader.dict.ScanText.Rule> = emptyList()
    private var insideText: String? = null
    private var insideWhole = false
    private var shownWord = ""

    /** Looks up [text], tapped in a meaning, in the open popup; the popup can go back. */
    private fun lookInside(text: String, whole: Boolean = false) {
        val pin = pinned ?: return
        val beside = anchor ?: return
        countLookup() // the word whose meaning it was found in
        look(pin.target, pin.presented, pin.offset, beside, false, text, 1, whole = whole, maxLength = pin.maxLength)
    }

    /** Back to the word at [to] of the trail, or to the one before (-1). */
    private fun back(to: Int) {
        val pin = pinned ?: return
        val beside = anchor ?: return
        val index = if (to in trail.indices) to else trail.lastIndex
        if (index < 0) return
        val step = trail[index]
        look(pin.target, pin.presented, pin.offset, beside, false, step.text, -1, whole = step.whole, backTo = index,
            maxLength = pin.maxLength)
    }

    /**
     * [inside]: text from a meaning in the open popup, looked up in place of the line's. [step]: 1
     * for a new word inside the popup (the word shown now joins the trail), -1 for a step back,
     * 0 for a lookup in the game's text.
     */
    private fun look(target: Target, presented: PresentedLine, offset: Int, beside: Anchor, quiet: Boolean,
                     inside: String?, step: Int, whole: Boolean = false, backTo: Int = -1, maxLength: Int = Int.MAX_VALUE,
                     countAfter: Long = COUNT_AFTER_MS) {
        val text = presented.line.text
        if (offset !in text.indices) return
        val forward = step > 0
        val root = if (step != 0) pinned else null
        // The cursor on its way to the question about a card's audio looks nothing up.
        if (quiet && (prompt.visibility == VISIBLE || askingOnPage)) return
        ReaderSession.noteInteraction()
        val request = ++asked
        // The settings' text replacements change what is looked up, never the line (ScanText).
        val rulesText = settings.scanReplacements
        if (rulesText != scanRulesText) {
            scanRulesText = rulesText
            scanRules = org.readers.app.reader.dict.ScanText.parse(rulesText)
        }
        // A word wrapped onto the next row is found whole, and a lookup in a choice stops at the
        // end of its answer (ScanText.forLookup).
        val replaced = if (inside == null) {
            org.readers.app.reader.dict.ScanText.forLookup(presented.line, offset, scanRules, maxLength)
        } else null
        val rest = when {
            inside != null && scanRules.isNotEmpty() -> org.readers.app.reader.dict.ScanText.apply(inside, scanRules).text
            inside != null -> inside
            else -> replaced?.text.orEmpty()
        }
        val store = DictionaryStore.get(context)
        val lookups = settings.popupLookups
        val database = ReaderSession.database(context)
        // The running game's names dictionaries are used, and first (DictionaryLookup.lookup).
        val game = this.game?.invoke() ?: ReaderSession.gameKey
        val kinds = settings.dictionaryKinds
        val asked_at = android.os.SystemClock.elapsedRealtime()
        worker.execute {
            // The cursor has gone on to another word since.
            if (request != asked) return@execute
            val hasDictionaries = store.database.hasEnabledDictionaries()
            // Installed but every one switched off: another thing to say than that there is none.
            val allOff = !hasDictionaries && store.database.dictionaries().isNotEmpty()
            // The first headwords' definitions before the popup shows, the rest just after.
            val rawResults = when {
                !hasDictionaries -> emptyList()
                replaced != null -> store.lookup.lookupInLine(presented.line, offset, replaced, maxLength, game = game, readFirst = READ_FIRST)
                else -> store.lookup.lookup(rest, game = game, readFirst = READ_FIRST)
            }
            val results = if (inside != null && whole) {
                org.readers.app.reader.dict.DictionaryLookup.filterWholeMatch(rawResults, rest)
            } else rawResults
            val history = if (lookups == "off") emptyList() else results.map { database.lookups(it.expression, it.reading) }
            val found_at = android.os.SystemClock.elapsedRealtime()
            // The page's model made here too, not on the main thread.
            val prepared = if (results.isNotEmpty() && request == asked) runCatching {
                popup.prepare(results, history, lookups == "where", kinds)
            }.getOrNull() else null
            post {
                val handed_at = android.os.SystemClock.elapsedRealtime()
                // Log lookup and model-preparation timings for performance diagnostics.
                ReaderLog.info("[Reader] lookup: ${results.size} results in ${found_at - asked_at} ms, " +
                    "model ready and on the main thread after ${handed_at - asked_at} ms")
                if (request != asked) return@post
                // Nothing under a tap inside a meaning or a failed back step: keep popup and trail intact.
                if (root != null && results.isEmpty()) return@post
                if (root != null && pinned !== root) return@post
                if (root == null) trail.clear()
                else if (forward) trail.add(Step(shownWord, insideText, insideWhole))
                else if (backTo in 0..trail.size) while (trail.size > backTo) trail.removeAt(trail.lastIndex)
                insideText = inside
                insideWhole = whole
                popup.trail = trail.map { it.word }
                popup.here = results.firstOrNull()?.expression.orEmpty()
                shownWord = popup.here
                if (quiet && hasDictionaries && results.isEmpty()) {
                    // No word here: the popup about the word the cursor came from goes.
                    close()
                    return@post
                }
                val shown = ++token
                anchor = beside
                if (root == null) {
                    pinned?.target?.setHighlight(null)
                    wordLine = presented
                    wordRange = offset..offset
                }
                pinned = null
                notes.clear()
                popup.textScale = settings.popupScale
                popup.theme = settings.popupTheme
                popup.userCss = settings.popupCss
                popup.dictionaryKinds = settings.dictionaryKinds
                popup.dictionaryCss = settings.dictionaryCss.let { css -> css.keys().asSequence().associateWith { css.optString(it) } }
                // Marked with the controller's buttons only while a controller is the input.
                popup.pad = PopupKeys.padInUse && hasPad
                popup.look = settings.popupLook.apply {
                    if (!nameCards) put("cards", false)
                    if (ownDisplay) put("opacity", 100)
                    // The height follows the entry scrolled to (popup.js, settled) where it fits the entry.
                    put("fit", settings.popupFitEntry && !fillRoom)
                }
                popup.cardCorner = LookupPopupView.Corner.of(settings.cardCorner)
                when {
                    !hasDictionaries ->
                        popup.showMessage(context.getString(if (allOff) R.string.reader_lookup_all_off else R.string.reader_lookup_no_dictionaries), true)

                    results.isEmpty() -> popup.showMessage(
                        context.getString(R.string.reader_lookup_no_entry, rest.take(8)),
                        false
                    )

                    else -> {
                        if (root == null) {
                            val length = results[0].matchedText.length
                            wordRange = offset until offset + (replaced?.sourceLength(length) ?: length)
                            target.setHighlight(wordRange)
                        }
                        // A card of a word found inside a meaning keeps the game's line, with
                        // the game's own word marked in it.
                        val rootLength = when {
                            root == null -> -1
                            inside == null -> -1
                            root.rootLength >= 0 -> root.rootLength
                            else -> wordRange.last - wordRange.first + 1
                        }
                        pinned = Pinned(presented, offset, target, results[0], rootLength, replaced, maxLength)
                        popup.allowDuplicates = settings.ankiAllowDuplicates || settings.ankiUpdateExisting
                        popup.markUnknown = settings.popupMarkUnknown
                        val model_from = android.os.SystemClock.elapsedRealtime()
                        popup.showResults(results, history, lookups == "where", prepared)
                        ReaderLog.info("[Reader] lookup: the popup's model made in ${android.os.SystemClock.elapsedRealtime() - model_from} ms")
                        askAnki(shown, presented, offset, results)
                        if (results.any { store.lookup.unread(it) }) worker.execute {
                            if (request != asked) return@execute
                            val read = store.lookup.readRest(results)
                            val filled = results.map { r ->
                                if (r.entries.any { it.glossaryJson.isEmpty() }) {
                                    r.copy(entries = r.entries.map { read[it.id] ?: it })
                                } else r
                            }
                            val preparedRest = if (request == asked) runCatching {
                                popup.prepare(filled, history, lookups == "where", kinds)
                            }.getOrNull() else null
                            post {
                                store.lookup.fillIn(results, read)
                                if (shown == token && request == asked) popup.fillIn(preparedRest)
                            }
                        }
                        removeCallbacks(countLater)
                        if (countAfter != COUNT_ON_USE) postDelayed(countLater, countAfter)
                    }
                }
                scrim.visibility = VISIBLE
                popup.visibility = VISIBLE
                position()
                removeCallbacks(exitHide)
                exitPending = false
                // A cursor that was resting on the word when its popup came up is on it.
                cursorInside = holdOpen?.invoke() == true
                keepOpen()
            }
        }
    }

    fun close() {
        // The question goes with the popup it stood in: the card is not made.
        if (askingOnPage) while (asking.isNotEmpty()) answer(null)
        token++
        asked++
        trail.clear()
        insideText = null
        insideWhole = false
        popup.trail = emptyList()
        pinned?.target?.setHighlight(null)
        pinned = null
        wordLine = null
        wordRange = IntRange.EMPTY
        removeCallbacks(autoHide)
        removeCallbacks(exitHide)
        removeCallbacks(countLater)
        exitPending = false
        cursorInside = false
        notes.clear()
        val wasOpen = isOpen
        popup.visibility = GONE
        scrim.visibility = GONE
        if (wasOpen) onClosed?.invoke()
    }

    /**
     * Finds out which of [results] Anki has already: at once from this device's copy of the
     * deck, where it can tell (a turning ring where it cannot), then from Anki, for all of
     * them in one request. Their boxes turn into open books; where Anki does not answer, the
     * plus shows that it is away.
     */
    private fun askAnki(request: Int, presented: PresentedLine, offset: Int, results: List<LookupResult>) {
        val initial = ArrayList<LookupPopupView.StateUpdate>(results.size)
        val knownNow = miner.knownNow()
        for (result in results) {
            val length = pinned?.let { if (it.rootLength >= 0) it.rootLength else it.lineLength(result.matchedText.length) }
                ?: result.matchedText.length
            val range = offset until offset + length
            val known = knownNow(presented, result, range)
            // No card can be made: the plus says why when it is pressed.
            if (!known.setUp) {
                popup.setAnkiStates(initial)
                return
            }
            if (known.answer == AnkiIndex.Answer.PRESENT) notes[result] = known.notes
            if (wordKey(result) in sending) {
                initial.add(LookupPopupView.StateUpdate(result, state = LookupPopupView.CardState.IN_DECK, unknown = false))
                continue
            }
            initial.add(
                LookupPopupView.StateUpdate(
                    result,
                    state = when (known.answer) {
                        AnkiIndex.Answer.PRESENT -> LookupPopupView.CardState.IN_DECK
                        AnkiIndex.Answer.ABSENT -> LookupPopupView.CardState.ADD
                        AnkiIndex.Answer.NOT_READY -> LookupPopupView.CardState.CHECKING
                    },
                    unknown = known.answer == AnkiIndex.Answer.ABSENT
                )
            )
        }
        popup.setAnkiStates(initial)
        miner.confirm(presented, results, offset, pinned?.rootLength ?: -1) { confirmed ->
            // The popup may show other words by now; those were asked about separately.
            if (request != token) return@confirm
            val updates = ArrayList<LookupPopupView.StateUpdate>(results.size)
            results.forEachIndexed { index, result ->
                val now = popup.cardState(result) ?: return@forEachIndexed
                if (now == LookupPopupView.CardState.WORKING || wordKey(result) in sending) return@forEachIndexed
                val found = confirmed.notes.getOrNull(index)
                when {
                    !confirmed.reached -> if (now != LookupPopupView.CardState.IN_DECK) {
                        updates.add(LookupPopupView.StateUpdate(result, state = LookupPopupView.CardState.AWAY))
                    }

                    found == null -> if (now == LookupPopupView.CardState.CHECKING) {
                        updates.add(LookupPopupView.StateUpdate(result, state = LookupPopupView.CardState.ADD))
                    }

                    found.isEmpty() -> {
                        notes.remove(result)
                        updates.add(LookupPopupView.StateUpdate(result, state = LookupPopupView.CardState.ADD, unknown = true))
                    }

                    else -> {
                        notes[result] = found
                        updates.add(LookupPopupView.StateUpdate(result, state = LookupPopupView.CardState.IN_DECK, unknown = false))
                    }
                }
            }
            popup.setAnkiStates(updates)
        }
    }

    /** The last card was removed from Anki: the open popup's words are asked about again. */
    fun cardUndone() {
        val pin = pinned ?: return
        if (!isOpen) return
        notes.clear()
        askAnki(token, pin.presented, pin.offset, popup.shownResults)
    }

    /** A card of the open popup's word, as its first plus makes it (a button put on it). */
    fun mineWord(audio: Boolean? = null): Boolean {
        val pin = pinned ?: return false
        if (!isOpen) return false
        if (audio != null && popup.addChosen(audio)) return true
        mine(pin.word, audio)
        return true
    }

    /** Another tab of the open popup (PopupKeys: R1 and L1). */
    fun tab(step: Int) {
        if (isOpen) used().tab(step)
    }

    /** The chosen entry's "more" opened or closed (PopupKeys: east). */
    fun toggleMore() {
        if (isOpen) used().toggleMore()
    }

    /** East pressed ([down]) and let go: a tap is [toggleMore], a hold opens an inflected word's parts. */
    fun more(down: Boolean) {
        if (!isOpen) return
        if (down) used().more(true) else popup.more(false)
    }

    /** L1 (-1) and R1 (1) between an inflected word's parts; false when they are not open or end there. */
    fun part(step: Int): Boolean = isOpen && popup.part(step)

    /** Collapses what was opened last in the chosen entry (PopupKeys: south); false when nothing is. */
    fun collapse(): Boolean = isOpen && popup.collapse()

    /** The definition the controller is at, on the card or off it (PopupKeys: Start). */
    fun pick() {
        if (isOpen) used().pick()
    }

    /** The right stick (PopupKeys): from word to word of the meanings. */
    fun stick(x: Float, y: Float) {
        if (!isOpen) return
        if (kotlin.math.abs(x) > 0.25f || kotlin.math.abs(y) > 0.25f) {
            keepOpen()
            countLookup()
        }
        popup.stick(x, y)
    }

    /** Back from a word looked up inside a meaning (PopupKeys: south); false when there is none to go back to. */
    fun backInside(): Boolean {
        if (!isOpen || trail.isEmpty()) return false
        back(-1)
        return true
    }

    /** The chosen entry's word said aloud (PopupKeys: L3, or P on a keyboard). */
    fun sayChosen() {
        if (isOpen) used().sayChosen()
    }

    fun copyChosen() {
        if (isOpen) used().copyChosen()
    }

    private fun copy(text: String) {
        val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as android.content.ClipboardManager
        clipboard.setPrimaryClip(android.content.ClipData.newPlainText("", text))
        // Android 13 and later show what was copied themselves.
        if (android.os.Build.VERSION.SDK_INT < 33) Toast.makeText(context, R.string.reader_copied, Toast.LENGTH_SHORT).show()
    }

    /** A dictionary's link to a page on the web. During a game it asks first: the browser takes the screen. */
    private fun openAddress(address: String) {
        val open = {
            val intent = android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse(address))
                .addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK)
            if (runCatching { context.startActivity(intent) }.isFailure) {
                Toast.makeText(context, R.string.reader_open_address_failed, Toast.LENGTH_LONG).show()
            }
        }
        if (ReaderSession.gameKey.isEmpty()) { open(); return }
        val activity = SheetBuilder.hostOf(context) ?: return open()
        ReaderSheet.ask(activity, context.getString(R.string.reader_open_address), address, context.getString(R.string.reader_open_address_yes)) { open() }.show()
    }

    /** Cycles characters on the Kanji tab (PopupKeys: d-pad Left and Right). */
    fun kanjiStep(step: Int) {
        if (isOpen) used().kanjiStep(step)
    }

    /** The controller became the input, or touch did: the open popup's marks follow. */
    fun padChanged(pad: Boolean) {
        popup.pad = pad && hasPad
    }

    /** Lookup mode went into the popup, or back to the text. */
    fun insideChanged(inside: Boolean) {
        padChanged(PopupKeys.padInUse)
        popup.insideChanged(inside)
    }

    /** The controller's buttons are called otherwise now, or lookup mode moved the tabs to L2 and R2. */
    fun padNamesChanged() {
        popup.padNamesChanged()
    }

    /** A step through the open popup (PopupKeys: the left stick). */
    fun entry(step: Int, fallback: Int) {
        if (isOpen) used().entry(step, fallback)
    }

    fun scrollBy(dy: Int) {
        if (isOpen) used().scrollBy(dy)
    }

    /** [chosen]: the word's definitions chosen for the card. [audio]: with the line's audio (true), without (false), or as the settings say (null). */
    private fun mine(result: LookupResult, audio: Boolean? = null, chosen: List<Int> = emptyList()) {
        val pin = pinned ?: return
        val request = token
        val range = pin.offset until pin.offset + (if (pin.rootLength >= 0) pin.rootLength else pin.lineLength(result.matchedText.length))
        val shown = popup.cardState(result) ?: return
        val key = wordKey(result)
        if (shown == LookupPopupView.CardState.WORKING || key in sending) return
        // Making the card finds out what Anki has; a card that fails leaves the plus.
        val before = if (shown == LookupPopupView.CardState.CHECKING || shown == LookupPopupView.CardState.AWAY) {
            LookupPopupView.CardState.ADD
        } else {
            shown
        }
        val unknownBefore = popup.isUnknown(result)
        popup.setCardState(result, LookupPopupView.CardState.WORKING)
        countLookup()
        val store = DictionaryStore.get(context)
        if (store.lookup.unread(result)) {
            store.lookup.fillIn(listOf(result), store.lookup.readRest(listOf(result)))
        }
        miner.mine(
            pin.presented, if (chosen.isEmpty()) result else CardBuilder.pick(result, chosen), range,
            if (audio == null) wordQuestion(result) else null, audio,
            onSending = {
                // The card is complete and on its way: the word shows as in the deck at once. Should
                // Anki refuse it, the plus comes back below.
                sending[key] = false
                ReaderHaptics.tick(context, ReaderHaptics.LAND)
                if (request == token) {
                    popup.setUnknown(result, false)
                    popup.setCardState(result, LookupPopupView.CardState.IN_DECK)
                }
            }
        ) { outcome ->
            val sent = key in sending
            val open = sending.remove(key) == true
            report(context, outcome, felt = sent, offerSetup = onAnkiSetup)
            // The same word may have been looked up again while its card was on its way.
            val now = if (request == token) result else popup.shownResults.firstOrNull { isOpen && wordKey(it) == key } ?: return@mine
            val known = when (outcome) {
                is Miner.Outcome.Added -> notes[now].orEmpty() + outcome.noteId
                is Miner.Outcome.Exists -> outcome.notes
                is Miner.Outcome.Updated -> outcome.notes
                // A card that waits reaches Anki later: the word stays marked, so that it is not
                // queued twice.
                Miner.Outcome.Queued -> notes[now].orEmpty()
                is Miner.Outcome.Failed, Miner.Outcome.Cancelled -> null
            }
            if (known != null) notes[now] = known
            popup.setUnknown(now, if (known != null) false else unknownBefore)
            popup.setCardState(now, if (known != null) LookupPopupView.CardState.IN_DECK else before)
            if (open && known != null) showNotes(now)
        }
    }

    /** The popup, for something done in it with a controller: its word counts as looked up. */
    private fun used(): LookupPopupView {
        countLookup()
        return popup
    }

    /**
     * Counts the open popup's word as looked up, once: when the popup stayed up for a moment
     * ([lookup]'s countAfter) or something was done in it. Passing over a word under the cursor,
     * which looks it up at once, does not count; nor does the same word in the same line again.
     */
    fun countLookup() {
        val pin = pinned ?: return
        if (pin.counted) return
        pin.counted = true
        val word = pin.word
        val database = ReaderSession.database(context)
        val game = pin.presented.game.ifEmpty { ReaderSession.gameKey }
        val line = pin.presented.line.text
        val now = System.currentTimeMillis()
        worker.execute {
            try {
                // Once a line, whichever layer or display looked it up (the database keeps which).
                database.countLookupOnLine(word.expression, word.reading, game, line, now)
            } catch (e: Exception) {
                ReaderLog.warning("[Reader] Could not count a lookup: ${e.message}")
            }
        }
    }

    private fun showNotes(result: LookupResult) {
        val known = notes[result]?.takeIf { it.isNotEmpty() }
        if (known == null) {
            if (wordKey(result) in sending) sending[wordKey(result)] = true
            return
        }
        countLookup()
        miner.showNotes(known) { failure ->
            if (failure != null) {
                val message = context.getString(R.string.reader_card_show_failed, failure)
                Toast.makeText(context, message, Toast.LENGTH_LONG).show()
            }
        }
    }

    private fun dp(value: Float): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics).toInt()

    companion object {
        /** How much of a display of its own the popup may always have. */
        private const val OWN_DISPLAY_PERCENT = 60

        /** Headwords whose definitions are read before the popup shows; the others' just after. */
        const val READ_FIRST = 3

        /**
         * How long the cursor may be off the word and the popup before the popup goes (a slip
         * off the word; the way to the popup is the popup's anyway, PlacedText.keptByPopup).
         */
        const val EXIT_GRACE_MS = 150L

        /** A popup up this long counts its word as looked up. */
        const val COUNT_AFTER_MS = 1000L

        /** The same for a word the d-pad was moved to: it stops at words on its way to others. */
        const val COUNT_STEPPED_AFTER_MS = 2000L

        /**
         * Counted only when something is done in the popup, however long it is up: it came up by
         * itself, and stays while the line is read.
         */
        const val COUNT_ON_USE = -1L
        /** The popup is at most this wide; how tall it may get is a setting. */
        private const val MAX_WIDTH_DP = 340f
        private const val PAGE_WIDTH_DP = 400f

        private val worker = Executors.newSingleThreadExecutor { r -> Thread(r, "ReaderLookup") }
        private val voices = Executors.newSingleThreadExecutor { r -> Thread(r, "ReaderWordAudio") }

        /** The rectangle of [view] in [layer]'s coordinates. */
        fun areaOf(view: View, layer: View): Area {
            val own = IntArray(2).also { layer.getLocationInWindow(it) }
            val other = IntArray(2).also { view.getLocationInWindow(it) }
            val left = (other[0] - own[0]).toFloat()
            val top = (other[1] - own[1]).toFloat()
            return Area(left, top, left + view.width, top + view.height)
        }

        /**
         * Displays feedback for a card mining [outcome] (silent when cancelled). If mining failed
         * due to missing Anki setup and [offerSetup] handles it, shows an actionable setup prompt
         * instead of a plain toast. [felt]: the card's tick was given when it was sent.
         */
        fun report(
            context: Context, outcome: Miner.Outcome, felt: Boolean = false, offerSetup: ((String) -> Boolean)? = null
        ) {
            if (outcome is Miner.Outcome.Failed && outcome.setup && offerSetup?.invoke(outcome.message) == true) return
            val message = when (outcome) {
                is Miner.Outcome.Added -> outcome.deck?.let { context.getString(R.string.reader_card_added_to, it) }
                    ?: context.getString(R.string.reader_card_added)
                is Miner.Outcome.Exists -> context.getString(R.string.reader_card_exists)
                is Miner.Outcome.Updated -> context.getString(R.string.reader_card_updated)
                is Miner.Outcome.Failed -> context.getString(R.string.reader_card_failed, outcome.message)
                Miner.Outcome.Queued -> context.getString(R.string.reader_card_queued)
                Miner.Outcome.Cancelled -> return
            }
            // A card made is felt, whichever popup or key made it (the page's own ask is the same tick).
            val made = outcome is Miner.Outcome.Added || outcome is Miner.Outcome.Updated || outcome is Miner.Outcome.Queued
            if (made && !felt) ReaderHaptics.tick(context, ReaderHaptics.LAND)
            Toast.makeText(context, message, Toast.LENGTH_LONG).show()
        }
    }
}
