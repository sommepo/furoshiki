// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.util.AttributeSet
import android.util.TypedValue
import android.widget.CompoundButton
import com.google.android.material.color.MaterialColors

/**
 * The app's one on/off switch: a square frame with a square inside, at the left while off and at
 * the right on an accent ground while on. The page's `.square-switch` (rows.css) is the same drawing.
 */
class SquareSwitch @JvmOverloads constructor(context: Context, attrs: AttributeSet? = null) : CompoundButton(context, attrs) {
    private val paint = Paint()
    private val accent = MaterialColors.getColor(this, com.google.android.material.R.attr.colorPrimary)
    private val onAccent = MaterialColors.getColor(this, com.google.android.material.R.attr.colorOnSurface)
    private val muted = MaterialColors.getColor(this, com.google.android.material.R.attr.colorOnSurfaceVariant)

    private fun dp(value: Float) = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics)

    /** The thumb on the accent: whichever of the theme's ink and ground is easier to see there. */
    private val thumb: Int = run {
        val ground = MaterialColors.getColor(this, com.google.android.material.R.attr.colorSurface)
        val contrast = androidx.core.graphics.ColorUtils::calculateContrast
        val solid = accent or (0xFF shl 24)
        if (contrast(onAccent or (0xFF shl 24), solid) >= contrast(ground or (0xFF shl 24), solid)) onAccent else ground
    }

    /** Android redraws a changed switch only through its button drawable, which this one doesn't have. */
    override fun setChecked(checked: Boolean) {
        val changed = checked != isChecked
        super.setChecked(checked)
        if (changed) invalidate()
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) = setMeasuredDimension(dp(40f).toInt(), dp(22f).toInt())

    override fun onDraw(canvas: Canvas) {
        val wide = width.toFloat()
        val tall = height.toFloat()
        val side = dp(13f)
        val gap = (tall - side) / 2
        paint.alpha = 255
        if (isChecked) {
            paint.style = Paint.Style.FILL
            paint.color = accent
            canvas.drawRect(0f, 0f, wide, tall, paint)
        } else {
            val line = dp(1.5f)
            paint.style = Paint.Style.STROKE
            paint.strokeWidth = line
            paint.color = muted
            canvas.drawRect(line / 2, line / 2, wide - line / 2, tall - line / 2, paint)
        }
        paint.style = Paint.Style.FILL
        paint.color = if (isChecked) thumb else muted
        val left = if (isChecked) wide - gap - side else gap
        canvas.drawRect(left, gap, left + side, gap + side, paint)
    }

    override fun getAccessibilityClassName(): CharSequence = "android.widget.Switch"
}
