// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.graphics.drawable.GradientDrawable
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.ImageButton
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import com.google.android.material.color.MaterialColors
import com.google.android.material.progressindicator.LinearProgressIndicator
import org.readers.app.R

/**
 * The parts the long list screens (Dictionaries, Game scripts) are made of on a phone held
 * upright: a heading that folds its section, a row's line of small capitals, the foot of actions
 * for marked rows, the strip that shows a running job and its summary, and the search field.
 */
object ListParts {
    private const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
    private const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT

    /**
     * Holds the screen upright on a phone: one display narrower than 600 dp. A device with a second
     * display (the Thor's two screens), a tablet or an unfolded foldable keeps the shape of the
     * screen it is on, as the other settings screens do.
     */
    fun uprightOnPhone(activity: android.app.Activity) {
        // An activity that is not yet on a display has none to give (Context.getDisplay throws):
        // its window manager's display is asked then.
        @Suppress("DEPRECATION")
        val on = runCatching { activity.display }.getOrNull() ?: runCatching { activity.windowManager.defaultDisplay }.getOrNull()
        val phone = activity.resources.configuration.smallestScreenWidthDp < 600 &&
            org.readers.app.reader.ReaderSettings.secondDisplayOf(activity) == null &&
            (on?.displayId ?: android.view.Display.DEFAULT_DISPLAY) == android.view.Display.DEFAULT_DISPLAY
        activity.requestedOrientation =
            if (phone) android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
            else android.content.pm.ActivityInfo.SCREEN_ORIENTATION_BEHIND
    }

