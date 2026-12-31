// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.cursor

import android.os.Handler
import android.os.Looper
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import org.readers.app.reader.ReaderSession
import org.readers.app.reader.ui.PopupKeys
import java.util.concurrent.CopyOnWriteArrayList
import kotlin.math.abs

/**
 * Controller reading mode: walks words on screen with the d-pad while leaving South, Start, and
 * the left stick to the game so dialogue can be advanced without leaving reading mode.
 *
 * Activated by [button] (Select by default, matching desktop's "Lookup mode with"). When bound
 * to Select, toggling fires on key release if no chord button (such as Start for the game menu or
 * L1/R1 for the guide) was pressed while Select was held. Main thread throughout.
 */
object ReadMode {
    enum class Key {
        LEFT, RIGHT, UP, DOWN,
        UNKNOWN_PREV, UNKNOWN_NEXT,
        SHORTER, LONGER,
        START_BEFORE, START_AFTER,
        ENTRY_PREV, ENTRY_NEXT,
        TAB_PREV, TAB_NEXT,
        MINE_AUDIO, MINE_NO_AUDIO, TOGGLE_MORE,
    }

    /** What has text to walk: the game's picture, or the line on a second display ([below]). */
    interface Host {
        fun onReadModeChanged()
        /** The controller's input changed while it is drawn ([showInput], [Input]). */
        fun onReadInput() {}
        fun onReadKey(key: Key): Boolean
        fun onReadScroll(dy: Int)
        fun hasReadableText(): Boolean
    }

    /** Button that toggles reading mode (Android KeyEvent code), or -1 for none. */
    @Volatile
    var button: Int = KeyEvent.KEYCODE_BUTTON_SELECT
        private set

    /**
     * The shoulder buttons pass over a word whose frequency rank is this or lower (1 is the most
     * common word); 0: no word is passed over for being common ([WordWalk.isNew]).
     */
    @Volatile
    var skipRank: Int = 1000
        private set

    /**
     * The d-pad passes over a word whose frequency rank is this or lower, in Anki or not (1 is the
     * most common word); 250 by default, 0: no word is passed over ([WordWalk.isCommon]).
     */
    @Volatile
    var stepSkipRank: Int = 250
        private set

    /** Whether to show the top-left reading status badge. */
    @Volatile
    var showMark: Boolean = true
        private set

    /** Whether to show the bottom controller hint bar while reading. */
    @Volatile
    var showHints: Boolean = true
        private set

    /** Whether to draw the controller's input under the status badge (a setting of dev builds only). */
    @Volatile
    var showInput: Boolean = false
        private set

    /**
     * What the controller is doing, for the input drawn under the badge: the keys held (KeyEvent
     * codes, the face buttons by place), the sticks from -1 to 1 (down and right positive) and the
     * triggers from 0 to 1. The game's activity tells it; the hosts hear of a change only while it
     * is drawn, and only when a key or a stick's tenth of its travel changes.
     */
    object Input {
        @Volatile
        var keys: Set<Int> = emptySet()
            private set
        /** Left x, left y, right x, right y, left trigger, right trigger, in tenths. */
        @Volatile
        var tenths: IntArray = IntArray(6)
            private set
        private var hat = IntArray(2)
        private val hatCodes = intArrayOf(
            android.view.KeyEvent.KEYCODE_DPAD_LEFT, android.view.KeyEvent.KEYCODE_DPAD_RIGHT,
            android.view.KeyEvent.KEYCODE_DPAD_UP, android.view.KeyEvent.KEYCODE_DPAD_DOWN,
        )

        fun key(code: Int, down: Boolean) {
            if (!showInput) return
            val now = if (down) keys + code else keys - code
            if (now != keys) {
                keys = now
                changed()
            }
        }

        fun motion(leftX: Float, leftY: Float, rightX: Float, rightY: Float, leftTrigger: Float, rightTrigger: Float, hatX: Float, hatY: Float) {
            if (!showInput) return
            val next = floatArrayOf(leftX, leftY, rightX, rightY, leftTrigger, rightTrigger)
                .map { Math.round(it.coerceIn(-1f, 1f) * 10) }.toIntArray()
            val nextHat = intArrayOf(if (hatX < -0.5f) -1 else if (hatX > 0.5f) 1 else 0, if (hatY < -0.5f) -1 else if (hatY > 0.5f) 1 else 0)
            if (next.contentEquals(tenths) && nextHat.contentEquals(hat)) return
            tenths = next
            if (!nextHat.contentEquals(hat)) {
                // A d-pad that comes as a hat is drawn as its keys.
                var held = keys - hatCodes.toSet()
                if (nextHat[0] < 0) held = held + hatCodes[0]
                if (nextHat[0] > 0) held = held + hatCodes[1]
                if (nextHat[1] < 0) held = held + hatCodes[2]
                if (nextHat[1] > 0) held = held + hatCodes[3]
                keys = held
                hat = nextHat
            }
            changed()
        }

