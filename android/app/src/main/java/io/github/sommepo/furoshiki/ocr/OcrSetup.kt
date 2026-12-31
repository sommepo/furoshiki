// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.app.Activity
import android.app.Dialog
import android.content.Context
import android.content.res.Configuration
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.DashPathEffect
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.SystemClock
import android.os.Handler
import android.os.Looper
import android.text.TextUtils
import android.view.Gravity
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import io.github.sommepo.furoshiki.FaceButtons
import io.github.sommepo.furoshiki.KeyRows
import io.github.sommepo.furoshiki.R
import io.github.sommepo.furoshiki.reader.ui.PadNames
import io.github.sommepo.furoshiki.reader.ui.SheetKeys
import io.github.sommepo.furoshiki.reader.ui.SheetPlace
import java.util.concurrent.Executors
import kotlin.math.abs

/**
 * Setting a game's text areas up, over the game held still: its picture as it was, a box dragged
 * over the text with a finger (more boxes for a name or a second window; a box read only when
 * asked for, for a menu), what OCR reads in them tried at once, and kept for the game by its ID.
 * The picture has the room that the keys leave: they are beside it on a phone held sideways, else
 * under it, never over it, as a game's text is most often at its foot. What the box in hand holds
 * is read as soon as the box is let go.
 * With a controller a box of a message window's shape is there to begin with: the left stick or
 * the d-pad moves it and the right stick sizes it ([OcrPadState]); until a stick is pushed, the
 * d-pad and A work the keys along the foot.
 */
