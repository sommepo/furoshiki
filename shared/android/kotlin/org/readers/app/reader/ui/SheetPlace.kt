// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import android.graphics.Color
import android.view.ContextThemeWrapper
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout

/**
 * Where menus and panels asked for on a second display open. That window belongs to no activity, so
 * Android has nothing to hang a dialog of its own on, and it never takes the focus, so that the
 * controller stays with the game. A panel is therefore a view of that same window, over all else in
 * it, and the activity hands it the controller's keys ([key]).
 *
 * What is drawn there has a context that leads here ([of]).
 */
interface SheetPlace {
    /** The layer the panels are put on; as large as the display. */
    val sheets: SheetStack

    /**
     * Something in the window is typed in ([on]), or no longer: the window takes the focus meanwhile,
     * as the keyboard writes only into the window that has it.
     */
    fun typing(on: Boolean)

    companion object {
        /** The place [context] belongs to, or null where it is an activity's. */
        fun of(context: Context): SheetPlace? {
            var at: Context? = context
            while (at != null) {
                if (at is SheetPlace) return at
                if (at is Activity) return null
                at = (at as? ContextWrapper)?.baseContext
            }
            return null
        }
    }
}

/** A context whose menus and panels open in [place]. */
class PlaceContext(base: Context, theme: Int, private val place: SheetPlace) : ContextThemeWrapper(base, theme), SheetPlace by place

/** The panels open on a second display, one over the other. Out of the way while there is none. */
@SuppressLint("ViewConstructor")
class SheetStack(context: Context) : FrameLayout(context) {
    /** One open panel: its [box] on a ground of [dim] over what lies behind. */
    inner class Shown internal constructor(
        private val layer: FrameLayout, private val box: View,
        private val keys: (KeyEvent) -> Boolean, internal val away: () -> Unit, private val gone: () -> Unit,
    ) {
        var isShowing = true
            private set

        internal fun key(event: KeyEvent) = keys(event)

        /** Takes the panel away. What it leads to is done at once ([gone]), as the panel still slides out. */
        fun dismiss() {
            if (!isShowing) return
            isShowing = false
            open.remove(this)
            Motion.slideOut(box) {}
            Motion.fadeOut(layer) { removeView(layer); if (childCount == 0) visibility = GONE }
            gone()
        }
    }

    private val open = ArrayList<Shown>()

    val isOpen: Boolean get() = open.isNotEmpty()

    init {
        visibility = GONE
    }

    /**
     * Opens [box], laid out by [at] and [edge] pixels off the display's edges, over [dim]. [keys] has
     * the controller's keys while it is the top one; [away] is asked by a tap beside it, and [gone]
     * is called as it goes.
     */
    fun show(box: View, at: LayoutParams, edge: Int, dim: Int, keys: (KeyEvent) -> Boolean, away: () -> Unit, gone: () -> Unit): Shown {
        val layer = FrameLayout(context).apply {
            setPadding(edge, edge, edge, edge)
            setBackgroundColor(dim)
            addView(box, at)
        }
        val shown = Shown(layer, box, keys, away, gone)
        // One on its way out takes no more touches: they are the new one's, or what lies beneath.
        layer.setOnTouchListener { _, _ -> !shown.isShowing }
        layer.setOnClickListener { if (shown.isShowing) shown.away() }
        open.add(shown)
        visibility = VISIBLE
        addView(layer, LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        Motion.fadeIn(layer)
        Motion.slideIn(box)
        return shown
    }

    override fun dispatchTouchEvent(event: android.view.MotionEvent): Boolean =
        // While the last one fades away the display beneath has the fingers already.
        isOpen && super.dispatchTouchEvent(event)

    /** A key of the controller: the top panel's, whatever it does with it. False where none is open. */
    fun key(event: KeyEvent): Boolean {
        val top = open.lastOrNull() ?: return false
        top.key(event)
        return true
    }

    /** Every panel goes at once: the display goes, or something else is put on it. */
    fun clear() {
        while (open.isNotEmpty()) open.last().dismiss()
    }

    companion object {
        /** The ground behind a menu or panel: [colour] with the picture faintly through it. */
        fun dimOf(colour: Int) = Color.argb(209, Color.red(colour), Color.green(colour), Color.blue(colour))
    }
}

/**
 * The controller's keys for a panel made of ordinary views in a window without the focus: up and
 * down (and left and right) go from one thing that can be pressed to the next, A presses it, B is
 * [back]. A key held since before the panel opened does nothing as it is let go.
 */
class SheetKeys(private val root: () -> ViewGroup, private val back: () -> Unit) {
    private var pressed = 0