        private fun changed() {
            if (active) hosts.forEach { it.onReadInput() }
        }
    }

    /** True while reading mode is active. */
    @Volatile
    var active: Boolean = false
        private set

    /** True while the user stepped into the open lookup popup modal (via R3 / L3). */
    @Volatile
    var inPopup: Boolean = false
        private set(value) {
            if (field == value) return
            field = value
            PopupKeys.insideChanged(value)
        }

    /** Whether reading mode can be armed for the current session. */
    var armed: () -> Boolean = {
        ReaderSession.isActive && (ReaderSession.profileStatus.loaded || ReaderSession.current != null || ReaderSession.ocrActive)
    }

    /** True while the game is presenting a dialogue choice (hands all buttons back to the game). */
    var choicesUp: () -> Boolean = { ReaderSession.currentChoices != null }

    /**
     * True while the controller works the words and their popup and not the game: there is text to
     * read, and no choice is up. Only south, with no popup open, is then the game's.
     */
    val hasController: Boolean
        get() = active && !choicesUp() && readers.any { it.hasReadableText() }

    /** Whether the left stick comes as d-pad keys instead (the controller map gives it the d-pad's directions). */
    var leftStickIsKeys: () -> Boolean = { false }

    /** Called when Select + Start is pressed while Select is held for tap-toggle. */
    var onMenuChord: () -> Unit = {}

    /** Called when Select + L1 (1) or Select + R1 (2) is pressed while Select is held. */
    var onGuideChord: (Int) -> Boolean = { false }

    /** The hosts with the game's own text. */
    private val hosts = CopyOnWriteArrayList<Host>()

    /** The line on a second display, while Lookup mode is to work on that and not on the game's own text. */
    @Volatile
    private var below: Host? = null

    /** Those that Lookup mode works on now. */
    private val readers: List<Host> get() = below?.let(::listOf) ?: hosts

    /** Whether Lookup mode, when it is on, works on [host]'s text. */
    fun reads(host: Host): Boolean = host in readers

    /** [host], the line on a second display, is where Lookup mode is to work from now on ([on]), or no longer is. */
    fun below(host: Host, on: Boolean) {
        val before = below
        val now = if (on) host else before.takeIf { it !== host }
        if (now === before) return
        below = now
        if (!active) return
        inPopup = false
        stopRepeat()
        // The one that had it lets go of its word and popup before the other opens its own.
        before?.onReadModeChanged()
        notifyHosts()
    }
    private val main = Handler(Looper.getMainLooper())

    /** Keys consumed on ACTION_DOWN so their repeats and ACTION_UP are also consumed. */
    private val taken = HashSet<Int>()

    /** True while Select is held waiting to see if it is a solo tap or a chord. */
    private var selectPending = false

    /** D-pad repeat state. */
    private var repeatKey: Key? = null
    private var repeatIntervalMs = REPEAT_STEP_MS
    private val repeatTick = object : Runnable {
        override fun run() {
            val key = repeatKey ?: return
            if (!active || inPopup || choicesUp()) {
                stopRepeat()
                return
            }
            dispatchKey(key)
            repeatIntervalMs = (repeatIntervalMs - 20L).coerceAtLeast(REPEAT_MIN_MS)
            main.postDelayed(this, repeatIntervalMs)
        }
    }

    /** Right stick Y scroll state. */
    private var scrollAxis = 0f
    private val scrollTick = object : Runnable {
        override fun run() {
            if (!active || inPopup || abs(scrollAxis) < SCROLL_DEAD) {
                scrollAxis = 0f
                return
            }
            val dy = (scrollAxis * abs(scrollAxis) * SCROLL_STEP).toInt()
            readers.forEach { it.onReadScroll(dy) }
            main.postDelayed(this, FRAME_MS)
        }
    }

    /** Right stick X debounce (prevents rapid resize repeats from one push). */
    private var resizeDir = 0

    /** The left stick has been let go since its last push, so that the next one counts. */
    private var leftReady = false

    /** Hat d-pad and trigger axis states. */
    private val hatDown = BooleanArray(4)
    private val triggerDown = BooleanArray(2)

