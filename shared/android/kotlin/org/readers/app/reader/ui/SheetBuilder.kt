// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import android.content.DialogInterface
import android.view.View

/**
 * A question, a list or a small form in the app's own panel ([ReaderSheet]), written as Android's
 * dialog builder is. An item's second line, after a line break, is said under its name.
 */
class SheetBuilder(private val context: Context) {
    private var title: CharSequence = ""
    private var message: CharSequence = ""
    private var view: View? = null
    private var items: List<CharSequence> = emptyList()
    private var chosen = -1
    private var ticked: BooleanArray? = null
    private var onItem: (ReaderSheet, Int) -> Unit = { _, _ -> }
    private var onTick: (ReaderSheet, Int, Boolean) -> Unit = { _, _, _ -> }
    private val buttons = HashMap<Int, Pair<CharSequence, (ReaderSheet, Int) -> Unit>>()
    private var gone: (() -> Unit)? = null
    private var cancelled: (() -> Unit)? = null
    private var cancelable = true

    fun setTitle(said: CharSequence?) = apply { title = said ?: "" }
    fun setTitle(said: Int) = setTitle(context.getString(said))
    fun setMessage(said: CharSequence?) = apply { message = said ?: "" }
    fun setMessage(said: Int) = setMessage(context.getString(said))
    fun setView(shown: View?) = apply { view = shown }
    fun setCancelable(can: Boolean) = apply { cancelable = can }

    fun setItems(names: Array<out CharSequence>, tap: (ReaderSheet, Int) -> Unit) = apply {
        items = names.toList()
        onItem = tap
    }

    /** One tap chooses: the panel goes with it. */
    fun setSingleChoiceItems(names: Array<out CharSequence>, now: Int, tap: (ReaderSheet, Int) -> Unit) = apply {
        setItems(names, tap)
        chosen = now
    }

    fun setMultiChoiceItems(names: Array<out CharSequence>, on: BooleanArray, tap: (ReaderSheet, Int, Boolean) -> Unit) = apply {
        items = names.toList()
        ticked = on.copyOf()
        onTick = tap
    }

    fun setPositiveButton(said: CharSequence, tap: ((ReaderSheet, Int) -> Unit)? = null) = button(DialogInterface.BUTTON_POSITIVE, said, tap)
    fun setPositiveButton(said: Int, tap: ((ReaderSheet, Int) -> Unit)? = null) = setPositiveButton(context.getString(said), tap)
    fun setNegativeButton(said: CharSequence, tap: ((ReaderSheet, Int) -> Unit)? = null) = button(DialogInterface.BUTTON_NEGATIVE, said, tap)
    fun setNegativeButton(said: Int, tap: ((ReaderSheet, Int) -> Unit)? = null) = setNegativeButton(context.getString(said), tap)
    fun setNeutralButton(said: CharSequence, tap: ((ReaderSheet, Int) -> Unit)? = null) = button(DialogInterface.BUTTON_NEUTRAL, said, tap)
    fun setNeutralButton(said: Int, tap: ((ReaderSheet, Int) -> Unit)? = null) = setNeutralButton(context.getString(said), tap)

    private fun button(which: Int, said: CharSequence, tap: ((ReaderSheet, Int) -> Unit)?) = apply { buttons[which] = said to (tap ?: { _, _ -> }) }

    fun setOnDismissListener(act: () -> Unit) = apply { gone = act }
    /** Called when the panel is left by Back or a tap beside it. */
    fun setOnCancelListener(act: () -> Unit) = apply { cancelled = act }

    fun create(): ReaderSheet {
        val sheet = ReaderSheet(hostOf(context) ?: throw IllegalArgumentException("a panel needs an activity or a second display's window"), title)
        if (message.isNotEmpty()) sheet.note(message)
        view?.let { sheet.content(it) }
        items.forEachIndexed { at, item ->
            val name = item.toString().substringBefore('\n')
            val said = item.toString().substringAfter('\n', "")
            val on = ticked
            if (on != null) {
                val use = SquareSwitch(sheet.activity).apply { isChecked = on[at]; isClickable = false; isFocusable = false }
                sheet.row(name, said, stay = true, widget = use) {
                    on[at] = !on[at]
                    use.isChecked = on[at]
                    onTick(sheet, at, on[at])
                }
            } else sheet.row(name, said, chosen = at == chosen) { onItem(sheet, at) }
        }
        for (which in listOf(DialogInterface.BUTTON_NEGATIVE, DialogInterface.BUTTON_NEUTRAL, DialogInterface.BUTTON_POSITIVE)) {
            val (said, tap) = buttons[which] ?: continue
            sheet.buttons[which] = sheet.button(said, strong = which == DialogInterface.BUTTON_POSITIVE) { tap(sheet, which) }
        }
        sheet.onDismiss = gone
        sheet.onCancel = cancelled
        sheet.cancelable = cancelable
        return sheet
    }

    fun show(): ReaderSheet = create().also { it.show() }

    companion object {
        /** What a panel asked for from [context] opens over: a second display's window, else the activity; null for neither. */
        fun hostOf(context: Context): Context? = if (SheetPlace.of(context) != null) context else runCatching { activityOf(context) }.getOrNull()

        fun activityOf(context: Context): Activity {
            var at: Context = context
            while (at !is Activity) at = (at as? ContextWrapper)?.baseContext ?: throw IllegalArgumentException("a panel needs an activity")
            return at
        }
    }
}
