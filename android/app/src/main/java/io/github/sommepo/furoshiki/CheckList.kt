// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.drawable.ColorDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.BaseAdapter
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.TextView

/** The lines of a [ShelfMenu.Checks]: a box, the step's words and its note. Only those in sight are views. */
internal class CheckList(private val context: Context, private val look: ShelfLook.Look, private val checks: ShelfMenu.Checks, at: Int) {
    private val density = context.resources.displayMetrics.density
    private fun dp(value: Float) = (value * density).toInt()

    /** The step in hand. */
    private var inHand = at

    private inner class Line : LinearLayout(context) {
        val bar = View(context).apply { setBackgroundColor(look.accent) }
        val box = Box()
        val text = label(16f)
        val note = label(13f).apply { setPadding(0, dp(2f), 0, 0) }

        init {
            orientation = HORIZONTAL
            minimumHeight = dp(48f)
            addView(bar, LayoutParams(dp(3f), LayoutParams.MATCH_PARENT))
            addView(box, LayoutParams(dp(20f), dp(20f)).apply { marginStart = dp(15f); topMargin = dp(13f) })
            addView(LinearLayout(context).apply {
                orientation = VERTICAL
                addView(text)
                addView(note)
            }, LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f).apply {
                marginStart = dp(12f); marginEnd = dp(18f); topMargin = dp(11f); bottomMargin = dp(11f)
            })
        }

        private fun label(size: Float) = TextView(context).apply {
            typeface = ShelfLook.text(context)
            textSize = size
        }

        /** The box says "checked" to a screen reader; the line is one control. */
        override fun onInitializeAccessibilityNodeInfo(info: android.view.accessibility.AccessibilityNodeInfo) {
            super.onInitializeAccessibilityNodeInfo(info)
            info.className = "android.widget.CheckBox"
            info.isCheckable = true
            @Suppress("DEPRECATION")
            info.isChecked = box.on
        }
    }

    private inner class Box : View(context) {
        var on = false
            set(value) { field = value; invalidate() }
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeCap = Paint.Cap.ROUND
            strokeJoin = Paint.Join.ROUND
        }
        private val tick = Path()

        override fun onDraw(canvas: Canvas) {
            val inset = 1.5f * density
            paint.strokeWidth = 1.4f * density
            paint.color = if (on) look.ink else look.muted
            canvas.drawRoundRect(inset, inset, width - inset, height - inset, 3 * density, 3 * density, paint)
            if (!on) return
            paint.strokeWidth = 2 * density
            tick.rewind()
            tick.moveTo(width * .27f, height * .52f)
            tick.lineTo(width * .43f, height * .68f)
            tick.lineTo(width * .74f, height * .33f)
            canvas.drawPath(tick, paint)
        }
    }

    private val lines = object : BaseAdapter() {
        override fun getCount() = checks.steps.size
        override fun getItem(position: Int) = checks.steps[position]
        override fun getItemId(position: Int) = position.toLong()
        override fun getViewTypeCount() = 2
        override fun getItemViewType(position: Int) = if (checks.steps[position].id.isEmpty()) 1 else 0
        override fun isEnabled(position: Int) = checks.steps[position].id.isNotEmpty()

        override fun getView(position: Int, old: View?, parent: ViewGroup): View {
            val step = checks.steps[position]
            if (step.id.isEmpty()) {
                val head = old as? TextView ?: TextView(context).apply {
                    typeface = ShelfLook.display(context)
                    textSize = 12f
                    letterSpacing = .14f
                    setTextColor(look.muted)
                    gravity = Gravity.BOTTOM
                    setPadding(dp(18f), dp(20f), dp(18f), dp(8f))
                }
                head.text = step.text.uppercase()
                return head
            }
            val line = old as? Line ?: Line()
            val mine = position == inHand
            line.bar.visibility = if (mine) View.VISIBLE else View.INVISIBLE
            line.box.on = step.done
            line.text.text = step.text
            line.text.setTextColor(if (mine) look.ink else if (step.done) look.muted else faint)
            line.note.text = step.note
            line.note.setTextColor(look.muted)
            line.note.visibility = if (step.note.isEmpty()) View.GONE else View.VISIBLE
            return line
        }
    }

    private val faint = Color.argb(200, Color.red(look.ink), Color.green(look.ink), Color.blue(look.ink))

    val view: ListView = ListView(context).apply {
        adapter = lines
        divider = ColorDrawable(look.rule)
        dividerHeight = 1
        selector = ColorDrawable(Color.TRANSPARENT)
        isScrollbarFadingEnabled = false
        scrollBarSize = dp(3f)
        verticalScrollbarThumbDrawable = ColorDrawable(look.muted)
        isVerticalFadingEdgeEnabled = true
        setFadingEdgeLength(dp(36f))
        isFocusable = false
        isFocusableInTouchMode = false
        defaultFocusHighlightEnabled = false
        setOnItemClickListener { _, _, position, _ -> inHand = position; press() }
        post { setSelectionFromTop(inHand, height / 3) }
    }

    init {
        checks.redraw = { lines.notifyDataSetChanged() }
    }

    fun move(by: Int) = go(checks.next(inHand, by))

    /** About a screen of steps on, or back. */
    fun page(by: Int) {
        var at = inHand
        repeat(maxOf(1, view.childCount - 2)) { at = checks.next(at, by) }
        go(at)
    }

    fun press() {
        if (inHand in checks.steps.indices && checks.steps[inHand].id.isNotEmpty()) checks.press(inHand)
        lines.notifyDataSetChanged()
    }

    private fun go(to: Int) {
        if (to !in checks.steps.indices) return
        inHand = to
        lines.notifyDataSetChanged()
        // Kept clear of the edges, where the lines fade.
        val first = view.firstVisiblePosition
        val last = view.lastVisiblePosition
        if (to <= first) view.setSelectionFromTop(to, dp(40f))
        else if (to >= last) view.setSelectionFromTop(to, maxOf(0, view.height - (view.getChildAt(view.childCount - 1)?.height ?: 0) - dp(60f)))
    }
}
