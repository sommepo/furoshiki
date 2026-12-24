// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.companion

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.DashPathEffect
import android.graphics.Paint
import android.graphics.RectF
import android.view.View
import io.github.sommepo.furoshiki.ocr.OcrArea

/**
 * One display: the game as it was when the companion's page covered it, with its text areas marked,
 * so that the page shows what is being read and from where.
 */
class GamePicture(context: Context) : View(context) {
    var picture: Bitmap? = null
        set(value) {
            field = value
            requestLayout()
            invalidate()
        }

    /** The areas read; dashed while they are the first guess ([drawn] false). */
    var areas: List<OcrArea> = emptyList()
    var drawn = false

    private val density = resources.displayMetrics.density
    private val at = RectF()
    private val image = Paint(Paint.FILTER_BITMAP_FLAG)
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeWidth = 2 * density
    }

    /** As high as the picture is at this width, where the height is not given. */
    override fun onMeasure(widthSpec: Int, heightSpec: Int) {
        val width = MeasureSpec.getSize(widthSpec)
        val most = MeasureSpec.getSize(heightSpec)
        val wanted = picture?.let { width * it.height / it.width.coerceAtLeast(1) } ?: 0
        setMeasuredDimension(width, if (MeasureSpec.getMode(heightSpec) == MeasureSpec.EXACTLY) most else minOf(wanted, most))
    }

    override fun onDraw(canvas: Canvas) {
        val bitmap = picture ?: return
        val scale = minOf(width.toFloat() / bitmap.width, height.toFloat() / bitmap.height)
        val w = bitmap.width * scale
        val h = bitmap.height * scale
        at.set((width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2)
        canvas.drawBitmap(bitmap, null, at, image)
        line.pathEffect = if (drawn) null else DashPathEffect(floatArrayOf(8 * density, 5 * density), 0f)
        for (area in areas) {
            line.color = if (area.ask) 0xFF6FA8DC.toInt() else 0xFFD9472B.toInt()
            canvas.drawRect(at.left + area.x * w, at.top + area.y * h, at.left + area.right * w, at.top + area.bottom * h, line)
        }
    }
}