    /**
     * Many controllers say a full press of L2 or R2 twice: as an axis on its way down, then as a
     * button at the end. When the axis did something here, from when to when it was down (event
     * times), so that the button of the same press does nothing more; [NOT_TAKEN] otherwise.
     */
    private val axisFrom = longArrayOf(NOT_TAKEN, NOT_TAKEN)
    private val axisUntil = longArrayOf(NOT_TAKEN, NOT_TAKEN)

    /** Whether the button [event] is the end of a press that the trigger's axis already counted for. */
    private fun axisHadIt(event: KeyEvent): Boolean {
        val index = when (event.keyCode) {
            KeyEvent.KEYCODE_BUTTON_L2 -> 0
            KeyEvent.KEYCODE_BUTTON_R2 -> 1
            else -> return false
        }
        val from = axisFrom[index]
        if (from == NOT_TAKEN) return false
        axisFrom[index] = NOT_TAKEN
        return event.eventTime in from - AXIS_KEY_SLACK_MS..axisUntil[index]
    }

    fun configure(
        button: Int,
        showMark: Boolean = true,
        showHints: Boolean = true,
        skipRank: Int = 1000,
        stepSkipRank: Int = 250,
        showInput: Boolean = false,
    ) {
        if (button != this.button) {
            selectPending = false
        }
        this.button = button
        this.showMark = showMark
        this.showHints = showHints
        this.skipRank = skipRank
        this.stepSkipRank = stepSkipRank
        this.showInput = showInput
        if (button < 0 && active) stop() else notifyHosts()
    }

    fun attach(host: Host) {
        hosts.addIfAbsent(host)
    }

    fun detach(host: Host) {
        hosts.remove(host)
    }

    fun toggle() {
        if (active) stop() else start()
    }

    fun start() {
        if (active || !armed()) return
        active = true
        inPopup = false
        HoverCursor.cancel()
        HoverCursor.hide() // a second display's trackpad has its cursor all the time
        PopupKeys.inputFrom(pad = true)
        notifyHosts()
    }

    fun stop() {
        if (!active && !inPopup && !selectPending) return
        active = false
        inPopup = false
        selectPending = false
        stopRepeat()
        scrollAxis = 0f
        resizeDir = 0
        leftReady = false
        hatDown.fill(false)
        taken.clear()
        notifyHosts()
    }

    /**
     * Two buttons held together did a shortcut of their own (a combo): a tap of Select that was
     * waiting to start or stop reading is not one, and a d-pad step repeating stops.
     */
    fun onChord() {
        selectPending = false
        stopRepeat()
    }

    fun exitPopup() {
        if (!inPopup) return
        inPopup = false
        notifyHosts()
    }

    /** Called when the player explicitly moves or taps the pointer, ending reading mode. */
    fun onPointerUsed() {
        if (active) stop()
    }

    /** The button that steps into/out of the popup (R3, or L3 if R3 is the toggle button). */
    val intoPopupButton: Int
        get() = if (button == KeyEvent.KEYCODE_BUTTON_THUMBR) KeyEvent.KEYCODE_BUTTON_THUMBL else KeyEvent.KEYCODE_BUTTON_THUMBR

