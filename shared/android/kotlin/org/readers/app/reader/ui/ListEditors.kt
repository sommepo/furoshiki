// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.app.Activity
import android.text.InputType
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.Toast
import org.readers.app.R
import org.readers.app.reader.dict.FindReplace
import org.readers.app.reader.mining.AudioSources
import org.readers.app.reader.mining.WordAudio

/** The panels of the two settings that are lists of the user's own: Audio sources and Text replacements. */
object ListEditors {
    private fun dp(activity: Activity, value: Float) = (value * activity.resources.displayMetrics.density).toInt()

    /**
     * Audio sources, asked in their order: a tap turns one on or off, its button at the right
     * moves, edits or removes it. [keep] gets the setting's text after each change.
     */
    fun audioSources(activity: Activity, setting: String, show: (ReaderSheet) -> Unit, keep: (String) -> Unit) {
        val list = AudioSources.of(setting)
        val sheet = ReaderSheet(activity, activity.getString(R.string.reader_pref_word_audio_sources))
        lateinit var draw: () -> Unit
        fun changed() {
            keep(list.store())
            draw()
        }
        fun address(title: Int, now: String, take: (String) -> Unit) = show(
            ReaderSheet.type(activity, activity.getString(title), now, "https://example.com/?term={term}&reading={reading}",
                note = activity.getString(R.string.reader_audio_source_address_note),
                type = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI) { typed ->
                val said = typed.trim()
                if (Regex("https?://\\S+").matches(said)) take(said)
                else if (said.isNotEmpty()) Toast.makeText(activity, R.string.reader_audio_source_not_address, Toast.LENGTH_LONG).show()
            }
        )
        fun options(at: Int) {
            val source = list.sources[at]
            val more = ReaderSheet(activity, AudioSources.name(source.address), capitals = false)
            if (at > 0) more.row(activity.getString(R.string.reader_list_up)) { list.move(at, -1); changed() }
            if (at < list.sources.lastIndex) more.row(activity.getString(R.string.reader_list_down)) { list.move(at, 1); changed() }
            if (!source.builtIn) {
                more.row(activity.getString(R.string.reader_audio_source_edit)) {
                    address(R.string.reader_audio_source_edit, source.address) { list.set(at, source.copy(address = it)); changed() }
                }
                more.row(activity.getString(R.string.reader_list_remove)) { list.remove(at); changed() }
            }
            show(more)
        }
        draw = {
            sheet.clearRows()
            list.sources.forEachIndexed { at, source ->
                val switch = SquareSwitch(sheet.activity).apply {
                    isChecked = source.on
                    isClickable = false
                    isFocusable = false
                }
                val widget = LinearLayout(sheet.activity).apply {
                    gravity = android.view.Gravity.CENTER_VERTICAL
                    if (list.sources.size > 1 || !source.builtIn) addView(ImageView(sheet.activity).apply {
                        setImageResource(R.drawable.ic_reader_x_more_vert)
                        scaleType = ImageView.ScaleType.CENTER
                        contentDescription = activity.getString(R.string.reader_dict_options, AudioSources.name(source.address))
                        isFocusable = true
                        setBackgroundResource(R.drawable.reader_row_ground)
                        setOnClickListener { options(at) }
                    }, LinearLayout.LayoutParams(dp(activity, 48f), dp(activity, 48f)))
                    addView(switch, LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT)
                        .apply { marginStart = dp(activity, 10f) })
                }
                sheet.row(AudioSources.name(source.address), source.address.takeIf { !source.builtIn }, stay = true, widget = widget) {
                    list.turn(at, !source.on)
                    changed()
                }
            }
            sheet.row(activity.getString(R.string.reader_audio_source_add), stay = true) {
                address(R.string.reader_audio_source_add, "") { list.add(it); changed() }
            }
        }
        draw()
        sheet.button(activity.getString(R.string.reader_anki_done), strong = true)
        show(sheet)
    }

    /** Text replacements: a row for each pair, with Find and Replace in a panel of their own. */
    fun replacements(activity: Activity, setting: String, show: (ReaderSheet) -> Unit, keep: (String) -> Unit) {
        val list = FindReplace.of(setting)
        val sheet = ReaderSheet(activity, activity.getString(R.string.reader_pref_scan_replacements))
        lateinit var draw: () -> Unit
        fun changed() {
            keep(list.store())
            draw()
        }
        fun edit(at: Int?) {
            val now = at?.let { list.pairs[it] }
            val one = ReaderSheet(activity, activity.getString(if (at == null) R.string.reader_replacement_add else R.string.reader_replacement_edit))
            val find = one.edit(now?.find.orEmpty(), label = activity.getString(R.string.reader_replacement_find))
            val replace = one.edit(now?.replace.orEmpty(), activity.getString(R.string.reader_replacement_nothing),
                label = activity.getString(R.string.reader_replacement_with))
            val pattern = SquareSwitch(one.activity).apply {
                isChecked = now?.pattern == true
                isClickable = false
                isFocusable = false
            }
            one.row(activity.getString(R.string.reader_replacement_pattern), stay = true, widget = pattern) { pattern.isChecked = !pattern.isChecked }
            if (at != null) one.button(activity.getString(R.string.reader_list_remove)) { list.remove(at); changed() }
            one.button(activity.getString(R.string.reader_dict_cancel))
            one.button(activity.getString(R.string.reader_anki_save), strong = true, stay = true) {
                val pair = FindReplace.Pair(find.text.toString(), replace.text.toString(), pattern.isChecked)
                when {
                    pair.find.isEmpty() -> Toast.makeText(activity, R.string.reader_replacement_empty, Toast.LENGTH_SHORT).show()
                    !pair.works -> Toast.makeText(activity, R.string.reader_replacement_not_pattern, Toast.LENGTH_LONG).show()
                    else -> {
                        if (at == null) list.add(pair) else list.set(at, pair)
                        one.dismiss()
                        changed()
                    }
                }
            }
            show(one)
        }
        draw = {
            sheet.clearRows()
            list.pairs.forEachIndexed { at, pair ->
                sheet.row(
                    pair.find.replace(' ', '␣').replace('\u3000', '␣') + "  →  " + pair.replace.ifEmpty { activity.getString(R.string.reader_replacement_nothing) },
                    if (!pair.works) activity.getString(R.string.reader_replacement_not_pattern) else null,
                    code = pair.pattern, stay = true,
                ) { edit(at) }
            }
            sheet.row(activity.getString(R.string.reader_replacement_add), stay = true) { edit(null) }
        }
        draw()
        sheet.button(activity.getString(R.string.reader_anki_done), strong = true)
        show(sheet)
    }

    /** What the row says of its list. */
    fun summary(sources: String): String = WordAudio.sourcesOf(sources).joinToString(", ") { AudioSources.name(it) }
}
