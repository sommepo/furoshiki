// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.graphics.ColorUtils
import kotlin.math.abs
import org.readers.app.R

/**
 * How a second display that shows no game is divided. The thumbs of hands that hold the device reach
 * its foot, so what is touched most is there. From the foot: the line itself ([body]), a strip with
 * the session's figures, the text's size and the button that pauses the figures, a handle, and the
 * trackpad in the room that is left ([taken]).
 *
 * The handle stops at three places ([Stop]): at the foot with the line put away, over the line, and at
 * the top, where every line of the game fills the display and there is no trackpad. It is dragged
 * from one to another; a tap folds the line, and the arrow in the strip goes to the top and back.
 *
 * The parts are laid out once and stay as they are: only their places move, so the line rises from
 * the foot and sinks back into it as the trackpad gives way, without a layout on the way. The last
 * line of all lines lies exactly where the line alone does, so the ones before it come into sight over it.
 */
@SuppressLint("ViewConstructor")
class LowerDesk(
    private val overlay: FrameLayout,
    private val body: LinearLayout,
    /** The button beside the figures: pause the statistics, or go on with them. */
    private val onPause: () -> Unit,
    /** Minus or plus was pressed: the text is to be larger, or smaller. */
    private val onSize: (larger: Boolean) -> Unit,
    /** The handle or the arrow was tapped, or the handle dragged: it is to stop there. */
    private val onStop: (Stop) -> Unit,
    /** Makes the list of all lines, each time it is needed; [LowerDesk] lets it go. */
    private val makeStream: () -> BacklogView,
    /** The trackpad's lower edge moved. */
    private val onMoved: () -> Unit,
) {
    /** Where the handle rests: the line put away, the line shown, all lines shown. */
    enum class Stop { FOLDED, LINE, STREAM }

    private val context: Context = overlay.context
    val look = ReaderFaces.look(context)

    private val strip = dp(STRIP_DP)
    private val grip = dp(GRIP_DP)

    private val figures = TextView(context).apply {
        typeface = ReaderFaces.mono(context)
        letterSpacing = .06f
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
        gravity = Gravity.CENTER_VERTICAL
        maxLines = 1
        ellipsize = TextUtils.TruncateAt.END
        setPadding(0, 0, dp(12f), 0)
    }

    /** Two bars in a frame, or a triangle while the statistics are paused. Only this pauses them, never the figures. */
    private val pause: View = object : View(context) {
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
        private val play = Path()

        override fun onDraw(canvas: Canvas) {
            val x = width / 2f
            val y = height / 2f
            val unit = dp(1f).toFloat()
            val colour = if (statsPaused) look.paused else look.ink
            paint.color = ColorUtils.setAlphaComponent(colour, if (isPressed) 255 else if (statsPaused) 178 else 90)
            paint.style = Paint.Style.STROKE
            paint.strokeWidth = unit
            canvas.drawRect(x - 24 * unit, y - 15 * unit, x + 24 * unit, y + 15 * unit, paint)
            paint.style = Paint.Style.FILL
            if (isPressed) {
                paint.color = ColorUtils.setAlphaComponent(colour, 30)
                canvas.drawRect(x - 24 * unit, y - 15 * unit, x + 24 * unit, y + 15 * unit, paint)
            }
            paint.color = colour
            if (statsPaused) {
                play.rewind()
                play.moveTo(x - 4 * unit, y - 6 * unit)
                play.lineTo(x + 6 * unit, y)
                play.lineTo(x - 4 * unit, y + 6 * unit)
                play.close()
                canvas.drawPath(play, paint)
            } else {
                canvas.drawRect(x - 5 * unit, y - 6 * unit, x - 2 * unit, y + 6 * unit, paint)
                canvas.drawRect(x + 2 * unit, y - 6 * unit, x + 5 * unit, y + 6 * unit, paint)
            }
        }

        override fun drawableStateChanged() {
            super.drawableStateChanged()
            invalidate()
        }
    }.apply {
        isClickable = true
        isFocusable = true
        visibility = View.GONE
        setOnClickListener { onPause() }
    }
    private var statsPaused = false

    /** One half of the frame with minus and plus in it, which it shares with the other. */
    private inner class SizeKey(private val larger: Boolean) : View(context) {
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG)

        init {
            isClickable = true
            isFocusable = true
            visibility = View.INVISIBLE
            contentDescription = context.getString(if (larger) R.string.reader_text_larger else R.string.reader_text_smaller)
            setOnClickListener { onSize(larger) }
        }

        override fun onDraw(canvas: Canvas) {
            val unit = dp(1f).toFloat()
            val y = height / 2f
            // The two frames meet, and the line between them is drawn once, by the left one.
            val left = if (larger) 0f else width - SIZE_FRAME_DP * unit
            val right = if (larger) SIZE_FRAME_DP * unit else width - unit / 2
            val colour = if (statsPaused) look.paused else look.ink
            if (isPressed) {
                paint.style = Paint.Style.FILL
                paint.color = ColorUtils.setAlphaComponent(colour, 30)
                canvas.drawRect(left, y - 15 * unit, right, y + 15 * unit, paint)
            }
            paint.style = Paint.Style.STROKE
            paint.strokeWidth = unit
            paint.color = ColorUtils.setAlphaComponent(colour, if (statsPaused) 178 else 90)
            canvas.drawLine(left, y - 15 * unit, right, y - 15 * unit, paint)
            canvas.drawLine(left, y + 15 * unit, right, y + 15 * unit, paint)
            if (!larger) canvas.drawLine(left, y - 15 * unit, left, y + 15 * unit, paint)
            canvas.drawLine(right, y - 15 * unit, right, y + 15 * unit, paint)
            paint.strokeWidth = 2 * unit
            paint.color = ColorUtils.setAlphaComponent(colour, if (isEnabled) 255 else 70)
            val x = (left + right) / 2
            canvas.drawLine(x - 6 * unit, y, x + 6 * unit, y, paint)
            if (larger) canvas.drawLine(x, y - 6 * unit, x, y + 6 * unit, paint)
        }

        override fun drawableStateChanged() {
            super.drawableStateChanged()
            invalidate()
        }
    }

    private val smaller = SizeKey(larger = false)
    private val larger = SizeKey(larger = true)

    /** Whether the text can still be made smaller, and larger. */
    fun sizes(smaller: Boolean, larger: Boolean) {
        this.smaller.isEnabled = smaller
        this.larger.isEnabled = larger
    }

    /** Points up while the lines can go to the top, and down once they are there; it turns with the drawer. */
    private val arrow: View = object : View(context) {
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeCap = Paint.Cap.SQUARE
            strokeWidth = dp(2f).toFloat()
        }
        private val shape = Path()

        override fun onDraw(canvas: Canvas) {
            val line = if (open) body.height.toFloat() else 0f
            val way = if (room > line) ((edge.at - line) / (room - line)).coerceIn(0f, 1f) else 0f
            val x = dp(ARROW_AT_DP).toFloat()
            val y = height / 2f
            val wide = dp(6f).toFloat()
            val tall = dp(3f) * (1 - 2 * way)
            paint.color = if (isPressed) look.ink else look.muted
            shape.rewind()
            shape.moveTo(x - wide, y + tall)
            shape.lineTo(x, y - tall)
            shape.lineTo(x + wide, y + tall)
            canvas.drawPath(shape, paint)
        }

        override fun drawableStateChanged() {
            super.drawableStateChanged()
            invalidate()
        }
    }.apply {
        isClickable = true
        isFocusable = true
        visibility = View.INVISIBLE
        setOnClickListener { onStop(if (stop == Stop.STREAM) Stop.LINE else Stop.STREAM) }
    }

    private val header = LinearLayout(context).apply {
        orientation = LinearLayout.HORIZONTAL
        setBackgroundColor(look.ground)
        isClickable = true
        setOnTouchListener(Drag { })
        addView(arrow, LinearLayout.LayoutParams(dp(ARROW_DP), MATCH))
        addView(figures, LinearLayout.LayoutParams(0, MATCH, 1f))
        addView(smaller, LinearLayout.LayoutParams(dp(SIZE_DP), MATCH))
        addView(larger, LinearLayout.LayoutParams(dp(SIZE_DP), MATCH))
        addView(pause, LinearLayout.LayoutParams(dp(PAUSE_DP), MATCH))
    }

    /** The bar over the strip and the line, under the ink rule that the trackpad ends at. */
    private val handle: View = object : View(context) {
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG)

        override fun onDraw(canvas: Canvas) {
            paint.color = look.muted
            val wide = dp(40f) / 2f
            val thick = dp(3f).toFloat()
            val middle = (height - thick) / 2f
            canvas.drawRect(width / 2f - wide, middle, width / 2f + wide, middle + thick, paint)
            // Where there is no trackpad over it, there is nothing to part it from.
            if (atTop) return
            paint.color = look.ink
            canvas.drawRect(0f, 0f, width.toFloat(), dp(2f).toFloat(), paint)
        }

        override fun performClick(): Boolean {
            super.performClick()
            onStop(if (stop == Stop.LINE) Stop.FOLDED else Stop.LINE)
            return true
        }
    }.apply {
        setBackgroundColor(look.ground)
        isClickable = true
        isFocusable = true
        setOnTouchListener(Drag { performClick() })
    }

    /** Drags the edge from one stop to another, by the handle or by the strip under it. */
    private inner class Drag(private val tap: () -> Unit) : View.OnTouchListener {
        private val slop = ViewConfiguration.get(context).scaledTouchSlop
        private var downY = 0f
        private var from = 0f
        private var dragged = false

        @SuppressLint("ClickableViewAccessibility")
        override fun onTouch(view: View, event: MotionEvent): Boolean {
            // In the display's coordinates: what is held moves under the finger.
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    downY = event.rawY
                    from = edge.at
                    dragged = false
                }
                MotionEvent.ACTION_MOVE -> {
                    // Up brings the line and then all lines, down puts them away.
                    val by = downY - event.rawY
                    if (!dragged && abs(by) > slop && covered == 0 && body.height > 0) {
                        dragged = true
                        sliding = true
                        body.visibility = View.VISIBLE
                    }
                    if (dragged) {
                        val to = (from + by).coerceIn(0f, room)
                        if (to > body.height) needStream()
                        edge.go(to, glide = false)
                    }
                }
                MotionEvent.ACTION_UP -> if (dragged) {
                    val wanted = stopAt(edge.at, up = edge.at > from)
                    if (wanted != stop) onStop(wanted) else settle(glide = true)
                } else tap()
                MotionEvent.ACTION_CANCEL -> if (dragged) settle(glide = true)
            }
            return true
        }
    }

    /** Where it goes from [at]: past a quarter of the way to the next stop it goes on; short of that, back. */
    private fun stopAt(at: Float, up: Boolean): Stop {
        val line = body.height.toFloat()
        val (low, high) = if (at > line) Stop.LINE to Stop.STREAM else Stop.FOLDED to Stop.LINE
        val from = if (at > line) line else 0f
        val part = ((if (at > line) room else line) - from) / 4
        return if (at > (if (up) from + part else from + 3 * part)) high else low
    }

    /** There is a line to show; without one the arrow has nowhere to go. */
    var hasLine = false
        set(value) {
            field = value
            arrow.visibility = if (value) View.VISIBLE else View.INVISIBLE
        }

    /** Where it stops now. */
    var stop = Stop.FOLDED
        private set

    /** The line is shown, alone or with all before it. */
    val open: Boolean get() = stop != Stop.FOLDED

    /** All lines, from the moment that they are wanted until they have gone again. */
    var stream: BacklogView? = null
        private set

    /** How far the edge can go: the strip and the handle stay on the display. */
    private val room: Float get() = (overlay.height - strip - grip).toFloat()

    /** How much of the display, from its foot, something else lies over (the backlog). */
    private var covered = 0
    private var sliding = false
    private var atTop = false
    private var placed = false
    private val clip = Rect()
    private val streamClip = Rect()

    private val edge: MovingEdge = MovingEdge(context) { at ->
        if (sliding) {
            body.translationY = body.height - at
            body.clipBounds = null
        } else {
            body.translationY = 0f
            clip.set(0, body.height - at.toInt(), body.width, body.height)
            body.clipBounds = clip
        }
        stream?.let {
            // Over the line's height the lines are all there; under it the line goes on alone.
            val tall = at > body.height
            streamClip.set(0, (it.height - at).toInt().coerceAtLeast(0), it.width, it.height)
            it.clipBounds = streamClip
            it.visibility = if (tall) View.VISIBLE else View.INVISIBLE
            body.visibility = if (tall) View.INVISIBLE else View.VISIBLE
        }
        header.translationY = -at
        handle.translationY = -at
        arrow.invalidate()
        if (atTop != at >= room) {
            atTop = at >= room
            handle.invalidate()
        }
        onMoved()
    }

    /** How much of the display, from its foot, is not the trackpad's. */
    val taken: Float get() = if (shown) edge.at + strip + grip else 0f

    /**
     * The same for a popup, which must not lie over the sentence or the figures (the handle may be
     * under it), once the edge has come to rest.
     */
    val lineTaken: Float get() = if (shown) edge.target + strip else 0f

    /** Whether the desk is there at all: not while there is nothing to read. */
    var shown = false
        set(value) {
            field = value
            // Never GONE: this can come in the middle of a layout, which would leave them without a size.
            val now = if (value) View.VISIBLE else View.INVISIBLE
            header.visibility = now
            handle.visibility = now
            if (!value) {
                body.visibility = View.INVISIBLE
                stream?.visibility = View.INVISIBLE
            } else settle(glide = false)
            onMoved()
        }

    /** Puts the parts into the overlay, over what it has so far. */
    fun attach() {
        body.setBackgroundColor(look.ground)
        overlay.addView(body, FrameLayout.LayoutParams(MATCH, WRAP, Gravity.BOTTOM))
        overlay.addView(header, FrameLayout.LayoutParams(MATCH, strip, Gravity.BOTTOM))
        overlay.addView(handle, FrameLayout.LayoutParams(MATCH, grip, Gravity.BOTTOM).apply { bottomMargin = strip })
        body.visibility = View.INVISIBLE
        header.visibility = View.INVISIBLE
        handle.visibility = View.INVISIBLE
        // Another line with more rows or fewer: the edge follows, the last row stands still.
        body.addOnLayoutChangeListener { _, _, top, _, bottom, _, oldTop, _, oldBottom ->
            if (bottom - top == oldBottom - oldTop && placed) return@addOnLayoutChangeListener
            if (!edge.moving) sliding = false
            settle(glide = placed)
            placed = true
        }
        // Another height of the display itself: the top is elsewhere.
        overlay.addOnLayoutChangeListener { _, _, top, _, bottom, _, oldTop, _, oldBottom ->
            if (stop == Stop.STREAM && bottom - top != oldBottom - oldTop) settle(glide = false)
        }
    }

    /** Sends the handle to a stop. [glide]: the player asked for it, so it is seen to go. */
    fun setStop(wanted: Stop, glide: Boolean) {
        handle.contentDescription = context.getString(if (wanted == Stop.LINE) R.string.reader_hide_panel else R.string.reader_show_panel)
        arrow.contentDescription = context.getString(if (wanted == Stop.STREAM) R.string.reader_collapse_panel else R.string.reader_expand_panel)
        // With the line put away there is no text to size.
        val sized = if (wanted == Stop.FOLDED) View.INVISIBLE else View.VISIBLE
        smaller.visibility = sized
        larger.visibility = sized
        if (wanted == stop && (wanted != Stop.STREAM || stream != null)) return
        stop = wanted
        sliding = covered == 0
        // On the way down the last line has to be where the line alone is shown.
        if (wanted == Stop.STREAM) needStream() else stream?.toNewest()
        settle(glide && placed)
    }

    private fun needStream() {
        if (stream != null) return
        val made = makeStream()
        stream = made
        made.visibility = View.INVISIBLE
        overlay.addView(made, overlay.indexOfChild(body) + 1, FrameLayout.LayoutParams(MATCH, MATCH).apply { topMargin = strip + grip })
        // Without a size until the next layout, it cannot be cut to the edge before that.
        made.addOnLayoutChangeListener { _, _, top, _, bottom, _, oldTop, _, oldBottom ->
            if (bottom - top != oldBottom - oldTop && stream === made) edge.again()
        }
    }

    /** Lets the list of all lines go. */
    fun dropStream() {
        val gone = stream ?: return
        stream = null
        gone.release()
        overlay.removeView(gone)
    }

    /** How much of the display the backlog may take: [percent] of it, or all under the handle where that is at the top. */
    fun roomFor(percent: Int): Int = if (stop == Stop.STREAM) overlay.height - grip else overlay.height * percent / 100

    /** [height] pixels from the foot are covered: the trackpad ends over them. */
    fun cover(height: Int) {
        if (covered == height) return
        covered = height
        sliding = false
        settle(glide = placed)
    }

    private fun settle(glide: Boolean) {
        if (!shown) return
        if (open) body.visibility = View.VISIBLE
        val own = when (stop) {
            Stop.FOLDED -> 0f
            Stop.LINE -> body.height.toFloat()
            Stop.STREAM -> room
        }
        edge.go(maxOf(own, (covered - strip).toFloat()), glide) {
            sliding = false
            if (stop != Stop.STREAM) dropStream()
            if (!open) body.visibility = View.INVISIBLE
        }
    }

    /** What the strip says of the session, and whether its figures are paused. */
    fun figures(figuresNow: String, paused: Boolean) {
        val mark = if (paused) context.getString(R.string.reader_stats_paused_icon) else ""
        val said = listOf(mark, figuresNow).filter { it.isNotEmpty() }.joinToString(" · ")
        if (figures.text.toString() != said) figures.text = said
        figures.setTextColor(if (paused) look.paused else look.muted)
        header.setBackgroundColor(if (paused) look.pausedGround else look.ground)
        pause.visibility = if (said.isEmpty()) View.GONE else View.VISIBLE
        pause.contentDescription = context.getString(if (paused) R.string.reader_stats_resume else R.string.reader_stats_pause)
        if (statsPaused != paused) {
            statsPaused = paused
            pause.invalidate()
            smaller.invalidate()
            larger.invalidate()
        }
    }

    private fun dp(value: Float): Int = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, context.resources.displayMetrics).toInt()

    private companion object {
        const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
        const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT
        const val STRIP_DP = 44f
        const val PAUSE_DP = 76f

        /** The room of minus and of plus, for a thumb, and the part of it that has a frame. */
        const val SIZE_DP = 52f
        const val SIZE_FRAME_DP = 44f
        const val GRIP_DP = 28f

        /** The arrow's room in the strip, for a thumb, and its middle there: over the line's first letter. */
        const val ARROW_DP = 52f
        const val ARROW_AT_DP = 25f
    }
}
