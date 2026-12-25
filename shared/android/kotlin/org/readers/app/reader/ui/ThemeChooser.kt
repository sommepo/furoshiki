// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.app.Activity
import org.json.JSONObject
import org.readers.app.R
import org.readers.app.reader.Console
import org.readers.app.reader.ReaderSettings

/**
 * The list of popup styles with a live [PopupPage] above it, showing a sample word and grammar
 * entry. The style that a controller's focus is on is drawn at once; a tap chooses it.
 */
object ThemeChooser {
    fun sheet(activity: Activity, preference: ListRow): ReaderSheet {
        val settings = ReaderSettings(activity)
        val values = preference.entryValues.map { it.toString() }
        val metrics = activity.resources.displayMetrics
        val sheet = ReaderSheet(activity, preference.title ?: "")
        val page = PopupPage(sheet.activity) { }
        // As tall as the room allows above the list: on a phone held sideways, less.
        sheet.view(page, minOf((210 * metrics.density).toInt(), metrics.heightPixels * 34 / 100))
        val labels = JSONObject()
            .put("add", activity.getString(R.string.reader_lookup_add))
            .put("addAudio", activity.getString(R.string.reader_lookup_add_audio))
            .put("book", activity.getString(R.string.reader_lookup_in_deck))
            .put("more", activity.getString(R.string.reader_lookup_more))
        var drawn: String? = null
        fun draw(value: String) {
            val theme = settings.themeOf(value)
            if (theme == drawn) return
            drawn = theme
            page.setStyle("theme", if (theme == "console" || theme == "classic") PopupPage.consoleCss(activity) else PopupPage.themeCss(activity, theme))
            page.setStyle("device", PopupPage.DEVICE_CSS)
            val look = settings.popupLook.put("fit", false)
            page.call("Reader.show(${PopupPage.model(PopupPage.SAMPLE, null, settings.cardCorner, false, true, settings.popupScale, Console.APP_KEY, "", labels, look)})")
        }
        preference.entries.forEachIndexed { at, name ->
            sheet.row(name, chosen = values[at] == preference.value,
                mark = if (values[at] == preference.default) activity.getString(R.string.reader_value_default) else null) { preference.take(values[at]) }
                .setOnFocusChangeListener { _, has -> if (has) draw(values[at]) }
        }
        draw(preference.value ?: values.first())
        sheet.onDismiss = { page.destroy() }
        return sheet
    }
}
