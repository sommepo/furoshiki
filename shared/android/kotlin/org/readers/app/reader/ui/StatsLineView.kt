// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.util.TypedValue
import android.widget.TextView
import kotlin.math.max

/**
 * Renders the in-game reading session HUD ("1,186字 · 6,910/h · 10m") in the corner, as desktop
 * `reader_overlay.cpp` does: a pill in a popup look's [colours] and corner (ReaderSettings.statsStyle,
 * "popup" being the popup's own look), a cream slip where none could be read. Extends TextView to
 * retain text content and pause icon compound drawable while custom-drawing its background and layout.
 */
@SuppressLint("AppCompatCustomView", "ViewConstructor")
class StatsLineView(context: Context) : TextView(context) {

    /**
     * The popup look's palette: a pill in its ground at 80% opacity at most, its text, dim units,
     * accent and rule, its corner [radius] in CSS pixels (-1: the line's own). Null: a cream slip.
     */
    class Colours(val ground: Int, val text: Int, val dim: Int, val accent: Int, val rule: Int, val radius: Int = -1)

    var colours: Colours? = null
        set(value) {
            if (field != value) {
                field = value
                requestLayout()
                invalidate()
            }
        }

    /** The figures' face (Furoshiki's Michroma), where the app has one; null: a serif. */
    var face: Typeface? = null
        set(value) {
            if (field != value) {
                field = value
                requestLayout()
                invalidate()
            }
        }

    /** The statistics are paused: two bars before the line. */
    var paused = false
        set(value) {
            if (field != value) {
                field = value
                requestLayout()
                invalidate()
            }
        }

    /**
     * TextView asks for a new layout only once it has made a text layout of its own, which
     * [onMeasure] here never lets it, so a new text would stay undrawn. Runs in TextView's
     * constructor too, before this class's fields exist.
     */
    override fun onTextChanged(text: CharSequence?, start: Int, lengthBefore: Int, lengthAfter: Int) {
        super.onTextChanged(text, start, lengthBefore, lengthAfter)
        requestLayout()
        invalidate()
    }