    /**
     * Handles controller key events for reading mode. Returns true when consumed so the game
     * does not receive the event.
     */
    fun onKey(event: KeyEvent, inGame: Boolean): Boolean {
        val code = event.keyCode
        when (event.action) {
            KeyEvent.ACTION_DOWN -> {
                if (taken.contains(code)) return true
                if (axisHadIt(event)) {
                    taken.add(code)
                    return true
                }
                // Handle Select chords (Select + Start = menu, Select + L1/R1 = guide) while Select is held.
                if (selectPending) {
                    if (code == KeyEvent.KEYCODE_BUTTON_START) {
                        selectPending = false
                        taken.add(code)
                        onMenuChord()
                        return true
                    }
                    if (code == KeyEvent.KEYCODE_BUTTON_L1 || code == KeyEvent.KEYCODE_BUTTON_R1) {
                        val shoulder = if (code == KeyEvent.KEYCODE_BUTTON_L1) 1 else 2
                        if (onGuideChord(shoulder)) {
                            selectPending = false
                            taken.add(code)
                            return true
                        }
                    }
                    selectPending = false
                }

                // Toggle button check.
                if (button >= 0 && code == button && (inGame || active)) {
                    if (!active && !armed()) return false
                    if (button == KeyEvent.KEYCODE_BUTTON_SELECT) {
                        selectPending = true
                        taken.add(code)
                        return true
                    }
                    toggle()
                    taken.add(code)
                    return true
                }

                if (!active) return false

                // South is an open popup's: the press that closes it is kept from the game until it
                // is let go. With none open it is the game's.
                if (!inPopup && PopupKeys.faceButtonOf(code) == "south" && PopupKeys.back()) {
                    PopupKeys.inputFrom(pad = true)
                    taken.add(code)
                    return true
                }

                // While choices are up, hand all game buttons back to the game.
                if (choicesUp()) return false

                // When inside the popup modal, R3 (or L3) exits back to word walking; other keys go to PopupKeys.
                if (inPopup) {
                    if (code == intoPopupButton) {
                        exitPopup()
                        taken.add(code)
                        return true
                    }
                    return false
                }

                // Reading mode on text: Back exits reading mode.
                if (code == KeyEvent.KEYCODE_BACK) {
                    stop()
                    taken.add(code)
                    return true
                }

                // Enter popup modal if a popup is open.
                if (code == intoPopupButton && PopupKeys.isOpen) {
                    inPopup = true
                    stopRepeat()
                    taken.add(code)
                    notifyHosts()
                    return true
                }

                // The stick click that neither starts reading nor goes into the popup says the word.
                if (code == KeyEvent.KEYCODE_BUTTON_THUMBL && PopupKeys.isOpen) {
                    PopupKeys.onKey(code, true)
                    taken.add(code)
                    return true
                }

                val key = mapKey(code) ?: return false
                PopupKeys.inputFrom(pad = true)
                dispatchKey(key)
                if (key == Key.LEFT || key == Key.RIGHT || key == Key.UP || key == Key.DOWN) {
                    startRepeat(key)
                }
                taken.add(code)
                return true
            }
            KeyEvent.ACTION_UP -> {
                val wasTaken = taken.remove(code)
                if (code == KeyEvent.KEYCODE_BUTTON_SELECT && selectPending) {
                    selectPending = false
                    if (inGame || active) toggle()
                    return true
                }
                val mapped = mapKey(code)
                if (wasTaken && mapped == Key.TOGGLE_MORE) PopupKeys.onKey(code, false)
                if (mapped != null && mapped == repeatKey) {
                    stopRepeat()
                }
                return wasTaken
            }
        }
        return false
    }

    /**
     * Handles hat d-pad, trigger axes (L2/R2), and right stick (resize/scroll) while reading.
     * The left stick moves the match's start, and up and down go to the popup's entry before and
     * after. Always false: the game's activity takes out what is not the game's ([hasController]).
     */
    fun onMotion(event: MotionEvent, inGame: Boolean): Boolean {
        if (event.source and InputDevice.SOURCE_CLASS_JOYSTICK == 0 || event.action != MotionEvent.ACTION_MOVE) {
            return false
        }
        // Trigger axes can also act as the toggle button (if bound to L2/R2) or popup tab switches.
        val l2 = maxOf(event.getAxisValue(MotionEvent.AXIS_LTRIGGER), event.getAxisValue(MotionEvent.AXIS_BRAKE))
        val r2 = maxOf(event.getAxisValue(MotionEvent.AXIS_RTRIGGER), event.getAxisValue(MotionEvent.AXIS_GAS))
        handleTriggerAxis(0, KeyEvent.KEYCODE_BUTTON_L2, l2, event.eventTime, inGame)
        handleTriggerAxis(1, KeyEvent.KEYCODE_BUTTON_R2, r2, event.eventTime, inGame)

        if (!active || inPopup || choicesUp()) {
            hatDown.fill(false)
            scrollAxis = 0f
            resizeDir = 0
            leftReady = false
            return false
        }

        // Hat d-pad walks words.
        val hatX = event.getAxisValue(MotionEvent.AXIS_HAT_X)
        val hatY = event.getAxisValue(MotionEvent.AXIS_HAT_Y)
        val hatKeys = arrayOf(
            Key.LEFT to (hatX < -0.5f),
            Key.RIGHT to (hatX > 0.5f),
            Key.UP to (hatY < -0.5f),
            Key.DOWN to (hatY > 0.5f),
        )
        for (i in hatKeys.indices) {
            val (key, down) = hatKeys[i]
            if (down != hatDown[i]) {
                hatDown[i] = down
                if (down) {
                    PopupKeys.inputFrom(pad = true)
                    dispatchKey(key)
                    startRepeat(key)
                } else if (repeatKey == key) {
                    stopRepeat()
                }
            }
        }

        // The left stick, once a push: the match's start, or the popup's entries.
        if (!leftStickIsKeys() && readers.any { it.hasReadableText() }) {
            val x = event.getAxisValue(MotionEvent.AXIS_X)
            val y = event.getAxisValue(MotionEvent.AXIS_Y)
            val far = maxOf(abs(x), abs(y))
            if (far < RESIZE_RELEASE) {
                leftReady = true
            } else if (leftReady && far > RESIZE_THRESHOLD) {
                leftReady = false
                dispatchKey(
                    if (abs(x) >= abs(y)) (if (x < 0) Key.START_BEFORE else Key.START_AFTER)
                    else if (y < 0) Key.ENTRY_PREV else Key.ENTRY_NEXT
                )
            }
        }

        // Right stick X adjusts match length (shorter/longer).
        val rx = event.getAxisValue(MotionEvent.AXIS_Z)
        val newResize = when {
            rx < -RESIZE_THRESHOLD -> -1
            rx > RESIZE_THRESHOLD -> 1
            abs(rx) < RESIZE_RELEASE -> 0
            else -> resizeDir
        }
        if (newResize != resizeDir) {
            resizeDir = newResize
            if (newResize < 0) dispatchKey(Key.SHORTER)
            else if (newResize > 0) dispatchKey(Key.LONGER)
        }

        // Right stick Y scrolls the popup.
        val ry = event.getAxisValue(MotionEvent.AXIS_RZ)
        val wasScrolling = abs(scrollAxis) >= SCROLL_DEAD
        scrollAxis = ry
        if (!wasScrolling && abs(ry) >= SCROLL_DEAD) {
            main.post(scrollTick)
        }

        // Never swallow the whole MotionEvent here: GameActivity takes out the axes that are not the game's.
        return false
    }

