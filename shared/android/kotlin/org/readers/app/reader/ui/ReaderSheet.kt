// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.text.InputType
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.Window
import android.view.WindowManager
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import com.google.android.material.color.MaterialColors
import org.readers.app.R

/**
 * The app's one panel for a list, a value to type or a question: a square frame on the raised
 * ground, a heading in small spaced capitals and rows with hairlines between them. The value in
 * use has the accent bar and a tint, and one tap chooses. Works over any of the app's activities,
 * as a dialog, and on a second display, as a view of its window ([SheetPlace])
 * ([ReaderFaces.themed] gives it the reader's colours).
 *
 * Rows are focusable so d-pad and controller navigation work alongside touch.
 */
class ReaderSheet(
    private val host: Context,
    title: CharSequence,
    private val text: Typeface? = ReaderFaces.text(host),
    private val mono: Typeface? = ReaderFaces.mono(host),
    /** False for a name that is written as it is (a note type's field): no capitals. */
    capitals: Boolean = true,
) : android.content.DialogInterface {
    /** What the views are made with: the activity in the reader's theme. */
    val activity: Context = ReaderFaces.themed(host)
    /** The second display's window this opens in, or null: a dialog over the activity. */
    private val place = SheetPlace.of(host)
    private val dialog: SheetDialog? = if (place == null) SheetDialog(this.activity) { window?.decorView } else null
    private var shown: SheetStack.Shown? = null
    private var onKey: android.content.DialogInterface.OnKeyListener? = null
    private val root = LinearLayout(activity).apply { orientation = LinearLayout.VERTICAL }
    private val head = LinearLayout(activity).apply { orientation = LinearLayout.VERTICAL }
    private val rows = LinearLayout(activity).apply { orientation = LinearLayout.VERTICAL }
    private val foot = LinearLayout(activity).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.END
    }
    private var editor: EditText? = null

    /** Called as the sheet goes, however it goes (a choice, the foot's button, back). */
    var onDismiss: (() -> Unit)? = null

    /** Called before [onDismiss] when the sheet is left by back or a tap beside it. */
    var onCancel: (() -> Unit)? = null

    /** False: only its buttons take the sheet away. */
    var cancelable: Boolean = true
        set(can) {
            field = can
            dialog?.setCancelable(can)
        }

    /** The foot's buttons that [SheetBuilder] made, by DialogInterface's numbers. */
    internal val buttons = HashMap<Int, View>()

    fun getButton(which: Int): View? = buttons[which]

    private fun colour(attribute: Int) = MaterialColors.getColor(root, attribute)
    private fun dp(value: Float): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, activity.resources.displayMetrics).toInt()

    init {
        dialog?.requestWindowFeature(Window.FEATURE_NO_TITLE)
        root.setPadding(1, 1, 1, 1)
        root.addView(TextView(activity).apply {
            this.text = if (capitals) title.toString().uppercase() else title
            typeface = mono
            letterSpacing = if (capitals) .14f else .04f
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
            setPadding(dp(18f), dp(15f), dp(18f), dp(13f))
            androidx.core.view.ViewCompat.setAccessibilityHeading(this, true)
            // A question that is its own heading: only the space above it.
            if (title.isEmpty()) {
                setPadding(0, dp(16f), 0, 0)
                textSize = 0f
            }
        })
        root.addView(head, LinearLayout.LayoutParams(MATCH, WRAP))
        val scroll = ScrollView(activity)
        scroll.addView(rows, ViewGroup.LayoutParams(MATCH, WRAP))
        // The rows give way where the screen is short: the name, a value being typed and the foot stay.
        root.addView(scroll, LinearLayout.LayoutParams(MATCH, 0, 1f))
        root.addView(foot, LinearLayout.LayoutParams(MATCH, WRAP))
        dialog?.setContentView(root)
        dialog?.gone = { onDismiss?.invoke() }
        dialog?.cancelled = { onCancel?.invoke() }
    }

    /** A line of words under the name: what the value is for. */
    fun note(said: CharSequence) {
        head.addView(TextView(activity).apply {
            if (message == null) message = this
            this.text = said
            typeface = this@ReaderSheet.text
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
            setLineSpacing(0f, 1.2f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
            setPadding(dp(18f), 0, dp(18f), dp(14f))
        })
    }

    private var message: TextView? = null

    /** Says something else where the first [note] stands. */
    fun setMessage(said: CharSequence) {
        message?.text = said
    }

    val window: Window? get() = dialog?.window

    fun setOnKeyListener(listener: android.content.DialogInterface.OnKeyListener) {
        onKey = listener
        dialog?.setOnKeyListener(listener)
    }

    fun setOnDismissListener(act: () -> Unit) {
        onDismiss = act
    }

    /** What something is, by the name of it: a line that is only read. */
    fun fact(what: CharSequence, value: CharSequence, hot: Boolean = false) {
        fun words(said: CharSequence, face: Typeface?, size: Float, tint: Int) = TextView(activity).apply {
            this.text = said
            typeface = face
            setTextSize(TypedValue.COMPLEX_UNIT_SP, size)
            setTextColor(colour(tint))
        }
        rows.addView(LinearLayout(activity).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(dp(18f), dp(4f), dp(18f), dp(4f))
            addView(words(what, this@ReaderSheet.text, 14f, com.google.android.material.R.attr.colorOnSurfaceVariant), LinearLayout.LayoutParams(dp(104f), WRAP))
            addView(words(value, this@ReaderSheet.text, 14f,
                if (hot) com.google.android.material.R.attr.colorPrimary else com.google.android.material.R.attr.colorOnSurface), LinearLayout.LayoutParams(0, WRAP, 1f))
        })
    }

    /** The name of the rows after it, in a panel with more than one group of them. */
    fun caption(said: CharSequence) {
        rows.addView(TextView(activity).apply {
            this.text = said.toString().uppercase()
            typeface = mono
            letterSpacing = .1f
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
            setPadding(dp(18f), dp(16f), dp(18f), dp(8f))
            androidx.core.view.ViewCompat.setAccessibilityHeading(this, true)
        })
    }

    /** Something drawn under the heading: a preview, a progress line. [tall] in pixels, or the view's own height. */
    fun view(view: View, tall: Int = WRAP) {
        head.addView(view, LinearLayout.LayoutParams(MATCH, tall).apply {
            marginStart = dp(18f)
            marginEnd = dp(18f)
            bottomMargin = dp(12f)
        })
    }

    /** A form or a page of its own, which scrolls with the rows; its text fields get the sheet's look. */
    fun content(view: View) {
        (view.parent as? ViewGroup)?.removeView(view)
        fun dress(one: View) {
            if (one is EditText) {
                if (editor == null) editor = one
                dressField(one)
            }
            if (one is ViewGroup) for (at in 0 until one.childCount) dress(one.getChildAt(at))
        }
        dress(view)
        rows.addView(view, LinearLayout.LayoutParams(MATCH, WRAP).apply { bottomMargin = dp(12f) })
    }

    private fun dressField(field: EditText) = field.apply {
        minimumHeight = dp(48f)
        typeface = if (inputType and InputType.TYPE_TEXT_VARIATION_PASSWORD == InputType.TYPE_TEXT_VARIATION_PASSWORD) Typeface.DEFAULT else mono
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
        setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
        setHintTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
        background = GradientDrawable().apply {
            setColor(colour(com.google.android.material.R.attr.colorSurface))
            setStroke(dp(1f), colour(com.google.android.material.R.attr.colorPrimary))
        }
        setPadding(dp(12f), dp(12f), dp(12f), dp(12f))
        (layoutParams as? ViewGroup.MarginLayoutParams)?.let { if (it.bottomMargin < dp(8f)) it.bottomMargin = dp(8f) }
    }

    /** Takes the rows away, for a list that is made again while the panel stays open. */
    fun clearRows() {
        rows.removeAllViews()
        current = null
    }

    /** A value typed here; the keyboard comes with the sheet. */
    fun edit(value: CharSequence, hint: CharSequence = "", type: Int = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS,
             label: CharSequence? = null, lines: Int = 1): EditText {
        if (label != null) head.addView(TextView(activity).apply {
            this.text = label
            typeface = this@ReaderSheet.text
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
            setPadding(dp(18f), 0, dp(18f), dp(4f))
        })
        val field = EditText(activity).apply {
            setText(value)
            this.hint = hint
            inputType = type
            if (lines == 1) isSingleLine = true else {
                minLines = lines
                maxLines = lines * 2
                gravity = Gravity.TOP or Gravity.START
            }
            dressField(this)
            setSelection(this.text.length)
        }
        head.addView(field, LinearLayout.LayoutParams(MATCH, WRAP).apply {
            marginStart = dp(18f)
            marginEnd = dp(18f)
            bottomMargin = dp(12f)
        })
        if (editor == null) editor = field
        return field
    }

    /**
     * Adds toggle chips below the text field for each (label, token) pair in [words]. Tapping a
     * chip inserts or removes the space-delimited token and displays a checkmark while present.
     * Must be called after [edit].
     */
    fun toggles(words: List<Pair<String, String>>) {
        val field = editor ?: return
        val line = LinearLayout(activity).apply { orientation = LinearLayout.HORIZONTAL }
        val buttons = words.map { (label, word) ->
            TextView(activity).apply {
                typeface = mono
                letterSpacing = .1f
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
                gravity = Gravity.CENTER
                minimumHeight = dp(48f)
                setPadding(dp(12f), 0, dp(12f), 0)
                isFocusable = true
                isClickable = true
                setOnClickListener {
                    val now = field.text.toString().split(' ').filter { it.isNotEmpty() }.toMutableList()
                    if (word in now) now.removeAll { it == word } else now += word
                    field.setText(now.joinToString(" "))
                    field.setSelection(field.text.length)
                }
            }
        }
        fun mark() {
            val now = field.text.toString().split(' ')
            for ((button, said) in buttons.zip(words)) {
                val (label, word) = said
                val on = word in now
                button.text = (if (on) "✓ " else "+ ") + label.uppercase()
                button.setTextColor(colour(if (on) com.google.android.material.R.attr.colorOnSurface else com.google.android.material.R.attr.colorOnSurfaceVariant))
                button.background = GradientDrawable().apply {
                    if (on) setColor(colour(com.google.android.material.R.attr.colorPrimary) and 0x00FFFFFF or 0x2E000000)
                    setStroke(dp(1f), colour(if (on) com.google.android.material.R.attr.colorPrimary else com.google.android.material.R.attr.colorOutlineVariant))
                }
            }
        }
        for (button in buttons) line.addView(button, LinearLayout.LayoutParams(WRAP, WRAP).apply { marginEnd = dp(8f) })
        mark()
        field.addTextChangedListener(object : android.text.TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {}
            override fun afterTextChanged(s: android.text.Editable?) = mark()
        })
        head.addView(line, LinearLayout.LayoutParams(MATCH, WRAP).apply {
            marginStart = dp(18f)
            marginEnd = dp(18f)
            bottomMargin = dp(12f)
        })
    }

    /** The row of the value in use: in sight and in hand as the panel opens. */
    private var current: View? = null

    /**
     * A choice: its [label] ([code]: in the capitals' face as it is written, a marker), under it
     * what it gives, at its right a short [mark] ("Default") or a [widget]. [chosen]: the value in
     * use. The panel goes with the tap unless [stay].
     */
    fun row(label: CharSequence, said: CharSequence? = null, chosen: Boolean = false, code: Boolean = false, stay: Boolean = false,
            mark: CharSequence? = null, widget: View? = null, tap: () -> Unit): View {
        val row = LinearLayout(activity).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(52f)
            setPadding(dp(18f), dp(8f), dp(18f), dp(8f))
            isFocusable = true
            isClickable = true
            isActivated = chosen
            setBackgroundResource(R.drawable.reader_row_ground)
            setOnClickListener {
                if (!stay) dismiss()
                tap()
            }
        }
        val words = LinearLayout(activity).apply { orientation = LinearLayout.VERTICAL }
        words.addView(TextView(activity).apply {
            this.text = label
            typeface = if (code) mono else this@ReaderSheet.text
            setTextSize(TypedValue.COMPLEX_UNIT_SP, if (code) 14f else 16f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
        })
        if (!said.isNullOrEmpty()) {
            words.addView(TextView(activity).apply {
                this.text = said
                typeface = this@ReaderSheet.text
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
                setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
            })
        }
        row.addView(words, LinearLayout.LayoutParams(0, WRAP, 1f))
        if (!mark.isNullOrEmpty()) row.addView(TextView(activity).apply {
            this.text = mark.toString().uppercase()
            typeface = mono
            letterSpacing = .08f
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
        }, LinearLayout.LayoutParams(WRAP, WRAP).apply { marginStart = dp(14f) })
        if (widget != null) row.addView(widget, LinearLayout.LayoutParams(WRAP, WRAP).apply { marginStart = dp(14f) })
        rows.addView(hairline(), LinearLayout.LayoutParams(MATCH, 1))
        rows.addView(row, LinearLayout.LayoutParams(MATCH, WRAP))
        if (chosen) current = row
        return row
    }

    private fun hairline() = View(activity).apply { setBackgroundColor(colour(com.google.android.material.R.attr.colorOutlineVariant)) }

    /** A button at the foot ([strong]: the accent's, what the sheet is for). The sheet goes with it. */
    fun button(label: CharSequence, strong: Boolean = false, stay: Boolean = false, tap: () -> Unit = {}): View {
        foot.setPadding(dp(18f), dp(10f), dp(18f), dp(14f))
        val button = TextView(activity).apply {
            this.text = label.toString().uppercase()
            typeface = mono
            letterSpacing = .1f
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            gravity = Gravity.CENTER
            minimumHeight = dp(48f)
            maxLines = 2
            setPadding(dp(16f), 0, dp(16f), 0)
            isFocusable = true
            isClickable = true
            // In hand with a controller: a frame in the ink, which shows on the accent too.
            val ink = colour(com.google.android.material.R.attr.colorOnSurface)
            fun face(focused: Boolean) {
                background = GradientDrawable().apply {
                    if (strong) setColor(colour(com.google.android.material.R.attr.colorPrimary))
                    setStroke(if (focused) dp(2f) else dp(1f), if (focused) ink else colour(
                        if (strong) com.google.android.material.R.attr.colorPrimary else com.google.android.material.R.attr.colorOutline))
                }
            }
            setTextColor(if (strong) colour(com.google.android.material.R.attr.colorOnPrimary) else ink)
            face(false)
            setOnFocusChangeListener { _, has -> face(has) }
            setOnClickListener {
                if (!stay) dismiss()
                tap()
            }
        }
        foot.addView(button, LinearLayout.LayoutParams(WRAP, WRAP).apply { marginStart = dp(8f) })
        if (strong && editor == null) current = current ?: button
        return button
    }

    override fun cancel() {
        dialog?.cancel()
        if (shown?.isShowing == true) {
            onCancel?.invoke()
            shown?.dismiss()
        }
    }

    override fun dismiss() {
        if (dialog?.isShowing == true) dialog.dismiss()
        shown?.dismiss()
    }

    val isShowing: Boolean get() = dialog?.isShowing ?: (shown?.isShowing == true)

    /** The display this is drawn on, wide: the second display's own, where it opens there. */
    private val across: Int get() = place?.sheets?.width?.takeIf { it > 0 } ?: activity.resources.displayMetrics.widthPixels

    private fun width(): Int = minOf(across - dp(32f), dp(if (editor == null) 460f else 560f))

    /** Adjusts the sheet width after a fold, rotation or split-screen resize. */
    fun resize() {
        if (dialog?.isShowing == true) dialog.window?.setLayout(width(), WRAP)
    }

    /** Buttons too long to stand side by side stand under each other, what the panel is for on top. */
    private fun stackButtons() {
        if (foot.childCount < 2 || foot.orientation == LinearLayout.VERTICAL) return
        foot.measure(View.MeasureSpec.UNSPECIFIED, View.MeasureSpec.UNSPECIFIED)
        if (foot.measuredWidth <= width()) return
        val buttons = (0 until foot.childCount).map { foot.getChildAt(it) }.reversed()
        foot.removeAllViews()
        foot.orientation = LinearLayout.VERTICAL
        for (button in buttons) foot.addView(button, LinearLayout.LayoutParams(MATCH, WRAP).apply { topMargin = dp(8f) })
    }

    private fun ground() = GradientDrawable().apply {
        setColor(colour(com.google.android.material.R.attr.colorSurfaceContainer))
        setStroke(1, colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
    }

    /** On a second display: over what is in its window, with the controller's keys handed to it. */
    private fun showIn(place: SheetPlace) {
        root.background = ground()
        root.isClickable = true // a tap on the panel is not one beside it
        stackButtons()
        val leave = { if (cancelable) cancel() }
        val walk = SheetKeys({ root }, leave)
        shown = place.sheets.show(
            root, android.widget.FrameLayout.LayoutParams(width(), WRAP, Gravity.CENTER), dp(8f),
            SheetStack.dimOf(colour(com.google.android.material.R.attr.colorSurface)),
            keys = { event -> onKey?.onKey(this, event.keyCode, event) == true || walk.key(event) }, away = leave,
            gone = {
                if (editor != null) place.typing(false)
                onDismiss?.invoke()
            },
        )
        val first = editor ?: current
        if (editor != null) place.typing(true)
        first?.requestFocusFromTouch()
        if (editor == null) first?.post { first.requestRectangleOnScreen(android.graphics.Rect(0, -first.height, first.width, first.height * 2)) }
    }

    fun show() {
        place?.let { return showIn(it) }
        val host = SheetBuilder.activityOf(host)
        if (host.isFinishing || host.isDestroyed) return
        val window = dialog?.window ?: return
        window.setBackgroundDrawable(ground())
        window.setLayout(width(), WRAP)
        stackButtons()
        if (editor != null) {
            window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE or WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
        }
        dialog.show()
        // Asked again once shown: a dialog's first layout is the theme's own width.
        window.setLayout(width(), WRAP)
        window.withoutBarsAs(host)
        val first = editor ?: current
        first?.requestFocus()
        if (editor == null) first?.post { first.requestRectangleOnScreen(android.graphics.Rect(0, -first.height, first.width, first.height * 2)) }
    }

    companion object {
        private const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
        private const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT

        /** One of [labels], tapped; [now] is in use and [default] is marked, each by its place or -1. */
        fun list(activity: Context, title: CharSequence, labels: List<CharSequence>, now: Int = -1, default: Int = -1, take: (Int) -> Unit): ReaderSheet {
            val sheet = ReaderSheet(activity, title)
            labels.forEachIndexed { at, label ->
                sheet.row(label, chosen = at == now, mark = if (at == default) activity.getString(R.string.reader_value_default) else null) { take(at) }
            }
            return sheet
        }

        /** A question with [yes] and Cancel; [note] says what goes. */
        fun ask(activity: Context, title: CharSequence, note: CharSequence?, yes: CharSequence, no: CharSequence = activity.getString(R.string.reader_dict_cancel),
                capitals: Boolean = true, done: () -> Unit): ReaderSheet {
            val sheet = ReaderSheet(activity, title, capitals = capitals)
            if (!note.isNullOrEmpty()) sheet.note(note)
            sheet.button(no)
            sheet.button(yes, strong = true, tap = done)
            return sheet
        }

        /** One value to type. */
        fun type(activity: Context, title: CharSequence, value: CharSequence, hint: CharSequence = "", note: CharSequence? = null,
                 type: Int = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS, lines: Int = 1,
                 yes: CharSequence = activity.getString(android.R.string.ok), take: (String) -> Unit): ReaderSheet {
            val sheet = ReaderSheet(activity, title)
            if (!note.isNullOrEmpty()) sheet.note(note)
            val field = sheet.edit(value, hint, type, lines = lines)
            if (type and InputType.TYPE_CLASS_NUMBER == InputType.TYPE_CLASS_NUMBER) field.selectAll()
            if (lines == 1) field.setOnEditorActionListener { _, _, _ ->
                sheet.dismiss()
                take(field.text.toString())
                true
            }
            sheet.button(activity.getString(R.string.reader_dict_cancel))
            sheet.button(yes, strong = true) { take(field.text.toString()) }
            return sheet
        }
    }
}

/** Over a screen without the system's bars, a dialog's window (once shown) leaves them away too. */
internal fun android.view.Window.withoutBarsAs(host: android.app.Activity) {
    if (host.window?.decorView?.rootWindowInsets?.isVisible(android.view.WindowInsets.Type.statusBars()) != false) return
    runCatching { SystemBars.hide(this) }
}
