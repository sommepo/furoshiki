// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.LayerDrawable
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import io.github.sommepo.furoshiki.reader.ui.SheetDialog
import io.github.sommepo.furoshiki.reader.ui.SheetPlace
import io.github.sommepo.furoshiki.reader.ui.SheetStack

/**
 * Every menu and question over a game, drawn as the home page draws a list (front.css, #pick): a
 * sheet in the theme's raised colour with the ink rule along its top, the title in small tracked
 * capitals, rows between hairlines, and the row in hand marked by the accent bar the page's rows
 * have. One builder for all of them (the game menu, the Quick menu, save slots, patches, discs,
 * "Quit game?"), so none looks like another app's dialog. The theme is the page's
 * ([ShelfLook]): Kon, Mono, Paper or Solarized.
 *
 * A finger taps a row; a controller walks the rows with the d-pad, A (or Enter) does the row in
 * hand, B or Back shuts the menu. A row that [keep]s the menu open is a switch: it shows its
 * value at the right and changes it in place. A row that [opens] another menu has an arrow there.
 *
 * Rows that do not fit the height go in two columns where the display is wide enough, left and
 * right going from one to the other; rows still out of sight fade at the edge they go on past, and
 * a bar says how far they go.
 *
 * The same sheet is shown in a dialog of its own over the activity, or, when [context] leads to a
 * second display's window ([SheetPlace]), in that window: whoever asks for a menu there gets it there.
 */
class ShelfMenu(private val context: Context) {
    private class Row(val label: CharSequence, val value: (() -> String)?, val keep: Boolean, val opens: Boolean, val act: () -> Unit)

    /** A step of a [Checks] list: its words, a note under them, whether it is checked. Without an [id], a title over the steps after it. */
    class Check(val id: String, val text: String, val note: String, var done: Boolean)

    /**
     * A long list in place of the rows: its lines are made as they come into sight. [press] is a tap, or
     * A, on the step at an index; it changes [steps] and calls [refresh]. The menu stays open.
     */
    class Checks(var steps: List<Check>, val press: (Int) -> Unit) {
        internal var redraw: () -> Unit = {}

        fun refresh() = redraw()

        /** The next step [by] lines on from [from], past the titles; [from] where there is none. */
        fun next(from: Int, by: Int): Int {
            var at = from + by
            while (at in steps.indices) {
                if (steps[at].id.isNotEmpty()) return at
                at += by
            }
            return from
        }

        /** Where the list opens: the first step not checked at or after [from], else the first of all, else the last. */
        fun start(from: Int = 0): Int {
            val open = { step: Check -> step.id.isNotEmpty() && !step.done }
            for (i in maxOf(from, 0)..steps.lastIndex) if (open(steps[i])) return i
            return steps.indexOfFirst(open).takeIf { it >= 0 } ?: maxOf(steps.lastIndex, 0)
        }
    }

    /** The arrow of a row that leads to another list or page, as the desktop's menu draws it (home/src/section_menu.cpp). */
    internal class Arrow(context: Context, colour: Int) : View(context) {
        private val unit = resources.displayMetrics.density
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeCap = Paint.Cap.ROUND
            strokeJoin = Paint.Join.ROUND
            strokeWidth = 1.8f * unit
            color = colour
        }
        private val shape = Path()