    private fun steps(): List<View> = ArrayList<View>().also { found ->
        fun look(view: View) {
            if (view.visibility != View.VISIBLE) return
            if (view.isFocusable && (view.isClickable || view is android.widget.EditText)) found += view
            else if (view is ViewGroup) for (at in 0 until view.childCount) look(view.getChildAt(at))
        }
        look(root())
    }

    fun key(event: KeyEvent): Boolean {
        val down = event.action == KeyEvent.ACTION_DOWN
        when (event.keyCode) {
            KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT -> if (down) {
                val all = steps()
                val back = event.keyCode == KeyEvent.KEYCODE_DPAD_UP || event.keyCode == KeyEvent.KEYCODE_DPAD_LEFT
                val now = all.indexOfFirst { it.isFocused }
                val next = if (now < 0) 0 else (now + if (back) -1 else 1).coerceIn(0, maxOf(all.lastIndex, 0))
                all.getOrNull(next)?.let { it.requestFocusFromTouch(); it.requestRectangleOnScreen(android.graphics.Rect(0, 0, it.width, it.height)) }
            }
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER ->
                once(event) { steps().firstOrNull { it.isFocused }?.performClick() }
            KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_ESCAPE -> once(event, back)
        }
        return true
    }

    private fun once(event: KeyEvent, act: () -> Unit) {
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) pressed = event.keyCode
        if (event.action == KeyEvent.ACTION_UP && pressed == event.keyCode) {
            pressed = 0
            if (!event.isCanceled) act()
        }
    }
}

/**
 * A dialog that comes and goes as [Motion] says: [moving] slides as the whole fades. What its
 * closing leads to is done at once ([gone]), while the window, which takes no more keys or touches,
 * still fades out.
 */
open class SheetDialog(context: Context, theme: Int = 0, private val moving: () -> View?) : android.app.Dialog(context, theme) {
    var gone: () -> Unit = {}
    var cancelled: () -> Unit = {}
    private var leaving = false

    override fun isShowing(): Boolean = super.isShowing() && !leaving

    override fun show() {
        val before = super.isShowing()
        leaving = false
        super.show()
        if (before) return
        val whole = window?.decorView
        val part = moving()
        if (part !== whole) whole?.let { Motion.fadeIn(it) }
        part?.let { Motion.slideIn(it) }
    }

    override fun cancel() {
        if (!isShowing) return
        cancelled()
        dismiss()
    }

    private fun close() {
        // The activity may have gone while it faded, and its windows with it.
        runCatching { super.dismiss() }
    }

    override fun dismiss() {
        if (leaving) return
        if (!super.isShowing()) return close()
        leaving = true
        window?.addFlags(
            android.view.WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or android.view.WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
        )
        val whole = window?.decorView
        val part = moving()
        val host = runCatching { SheetBuilder.activityOf(context) }.getOrNull()
        when {
            whole == null || host?.isFinishing == true || host?.isDestroyed == true -> close()
            part == null || part === whole -> Motion.slideOut(whole) { close() }
            else -> {
                Motion.slideOut(part) {}
                Motion.fadeOut(whole) { close() }
            }
        }
        gone()
    }
}