    fun dp(context: Context, value: Float): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, context.resources.displayMetrics).toInt()

    fun colour(view: View, attr: Int) = MaterialColors.getColor(view, attr)
    fun ink(view: View) = colour(view, com.google.android.material.R.attr.colorOnSurface)
    fun muted(view: View) = colour(view, com.google.android.material.R.attr.colorOnSurfaceVariant)
    fun accent(view: View) = colour(view, com.google.android.material.R.attr.colorPrimary)
    fun raised(view: View) = colour(view, com.google.android.material.R.attr.colorSurfaceVariant)

    /** The pages' small tracked capitals (the summary id is the one the page's look sets in its face). */
    fun caps(context: Context, said: CharSequence = "", sizeSp: Float = 11f): TextView = TextView(context).apply {
        id = android.R.id.summary
        text = said
        isAllCaps = true
        letterSpacing = .12f
        setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp)
        setTextColor(muted(this))
        maxLines = 1
        ellipsize = TextUtils.TruncateAt.END
    }

    /** A flat button of small capitals, as the page's look draws buttons. */
    fun flat(context: Context, said: CharSequence, action: () -> Unit): Button =
        Button(context, null, android.R.attr.borderlessButtonStyle).apply {
            text = said
            isAllCaps = true
            minWidth = 0
            minimumWidth = 0
            setPadding(dp(context, 10f), 0, dp(context, 10f), 0)
            setOnClickListener { action() }
        }

    /** A framed button ([strong]: filled with the accent, what the page is for), as [ReaderSheet] draws its own. */
    fun framed(context: Context, said: CharSequence, strong: Boolean = false, action: () -> Unit): TextView = TextView(context).apply {
        id = android.R.id.summary
        text = said
        isAllCaps = true
        letterSpacing = .08f
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
        gravity = Gravity.CENTER
        minimumHeight = dp(context, 50f)
        setPadding(dp(context, 20f), 0, dp(context, 20f), 0)
        isFocusable = true
        isClickable = true
        setTextColor(if (strong) colour(this, com.google.android.material.R.attr.colorOnPrimary) else ink(this))
        val lines = listOf(ink(this), accent(this), colour(this, com.google.android.material.R.attr.colorOutline))
        fun face(focused: Boolean) {
            background = GradientDrawable().apply {
                if (strong) setColor(lines[1])
                setStroke(dp(context, if (focused) 2f else 1f), if (focused) lines[0] else if (strong) lines[1] else lines[2])
            }
        }
        face(false)
        setOnFocusChangeListener { _, has -> face(has) }
        setOnClickListener { action() }
    }

    /** A row of a page: its [name], what is [said] of it at the right, and a [widget]; a tap anywhere on it acts. */
    fun choice(context: Context, name: CharSequence, said: CharSequence, widget: View?, action: () -> Unit): View {
        val line = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(context, 52f)
            setPadding(dp(context, 14f), 0, dp(context, 10f), 0)
            isFocusable = true
            isClickable = true
            setBackgroundResource(R.drawable.reader_row_ground)
            setOnClickListener { action() }
        }
        line.addView(TextView(context).apply {
            text = name
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            setTextColor(ink(this))
        }, LinearLayout.LayoutParams(0, WRAP, 1f))
        if (said.isNotEmpty()) line.addView(caps(context, said, 13f), LinearLayout.LayoutParams(WRAP, WRAP).apply { marginStart = dp(context, 14f) })
        if (widget != null) line.addView(widget, LinearLayout.LayoutParams(WRAP, WRAP).apply { marginStart = dp(context, 14f) })
        return LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            addView(line, LinearLayout.LayoutParams(MATCH, WRAP))
            addView(hairline(context))
        }
    }

    /**
     * The tabs of a page in [row]: words in small capitals, the one at [on] in ink over an accent
     * line, those of [hot] in the accent. [pick] is told which one was chosen.
     */
    fun tabs(row: LinearLayout, names: List<String>, on: Int, hot: Set<Int> = emptySet(), pick: (Int) -> Unit) {
        val context = row.context
        val focused = (0 until row.childCount).firstOrNull { row.getChildAt(it).isFocused }
        row.removeAllViews()
        names.forEachIndexed { at, said ->
            row.addView(caps(context, said, 13f).apply {
                gravity = Gravity.CENTER
                setPadding(dp(context, 12f), 0, dp(context, 12f), 0)
                setTextColor(if (at == on) ink(this) else if (at in hot) accent(this) else muted(this))
                if (at == on) foreground = android.graphics.drawable.LayerDrawable(
                    arrayOf(android.graphics.drawable.ColorDrawable(accent(this)))
                ).apply { setLayerInset(0, 0, dp(context, 46f), 0, 0) }
                setBackgroundResource(R.drawable.reader_row_ground)
                isSelected = at == on
                isClickable = true
                isFocusable = true
                setOnClickListener { if (at != on) pick(at) }
            }, LinearLayout.LayoutParams(WRAP, dp(context, 48f)))
        }
        if (focused != null) row.getChildAt(focused.coerceAtMost(row.childCount - 1))?.requestFocus()
    }

    /** Every word of [view] in [colour]. */
    fun tint(view: View, colour: Int) {
        if (view is TextView) view.setTextColor(colour)
        if (view is ViewGroup) for (at in 0 until view.childCount) tint(view.getChildAt(at), colour)
    }

    /** What a page has while there is nothing in it: a heading, a sentence, [rows] of choices and [button]s for what to do next. */
    class Empty(context: Context, title: CharSequence, said: CharSequence) : ScrollView(context) {
        val rows = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }
        private val wide = resources.configuration.screenWidthDp >= 600
        private val buttons = LinearLayout(context).apply { orientation = if (wide) LinearLayout.HORIZONTAL else LinearLayout.VERTICAL }

        init {
            isFillViewport = false
            // Only its rows and buttons are stops for a controller.
            isFocusable = false
            val column = LinearLayout(context).apply {
                orientation = LinearLayout.VERTICAL
                val side = resources.getDimensionPixelSize(R.dimen.shelf_margin)
                setPadding(side, dp(context, 34f), side, dp(context, 24f))
            }
            column.addView(TextView(context).apply {
                text = title
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 22f)
                setTextColor(ink(this))
                androidx.core.view.ViewCompat.setAccessibilityHeading(this, true)
            })
            column.addView(TextView(context).apply {
                text = said
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
                setLineSpacing(0f, 1.3f)
                setTextColor(muted(this))
                maxWidth = dp(context, 640f)
            }, LinearLayout.LayoutParams(WRAP, WRAP).apply { topMargin = dp(context, 10f) })
            column.addView(rows, LinearLayout.LayoutParams(MATCH, WRAP).apply { topMargin = dp(context, 14f) })
            column.addView(buttons, LinearLayout.LayoutParams(MATCH, WRAP).apply { topMargin = dp(context, 14f) })
            addView(column, ViewGroup.LayoutParams(MATCH, WRAP))
        }

        fun button(said: CharSequence, strong: Boolean = false, action: () -> Unit): TextView =
            framed(context, said, strong, action).also { buttons.addView(it, LinearLayout.LayoutParams(if (wide) WRAP else MATCH, WRAP).apply { if (wide) marginEnd = dp(context, 12f) else bottomMargin = dp(context, 10f) }) }
    }

    /** A plain row of the screen's hairline. */
    fun hairline(context: Context): View = View(context).apply {
        setBackgroundColor((ink(this) and 0x00FFFFFF) or 0x24000000)
        layoutParams = LinearLayout.LayoutParams(MATCH, 1)
    }

    /**
     * A section's heading: a chevron that says whether it is open, its name, an optional action
     * (Mark all while marking) and a count at the right. A tap on it folds or opens the section.
     */
    class Heading(context: Context) : LinearLayout(context) {
        val chevron = ImageView(context).apply {
            setImageResource(R.drawable.ic_reader_x_expand)
            imageTintList = android.content.res.ColorStateList.valueOf(muted(this))
        }
        val name = caps(context, "", 12f)
        val action = flat(context, "") {}.apply { visibility = View.GONE }
        val count = caps(context)

        init {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(context, 48f)
            setPadding(dp(context, 12f), 0, dp(context, 16f), 0)
            isClickable = true
            isFocusable = true
            name.setTextColor(ink(this))
            addView(chevron, LayoutParams(dp(context, 22f), dp(context, 22f)).apply { marginEnd = dp(context, 8f) })
            addView(name, LayoutParams(0, WRAP, 1f))
            addView(action, LayoutParams(WRAP, dp(context, 40f)))
            addView(count)
            layoutParams = ViewGroup.LayoutParams(MATCH, WRAP)
        }

        fun open(open: Boolean) {
            chevron.rotation = if (open) 0f else -90f
        }
    }

    /**
     * The foot: what can be done to the marked rows, or the order's undo, or nothing (then it is
     * gone). The buttons share the width; a ⋮ at the end holds the rest.
     */
    class Foot(context: Context) : LinearLayout(context) {
        init {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(context, 56f)
            setPadding(dp(context, 4f), 0, dp(context, 4f), 0)
            setBackgroundColor(raised(this))
            visibility = View.GONE
        }

        /** [buttons] as (words, accent, action); [more] adds the ⋮ at the end. */
        fun show(lead: CharSequence?, buttons: List<Triple<String, Boolean, () -> Unit>>, more: (() -> Unit)? = null): List<Button> {
            removeAllViews()
            val made = ArrayList<Button>()
            if (lead != null) addView(caps(context, lead).apply {
                setTextColor(ink(this))
                setPadding(dp(context, 12f), 0, dp(context, 8f), 0)
            }, LayoutParams(0, WRAP, 1f))
            for ((words, hot, action) in buttons) {
                addView(flat(context, words, action).apply { if (hot) setTextColor(accent(this)); made += this },
                    if (lead == null) LayoutParams(0, dp(context, 56f), 1f) else LayoutParams(WRAP, dp(context, 56f)))
            }
            if (more != null) addView(ImageButton(context, null, android.R.attr.borderlessButtonStyle).apply {
                setImageResource(R.drawable.ic_reader_x_more_vert)
                imageTintList = android.content.res.ColorStateList.valueOf(ink(this))
                contentDescription = context.getString(R.string.reader_dict_more)
                setOnClickListener { more() }
            }, LayoutParams(dp(context, 48f), dp(context, 56f)))
            visibility = View.VISIBLE
            return made
        }

        fun hide() {
            removeAllViews()
            visibility = View.GONE
        }
    }

    /**
     * The strip under the header while a job runs (an import, an install): which of how many and
     * the one in hand in small capitals, its name, a bar for the whole job; at its end what came
     * of it, each problem in full, and OK. The words and buttons are the caller's.
     */
    class Strip(context: Context) : LinearLayout(context) {
        val head = caps(context, "", 11f).apply { maxLines = 2 }
        val buttons = LinearLayout(context).apply { orientation = HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
        val name = TextView(context).apply {
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
            setTextColor(ink(this))
            maxLines = 2
            ellipsize = TextUtils.TruncateAt.END
        }
        val bar = LinearProgressIndicator(context).apply {
            max = 1000
            trackCornerRadius = dp(context, 2f)
            trackThickness = dp(context, 4f)
            setIndicatorColor(ink(this))
            trackColor = (ink(this) and 0x00FFFFFF) or 0x30000000
        }
        val detail = TextView(context).apply {
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            setTextColor(ink(this))
            setLineSpacing(0f, 1.15f)
            visibility = View.GONE
        }

        init {
            orientation = VERTICAL
            setPadding(dp(context, 16f), dp(context, 4f), dp(context, 8f), dp(context, 12f))
            setBackgroundColor(raised(this))
            visibility = View.GONE
            addView(LinearLayout(context).apply {
                orientation = HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
                minimumHeight = dp(context, 44f)
                addView(head, LayoutParams(0, WRAP, 1f))
                addView(buttons)
            }, LayoutParams(MATCH, WRAP))
            addView(name, LayoutParams(MATCH, WRAP).apply { marginEnd = dp(context, 8f) })
            addView(bar, LayoutParams(MATCH, WRAP).apply { topMargin = dp(context, 10f); marginEnd = dp(context, 8f) })
            addView(detail, LayoutParams(MATCH, WRAP).apply { topMargin = dp(context, 8f); marginEnd = dp(context, 8f) })
        }

        /** How far: [share] from 0 to 1. */
        fun progress(share: Double) = bar.setProgressCompat((share * 1000).toInt().coerceIn(0, 1000), true)
    }

    /** The search field under the header, with its own way to close it. */
    class Search(context: Context, hint: String, onText: (String) -> Unit, onClose: () -> Unit) : LinearLayout(context) {
        val field = EditText(context).apply {
            this.hint = hint
            isSingleLine = true
            inputType = android.text.InputType.TYPE_CLASS_TEXT
            imeOptions = android.view.inputmethod.EditorInfo.IME_ACTION_SEARCH
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            background = GradientDrawable().apply {
                cornerRadius = dp(context, 20f).toFloat()
                setColor(raised(this@Search))
            }
            setPadding(dp(context, 16f), dp(context, 8f), dp(context, 16f), dp(context, 8f))
            addTextChangedListener(object : android.text.TextWatcher {
                override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
                override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {}
                override fun afterTextChanged(s: android.text.Editable?) = onText(s?.toString().orEmpty())
            })
        }

        init {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(context, 12f), dp(context, 4f), dp(context, 4f), dp(context, 8f))
            visibility = View.GONE
            addView(field, LayoutParams(0, WRAP, 1f))
            addView(ImageButton(context, null, android.R.attr.borderlessButtonStyle).apply {
                setImageResource(R.drawable.ic_reader_x_close)
                imageTintList = android.content.res.ColorStateList.valueOf(ink(this))
                contentDescription = context.getString(R.string.reader_dict_search_clear)
                setOnClickListener { onClose() }
            }, LayoutParams(dp(context, 48f), dp(context, 48f)))
        }

        fun open() {
            visibility = View.VISIBLE
            field.requestFocus()
            (context.getSystemService(Context.INPUT_METHOD_SERVICE) as android.view.inputmethod.InputMethodManager)
                .showSoftInput(field, 0)
        }

        fun close() {
            (context.getSystemService(Context.INPUT_METHOD_SERVICE) as android.view.inputmethod.InputMethodManager)
                .hideSoftInputFromWindow(field.windowToken, 0)
            field.setText("")
            visibility = View.GONE
        }

        val isOpen get() = visibility == View.VISIBLE
    }
}
