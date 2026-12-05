// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.app.Activity
import android.app.Dialog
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

/**
 * A list to choose from, or a value to type, over one of the reader's screens, drawn as the
 * screen is (the maintainer, 2026-12-04: "we need to make the anki setup screens for handlebars
 * etc in our native look"): the theme's ground and ink, a rule of the accent at its top, its
 * name in small tracked capitals, a row a choice with a hairline under it and a line that says
 * what it gives. In place of a stock dialog or menu, whose grey sheet and round chips are no part
 * of the app. [text] and [mono] are the screen's faces, taken from views it has already dressed.
 *
 * Rows take focus, so a d-pad or a controller works it as a touch does.
 */
class ReaderSheet(
    private val activity: Activity,
    title: CharSequence,
    private val text: Typeface?,
    private val mono: Typeface?,
    /** False for a name that is written as it is (a note type's field): no capitals. */
    capitals: Boolean = true,
) {
    private val dialog = Dialog(activity)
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

    private fun colour(attribute: Int) = MaterialColors.getColor(root, attribute)
    private fun dp(value: Float): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, activity.resources.displayMetrics).toInt()

    init {
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE)
        root.addView(
            View(activity).apply { setBackgroundColor(colour(com.google.android.material.R.attr.colorPrimary)) },
            LinearLayout.LayoutParams(MATCH, dp(2f))
        )
        root.addView(TextView(activity).apply {
            this.text = if (capitals) title.toString().uppercase() else title
            typeface = mono
            letterSpacing = if (capitals) .14f else .04f
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
            setPadding(dp(20f), dp(16f), dp(20f), dp(10f))
        })
        root.addView(head, LinearLayout.LayoutParams(MATCH, WRAP))
        val scroll = ScrollView(activity)
        scroll.addView(rows, ViewGroup.LayoutParams(MATCH, WRAP))
        // The rows give way where the screen is short: the name, a value being typed and the foot stay.
        root.addView(scroll, LinearLayout.LayoutParams(MATCH, 0, 1f))
        root.addView(foot, LinearLayout.LayoutParams(MATCH, WRAP))
        dialog.setContentView(root)
        dialog.setOnDismissListener { onDismiss?.invoke() }
    }

    /** A line of words under the name: what the value is for. */
    fun note(said: CharSequence) {
        head.addView(TextView(activity).apply {
            this.text = said
            typeface = this@ReaderSheet.text
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
            setPadding(dp(20f), 0, dp(20f), dp(10f))
        })
    }

    /** A value typed here; the keyboard comes with the sheet. */
    fun edit(value: CharSequence, hint: CharSequence = "", type: Int = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS): EditText {
        val field = EditText(activity).apply {
            setText(value)
            this.hint = hint
            inputType = type
            isSingleLine = true
            typeface = if (type and InputType.TYPE_TEXT_VARIATION_PASSWORD == InputType.TYPE_TEXT_VARIATION_PASSWORD) Typeface.DEFAULT else mono
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
            setHintTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
            background = GradientDrawable().apply {
                setColor(colour(com.google.android.material.R.attr.colorSurface))
                setStroke(dp(1f), colour(com.google.android.material.R.attr.colorPrimary))
            }
            setPadding(dp(12f), dp(10f), dp(12f), dp(10f))
            setSelection(this.text.length)
        }
        head.addView(field, LinearLayout.LayoutParams(MATCH, WRAP).apply {
            marginStart = dp(20f)
            marginEnd = dp(20f)
            bottomMargin = dp(12f)
        })
        editor = field
        return field
    }

    /**
     * Buttons under the value being typed, each a word ([words]: its label and the word) that a tap
     * puts into the value or takes out again, marked ✓ while it is there (the maintainer, 2026-12-05,
     * of the tags: "need to be able to pick from the variables in here"). After [edit].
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
                minimumHeight = dp(36f)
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
            marginStart = dp(20f)
            marginEnd = dp(20f)
            bottomMargin = dp(12f)
        })
    }

    /**
     * A choice: its [label] ([code]: in the capitals' face as it is written, a marker), under it
     * what it gives, the one in use in the accent. The sheet goes with the tap unless [stay].
     */
    fun row(label: CharSequence, said: CharSequence? = null, chosen: Boolean = false, code: Boolean = false, stay: Boolean = false, tap: () -> Unit) {
        val row = LinearLayout(activity).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(48f)
            setPadding(dp(20f), dp(9f), dp(20f), dp(9f))
            isFocusable = true
            isClickable = true
            val ripple = TypedValue()
            activity.theme.resolveAttribute(android.R.attr.selectableItemBackground, ripple, true)
            setBackgroundResource(ripple.resourceId)
            setOnClickListener {
                if (!stay) dialog.dismiss()
                tap()
            }
        }
        row.addView(TextView(activity).apply {
            this.text = label
            typeface = if (code) mono else this@ReaderSheet.text
            setTextSize(TypedValue.COMPLEX_UNIT_SP, if (code) 14f else 16f)
            setTextColor(colour(if (chosen) com.google.android.material.R.attr.colorPrimary else com.google.android.material.R.attr.colorOnSurface))
        })
        if (!said.isNullOrEmpty()) {
            row.addView(TextView(activity).apply {
                this.text = said
                typeface = this@ReaderSheet.text
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
                setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
            })
        }
        rows.addView(row, LinearLayout.LayoutParams(MATCH, WRAP))
        rows.addView(
            View(activity).apply { setBackgroundColor(colour(com.google.android.material.R.attr.colorOutlineVariant)) },
            LinearLayout.LayoutParams(MATCH, 1).apply {
                marginStart = dp(20f)
                marginEnd = dp(20f)
            }
        )
    }

    /** A button at the foot ([strong]: the accent's, what the sheet is for). The sheet goes with it. */
    fun button(label: CharSequence, strong: Boolean = false, tap: () -> Unit = {}) {
        foot.setPadding(dp(14f), dp(8f), dp(14f), dp(10f))
        foot.addView(TextView(activity).apply {
            this.text = label.toString().uppercase()
            typeface = mono
            letterSpacing = .1f
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            gravity = Gravity.CENTER
            minimumHeight = dp(40f)
            setPadding(dp(18f), 0, dp(18f), 0)
            isFocusable = true
            isClickable = true
            if (strong) {
                setTextColor(colour(com.google.android.material.R.attr.colorOnPrimary))
                setBackgroundColor(colour(com.google.android.material.R.attr.colorPrimary))
            } else {
                setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
                background = GradientDrawable().apply { setStroke(dp(1f), colour(com.google.android.material.R.attr.colorOutline)) }
            }
            setOnClickListener {
                dialog.dismiss()
                tap()
            }
        }, LinearLayout.LayoutParams(WRAP, WRAP).apply { marginStart = dp(8f) })
    }

    fun dismiss() {
        if (dialog.isShowing) dialog.dismiss()
    }

    /** Adjusts the sheet width after a fold, rotation or split-screen resize. */
    fun resize() {
        if (!dialog.isShowing) return
        val metrics = activity.resources.displayMetrics
        dialog.window?.setLayout(minOf(metrics.widthPixels - dp(32f), dp(560f)), WRAP)
    }

    fun show() {
        if (activity.isFinishing || activity.isDestroyed) return
        val window = dialog.window ?: return
        window.setBackgroundDrawable(GradientDrawable().apply {
            setColor(colour(com.google.android.material.R.attr.colorSurfaceContainer))
            setStroke(1, colour(com.google.android.material.R.attr.colorOutline))
        })
        val metrics = activity.resources.displayMetrics
        window.setLayout(minOf(metrics.widthPixels - dp(32f), dp(560f)), WRAP)
        if (editor != null) {
            window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE or WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
        }
        dialog.show()
        // Asked again once shown: a dialog's first layout is the theme's own width.
        window.setLayout(minOf(metrics.widthPixels - dp(32f), dp(560f)), WRAP)
        editor?.requestFocus()
    }

    private companion object {
        const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
        const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT
    }
}
