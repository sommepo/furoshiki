// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.util.AttributeSet
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceViewHolder
import androidx.preference.SwitchPreferenceCompat
import org.readers.app.R
import org.readers.app.reader.ReaderSettings

/**
 * A setting with a list of values. Reads a value whatever type it was stored as, shows one that is
 * not in the list as it is (an imported style's own corners), and stores nothing until something is
 * chosen.
 */
class ListRow(context: Context, attrs: AttributeSet?) : ListPreference(context, attrs) {
    /** The value of the page's XML: the one that the list marks as the default. */
    var default: String? = null
        private set

    init {
        summaryProvider = SummaryProvider<ListRow> { it.said() }
    }

    private fun said(): CharSequence {
        entry?.let { return it }
        val kept = value ?: return ""
        if (key != ReaderSettings.KEY_POPUP_RADIUS) return kept
        // -1 leaves the corners to the style; any other number is a radius of the style's file.
        return if (kept.toIntOrNull().let { it == null || it < 0 }) context.getString(R.string.reader_corners_of_style) else "$kept px"
    }

    override fun getPersistedString(defaultReturnValue: String?): String? =
        if (!shouldPersist()) defaultReturnValue else sharedPreferences?.all?.get(key)?.toString() ?: defaultReturnValue

    override fun onSetInitialValue(defaultValue: Any?) {
        default = defaultValue as? String
        val now = getPersistedString(default)
        isPersistent = false
        value = now
        isPersistent = true
    }

    override fun onBindViewHolder(holder: PreferenceViewHolder) {
        super.onBindViewHolder(holder)
        dimIdle(holder)
    }

    /** Chosen in the panel. */
    fun take(chosen: String) {
        if (callChangeListener(chosen)) value = chosen
    }

    fun sheet(activity: android.app.Activity): ReaderSheet {
        val values = entryValues.map { it.toString() }
        return ReaderSheet.list(activity, title ?: "", entries.toList(), values.indexOf(value), values.indexOf(default)) { take(values[it]) }
    }
}

/** An on/off setting that stores nothing until it is changed. */
class SwitchRow(context: Context, attrs: AttributeSet?) : SwitchPreferenceCompat(context, attrs) {
    override fun onSetInitialValue(defaultValue: Any?) {
        val now = getPersistedBoolean(defaultValue as? Boolean ?: false)
        isPersistent = false
        isChecked = now
        isPersistent = true
    }

    override fun onBindViewHolder(holder: PreferenceViewHolder) {
        super.onBindViewHolder(holder)
        dimIdle(holder)
    }
}

/** A row that has no effect now is faint: its colours are the theme's plain ones, which don't change when it is disabled. */
internal fun Preference.dimIdle(holder: PreferenceViewHolder) {
    holder.itemView.alpha = if (isEnabled) 1f else .4f
}
