// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.app.Activity
import android.app.Dialog
import android.content.Context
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
import android.view.Gravity
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.TextView
import io.github.sommepo.furoshiki.FaceButtons
import io.github.sommepo.furoshiki.R
import io.github.sommepo.furoshiki.reader.ui.PadNames
import kotlin.concurrent.thread
import kotlin.math.abs

/**
 * Setting a game's text areas up, over the game held still: its picture as it was, a box dragged
 * over the text with a finger (more boxes for a name or a second window; a box read only when
 * asked for, for a menu), what OCR reads in them tried at once, and kept for the game by its ID.
 * With a controller a box of a message window's shape is there to begin with: the left stick or
 * the d-pad moves it and the right stick sizes it ([OcrPadState]); until a stick is pushed, the
 * d-pad and A work the keys along the foot.
 */
class OcrSetup(
    private val activity: Activity,
    /** The game's picture as it stood, a copy of the whole surface. */
    private val frame: Bitmap,
    /** Where the game's picture is in [frame], in its pixels. */
    private val picture: Rect,
    start: OcrGame,
    /** Reads [areas] in [frame] (off the main thread); throws with what went wrong. */
    private val read: (List<OcrArea>) -> OcrRead,
    private val onSave: (OcrGame) -> Unit,
    private val onClosed: () -> Unit,
    /**
     * A game script reads the game too: the areas are extra text (menus, descriptions), each new
     * one read on request until switched, with no switch for the game and no lower third where
     * none is drawn.
     */
    private val scripted: Boolean = false,
    private val padLogic: OcrPadLogic = NativeOcrPad,
) {
    private val density = activity.resources.displayMetrics.density
    private val areas = start.areas.map { it }.toMutableList()
    private var on = scripted || start.on || start.areas.isEmpty()
    private var chosen = if (areas.isEmpty()) -1 else 0
    private lateinit var board: Board
    private lateinit var said: TextView
    private var onKey: TextView? = null
    private lateinit var askKey: TextView
    private lateinit var head: TextView
    private var dialog: Dialog? = null
    private val pad = OcrPadState()
    /** The box that was there to begin with, not yet changed: a finger that draws one takes its place. */
    private var untouched = false
    private var steppedAt = 0L
    private val nintendo = FaceButtons.nintendo(activity)
    private var tries = 0
    private val tryLater = Runnable { tryIt() }

    fun show() {
        val dialog = object : Dialog(activity, android.R.style.Theme_Black_NoTitleBar_Fullscreen) {
            override fun dispatchKeyEvent(event: KeyEvent): Boolean = padKey(event) || super.dispatchKeyEvent(event)
            override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean = padMotion(event) || super.dispatchGenericMotionEvent(event)
        }
        this.dialog = dialog
        padLogic.open()
        if (scripted && areas.isEmpty() && hasController()) {
            areas.add(OcrArea.LOWER_THIRD.copy(ask = true))
            chosen = 0
            untouched = true
        }
        val root = FrameLayout(activity)
        root.setBackgroundColor(Color.BLACK)
        board = Board(activity)
        root.addView(board, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))

        head = TextView(activity).apply {
            text = activity.getString(R.string.ocr_setup_hint)
            setTextColor(TEXT)
            textSize = 14f
            setPadding(dp(12), dp(8), dp(12), dp(8))
            background = GradientDrawable().apply { setColor(0xCC101A3A.toInt()); cornerRadius = dp(8).toFloat() }
        }
        root.addView(head, FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP or Gravity.CENTER_HORIZONTAL).apply {
            topMargin = dp(10)
        })

        val foot = LinearLayout(activity).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(0xE6101A3A.toInt())
            setPadding(dp(8), dp(6), dp(8), dp(8))
        }
        said = TextView(activity).apply {
            setTextColor(TEXT)
            textSize = 16f
            setPadding(dp(6), dp(2), dp(6), dp(6))
            text = activity.getString(R.string.ocr_setup_try_hint)
            maxLines = 3
        }
        foot.addView(said)
        val keys = LinearLayout(activity).apply { orientation = LinearLayout.HORIZONTAL }
        // Save and Cancel first: the row scrolls sideways on a narrow screen, and the two that
        // leave the screen must never be the ones out of sight.
        key(keys, activity.getString(R.string.ocr_setup_save)) { save() }
        key(keys, activity.getString(android.R.string.cancel)) { dialog.dismiss() }
        if (!scripted) onKey = key(keys, "") { on = !on; paint() }
        key(keys, activity.getString(R.string.ocr_setup_try)) { tryIt() }
        key(keys, activity.getString(R.string.ocr_setup_lower_third)) {
            if (areas.size < OcrAreas.MOST) {
                areas.add(OcrArea.LOWER_THIRD.copy(ask = scripted))
                chosen = areas.size - 1
                paint()
            }
        }
        askKey = key(keys, activity.getString(R.string.ocr_setup_on_request)) { switchAsk() }
        key(keys, activity.getString(R.string.ocr_setup_next_box)) { next(1) }
        key(keys, activity.getString(R.string.ocr_setup_remove)) { remove() }
        foot.addView(HorizontalScrollView(activity).apply {
            // The bar stays in sight: it is what says there are more keys to the side.
            isHorizontalScrollBarEnabled = true
            isScrollbarFadingEnabled = false
            addView(keys)
        })
        root.addView(foot, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM))

        dialog.setContentView(root)
        dialog.setOnDismissListener {
            this.dialog = null
            pad.leave()
            board.removeCallbacks(tryLater)
            frame.recycle()
            onClosed()
        }
        dialog.show()
        paint()
        // A controller starts on the game's switch, or beside a script on the area's on request.
        (onKey ?: askKey).requestFocus()
    }

    private fun save() {
        onSave(OcrGame(on, areas.map { it.fitted() }))
        dialog?.dismiss()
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
        chosen = (chosen + by + areas.size) % areas.size
        paint()
    }

    private fun remove() {
        if (chosen !in areas.indices) return
        areas.removeAt(chosen)
        chosen = areas.size - 1
        paint()
    }

    /** Another area, to be moved into place: the first where a message window is, the rest smaller, at the top. */
    private fun add() {
        if (areas.size >= OcrAreas.MOST) return
        areas.add(
            if (areas.isEmpty()) OcrArea.LOWER_THIRD.copy(ask = scripted)
            else OcrArea(.08f, .06f + .16f * ((areas.size - 1) % 4), .4f, .12f, scripted)
        )
        chosen = areas.size - 1
        untouched = false
        paint()
    }

    // ---- The controller ----

    /** A controller's event that came to the activity instead (the Steam Controller's). */
    fun sendKey(event: KeyEvent): Boolean = dialog?.dispatchKeyEvent(event) ?: false

    fun sendMotion(event: MotionEvent): Boolean = dialog?.dispatchGenericMotionEvent(event) ?: false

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
                (onKey ?: askKey).requestFocus()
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
        if (dialog == null || !pad.adjusting) return
        val now = SystemClock.uptimeMillis()
        val seconds = if (steppedAt == 0L) 0f else (now - steppedAt) / 1000f
        steppedAt = now
        val hand = areas.getOrNull(chosen) ?: OcrArea.LOWER_THIRD.copy(ask = scripted)
        val changed = padLogic.step(pad.input, seconds, picture.width().toFloat() / picture.height().coerceAtLeast(1), hand)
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
            board.removeCallbacks(tryLater)
            board.postDelayed(tryLater, 600)
        }
        board.postOnAnimation(::goOn)
    }

    /** The line at the top: what the controller's buttons do now. */
    private fun sayPad() {
        val names = PadNames.current(activity)
        head.text = if (!pad.adjusting) activity.getString(R.string.ocr_setup_hint)
        else activity.getString(R.string.ocr_setup_pad, names.west, names.north, names.l1, names.r1, names.south, names.east)
    }

    private fun key(row: LinearLayout, label: String, act: () -> Unit): TextView {
        val view = TextView(activity).apply {
            text = label.uppercase()
            typeface = Typeface.MONOSPACE
            textSize = 13f
            letterSpacing = .08f
            gravity = Gravity.CENTER
            setTextColor(TEXT)
            setPadding(dp(14), 0, dp(14), 0)
            isFocusable = true
            isClickable = true
            setOnClickListener { act() }
            setOnFocusChangeListener { _, _ -> paintKey(this) }
        }
        row.addView(view, LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(48)).apply { marginEnd = dp(6) })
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

    private fun paint() {
        onKey?.text = activity.getString(if (on) R.string.ocr_setup_read_on else R.string.ocr_setup_read_off).uppercase()
        val box = areas.getOrNull(chosen)
        askKey.alpha = if (box == null) .4f else 1f
        askKey.text = activity.getString(if (box?.ask == true) R.string.ocr_setup_on_request_on else R.string.ocr_setup_on_request).uppercase()
        board.invalidate()
    }

    private fun tryIt() {
        val box = areas.getOrNull(chosen)
        val look = when {
            box != null -> listOf(box.fitted())
            areas.isNotEmpty() -> areas.filter { !it.ask }.ifEmpty { areas }
            scripted -> {
                said.text = activity.getString(R.string.ocr_setup_try_hint)
                return
            }
            else -> listOf(OcrArea.LOWER_THIRD)
        }
        said.text = activity.getString(R.string.ocr_setup_reading)
        val turn = ++tries
        thread(name = "OcrTry") {
            val answer = try {
                read(look).text.ifEmpty { activity.getString(R.string.ocr_nothing) }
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
        private val bitmapPaint = Paint(Paint.FILTER_BITMAP_FLAG)
        private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = 2 * density }
        private val fill = Paint().apply { style = Paint.Style.FILL }
        private val label = Paint(Paint.ANTI_ALIAS_FLAG).apply { textSize = 12 * density; typeface = Typeface.MONOSPACE }
        private var mode = 0 // 0 nothing, 1 drawing, 2 moving, 3 resizing
        private var downX = 0f
        private var downY = 0f
        private var before: OcrArea? = null

        /** The game's picture on this view. */
        private fun pictureOnView(): RectF {
            val scale = minOf(width.toFloat() / frame.width, height.toFloat() / frame.height)
            val w = frame.width * scale
            val h = frame.height * scale
            shown.set((width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2)
            return RectF(
                shown.left + picture.left * scale, shown.top + picture.top * scale,
                shown.left + picture.right * scale, shown.top + picture.bottom * scale
            )
        }

        private fun onView(area: OcrArea, at: RectF) =
            RectF(at.left + area.x * at.width(), at.top + area.y * at.height(), at.left + area.right * at.width(), at.top + area.bottom * at.height())

        override fun onDraw(canvas: Canvas) {
            val at = pictureOnView()
            canvas.drawBitmap(frame, null, shown, bitmapPaint)
            // The picture outside the boxes a little dimmed, so the boxes stand out.
            fill.color = 0x55000000
            canvas.drawRect(at, fill)
            val drawn = if (areas.isEmpty() && !scripted) listOf(OcrArea.LOWER_THIRD) else areas
            drawn.forEachIndexed { index, area ->
                val box = onView(area, at)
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
                canvas.drawText(name, box.left + 4 * density, box.top - 5 * density, label)
            }
        }

        override fun onTouchEvent(event: MotionEvent): Boolean {
            val at = pictureOnView()
            if (at.width() <= 0f || at.height() <= 0f) return false
            val x = ((event.x - at.left) / at.width()).coerceIn(0f, 1f)
            val y = ((event.y - at.top) / at.height()).coerceIn(0f, 1f)
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    downX = x
                    downY = y
                    val current = areas.getOrNull(chosen)
                    val box = current?.let { onView(it, at) }
                    val reach = HANDLE * 2 * density
                    mode = when {
                        box != null && abs(event.x - box.right) < reach && abs(event.y - box.bottom) < reach -> 3
                        else -> {
                            val inside = areas.indices.lastOrNull { onView(areas[it], at).contains(event.x, event.y) }
                            if (inside != null) {
                                chosen = inside
                                2
                            } else if (areas.size < OcrAreas.MOST) {
                                if (untouched) areas.clear()
                                areas.add(OcrArea(x, y, 0f, 0f, scripted))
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
                        1 -> OcrArea(minOf(downX, x), minOf(downY, y), abs(x - downX), abs(y - downY), was.ask)
                        2 -> was.copy(x = (was.x + x - downX).coerceIn(0f, 1f - was.width), y = (was.y + y - downY).coerceIn(0f, 1f - was.height))
                        3 -> was.copy(width = (x - was.x).coerceAtLeast(OcrArea.SMALLEST), height = (y - was.y).coerceAtLeast(OcrArea.SMALLEST))
                        else -> return true
                    }
                    invalidate()
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    val box = areas.getOrNull(chosen)
                    // A tap on nothing draws no box.
                    if (mode == 1 && box != null && (box.width < OcrArea.SMALLEST || box.height < OcrArea.SMALLEST)) {
                        areas.removeAt(chosen)
                        chosen = areas.size - 1
                    } else if (box != null) {
                        areas[chosen] = box.fitted()
                    }
                    mode = 0
                    before = null
                    paint()
                }
            }
            return true
        }
    }

    private companion object {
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