    private data class Figure(val number: String, val unit: String)

    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG)
    private val serif = Typeface.create(Typeface.SERIF, Typeface.BOLD)
    private val box = RectF()

    /** Text size percentage (60 to 200, default 100). */
    var textScale = 100
        set(value) {
            val clamped = value.coerceIn(60, 200)
            if (field != clamped) {
                field = clamped
                requestLayout()
                invalidate()
            }
        }

    /** The size the line is set at, in pixels: 11sp scaled by [textScale]. */
    private val size get() = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 11f * (textScale / 100f), resources.displayMetrics)

    private fun figures(): List<Figure> = text.toString().split(" · ").filter { it.isNotEmpty() }.map { part ->
        val at = part.indexOfLast { it.isDigit() } + 1
        val number = if (at > 0) part.substring(0, at) else part
        val unit = if (at > 0) part.substring(at) else ""
        Figure(number, unit)
    }

    private fun Paint.set(face: Typeface, pixels: Float, colour: Int): Paint {
        typeface = face
        textSize = pixels
        color = colour
        clearShadowLayer()
        return this
    }

    // ---- A row: pause sign, each figure with its unit smaller, a separator between ----

    // Michroma is wide: a little smaller than the serif. A unit such as 字 falls back to the system's.
    private fun numberPaint() = face?.let { ink.set(it, size * 0.86f, 0) } ?: ink.set(serif, size, 0)
    private fun unitPaint() = face?.let { ink.set(it, size * 0.62f, 0) } ?: ink.set(serif, size * 0.72f, 0)

    private fun rowWidth(): Float {
        val s = size
        val figures = figures()
        val barsHeight = numberPaint().fontMetrics.let { -it.ascent } * 0.72f
        var width = if (paused) max(2f, barsHeight * 0.28f) * 2.6f + (if (figures.isEmpty()) 0f else s * 0.55f) else 0f
        figures.forEachIndexed { i, figure ->
            width += numberPaint().measureText(figure.number) + unitPaint().measureText(figure.unit) +
                (if (figure.unit.isEmpty()) 0f else s * 0.1f) + (if (i > 0) s else 0f)
        }
        return width
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val s = size
        // Room for the slip's shadow around it.
        val shade = s * 0.4f
        val metrics = numberPaint().fontMetrics
        val height = metrics.descent - metrics.ascent + s * 0.56f
        setMeasuredDimension((rowWidth() + s * 1.4f + shade * 2).toInt() + 1, (height + shade * 2).toInt() + 1)
    }

    private fun shadow(radius: Float, alpha: Int) {
        val s = size
        for (i in 3 downTo 1) {
            val spread = s * 0.12f * i
            fill.color = Color.argb(alpha / (i + 1), 0, 0, 0)
            canvas?.drawRoundRect(
                box.left - spread, box.top - spread + s * 0.18f, box.right + spread, box.bottom + spread + s * 0.18f,
                radius + spread, radius + spread, fill
            )
        }
    }

    private var canvas: Canvas? = null

    private fun bars(left: Float, baseline: Float, height: Float, colour: Int) {
        val bar = max(2f, height * 0.28f)
        fill.color = colour
        for (x in listOf(left, left + bar * 1.6f)) {
            canvas?.drawRoundRect(x, baseline - height, x + bar, baseline, bar * 0.35f, bar * 0.35f, fill)
        }
    }

    override fun onDraw(canvas: Canvas) {
        this.canvas = canvas
        drawRow(size * 0.4f)
        this.canvas = null
    }

    private fun drawRow(shade: Float) {
        val c = canvas ?: return
        val s = size
        val palette = colours
        val figures = figures()
        val width = rowWidth()
        val pad = s * 0.7f
        val padY = s * 0.28f
        val metrics = numberPaint().fontMetrics
        box.set(this.width - shade - width - pad * 2, shade, this.width - shade, shade + metrics.descent - metrics.ascent + padY * 2)
        val baseline = box.top + padY - metrics.ascent
        val text: Int
        val unit: Int
        val sepColour: Int
        val barsColour: Int
        if (palette != null) {
            val radius = if (palette.radius >= 0) {
                minOf(palette.radius * resources.displayMetrics.density, box.height() / 2)
            } else {
                s * 0.45f
            }
            shadow(radius, 95)
            fill.color = Color.argb(minOf(204, Color.alpha(palette.ground)), Color.red(palette.ground),
                Color.green(palette.ground), Color.blue(palette.ground))
            c.drawRoundRect(box, radius, radius, fill)
            stroke.color = palette.rule; stroke.strokeWidth = 1f
            c.drawRoundRect(box, radius, radius, stroke)
            text = palette.text; unit = palette.dim
            sepColour = palette.dim; barsColour = palette.accent
        } else {
            shadow(s * 0.27f, 80)
            fill.color = Color.rgb(0xFB, 0xF8, 0xF1)
            c.drawRoundRect(box, s * 0.27f, s * 0.27f, fill)
            stroke.color = Color.rgb(0xD9, 0xD0, 0xBD); stroke.strokeWidth = 1f
            c.drawRoundRect(box, s * 0.27f, s * 0.27f, stroke)
            text = Color.rgb(0x2A, 0x26, 0x20); unit = Color.rgb(0x7A, 0x6E, 0x5A)
            sepColour = Color.rgb(0xC9, 0xBD, 0xA4); barsColour = Color.rgb(0xB0, 0x78, 0x2A)
        }
        fun draw(what: String, x: Float, paint: Paint, colour: Int) {
            paint.color = colour
            c.drawText(what, x, baseline, paint)
        }
        var x = box.left + pad
        if (paused) {
            val barsHeight = -metrics.ascent * 0.72f
            bars(x, baseline, barsHeight, barsColour)
            x += max(2f, barsHeight * 0.28f) * 2.6f + (if (figures.isEmpty()) 0f else s * 0.55f)
        }
        figures.forEachIndexed { i, figure ->
            if (i > 0) {
                val paint = numberPaint()
                draw("·", x + s / 2 - paint.measureText("·") / 2, paint, sepColour)
                x += s
            }
            val number = numberPaint()
            draw(figure.number, x, number, text)
            x += number.measureText(figure.number)
            if (figure.unit.isNotEmpty()) {
                x += s * 0.1f
                val small = unitPaint()
                draw(figure.unit, x, small, unit)
                x += small.measureText(figure.unit)
            }
        }
    }
}