class OcrSetup(
    private val activity: Activity,
    /** The game's picture as it stood, a copy of what [layout] says. */
    private val frame: Bitmap,
    /** Where the game's screens are in [frame], in its pixels. */
    private val layout: OcrLayout,
    start: OcrGame,
    /** The text of [areas] in [frame] (off the main thread); throws with what went wrong. */
    private val read: (List<OcrArea>) -> String,
    private val onSave: (OcrGame) -> Unit,
    private val onClosed: () -> Unit,
    /**
     * A game script reads the game too: the areas are extra text (menus, descriptions), each new
     * one read on request until switched, with no switch for the game and no lower third where
     * none is drawn.
     */
    private val scripted: Boolean = false,
    private val padLogic: OcrPadLogic = NativeOcrPad,
    /** Where the page opens: a second display's window ([SheetPlace]), or over the game. */
    private val place: Context = activity,
) {
    private val density = place.resources.displayMetrics.density
    private val areas = start.areas.map { it }.toMutableList()
    private var on = scripted || start.on || start.areas.isEmpty()
    private var chosen = if (areas.isEmpty()) -1 else 0
    private lateinit var board: Board
    private lateinit var said: TextView
    private var onKey: TextView? = null
    private lateinit var askKey: TextView
    private lateinit var head: TextView
    /** The open page: what shuts it, and where it takes the controller's keys. */
    private var page: Page? = null

    private class Page(val shut: () -> Unit, val key: (KeyEvent) -> Boolean, val motion: (MotionEvent) -> Boolean)
    private val pad = OcrPadState()
    /** The box that was there to begin with, not yet changed: a finger that draws one takes its place. */
    private var untouched = false
    private var steppedAt = 0L
    private val nintendo = FaceButtons.nintendo(activity)
    private var tries = 0
    private val tryLater = Runnable { tryIt() }
    private val later = Handler(Looper.getMainLooper())
    /** One read at a time; the last thing it does is to let the picture go. */
    private val reader = Executors.newSingleThreadExecutor { Thread(it, "OcrTry") }
    private lateinit var keys: KeyRows
    private var screenKey: TextView? = null
    /** The keys are beside the picture, where what is said has little room. */
    private var beside = false

    /** The box where none was drawn: on the upper screen, or the only one that is shown. */
    private fun firstBox() = OcrArea.LOWER_THIRD.copy(ask = scripted, screen = layout.screens.firstOrNull() ?: 0)

    fun show() {
        padLogic.open()
        if (scripted && areas.isEmpty() && hasController()) {
            areas.add(firstBox())
            chosen = 0
            untouched = true
        }
        board = Board(place)
        head = TextView(place).apply {
            setTextColor(TEXT)
            textSize = 13f
            setPadding(dp(12), dp(6), dp(12), dp(6))
        }
        said = TextView(place).apply {
            setTextColor(TEXT)
            textSize = 16f
            setPadding(dp(12), dp(6), dp(12), dp(2))
            text = activity.getString(R.string.ocr_setup_read_here)
            ellipsize = TextUtils.TruncateAt.END
        }
        keys = KeyRows(place, dp(44), dp(6)).apply { setPadding(dp(8), dp(6), dp(8), dp(8)) }
        // Save and Cancel first: the two that leave the screen are never looked for.
        key(keys, activity.getString(R.string.ocr_setup_save)) { save() }
        key(keys, activity.getString(android.R.string.cancel)) { page?.shut?.invoke() }
        if (!scripted) onKey = key(keys, "") { on = !on; paint() }
        key(keys, activity.getString(R.string.ocr_setup_try)) { tryIt() }
        key(keys, activity.getString(R.string.ocr_setup_lower_third)) {
            if (areas.size < OcrAreas.MOST) {
                board.letGo()
                areas.add(OcrArea.LOWER_THIRD.copy(ask = scripted, screen = areas.getOrNull(chosen)?.screen ?: firstBox().screen))
                chosen = areas.size - 1
                paint()
                readSoon()
            }
        }
        askKey = key(keys, activity.getString(R.string.ocr_setup_on_request)) { switchAsk() }
        if (layout.screens.size > 1) screenKey = key(keys, activity.getString(R.string.ocr_setup_to_lower)) { otherScreen() }
        key(keys, activity.getString(R.string.ocr_setup_next_box)) { next(1) }
        key(keys, activity.getString(R.string.ocr_setup_remove)) { remove() }
        val root = object : LinearLayout(place) {
            override fun onConfigurationChanged(config: Configuration) {
                super.onConfigurationChanged(config)
                post { arrange(this) }
            }
        }
        root.setBackgroundColor(Color.BLACK)
        arrange(root)

        page = SheetPlace.of(place)?.let { below(root, it) } ?: over(root)
        sayPad()
        paint()
        if (on) readSoon()
        // A controller starts on the game's switch, or beside a script on the area's on request.
        takeFocus()
    }

    /** Over the game, as a dialog of its activity. */
    private fun over(root: LinearLayout): Page {
        val dialog = object : Dialog(activity, android.R.style.Theme_Black_NoTitleBar_Fullscreen) {
            override fun dispatchKeyEvent(event: KeyEvent): Boolean = padKey(event) || super.dispatchKeyEvent(event)
            override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean = padMotion(event) || super.dispatchGenericMotionEvent(event)
        }
        dialog.setContentView(root)
        dialog.setOnDismissListener { ended() }
        dialog.show()
        return Page(dialog::dismiss, dialog::dispatchKeyEvent, dialog::dispatchGenericMotionEvent)
    }

    /** On the second display, whose window has no focus: the activity hands the controller's events on. */
    private fun below(root: LinearLayout, place: SheetPlace): Page {
        val all = FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
        var shut = {}
        val steps = SheetKeys({ keys }) { shut() }
        val key = { event: KeyEvent -> padKey(event) || steps.key(FaceButtons.byPlace(event, nintendo)) }
        shut = place.sheets.show(root, all, 0, Color.BLACK, keys = key, away = {}, gone = ::ended)::dismiss
        return Page(shut, key, ::padMotion)
    }

    private fun ended() {
        page = null
        pad.leave()
        later.removeCallbacks(tryLater)
        reader.execute { frame.recycle() }
        reader.shutdown()
        onClosed()
    }

    private fun takeFocus() {
        (onKey ?: askKey).let { if (SheetPlace.of(place) == null) it.requestFocus() else it.requestFocusFromTouch() }
    }

    /** The picture, its keys and what is said: beside each other on a low, wide screen, else one under the other. */
    private fun arrange(root: LinearLayout) {
        for (view in listOf(board, head, said, keys)) (view.parent as? ViewGroup)?.removeView(view)
        root.removeAllViews()
        val config = root.resources.configuration
        val wrap = ViewGroup.LayoutParams.WRAP_CONTENT
        val match = ViewGroup.LayoutParams.MATCH_PARENT
        beside = config.screenWidthDp * 3 > config.screenHeightDp * 4 && config.screenHeightDp < SHORT_DP
        keys.keyHeight = dp(if (beside) 40 else 44)
        said.textSize = if (beside) 14f else 16f
        sayHint()
        if (beside) {
            root.orientation = LinearLayout.HORIZONTAL
            root.addView(board, LinearLayout.LayoutParams(0, match, 1f))
            val words = LinearLayout(place).apply {
                orientation = LinearLayout.VERTICAL
                addView(head, LinearLayout.LayoutParams(match, wrap))
                addView(said, LinearLayout.LayoutParams(match, wrap))
            }
            said.minLines = 1
            said.maxLines = Int.MAX_VALUE
            root.addView(LinearLayout(place).apply {
                orientation = LinearLayout.VERTICAL
                setBackgroundColor(GROUND)
                addView(ScrollView(place).apply { isFocusable = false; addView(words) }, LinearLayout.LayoutParams(match, 0, 1f))
                addView(keys, LinearLayout.LayoutParams(match, wrap))
            }, LinearLayout.LayoutParams(dp(SIDE_DP), match))
        } else {
            root.orientation = LinearLayout.VERTICAL
            head.setBackgroundColor(GROUND)
            root.addView(head, LinearLayout.LayoutParams(match, wrap))
            root.addView(board, LinearLayout.LayoutParams(match, 0, 1f))
            // Always two lines high, so that the picture stays where it is as text comes.
            said.minLines = 2
            said.maxLines = 2
            root.addView(LinearLayout(place).apply {
                orientation = LinearLayout.VERTICAL
                setBackgroundColor(GROUND)
                addView(said, LinearLayout.LayoutParams(match, wrap))
                addView(keys, LinearLayout.LayoutParams(match, wrap))
            }, LinearLayout.LayoutParams(match, wrap))
        }
        board.invalidate()
    }

    /** Reads the box in hand, a moment after it was last changed. */
    private fun readSoon(after: Long = 250) {
        later.removeCallbacks(tryLater)
        later.postDelayed(tryLater, after)
    }

    /** The box in hand to the console's other screen, at the same place there. */
    private fun otherScreen() {
        if (chosen !in areas.indices) return
        untouched = false
        areas[chosen] = areas[chosen].copy(screen = 1 - areas[chosen].screen)
        paint()
        readSoon()
    }

    private fun save() {
        onSave(OcrGame(on, areas.map { it.fitted() }))
        page?.shut?.invoke()
    }

    private fun hasController() = InputDevice.getDeviceIds().any { id ->
        InputDevice.getDevice(id)?.let { !it.isVirtual && it.supportsSource(InputDevice.SOURCE_GAMEPAD) } == true
    }

    private fun switchAsk() {
        if (chosen !in areas.indices) return
        untouched = false
        areas[chosen] = areas[chosen].copy(ask = !areas[chosen].ask)
        paint()
    }

    private fun next(by: Int) {
        if (areas.isEmpty()) return
        board.letGo()
        chosen = (chosen + by + areas.size) % areas.size
        paint()
        readSoon()
    }

    private fun remove() {
        if (chosen !in areas.indices) return
        board.letGo()
        areas.removeAt(chosen)
        chosen = areas.size - 1
        paint()
        readSoon()
    }

    /** Another area, to be moved into place: the first where a message window is, the rest smaller, at the top. */
    private fun add() {
        if (areas.size >= OcrAreas.MOST) return
        board.letGo()
        areas.add(
            if (areas.isEmpty()) firstBox()
            else OcrArea(.08f, .06f + .16f * ((areas.size - 1) % 4), .4f, .12f, scripted, areas.getOrNull(chosen)?.screen ?: firstBox().screen)
        )
        chosen = areas.size - 1
        untouched = false
        paint()
    }

    // ---- The controller ----

    /** A controller's event that came to the activity instead (the Steam Controller's). */
    fun sendKey(event: KeyEvent): Boolean = page?.key?.invoke(event) ?: false

    fun sendMotion(event: MotionEvent): Boolean = page?.motion?.invoke(event) ?: false

    private fun padMotion(event: MotionEvent): Boolean {
        if (event.source and InputDevice.SOURCE_CLASS_JOYSTICK == 0) return false
        val was = pad.adjusting
        val taken = pad.motion(event)
        if (taken && !was) {
            PadNames.usedBy(event.device)
            steppedAt = 0L
            sayPad()
            board.postOnAnimation(::goOn)
        }
        return taken
    }

    private fun padKey(raw: KeyEvent): Boolean {
        val event = FaceButtons.byPlace(raw, nintendo)
        val down = event.action == KeyEvent.ACTION_DOWN
        val code = event.keyCode
        if (pad.key(code, down)) return true
        if (code !in PAD_KEYS) return false
        if (code == KeyEvent.KEYCODE_BUTTON_A && !pad.adjusting) return false // the key in hand's
        if (code == KeyEvent.KEYCODE_BUTTON_B) {
            if (!pad.adjusting && !swallowB) return false // the system's way back, as with the keys
            if (!down) {
                swallowB = false
                return true
            }
        }
        if (!down || event.repeatCount > 0) return true
        PadNames.usedBy(event.device)
        when (code) {
            KeyEvent.KEYCODE_BUTTON_B -> {
                swallowB = true // its release closes nothing
                pad.leave()
                takeFocus()
                sayPad()
            }
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_START -> save()
            KeyEvent.KEYCODE_BUTTON_L1 -> next(-1)
            KeyEvent.KEYCODE_BUTTON_R1 -> next(1)
            KeyEvent.KEYCODE_BUTTON_X -> add()
            KeyEvent.KEYCODE_BUTTON_Y -> switchAsk()
            KeyEvent.KEYCODE_BUTTON_SELECT -> remove()
        }
        return true
    }

    private var swallowB = false

    /** A frame of the area moved or sized, for as long as the controller has it. */
    private fun goOn() {
        if (page == null || !pad.adjusting) return
        val now = SystemClock.uptimeMillis()
        val seconds = if (steppedAt == 0L) 0f else (now - steppedAt) / 1000f
        steppedAt = now
        val hand = areas.getOrNull(chosen) ?: firstBox()
        val picture = layout.picture(hand.screen) ?: Rect(0, 0, layout.width, layout.height)
        val changed = padLogic.step(pad.input, seconds, picture.width().toFloat() / picture.height().coerceAtLeast(1), hand)?.copy(screen = hand.screen)
        if (changed != null) {
            if (chosen in areas.indices) {
                areas[chosen] = changed
            } else {
                areas.add(changed)
                chosen = areas.size - 1
            }
            untouched = false
            paint()
            // Read once it stands still, as on the desktop.
            readSoon(600)
        }
        board.postOnAnimation(::goOn)
    }

    /** The line at the top: what the controller's buttons do now. */
    private fun sayPad() {
        val names = PadNames.current(activity)
        head.text = if (!pad.adjusting) activity.getString(R.string.ocr_setup_hint) + if (hasController()) " " + activity.getString(R.string.ocr_setup_hint_pad) else ""
        else activity.getString(R.string.ocr_setup_pad, names.west, names.north, names.l1, names.r1, names.south, names.east)
    }

    private fun key(row: ViewGroup, label: String, act: () -> Unit): TextView {
        val view = TextView(place).apply {
            text = label.uppercase()
            typeface = Typeface.MONOSPACE
            textSize = 13f
            letterSpacing = .08f
            gravity = Gravity.CENTER
            setTextColor(TEXT)
            maxLines = 1
            setPadding(dp(10), 0, dp(10), 0)
            isFocusable = true
            isClickable = true
            setOnClickListener { act() }
            setOnFocusChangeListener { _, _ -> paintKey(this) }
        }
        row.addView(view)
        paintKey(view)
        return view
    }

    private fun paintKey(view: TextView) {
        val focused = view.isFocused
        view.background = GradientDrawable().apply {
            setColor(if (focused) 0x55ECE5D3 else Color.TRANSPARENT)
            setStroke(1, 0x66ECE5D3)
        }
    }

    /** Beside the picture, how to draw is said until an area is drawn; then the room is the read text's. */
    private fun sayHint() {
        head.visibility = if (beside && areas.isNotEmpty() && !hasController()) View.GONE else View.VISIBLE
    }

    private fun paint() {
        sayHint()
        onKey?.text = activity.getString(if (on) R.string.ocr_setup_read_on else R.string.ocr_setup_read_off).uppercase()
        val box = areas.getOrNull(chosen)
        askKey.alpha = if (box == null) .4f else 1f
        askKey.text = activity.getString(if (box?.ask == true) R.string.ocr_setup_on_request_on else R.string.ocr_setup_on_request).uppercase()
        screenKey?.let { key ->
            key.alpha = if (box == null) .4f else 1f
            key.text = activity.getString(if (box?.screen == 1) R.string.ocr_setup_to_upper else R.string.ocr_setup_to_lower).uppercase()
        }
        board.invalidate()
    }

    private fun tryIt() {
        later.removeCallbacks(tryLater)
        val box = areas.getOrNull(chosen)
        val look = when {
            box != null -> listOf(box.fitted())
            areas.isNotEmpty() -> areas.filter { !it.ask }.ifEmpty { areas }
            scripted -> {
                tries++
                said.text = activity.getString(R.string.ocr_setup_read_here)
                return
            }
            else -> listOf(firstBox())
        }
        said.text = activity.getString(R.string.ocr_setup_reading)
        val turn = ++tries
        if (reader.isShutdown) return
        reader.execute {
            if (turn != tries) return@execute // another was asked for meanwhile
            val answer = try {
                read(look).ifEmpty { activity.getString(R.string.ocr_nothing) }
            } catch (e: Exception) {
                activity.getString(R.string.ocr_failed, e.message ?: e.javaClass.simpleName)
            }
            activity.runOnUiThread { if (turn == tries) said.text = answer } // the newest one asked for
        }
    }

    private fun dp(value: Int) = (value * density).toInt()

    /** The picture held still and the boxes over it, drawn and moved by a finger. */
    private inner class Board(context: Context) : View(context) {
        private val shown = RectF()

        /** The part of the frame that is drawn: the game's screens, without what is black round them. */
        private val part = Rect().also { all -> layout.screens.forEach { all.union(layout.picture(it)!!) } }
            .also { if (it.isEmpty) it.set(0, 0, frame.width, frame.height) else it.intersect(0, 0, frame.width, frame.height) }
        private val bitmapPaint = Paint(Paint.FILTER_BITMAP_FLAG)
        private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = 2 * density }
        private val fill = Paint().apply { style = Paint.Style.FILL }
        private val label = Paint(Paint.ANTI_ALIAS_FLAG).apply { textSize = 12 * density; typeface = Typeface.MONOSPACE }
        private var mode = 0 // 0 nothing, 1 drawing, 2 moving, 3 resizing
        private var downX = 0f
        private var downY = 0f
        private var before: OcrArea? = null

        /** The screen that the box in the finger's hand is on. */
        private var screen = 0

        /** Ends a drag whose finger is still down: a key is about to change the areas under it. */
        fun letGo() {
            if (mode == 0) return
            mode = 0
            before = null
            areas.getOrNull(chosen)?.let { areas[chosen] = it.fitted() }
        }

        /** One of the game's screens on this view. */
        private fun screenOnView(screen: Int): RectF {
            val scale = minOf(width.toFloat() / part.width(), height.toFloat() / part.height())
            val w = part.width() * scale
            val h = part.height() * scale
            shown.set((width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2)
            val picture = layout.picture(screen) ?: return RectF(shown)
            return RectF(
                shown.left + (picture.left - part.left) * scale, shown.top + (picture.top - part.top) * scale,
                shown.left + (picture.right - part.left) * scale, shown.top + (picture.bottom - part.top) * scale
            )
        }

        private fun onView(area: OcrArea): RectF {
            val at = screenOnView(area.screen)
            return RectF(at.left + area.x * at.width(), at.top + area.y * at.height(), at.left + area.right * at.width(), at.top + area.bottom * at.height())
        }

        /** The screen at a point of this view: the one it is in, or the nearest. */
        private fun screenAt(x: Float, y: Float): Int = layout.screens.minByOrNull { screen ->
            val at = screenOnView(screen)
            maxOf(at.left - x, x - at.right, 0f) + maxOf(at.top - y, y - at.bottom, 0f)
        } ?: 0

        override fun onDraw(canvas: Canvas) {
            if (width <= 0 || height <= 0) return
            screenOnView(0)
            canvas.drawBitmap(frame, part, shown, bitmapPaint)
            // The picture a little dimmed, so that the boxes stand out.
            fill.color = 0x55000000
            canvas.drawRect(shown, fill)
            val drawn = if (areas.isEmpty() && !scripted) listOf(firstBox()) else areas
            drawn.forEachIndexed { index, area ->
                val box = onView(area)
                val isChosen = index == chosen
                val colour = if (area.ask) ASK else if (isChosen) CHOSEN else BOX
                line.color = colour
                line.pathEffect = if (areas.isEmpty()) DashPathEffect(floatArrayOf(10 * density, 6 * density), 0f) else null
                canvas.drawRect(box, line)
                if (isChosen) {
                    fill.color = colour
                    val r = HANDLE * density
                    canvas.drawRect(box.right - r, box.bottom - r, box.right + r * .4f, box.bottom + r * .4f, fill)
                }
                label.color = colour
                val name = when {
                    areas.isEmpty() -> context.getString(R.string.ocr_setup_default_box)
                    area.ask -> context.getString(R.string.ocr_setup_on_request)
                    else -> context.getString(R.string.ocr_setup_box, index + 1)
                }
                // Inside the box where there is no room over it.
                canvas.drawText(name, box.left + 4 * density, if (box.top < 18 * density) box.top + 14 * density else box.top - 5 * density, label)
            }
        }

        /** The area shown before any was drawn, while a finger may be drawing the first: a tap puts it back. */
        private var ready: List<OcrArea> = emptyList()

        override fun onTouchEvent(event: MotionEvent): Boolean {
            if (event.actionMasked == MotionEvent.ACTION_DOWN) {
                val handle = areas.getOrNull(chosen)?.takeIf { nearCorner(event, it) }
                screen = handle?.screen ?: areas.lastOrNull { onView(it).contains(event.x, event.y) }?.screen ?: screenAt(event.x, event.y)
            }
            val at = screenOnView(screen)
            if (at.width() <= 0f || at.height() <= 0f) return false
            val x = ((event.x - at.left) / at.width()).coerceIn(0f, 1f)
            val y = ((event.y - at.top) / at.height()).coerceIn(0f, 1f)
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    downX = x
                    downY = y
                    later.removeCallbacks(tryLater)
                    mode = when {
                        areas.getOrNull(chosen)?.let { nearCorner(event, it) } == true -> 3
                        else -> {
                            // The area shown before any was drawn covers where most games have their text:
                            // a drag over it draws one there rather than moving it.
                            ready = if (untouched) areas.toList() else emptyList()
                            val inside = areas.indices.lastOrNull { !untouched && onView(areas[it]).contains(event.x, event.y) }
                            if (inside != null) {
                                chosen = inside
                                2
                            } else if (areas.size < OcrAreas.MOST) {
                                if (untouched) areas.clear()
                                areas.add(OcrArea(x, y, 0f, 0f, scripted, screen))
                                chosen = areas.size - 1
                                1
                            } else {
                                0
                            }
                        }
                    }
                    before = areas.getOrNull(chosen)
                    untouched = false
                    paint()
                }
                MotionEvent.ACTION_MOVE -> {
                    val was = before ?: return true
                    areas[chosen] = when (mode) {
                        1 -> OcrArea(minOf(downX, x), minOf(downY, y), abs(x - downX), abs(y - downY), was.ask, screen)
                        2 -> was.copy(x = (was.x + x - downX).coerceIn(0f, 1f - was.width), y = (was.y + y - downY).coerceIn(0f, 1f - was.height))
                        3 -> was.copy(width = (x - was.x).coerceAtLeast(OcrArea.SMALLEST), height = (y - was.y).coerceAtLeast(OcrArea.SMALLEST))
                        else -> return true
                    }
                    invalidate()
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    if (mode == 0) return true
                    val box = areas.getOrNull(chosen)
                    // A tap on nothing draws no box.
                    if (mode == 1 && box != null && (box.width < OcrArea.SMALLEST || box.height < OcrArea.SMALLEST)) {
                        areas.removeAt(chosen)
                        if (areas.isEmpty() && ready.isNotEmpty()) {
                            areas.addAll(ready)
                            untouched = true
                        }
                        chosen = areas.size - 1
                    } else if (box != null) {
                        areas[chosen] = box.fitted()
                    }
                    mode = 0
                    before = null
                    paint()
                    readSoon()
                }
            }
            return true
        }

        private fun nearCorner(event: MotionEvent, area: OcrArea): Boolean {
            val box = onView(area)
            val reach = HANDLE * 2 * density
            return abs(event.x - box.right) < reach && abs(event.y - box.bottom) < reach
        }
    }

    private companion object {
        const val GROUND = 0xFF101A3A.toInt()

        /** Lower than this and wider than high, the screen has the keys beside the picture. */
        const val SHORT_DP = 480
        const val SIDE_DP = 212
        const val TEXT = 0xFFECE5D3.toInt()
        const val BOX = 0xFFECE5D3.toInt()
        const val CHOSEN = 0xFFD9472B.toInt()
        const val ASK = 0xFF6FA8DC.toInt()
        const val HANDLE = 9
        val PAD_KEYS = setOf(
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_X,
            KeyEvent.KEYCODE_BUTTON_Y, KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1
        )
    }
}
