package org.readers.app.reader.ui

import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import org.readers.app.reader.ReaderSettings

/**
 * How the word being looked up is marked (ReaderSettings.wordMark, wordMarkColour), over the
 * game's picture (ScreenTextLayer) and in the reader's text views (ReaderTextView). The same
 * styles, names and colours as on a computer (shared/reader/qt/reader_word_mark.h).
 */
object WordMarkLook {
    /** The colours by their names in the settings; "default" is each surface's own. */
    val COLOURS: Map<String, Int> = linkedMapOf(
        "yellow" to 0xFFFFD54F.toInt(),
        "orange" to 0xFFFF8A3D.toInt(),
        "red" to 0xFFFF5252.toInt(),
        "pink" to 0xFFFF6FB5.toInt(),
        "violet" to 0xFFA58BFF.toInt(),
        "blue" to 0xFF4FA3FF.toInt(),
        "cyan" to 0xFF35D0E0.toInt(),
        "green" to 0xFF7BD86A.toInt(),
        "white" to 0xFFF4F4F2.toInt(),
    )

    /** The colour named [name], opaque; [fallback] (its alpha left out) for "default" or a name not known. */
    fun colourOf(name: String, fallback: Int): Int = COLOURS[name] ?: (fallback or 0xFF000000.toInt())

    /**
     * [colour] for a mark of lines round text of the colour [ink]: the ink itself where the text is
     * dark and the mark light, as on a light page, where the mark could not be seen.
     */
    fun onPage(colour: Int, ink: Int): Int =
        if (Color.luminance(ink) < .3f && Color.luminance(colour) > .5f) ink or 0xFF000000.toInt() else colour

    /** Whether the mark is drawn behind the text (filled) rather than over it (lines). */
    fun behindText(style: String) =
        style == ReaderSettings.WORD_MARK_HIGHLIGHT || style == ReaderSettings.WORD_MARK_MARKER

    private fun withAlpha(colour: Int, alpha: Int) = (colour and 0x00FFFFFF) or (alpha.coerceIn(0, 255) shl 24)

    /**
     * Draws [rows] (one rectangle a row of the word) in [style] and [colour], at [opacity] (0 to
     * 1, as the mark fades). [vertical]: the text runs in columns, so a line or a marker stroke
     * goes down the right of the characters. [gap]: how far below (or right of) the characters an
     * underline stands, in pixels. [paint] is the caller's, reused.
     */
    fun draw(canvas: Canvas, rows: List<RectF>, style: String, colour: Int, opacity: Float, vertical: Boolean,
             density: Float, paint: Paint, gap: Float = 2f * density) {
        if (rows.isEmpty() || style == ReaderSettings.WORD_MARK_NONE) return
        val radius = 3f * density
        when (style) {
            ReaderSettings.WORD_MARK_OUTLINE -> {
                val width = 2f * density
                paint.style = Paint.Style.STROKE
                paint.strokeWidth = width
                paint.color = withAlpha(colour, (0xE6 * opacity).toInt())
                for (row in rows) {
                    canvas.drawRoundRect(row.left - width / 2, row.top - width / 2, row.right + width / 2,
                        row.bottom + width / 2, radius, radius, paint)
                }
            }
            ReaderSettings.WORD_MARK_UNDERLINE -> {
                paint.style = Paint.Style.FILL
                paint.color = withAlpha(colour, (0xFF * opacity).toInt())
                for (row in rows) {
                    // A little thicker for big characters, so that it is seen on a large screen.
                    val across = if (vertical) row.width() else row.height()
                    val thick = (across * 0.07f).coerceIn(2.5f * density, 6f * density)
                    if (vertical) {
                        canvas.drawRoundRect(row.right + gap, row.top, row.right + gap + thick, row.bottom,
                            thick / 2, thick / 2, paint)
                    } else {
                        canvas.drawRoundRect(row.left, row.bottom + gap, row.right, row.bottom + gap + thick,
                            thick / 2, thick / 2, paint)
                    }
                }
            }
            ReaderSettings.WORD_MARK_MARKER -> {
                // A highlighter pen's stroke over the lower part of the characters.
                paint.style = Paint.Style.FILL
                paint.color = withAlpha(colour, (0x80 * opacity).toInt())
                for (row in rows) {
                    if (vertical) {
                        canvas.drawRoundRect(row.left + row.width() * 0.55f, row.top, row.right + row.width() * 0.05f,
                            row.bottom, 2f * density, 2f * density, paint)
                    } else {
                        canvas.drawRoundRect(row.left, row.top + row.height() * 0.55f, row.right,
                            row.bottom + row.height() * 0.05f, 2f * density, 2f * density, paint)
                    }
                }
            }
            else -> {
                // Highlight: a box over the whole word, the game's text seen through it.
                paint.style = Paint.Style.FILL
                paint.color = withAlpha(colour, (0x66 * opacity).toInt())
                for (row in rows) canvas.drawRoundRect(row, radius, radius, paint)
            }
        }
    }
}
