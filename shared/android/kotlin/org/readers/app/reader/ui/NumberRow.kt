// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.content.res.TypedArray
import android.util.AttributeSet
import android.view.KeyEvent
import androidx.preference.Preference
import androidx.preference.PreferenceViewHolder
import org.readers.app.R
import org.readers.app.reader.ReaderSettings

/**
 * A setting that is a number, with minus and plus beside it ([Stepper]). Takes a SeekBarPreference's
 * attributes (`app:min`, `android:max`, `app:seekBarIncrement`, `app:defaultValue`). Opening a page
 * stores nothing: a setting left alone keeps following its default.
 */
class NumberRow(context: Context, attrs: AttributeSet?) : Preference(context, attrs) {
    private var default = 0
    val steps: NumberSteps
    private var stepper: Stepper? = null

    /** Asked for by a tap on the number or by the confirm button; the page shows the panel. */
    var onType: ((NumberRow) -> Unit)? = null

    init {
        widgetLayoutResource = R.layout.reader_row_number
        val low = attrs?.getAttributeIntValue(APP, "min", 0) ?: 0
        val high = attrs?.getAttributeIntValue(ANDROID, "max", 100) ?: 100
        val step = attrs?.getAttributeIntValue(APP, "seekBarIncrement", 1) ?: 1
        val floor = FLOORS[key]
        steps = if (floor != null) NumberSteps(floor, high, step, apart = low) else NumberSteps(low, high, step)
    }

    override fun onGetDefaultValue(a: TypedArray, index: Int): Any {
        default = a.getString(index)?.toIntOrNull() ?: 0
        return default
    }

    /** What is stored, whatever its type, else the default; never below what has an effect. */
    var value: Int
        get() = (sharedPreferences?.all?.get(key)?.toString()?.toDoubleOrNull()?.toInt() ?: default)
            .let { if (steps.apart != null && it != steps.apart && it < steps.low) steps.low else it }
        set(wanted) {
            val number = steps.nearest(wanted.toLong())
            if (number == value && sharedPreferences?.contains(key) == true || !callChangeListener(number)) return
            sharedPreferences?.edit()?.apply {
                if (key in AS_TEXT) putString(key, number.toString()) else putInt(key, number)
            }?.apply()
            show()
        }

    val isDefault: Boolean get() = value == default

    /** [number] as the row says it: "Never", "80%", "Top 1,000". */
    fun say(number: Int): String {
        WORDS[key]?.let { (at, word) -> if (number == at) return context.getString(word) }
        val plain = java.text.NumberFormat.getIntegerInstance(java.util.Locale.ENGLISH).format(number)
        if (key in RANKS) return context.getString(R.string.reader_number_top, plain)
        return (if (key == ReaderSettings.KEY_HOOK_PORT) number.toString() else plain) + UNITS[key].orEmpty()
    }

    private fun show() {
        val now = value
        stepper?.show(say(now), now > (steps.apart ?: steps.low), now < steps.high)
    }

    fun step(up: Boolean) {
        if (isEnabled) value = steps.next(value, up)
    }

    override fun onClick() {
        onType?.invoke(this)
    }

    override fun onBindViewHolder(holder: PreferenceViewHolder) {
        super.onBindViewHolder(holder)
        dimIdle(holder)
        stepper = (holder.findViewById(R.id.reader_stepper) as? Stepper)?.also {
            it.onStep = ::step
            it.onType = { performClick() }
        }
        holder.itemView.setOnKeyListener { _, code, event ->
            val up = when (code) {
                KeyEvent.KEYCODE_DPAD_RIGHT -> true
                KeyEvent.KEYCODE_DPAD_LEFT -> false
                else -> return@setOnKeyListener false
            }
            if (event.action == KeyEvent.ACTION_DOWN) step(up)
            true
        }
        show()
    }

    companion object {
        private const val APP = "http://schemas.android.com/apk/res-auto"
        private const val ANDROID = "http://schemas.android.com/apk/res/android"

        /** Settings kept as text since they were typed in a box. */
        private val AS_TEXT = setOf(
            ReaderSettings.KEY_READ_SKIP_RANK, ReaderSettings.KEY_READ_STEP_SKIP_RANK, ReaderSettings.KEY_READ_MIN_REVIEWS,
            ReaderSettings.KEY_HOOK_PORT,
        )
        private val RANKS = setOf(ReaderSettings.KEY_READ_SKIP_RANK, ReaderSettings.KEY_READ_STEP_SKIP_RANK)

        /** The smallest number that has an effect, above a lowest value that is a word. */
        private val FLOORS = mapOf(
            ReaderSettings.KEY_POPUP_WIDTH to ReaderSettings.POPUP_WIDTH_LEAST,
            ReaderSettings.KEY_POPUP_AUTOHIDE to 5,
        )

        private val WORDS = mapOf(
            ReaderSettings.KEY_POPUP_AUTOHIDE to (0 to R.string.reader_value_never),
            ReaderSettings.KEY_POPUP_COMPACT to (0 to R.string.reader_value_all),
            ReaderSettings.KEY_POPUP_WIDTH to (0 to R.string.reader_value_default),
            ReaderSettings.KEY_READ_SKIP_RANK to (0 to R.string.reader_pref_read_skip_rank_off),
            ReaderSettings.KEY_READ_STEP_SKIP_RANK to (0 to R.string.reader_pref_read_skip_rank_off),
            ReaderSettings.KEY_READ_MIN_REVIEWS to (0 to R.string.reader_pref_read_skip_rank_off),
        )

        private val UNITS = mapOf(
            ReaderSettings.KEY_POPUP_SCALE to "%",
            ReaderSettings.KEY_POPUP_OPACITY to "%",
            ReaderSettings.KEY_STATS_SCALE to "%",
            ReaderSettings.KEY_POPUP_AUTOHIDE to " s",
            ReaderSettings.KEY_POPUP_HEIGHT to "%",
            ReaderSettings.KEY_HOVER_DELAY to " ms",
            ReaderSettings.KEY_CURSOR_SPEED to "%",
            ReaderSettings.KEY_PANEL_HEIGHT to "%",
            ReaderSettings.KEY_PANEL_OPACITY to "%",
            ReaderSettings.KEY_IDLE_SECONDS to " s",
            ReaderSettings.KEY_AUDIO_MAX to " s",
            ReaderSettings.KEY_AUDIO_LEAD to " ms",
            ReaderSettings.KEY_SCREENSHOT_WIDTH to " px",
        )
    }
}
