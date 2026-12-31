// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF

/** The frame round the word that Lookup mode is on, in the game's picture and in the line on a second display. */
object ReadCursor {
    fun draw(canvas: Canvas, paint: Paint, rows: List<RectF>, density: Float) {
        val edge = maxOf(1f, 1.5f * density)
        val line = 2.5f * density
        val pad = 2f * density
        val corner = 4f * density
        paint.style = Paint.Style.STROKE
        for (row in rows) {
            for (pass in 0..1) {
                paint.color = if (pass == 0) ReaderStyle.CURSOR_EDGE else ReaderStyle.CURSOR
                paint.strokeWidth = if (pass == 0) line + 2 * edge else line
                canvas.drawRoundRect(row.left - pad, row.top - pad, row.right + pad, row.bottom + pad, corner, corner, paint)
            }
        }
    }
}