        override fun onDraw(canvas: Canvas) {
            val x = width - unit
            val y = height / 2f
            shape.rewind()
            shape.moveTo(x - 5 * unit, y - 5 * unit)
            shape.lineTo(x, y)
            shape.lineTo(x - 5 * unit, y + 5 * unit)
            canvas.drawPath(shape, paint)
        }
    }

    private var title: CharSequence = ""
    private var checks: Checks? = null
    private var message: CharSequence = ""
    private var content: View? = null
    private val rows = ArrayList<Row>()
    private var closed: ((() -> Unit)?) -> Unit = { picked -> picked?.invoke() }

    fun title(text: CharSequence) = apply { title = text }

    /** A sentence under the title (a question's second line). */
    fun message(text: CharSequence) = apply { message = text }

    /** A view of the caller's between the message and the rows (a field to type in). */
    fun view(view: View) = apply { content = view }

    /** A row; [value] is said at its right in small capitals (a slot's date). */
    fun row(label: CharSequence, value: String = "", act: () -> Unit) = apply {
        rows += Row(label, if (value.isEmpty()) null else ({ value }), keep = false, opens = false, act)
    }

    /** A row whose [act] opens another list or a settings page: an arrow at its right says so. */
    fun opens(label: CharSequence, value: String = "", act: () -> Unit) = apply {
        rows += Row(label, if (value.isEmpty()) null else ({ value }), keep = false, opens = true, act)
    }

    /** A long list of steps to check, in place of the rows; [show] opens at the step it is given. */
    fun checks(list: Checks) = apply { checks = list }

    /** A row that stays: [act] changes something and [value] says what it is now. */
    fun keep(label: CharSequence, value: () -> String, act: () -> Unit) = apply { rows += Row(label, value, keep = true, opens = false, act) }

    /**
     * What happens as the menu shuts, with what the chosen row does (null: none was chosen). By
     * itself the row's action is done; a caller that holds the game still does its own first.
     */
    fun onClosed(block: (picked: (() -> Unit)?) -> Unit) = apply { closed = block }

    /** An open menu, wherever it is shown. [box] is its sheet. */
    class Open internal constructor(val box: View, private val keys: (KeyEvent) -> Boolean, private val showing: () -> Boolean, private val close: () -> Unit) {
        val isShowing: Boolean get() = showing()
        fun dismiss() = close()

        /** A key of the controller, handed on by a window that has the keys itself. */
        fun dispatchKeyEvent(event: KeyEvent): Boolean = keys(event)
    }

    /** Shows it, the row [at] in hand. */
    fun show(at: Int = 0): Open {
        val place = SheetPlace.of(context)
        val look = ShelfLook.of(context)
        val density = context.resources.displayMetrics.density
        fun dp(value: Float) = (value * density).toInt()
        val metrics = context.resources.displayMetrics
        // The size of the display it is drawn on.
        val across = place?.sheets?.width?.takeIf { it > 0 } ?: metrics.widthPixels
        val tall = place?.sheets?.height?.takeIf { it > 0 } ?: metrics.heightPixels
        val short = tall < dp(480f)
        val edge = dp(if (short) 8f else 16f)
        val rowHeight = dp(if (short) 42f else 48f)
        val header = if (title.isEmpty()) 0 else dp(if (short) 40f else 46f)
        val columns = if (across >= dp(500f) && rows.size > 3 &&
            header + rows.size * (rowHeight + 1) > tall - 2 * edge) 2 else 1
        val inColumn = (rows.size + columns - 1) / columns
        var picked: (() -> Unit)? = null
        val views = ArrayList<View>()
        val marks = ArrayList<(Boolean) -> Unit>()
        var inHand = at.coerceIn(0, maxOf(rows.lastIndex, 0))
        fun mark(index: Int) {
            inHand = index.coerceIn(0, maxOf(rows.lastIndex, 0))
            marks.forEachIndexed { i, set -> set(i == inHand) }
            views.getOrNull(inHand)?.let { it.requestRectangleOnScreen(android.graphics.Rect(0, 0, it.width, it.height), false) }
        }
        var leave = {}
        val steps = checks
        val long = steps?.let { CheckList(context, look, it, at) }
        /** The key pressed in this menu: one held since before it opened does nothing as it is let go. */
        var pressed = 0
        fun done(event: KeyEvent, act: () -> Unit): Boolean {
            if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) pressed = event.keyCode
            if (event.action == KeyEvent.ACTION_UP && pressed == event.keyCode) {
                pressed = 0
                if (!event.isCanceled) act()
            }
            return true
        }
        /** The controller's keys, for either host; false for a key that is none of the menu's. */
        fun key(event: KeyEvent): Boolean {
            val down = event.action == KeyEvent.ACTION_DOWN
            if (long != null) when (event.keyCode) {
                KeyEvent.KEYCODE_DPAD_UP -> { if (down) long.move(-1); return true }
                KeyEvent.KEYCODE_DPAD_DOWN -> { if (down) long.move(1); return true }
                KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_BUTTON_L1 -> { if (down) long.page(-1); return true }
                KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_BUTTON_R1 -> { if (down) long.page(1); return true }
                KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER ->
                    return done(event) { long.press() }
            }
            when (event.keyCode) {
                KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN ->
                    if (down) mark(inHand + if (event.keyCode == KeyEvent.KEYCODE_DPAD_UP) -1 else 1)
                KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT -> {
                    if (columns < 2) return false
                    val left = event.keyCode == KeyEvent.KEYCODE_DPAD_LEFT
                    if (down && left == (inHand >= inColumn)) mark(inHand + if (left) -inColumn else inColumn)
                }
                KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER ->
                    return done(event) { views.getOrNull(inHand)?.performClick() }
                KeyEvent.KEYCODE_BUTTON_B -> return done(event) { leave() }
                // A dialog has its own Back; a second display's window has only what is handed to it.
                KeyEvent.KEYCODE_BACK -> return if (place != null) done(event) { leave() } else false
                else -> return false
            }
            return true
        }
        fun noFocusHighlight(view: View) {
            view.isFocusable = false
            view.isFocusableInTouchMode = false
            view.defaultFocusHighlightEnabled = false
        }

        val box = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            // The sheet: raised, a hairline all round, and the ink rule along its top.
            background = LayerDrawable(
                arrayOf(
                    GradientDrawable().apply { setColor(look.raised); setStroke(1, ShelfLook.over(look.rule, look.raised)) },
                    GradientDrawable().apply { setColor(look.ink) },
                )
            ).apply { setLayerGravity(1, Gravity.TOP); setLayerHeight(1, dp(2f)) }
            setPadding(0, dp(2f), 0, 0)
            isClickable = true // a tap on the sheet is not a tap beside it
            noFocusHighlight(this)
        }
        fun hairline() = View(context).apply {
            setBackgroundColor(look.rule)
            layoutParams = LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 1)
        }
        if (title.isNotEmpty()) {
            box.addView(TextView(context).apply {
                text = title.toString().uppercase()
                typeface = ShelfLook.display(context)
                textSize = 12f
                letterSpacing = .14f
                setTextColor(look.muted)
                val above = dp(if (short) 11f else 14f)
                setPadding(dp(18f), above, dp(18f), above)
            })
            box.addView(hairline())
        }
        if (message.isNotEmpty()) {
            box.addView(TextView(context).apply {
                text = message
                typeface = ShelfLook.text(context)
                textSize = 15f
                setLineSpacing(0f, 1.3f)
                setTextColor(look.ink)
                setPadding(dp(18f), dp(14f), dp(18f), dp(14f))
            })
            box.addView(hairline())
        }
        content?.let { view ->
            box.addView(FrameLayout(context).apply { setPadding(dp(18f), dp(10f), dp(18f), dp(10f)); addView(view) })
            box.addView(hairline())
        }

        val lists = List(columns) { LinearLayout(context).apply { orientation = LinearLayout.VERTICAL } }
        val faint = Color.argb(158, Color.red(look.ink), Color.green(look.ink), Color.blue(look.ink))
        rows.forEachIndexed { index, row ->
            val bar = View(context).apply { setBackgroundColor(look.accent); visibility = View.INVISIBLE }
            val label = TextView(context).apply {
                text = row.label
                typeface = ShelfLook.text(context)
                textSize = 16f
                setTextColor(faint)
            }
            val value = TextView(context).apply {
                typeface = ShelfLook.mono(context)
                textSize = 12f
                letterSpacing = .08f
                setTextColor(look.muted)
                text = row.value?.invoke()?.uppercase().orEmpty()
            }
            val line = LinearLayout(context).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
                minimumHeight = rowHeight
                isClickable = true
                contentDescription = row.label.toString() + (row.value?.invoke()?.let { ", $it" } ?: "")
                addView(bar, LinearLayout.LayoutParams(dp(3f), ViewGroup.LayoutParams.MATCH_PARENT).apply { topMargin = 1; bottomMargin = 1 })
                addView(label, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f).apply { marginStart = dp(15f); marginEnd = dp(12f); topMargin = dp(8f); bottomMargin = dp(8f) })
                addView(value, LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { marginEnd = dp(if (row.opens) 10f else 18f) })
                if (row.opens) addView(Arrow(context, look.muted), LinearLayout.LayoutParams(dp(8f), dp(14f)).apply { marginEnd = dp(18f) })
                setOnClickListener {
                    mark(index)
                    if (row.keep) {
                        row.act()
                        val now = row.value?.invoke().orEmpty()
                        value.text = now.uppercase()
                        contentDescription = row.label.toString() + ", " + now
                    } else {
                        picked = row.act
                        leave()
                    }
                }
                noFocusHighlight(this)
            }
            views += line
            marks += { on ->
                bar.visibility = if (on) View.VISIBLE else View.INVISIBLE
                label.setTextColor(if (on) look.ink else faint)
            }
            val list = lists[index / inColumn]
            list.addView(line)
            if (index < rows.lastIndex && (index + 1) % inColumn != 0) list.addView(hairline())
        }
        if (long != null) box.addView(long.view, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        else box.addView(ScrollView(context).apply {
            // Rows out of sight are told by the fade at that edge, and by the bar, which stays.
            isVerticalScrollBarEnabled = true
            isScrollbarFadingEnabled = false
            scrollBarSize = dp(3f)
            verticalScrollbarThumbDrawable = android.graphics.drawable.ColorDrawable(look.muted)
            isVerticalFadingEdgeEnabled = true
            setFadingEdgeLength(dp(36f))
            noFocusHighlight(this)
            addView(if (columns == 1) lists[0] else LinearLayout(context).apply {
                orientation = LinearLayout.HORIZONTAL
                isBaselineAligned = false
                lists.forEachIndexed { index, list ->
                    if (index > 0) addView(View(context).apply { setBackgroundColor(look.rule) }, LinearLayout.LayoutParams(1, ViewGroup.LayoutParams.MATCH_PARENT))
                    addView(list, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
                }
            })
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))

        val at = FrameLayout.LayoutParams(minOf(dp(if (columns > 1 || long != null) 780f else 440f), across - 2 * edge),
            if (long != null) tall - 2 * edge else ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER)
        // What is behind, dimmed in the theme's ground; a tap beside the sheet shuts it.
        val dim = SheetStack.dimOf(look.ground)
        val typed = content != null
        if (place != null) {
            val shown = place.sheets.show(box, at, edge, dim, ::key, away = { leave() }, gone = {
                if (typed) place.typing(false)
                closed(picked)
            })
            if (typed) place.typing(true)
            leave = { shown.dismiss() }
            mark(inHand)
            return Open(box, ::key, { shown.isShowing }, leave)
        }
        // The keys are taken before ViewRootImpl's touch-mode exit and focus search, which can
        // use up the first press or paint a full-screen focus highlight over the dialog.
        val dialog = object : SheetDialog(context, android.R.style.Theme_Translucent_NoTitleBar, { box }) {
            override fun dispatchKeyEvent(event: KeyEvent): Boolean = key(event) || super.dispatchKeyEvent(event)
        }
        leave = { dialog.dismiss() }
        dialog.gone = { closed(picked) }
        val root = FrameLayout(context).apply {
            setBackgroundColor(dim)
            setOnClickListener { leave() }
            noFocusHighlight(this)
            setPadding(edge, edge, edge, edge)
            addView(box, at)
        }
        dialog.setContentView(root)
        dialog.window?.let { window ->
            window.clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND)
            window.setWindowAnimations(0) // it moves by itself (SheetDialog)
            window.setLayout(WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT)
            // Over a game the system's bars stay away, as they are over the game itself.
            io.github.sommepo.furoshiki.reader.ui.SystemBars.hide(window)
        }
        dialog.show()
        mark(inHand)
        return Open(box, { dialog.dispatchKeyEvent(it) }, { dialog.isShowing }, leave)
    }
}
