// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.drawable.GradientDrawable
import android.util.AttributeSet
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.widget.LinearLayout
import android.widget.TextView
import com.google.android.material.color.MaterialColors
import org.readers.app.R

/**
 * A number between a minus and a plus. Held, a button repeats and gets faster; the number itself
 * is tapped to type one. With a controller the row has the focus and Left and Right step
 * ([NumberRow]), so nothing in here takes it.
 */
class Stepper @JvmOverloads constructor(context: Context, attrs: AttributeSet? = null) : LinearLayout(context, attrs) {
    /** One step down (false) or up (true). */
    var onStep: ((Boolean) -> Unit)? = null
    var onType: (() -> Unit)? = null

    private val value = TextView(context)
    private val less = button("−", R.string.reader_number_less, false)
    private val more = button("+", R.string.reader_number_more, true)

    private fun dp(v: Float) = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, resources.displayMetrics).toInt()
    private fun colour(attribute: Int) = MaterialColors.getColor(this, attribute)

    init {
        orientation = HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        value.apply {
            typeface = ReaderFaces.mono(context)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
            gravity = Gravity.CENTER
            minWidth = dp(74f)
            minHeight = dp(48f)
            maxLines = 1
            setPadding(dp(6f), 0, dp(6f), 0)
            isFocusable = false
            setOnClickListener { onType?.invoke() }
        }
        addView(less, LayoutParams(dp(48f), dp(40f)))
        addView(value, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))
        addView(more, LayoutParams(dp(48f), dp(40f)))
    }

    fun show(text: CharSequence, canLess: Boolean, canMore: Boolean) {
        value.text = text
        less.alpha = if (canLess) 1f else .35f
        more.alpha = if (canMore) 1f else .35f
    }

    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        for (view in listOf(less, value, more)) view.isEnabled = enabled
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun button(sign: String, said: Int, up: Boolean) = TextView(context).apply {
        text = sign
        contentDescription = context.getString(said)
        gravity = Gravity.CENTER
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 18f)
        setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
        background = GradientDrawable().apply { setStroke(dp(1f), colour(com.google.android.material.R.attr.colorOutlineVariant)) }
        isFocusable = false
        setOnClickListener { onStep?.invoke(up) }
        var repeats = 0
        val again = object : Runnable {
            override fun run() {
                repeats++
                onStep?.invoke(up)
                postDelayed(this, if (repeats > 12) 40L else 90L)
            }
        }
        setOnTouchListener { view: View, event ->
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    repeats = 0
                    if (isEnabled) postDelayed(again, 420L)
                }
                // The repeat has done the stepping: letting go is not one more tap.
                MotionEvent.ACTION_UP -> {
                    removeCallbacks(again)
                    if (repeats > 0) {
                        view.isPressed = false
                        return@setOnTouchListener true
                    }
                }
                MotionEvent.ACTION_CANCEL -> removeCallbacks(again)
            }
            false
        }
        addOnAttachStateChangeListener(object : OnAttachStateChangeListener {
            override fun onViewAttachedToWindow(view: View) = Unit
            override fun onViewDetachedFromWindow(view: View) { removeCallbacks(again) }
        })
    }
}