    private fun handleTriggerAxis(index: Int, code: Int, value: Float, time: Long, inGame: Boolean) {
        val down = if (triggerDown[index]) value > 0.25f else value > 0.5f
        if (down == triggerDown[index]) return
        triggerDown[index] = down
        if (!down) {
            axisUntil[index] = time
            return
        }
        axisFrom[index] = NOT_TAKEN
        if (code in taken) return // its button came first, and was counted
        val toggles = button == code && (inGame || active)
        if (toggles && !active && !armed()) return
        if (!toggles && (!active || inPopup || choicesUp())) return
        axisFrom[index] = time
        axisUntil[index] = Long.MAX_VALUE
        if (toggles) {
            toggle()
        } else {
            PopupKeys.inputFrom(pad = true)
            dispatchKey(if (index == 0) Key.TAB_PREV else Key.TAB_NEXT)
        }
    }

    private fun mapKey(code: Int): Key? {
        when (code) {
            KeyEvent.KEYCODE_DPAD_LEFT -> return Key.LEFT
            KeyEvent.KEYCODE_DPAD_RIGHT -> return Key.RIGHT
            KeyEvent.KEYCODE_DPAD_UP -> return Key.UP
            KeyEvent.KEYCODE_DPAD_DOWN -> return Key.DOWN
            KeyEvent.KEYCODE_BUTTON_L1 -> return Key.UNKNOWN_PREV
            KeyEvent.KEYCODE_BUTTON_R1 -> return Key.UNKNOWN_NEXT
            KeyEvent.KEYCODE_BUTTON_L2 -> return Key.TAB_PREV
            KeyEvent.KEYCODE_BUTTON_R2 -> return Key.TAB_NEXT
        }
        return when (PopupKeys.faceButtonOf(code)) {
            "west" -> Key.MINE_AUDIO
            "north" -> Key.MINE_NO_AUDIO
            "east" -> Key.TOGGLE_MORE
            else -> null
        }
    }

    private fun dispatchKey(key: Key) {
        readers.forEach { it.onReadKey(key) }
    }

    private fun startRepeat(key: Key) {
        stopRepeat()
        repeatKey = key
        repeatIntervalMs = REPEAT_STEP_MS
        main.postDelayed(repeatTick, REPEAT_INITIAL_MS)
    }

    private fun stopRepeat() {
        repeatKey = null
        main.removeCallbacks(repeatTick)
    }

    private fun notifyHosts() {
        hosts.forEach { it.onReadModeChanged() }
        below?.onReadModeChanged()
    }

    private const val REPEAT_INITIAL_MS = 380L
    private const val REPEAT_STEP_MS = 140L
    private const val REPEAT_MIN_MS = 60L
    private const val SCROLL_DEAD = 0.25f
    private const val SCROLL_STEP = 26f
    private const val FRAME_MS = 16L
    private const val RESIZE_THRESHOLD = 0.55f
    private const val RESIZE_RELEASE = 0.25f
    private const val NOT_TAKEN = -1L

    /** The button may carry a time a little before that of the axis, whose movements come in batches. */
    private const val AXIS_KEY_SLACK_MS = 100L
}
