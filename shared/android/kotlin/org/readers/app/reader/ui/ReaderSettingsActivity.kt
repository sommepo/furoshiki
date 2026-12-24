// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.text.InputType
import android.widget.LinearLayout
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.fragment.app.FragmentContainerView
import androidx.preference.EditTextPreference
import androidx.preference.Preference
import androidx.preference.PreferenceFragmentCompat
import java.util.concurrent.Executors
import org.readers.app.R
import org.readers.app.reader.ReaderCatalog
import org.readers.app.reader.ReaderSession
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.stats.ReadingRules
import org.readers.app.reader.stats.SessionSummary

/**
 * The reader's own page of the app: statistics and the supported games first, then one entry
 * per page of settings (Popup, Cards, Controller, Text panel, Statistics in game, Reading clock,
 * Lines to other apps). The app's Settings page opens each from the group it belongs to there.
 * A page shows its few most changed settings and keeps the rest behind "More"; "Find a setting"
 * on the first page finds any of them by its name. Back returns to the first.
 */
class ReaderSettingsActivity : ReaderScreen() {
    override val titleRes = R.string.reader_title

    /** A page of settings: the entry of the first page that opens it, its heading, its content. */
    enum class Section(val key: String, val title: Int, val preferences: Int) {
        /** Tapping the game's text, the mark on the word looked up, and the popup itself. */
        POPUP("reader_section_popup", R.string.reader_section_popup, R.xml.reader_prefs_popup),
        CARDS("reader_section_cards", R.string.reader_section_cards, R.xml.reader_prefs_cards),
        /** The on-screen controller, playing by touch, the pointer. */
        CONTROLLER("reader_section_controller", R.string.reader_section_controller, R.xml.reader_prefs_controller),
        TEXT_PANEL("reader_section_text_panel", R.string.reader_section_text_panel, R.xml.reader_prefs_text_panel),
        /** The line of reading statistics over the game. */
        STATS_LINE("reader_section_stats_line", R.string.reader_section_stats_line, R.xml.reader_prefs_stats_line),
        READING_CLOCK("reader_section_reading_clock", R.string.reader_section_reading_clock, R.xml.reader_prefs_reading_clock),
        /** The clipboard, and on the dev line the text server. */
        SOURCES("reader_section_sources", R.string.reader_section_sources, R.xml.reader_prefs_sources),

        /** The app's own page, where it has one (Console.CONSOLE_PAGE; reader_prefs_console.xml). */
        CONSOLE("reader_section_console", R.string.reader_pref_category_console, R.xml.reader_prefs_console)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val container = FragmentContainerView(this).apply { id = R.id.reader_fragment_container }
        content.addView(container, LinearLayout.LayoutParams(MATCH, MATCH))
        if (savedInstanceState == null) {
            // Asked for one section (the app's setup screen asks for Save sync): its page
            // alone, and Back leaves.
            val first = directSection?.let { SectionPage.of(it, intent?.getStringExtra(FOCUS)) } ?: FirstPage()
            supportFragmentManager.beginTransaction()
                .replace(R.id.reader_fragment_container, first)
                .commit()
        }
        // The arrow goes where Back goes: from a section to the first page, from there out.
        toolbar.setNavigationOnClickListener { onBackPressedDispatcher.onBackPressed() }
        supportFragmentManager.addOnBackStackChangedListener { showTitle() }
        showTitle()
    }

    override fun onPause() {
        // The game screen may not be attached to hear preference changes: apply them here too.
        ReaderSession.onSettingsChanged()
        super.onPause()
    }

    /** The section this screen was opened for, when it was opened for one. */
    private val directSection: Section? get() = section(intent?.getStringExtra(SECTION))

    /** The section whose page is open, or null on the first page. */
    val openSection: Section?
        get() = supportFragmentManager.run {
            if (backStackEntryCount == 0) directSection else section(getBackStackEntryAt(backStackEntryCount - 1).name)
        }

    /** Opens a page; with [focus], all of it (its "More" opened) and at that setting. */
    fun open(section: Section, focus: String? = null) {
        supportFragmentManager.beginTransaction()
            .replace(R.id.reader_fragment_container, SectionPage.of(section, focus))
            .addToBackStack(section.name)
            .commit()
    }

    private fun showTitle() {
        toolbar.setTitle(openSection?.title ?: titleRes)
    }

    /** Statistics and the supported games, then the sections. */
    class FirstPage : PreferenceFragmentCompat() {
        private val worker = Executors.newSingleThreadExecutor()

        override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
            setPreferencesFromResource(R.xml.reader_preferences, rootKey)
            link("reader_open_stats", ReaderStatsActivity::class.java)
            link("reader_open_games", ReaderGamesActivity::class.java)
            link("reader_open_crt", CrtSettingsActivity::class.java)
            link("reader_open_dictionaries", DictionaryManagerActivity::class.java)
            findPreference<Preference>("reader_find_setting")?.setOnPreferenceClickListener {
                findDialog()
                true
            }
            if (!org.readers.app.reader.Console.CONSOLE_PAGE) {
                findPreference<Preference>(Section.CONSOLE.key)?.isVisible = false
            }
            for (section in Section.values()) {
                findPreference<Preference>(section.key)?.setOnPreferenceClickListener {
                    (activity as? ReaderSettingsActivity)?.open(section)
                    true
                }
            }
        }

        override fun onResume() {
            super.onResume()
            // What was read today, and how many games can be read, where they are opened from.
            val context = requireContext().applicationContext
            ReaderSession.flush {
                worker.execute {
                    val today = ReaderSession.database(context)
                        .dayTotals(ReadingRules.readingDay(System.currentTimeMillis()))
                    val games = ReaderCatalog.games(context).size
                    activity?.runOnUiThread {
                        if (!isAdded) return@runOnUiThread
                        findPreference<Preference>("reader_open_stats")?.summary = if (today.isEmpty) {
                            getString(R.string.reader_statistics_nothing_today)
                        } else {
                            getString(R.string.reader_statistics_today, SessionSummary.format(today))
                        }
                        findPreference<Preference>("reader_open_games")?.summary =
                            resources.getQuantityString(R.plurals.reader_games_count, games, games)
                    }
                }
            }
        }

        override fun onDestroy() {
            worker.shutdown()
            super.onDestroy()
        }

        private var findAsked = false

        // Opened to find a setting (the app's "Search settings" row): the search at once, and
        // put away without a choice it leaves with it, so the row does what it says.
        override fun onStart() {
            super.onStart()
            if (!findAsked && activity?.intent?.getBooleanExtra(FIND, false) == true) {
                findAsked = true
                findDialog(leaveIfNone = true)
            }
        }

        /** What is typed finds settings by name; one tapped opens its page at it. */
        private fun findDialog(leaveIfNone: Boolean = false) {
            val context = requireContext()
            val field = android.widget.EditText(context).apply {
                hint = getString(R.string.reader_find_setting)
                inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
                isSingleLine = true
            }
            val list = android.widget.ListView(context)
            var found = emptyList<Found>()
            val adapter = android.widget.ArrayAdapter<String>(context, android.R.layout.simple_list_item_1)
            list.adapter = adapter
            val box = LinearLayout(context).apply {
                orientation = LinearLayout.VERTICAL
                val pad = (16 * resources.displayMetrics.density).toInt()
                setPadding(pad, pad / 2, pad, 0)
                addView(field)
                addView(list)
            }
            val dialog = androidx.appcompat.app.AlertDialog.Builder(context)
                .setTitle(R.string.reader_find_setting)
                .setView(box)
                .setNegativeButton(android.R.string.cancel, null)
                .create()
            var went = false
            dialog.setOnDismissListener { if (leaveIfNone && !went) activity?.finish() }
            field.addTextChangedListener(object : android.text.TextWatcher {
                override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
                override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) = Unit
                override fun afterTextChanged(s: android.text.Editable?) {
                    found = find(context, s?.toString().orEmpty())
                    adapter.clear()
                    adapter.addAll(found.map { "${it.title} · ${getString(it.section.title)}" })
                }
            })
            list.setOnItemClickListener { _, _, position, _ ->
                val chosen = found.getOrNull(position) ?: return@setOnItemClickListener
                went = true
                dialog.dismiss()
                (activity as? ReaderSettingsActivity)?.open(chosen.section, chosen.key)
            }
            dialog.window?.setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE)
            dialog.show()
            field.requestFocus()
        }

        private fun link(key: String, screen: Class<*>) {
            findPreference<Preference>(key)?.setOnPreferenceClickListener {
                startActivity(Intent(requireContext(), screen))
                true
            }
        }
    }

    /** One section's settings. */
    class SectionPage : PreferenceFragmentCompat() {
        override fun onDisplayPreferenceDialog(preference: Preference) {
            // The popup theme with the popup drawn in it, not a plain list (ThemeChooser).
            if (preference is androidx.preference.ListPreference && preference.key == ReaderSettings.KEY_POPUP_THEME && PopupPage.available) {
                ThemeChooser.show(requireContext(), preference)
                return
            }
            super.onDisplayPreferenceDialog(preference)
        }

        // A popup style file (PopupStyle), in and out.
        private val importStyle = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
            if (uri == null) return@registerForActivityResult
            val context = requireContext()
            val failure = runCatching {
                val text = (context.contentResolver.openInputStream(uri) ?: throw java.io.IOException("Couldn't open file"))
                    .bufferedReader().use { it.readText() }
                PopupStyle.import(org.json.JSONObject(text), androidx.preference.PreferenceManager.getDefaultSharedPreferences(context))
            }.getOrElse { it.message ?: it.javaClass.simpleName }
            Toast.makeText(
                context,
                if (failure == null) getString(R.string.reader_popup_style_imported) else getString(R.string.reader_popup_style_failed, failure),
                Toast.LENGTH_LONG
            ).show()
            if (failure == null) {
                // The page shows the imported values.
                onCreatePreferences(null, null)
            }
        }
        // Offline word audio: the Local Audio Server add-on's android.db, read where it is (the app
        // may read all files), so a file of several gigabytes is never copied.
        private val chooseLocalAudio = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
            if (uri == null) return@registerForActivityResult
            val context = requireContext().applicationContext
            val path = LocalAudioFile.pathOf(context, uri)
            if (path == null || !java.io.File(path).canRead()) {
                Toast.makeText(context, R.string.reader_word_audio_local_nowhere, Toast.LENGTH_LONG).show()
                return@registerForActivityResult
            }
            Thread {
                val count = org.readers.app.reader.mining.WordAudio.localCount(path)
                activity?.runOnUiThread {
                    if (!isAdded) return@runOnUiThread
                    if (count < 0) {
                        Toast.makeText(context, getString(R.string.reader_word_audio_local_unreadable, java.io.File(path).name), Toast.LENGTH_LONG).show()
                    } else {
                        androidx.preference.PreferenceManager.getDefaultSharedPreferences(context).edit()
                            .putString(ReaderSettings.KEY_WORD_AUDIO_LOCAL, path)
                            .putLong(LocalAudioFile.KEY_COUNT, count)
                            .apply()
                        Toast.makeText(context, getString(R.string.reader_word_audio_local_on, java.text.NumberFormat.getInstance().format(count)),
                            Toast.LENGTH_SHORT).show()
                        showLocalAudio()
                    }
                }
            }.start()
        }

        private fun showLocalAudio() {
            val row = findPreference<Preference>(ReaderSettings.KEY_WORD_AUDIO_LOCAL) ?: return
            val preferences = androidx.preference.PreferenceManager.getDefaultSharedPreferences(requireContext())
            val path = preferences.getString(ReaderSettings.KEY_WORD_AUDIO_LOCAL, "").orEmpty()
            val count = preferences.getLong(LocalAudioFile.KEY_COUNT, -1)
            row.summary = when {
                path.isEmpty() -> getString(R.string.reader_word_audio_local_off)
                !java.io.File(path).canRead() || count < 0 -> getString(R.string.reader_word_audio_local_broken, java.io.File(path).name)
                else -> getString(R.string.reader_word_audio_local_summary, java.io.File(path).name,
                    java.text.NumberFormat.getInstance().format(count))
            }
        }

        private val exportStyle = registerForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
            if (uri == null) return@registerForActivityResult
            val context = requireContext()
            runCatching {
                (context.contentResolver.openOutputStream(uri) ?: throw java.io.IOException("Couldn't open file")).use {
                    it.write(PopupStyle.export(ReaderSettings(context)).toString(2).toByteArray())
                }
            }.onSuccess {
                Toast.makeText(context, R.string.reader_popup_style_exported, Toast.LENGTH_SHORT).show()
            }
        }

        /**
         * The sliders whose lowest value is a word, not a number: the value beside the slider
         * says "Never", "Default" or "All" there (never "0" or "-1").
         */
        private val valueWords = mapOf(
            ReaderSettings.KEY_POPUP_AUTOHIDE to (0 to R.string.reader_value_never),
            ReaderSettings.KEY_POPUP_COMPACT to (0 to R.string.reader_value_all),
            ReaderSettings.KEY_POPUP_WIDTH to (0 to R.string.reader_value_default),
        )

        /** The unit beside a slider's value, where the value is not a plain count. */
        private val valueUnits = mapOf(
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

        /** The settings behind "More" (their page's initialExpandedChildrenCount), and whether they show. */
        private val nested = ArrayList<Preference>()
        private var moreRow: Preference? = null
        private var moreOpen = false

        /**
         * The page's first settings stay in sight and the rest stand behind a row of their own,
         * as a group: an arrow that turns as it opens, how many it holds, and its settings set in
         * under it on a line while open (NestLines). AndroidX's own "More" only opens once.
         */
        private fun groupMore(open: Boolean) {
            val screen = preferenceScreen
            val first = screen.initialExpandedChildrenCount
            screen.initialExpandedChildrenCount = Int.MAX_VALUE
            nested.clear()
            moreRow = null
            if (first <= 0 || first == Int.MAX_VALUE) return
            val shown = (0 until screen.preferenceCount).map { screen.getPreference(it) }.filter { it.isVisible }
            if (shown.size <= first) return
            nested += shown.drop(first)
            // In their order, with room for the group's row after the first ones.
            screen.isOrderingAsAdded = false
            (0 until screen.preferenceCount).forEach { screen.getPreference(it).order = it * 2 + 2 }
            val row = Preference(requireContext()).apply {
                key = MORE_KEY
                order = shown[first - 1].order + 1
                isPersistent = false
                isIconSpaceReserved = false
                setOnPreferenceClickListener { showMore(!moreOpen); true }
            }
            screen.addPreference(row)
            moreRow = row
            showMore(open)
        }

        private fun showMore(open: Boolean) {
            val row = moreRow ?: return
            moreOpen = open
            nested.forEach { it.isVisible = open }
            val count = resources.getQuantityString(R.plurals.reader_settings_count, nested.size, nested.size)
            row.title = getString(R.string.reader_settings_more)
            // Closed: how many it holds and what they are; open, the settings under it say that.
            row.summary = if (open) count else count + " · " + nested.joinToString(", ") { it.title ?: "" }
            listView?.invalidateItemDecorations()
        }

        /** The group's arrow (NestLines draws it): pointing at its settings while they are hidden, down while they show. */
        private class MoreArrow(context: android.content.Context, open: Boolean) : android.graphics.drawable.Drawable() {
            private val density = context.resources.displayMetrics.density
            private val turn = if (open) 90f else 0f
            private val paint = android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG).apply {
                style = android.graphics.Paint.Style.STROKE
                strokeWidth = 2 * density
                strokeCap = android.graphics.Paint.Cap.ROUND
                strokeJoin = android.graphics.Paint.Join.ROUND
                color = com.google.android.material.color.MaterialColors.getColor(context, com.google.android.material.R.attr.colorOnSurface, 0)
            }
            override fun draw(canvas: android.graphics.Canvas) {
                val b = bounds
                val half = 4 * density
                canvas.save()
                canvas.rotate(turn, b.exactCenterX(), b.exactCenterY())
                val path = android.graphics.Path().apply {
                    moveTo(b.exactCenterX() - half / 2, b.exactCenterY() - half)
                    lineTo(b.exactCenterX() + half / 2, b.exactCenterY())
                    lineTo(b.exactCenterX() - half / 2, b.exactCenterY() + half)
                }
                canvas.drawPath(path, paint)
                canvas.restore()
            }
            override fun getIntrinsicWidth() = (24 * density).toInt()
            override fun getIntrinsicHeight() = (24 * density).toInt()
            override fun setAlpha(alpha: Int) { paint.alpha = alpha }
            override fun setColorFilter(filter: android.graphics.ColorFilter?) { paint.colorFilter = filter }
            @Deprecated("Deprecated in Java")
            override fun getOpacity() = android.graphics.PixelFormat.TRANSLUCENT
        }

        /**
         * The group's settings while open: set in, a light tint behind them, and a line down from
         * the group's arrow that turns in at the last one, as the Cores page draws them.
         */
        private inner class NestLines : androidx.recyclerview.widget.RecyclerView.ItemDecoration() {
            private val density = resources.displayMetrics.density
            private val line = android.graphics.Paint().apply {
                strokeWidth = 2 * density
                color = androidx.core.graphics.ColorUtils.setAlphaComponent(
                    com.google.android.material.color.MaterialColors.getColor(requireContext(), com.google.android.material.R.attr.colorOnSurfaceVariant, 0), 110)
            }
            private val tint = android.graphics.Paint().apply {
                color = androidx.core.graphics.ColorUtils.setAlphaComponent(
                    com.google.android.material.color.MaterialColors.getColor(requireContext(), com.google.android.material.R.attr.colorOnSurface, 0), 8)
            }

            /** 3: the group's own row; 1: one of its settings, 2: its last; 0: neither. */
            private fun inside(parent: androidx.recyclerview.widget.RecyclerView, child: android.view.View): Int {
                val item = (parent.adapter as? androidx.preference.PreferenceGroupAdapter)
                    ?.getItem(parent.getChildAdapterPosition(child).takeIf { it >= 0 } ?: return 0) ?: return 0
                if (item === moreRow) return 3
                if (!moreOpen) return 0
                val at = nested.indexOf(item)
                return when { at < 0 -> 0; at == nested.lastIndex -> 2; else -> 1 }
            }

            override fun getItemOffsets(out: android.graphics.Rect, child: android.view.View,
                                        parent: androidx.recyclerview.widget.RecyclerView, state: androidx.recyclerview.widget.RecyclerView.State) {
                out.left = if (inside(parent, child) > 0) (34 * density).toInt() else 0
            }

            override fun onDraw(canvas: android.graphics.Canvas, parent: androidx.recyclerview.widget.RecyclerView,
                                state: androidx.recyclerview.widget.RecyclerView.State) {
                // Where the group's arrow stands, in the room its row is set in by.
                val x = parent.paddingLeft + 22 * density
                for (i in 0 until parent.childCount) {
                    val child = parent.getChildAt(i)
                    val kind = inside(parent, child)
                    if (kind == 0) continue
                    val top = child.top.toFloat()
                    val bottom = child.bottom.toFloat()
                    if (kind == 3) {
                        val arrow = MoreArrow(requireContext(), moreOpen)
                        val half = (12 * density).toInt()
                        val middle = ((top + bottom) / 2).toInt()
                        arrow.setBounds(x.toInt() - half, middle - half, x.toInt() + half, middle + half)
                        arrow.draw(canvas)
                        if (moreOpen) canvas.drawLine(x, middle + 10 * density, x, bottom, line)
                        continue
                    }
                    canvas.drawRect(parent.paddingLeft.toFloat(), top, parent.width.toFloat() - parent.paddingRight, bottom, tint)
                    val end = if (kind == 2) (top + bottom) / 2 else bottom
                    canvas.drawLine(x, top, x, end, line)
                    if (kind == 2) canvas.drawLine(x, end, x + 14 * density, end, line)
                }
            }
        }

        override fun onViewCreated(view: android.view.View, savedInstanceState: Bundle?) {
            super.onViewCreated(view, savedInstanceState)
            val list = listView
            list.addItemDecoration(NestLines())
            list.addOnChildAttachStateChangeListener(object : androidx.recyclerview.widget.RecyclerView.OnChildAttachStateChangeListener {
                override fun onChildViewAttachedToWindow(row: android.view.View) {
                    val label = row.findViewById<android.widget.TextView>(androidx.preference.R.id.seekbar_value) ?: return
                    fun word() {
                        val key = (list.adapter as? androidx.preference.PreferenceGroupAdapter)
                            ?.getItem(list.getChildAdapterPosition(row))?.key
                        val text = label.text.toString()
                        val (lowest, name) = valueWords[key] ?: (null to null)
                        if (lowest != null && name != null && text == lowest.toString()) {
                            label.setText(name)
                            return
                        }
                        // The unit after the number (the labels say none): set once, as setting it calls this again.
                        val unit = valueUnits[key] ?: return
                        if (text.toIntOrNull() != null) label.text = text + unit
                    }
                    // Once a row: a row's view is used again for another slider, which is looked up each time.
                    if (label.getTag(R.id.reader_fragment_container) == null) {
                        label.setTag(R.id.reader_fragment_container, true)
                        label.addTextChangedListener(object : android.text.TextWatcher {
                            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
                            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) = Unit
                            override fun afterTextChanged(s: android.text.Editable?) = word()
                        })
                    }
                    word()
                }

                override fun onChildViewDetachedFromWindow(row: android.view.View) = Unit
            })
        }

        override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
            val section = section(requireArguments().getString(SECTION)) ?: Section.POPUP
            if (section == Section.POPUP) {
                // A value kept in the other form is converted to what its row reads: a slider's
                // number, a list's text.
                val prefs = androidx.preference.PreferenceManager.getDefaultSharedPreferences(requireContext())
                val edit = prefs.edit()
                var changed = false
                (prefs.all[ReaderSettings.KEY_POPUP_OPACITY] as? String)?.let { v ->
                    edit.putInt(ReaderSettings.KEY_POPUP_OPACITY, v.toIntOrNull() ?: ReaderSettings.POPUP_OPACITY_DEFAULT)
                    changed = true
                }
                (prefs.all[ReaderSettings.KEY_POPUP_RADIUS] as? Number)?.toInt()?.let { v ->
                    val snapped = when { v >= 18 -> "24"; v >= 6 -> "12"; else -> "0" }
                    edit.putString(ReaderSettings.KEY_POPUP_RADIUS, snapped)
                    changed = true
                }
                if (changed) edit.apply()
            }
            // Play by touch's first value depends on the device: kept before its switch shows it.
            ReaderSettings(requireContext()).keepTouchPlayDefault()
            setPreferencesFromResource(section.preferences, rootKey)
            // Hide settings unsupported on this hardware: on-screen controls on dual-screen
            // devices, second-display options on single-screen devices, and pointer options
            // without a controller.
            for (key in hiddenHere(requireContext())) findPreference<Preference>(key)?.isVisible = false
            for (i in 0 until preferenceScreen.preferenceCount) {
                val category = preferenceScreen.getPreference(i) as? androidx.preference.PreferenceCategory ?: continue
                category.isVisible = (0 until category.preferenceCount).any { category.getPreference(it).isVisible }
            }
            // The outline of what can be tapped means nothing while tapping is off; that switch is
            // on the Popup page, out of reach of an XML dependency.
            findPreference<Preference>(ReaderSettings.KEY_SCREEN_TEXT_OUTLINE)?.isEnabled =
                preferenceManager.sharedPreferences?.getBoolean(ReaderSettings.KEY_SCREEN_TEXT, true) != false
            // The settings behind "More" as a group that opens and closes in place; come to from
            // "Find a setting", the whole page, at that setting.
            val focus = requireArguments().getString(FOCUS)
            groupMore(open = focus != null)
            focus?.let { scrollToPreference(it) }
            findPreference<EditTextPreference>(ReaderSettings.KEY_POPUP_CSS)?.setOnBindEditTextListener {
                it.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE or
                    InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
                it.minLines = 6
                it.typeface = android.graphics.Typeface.MONOSPACE
            }
            // A line a rule: pattern => replacement (dict/ScanText).
            findPreference<EditTextPreference>(ReaderSettings.KEY_SCAN_REPLACEMENTS)?.apply {
                setOnBindEditTextListener {
                    it.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE or
                        InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
                    it.minLines = 4
                    it.typeface = android.graphics.Typeface.MONOSPACE
                    it.hint = "[\\s　]+ =>\n｜?([一-龠々]+)《[^》]*》 => \$1"
                }
                summaryProvider = Preference.SummaryProvider<EditTextPreference> { row ->
                    val rules = org.readers.app.reader.dict.ScanText.parse(row.text.orEmpty()).size
                    if (rules == 0) "" else resources.getQuantityString(R.plurals.reader_pref_scan_replacements_count, rules, rules)
                }
            }
            // A line a source, tried in order: "jpod", or an address with {term} and {reading}.
            findPreference<EditTextPreference>(ReaderSettings.KEY_WORD_AUDIO_SOURCES)?.apply {
                setOnBindEditTextListener {
                    it.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE or
                        InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
                    it.minLines = 3
                    it.hint = "jpod\nhttp://localhost:5050/?term={term}&reading={reading}"
                }
                summaryProvider = Preference.SummaryProvider<EditTextPreference> { row ->
                    org.readers.app.reader.mining.WordAudio.sourcesOf(row.text.orEmpty())
                        .joinToString(", ") { if (it == "jpod") "JapanesePod101" else it.substringAfter("://").substringBefore('/') }
                }
            }
            findPreference<Preference>(ReaderSettings.KEY_WORD_AUDIO_LOCAL)?.apply {
                showLocalAudio()
                setOnPreferenceClickListener {
                    val now = androidx.preference.PreferenceManager.getDefaultSharedPreferences(requireContext())
                        .getString(ReaderSettings.KEY_WORD_AUDIO_LOCAL, "").orEmpty()
                    if (now.isEmpty()) {
                        chooseLocalAudio.launch(arrayOf("*/*"))
                    } else {
                        androidx.appcompat.app.AlertDialog.Builder(requireContext())
                            .setTitle(R.string.reader_pref_word_audio_local)
                            .setItems(arrayOf(getString(R.string.reader_word_audio_local_choose), getString(R.string.reader_word_audio_local_turn_off))) { _, which ->
                                if (which == 0) {
                                    chooseLocalAudio.launch(arrayOf("*/*"))
                                } else {
                                    androidx.preference.PreferenceManager.getDefaultSharedPreferences(requireContext()).edit()
                                        .remove(ReaderSettings.KEY_WORD_AUDIO_LOCAL).remove(LocalAudioFile.KEY_COUNT).apply()
                                    showLocalAudio()
                                }
                            }
                            .show()
                    }
                    true
                }
            }
            findPreference<Preference>("reader_popup_import")?.setOnPreferenceClickListener {
                importStyle.launch(arrayOf("application/json", "text/plain", "application/octet-stream"))
                true
            }
            findPreference<Preference>("reader_popup_export")?.setOnPreferenceClickListener {
                exportStyle.launch("popup-style.json")
                true
            }
            findPreference<Preference>("reader_open_anki")?.setOnPreferenceClickListener {
                startActivity(Intent(requireContext(), AnkiSetupActivity::class.java))
                true
            }
            findPreference<Preference>("reader_often_words")?.let { row ->
                val often = OftenWords(requireActivity())
                row.setOnPreferenceClickListener {
                    often.open()
                    true
                }
            }
            // A frequency rank, typed: 0 passes no word over and shows as Off.
            findPreference<EditTextPreference>(ReaderSettings.KEY_READ_SKIP_RANK)?.apply {
                setOnBindEditTextListener {
                    it.inputType = InputType.TYPE_CLASS_NUMBER
                    it.selectAll()
                }
                setOnPreferenceChangeListener { _, value ->
                    (value as? String)?.toIntOrNull()?.let { it in 0..100_000 } == true
                }
                summaryProvider = androidx.preference.Preference.SummaryProvider<EditTextPreference> { preference ->
                    val rank = preference.text?.toIntOrNull() ?: 1000
                    if (rank == 0) getString(R.string.reader_pref_read_skip_rank_off) else rank.toString()
                }
            }
            // The d-pad's own frequency rank, typed: 250 by default, 0 passes no word over.
            findPreference<EditTextPreference>(ReaderSettings.KEY_READ_STEP_SKIP_RANK)?.apply {
                setOnBindEditTextListener {
                    it.inputType = InputType.TYPE_CLASS_NUMBER
                    it.selectAll()
                }
                setOnPreferenceChangeListener { _, value ->
                    (value as? String)?.toIntOrNull()?.let { it in 0..100_000 } == true
                }
                summaryProvider = androidx.preference.Preference.SummaryProvider<EditTextPreference> { preference ->
                    val rank = preference.text?.toIntOrNull() ?: 250
                    if (rank == 0) getString(R.string.reader_pref_read_skip_rank_off) else rank.toString()
                }
            }
            // A number of reviews, typed: 0 is off.
            findPreference<EditTextPreference>(ReaderSettings.KEY_READ_MIN_REVIEWS)?.apply {
                setOnBindEditTextListener {
                    it.inputType = InputType.TYPE_CLASS_NUMBER
                    it.selectAll()
                }
                setOnPreferenceChangeListener { _, value ->
                    (value as? String)?.toIntOrNull()?.let { it in 0..1000 } == true
                }
                summaryProvider = androidx.preference.Preference.SummaryProvider<EditTextPreference> { preference ->
                    val reviews = preference.text?.toIntOrNull() ?: 0
                    if (reviews == 0) getString(R.string.reader_pref_read_skip_rank_off) else reviews.toString()
                }
            }
            findPreference<EditTextPreference>("reader_texthook_port")?.apply {
                setOnBindEditTextListener { it.inputType = InputType.TYPE_CLASS_NUMBER }
                setOnPreferenceChangeListener { _, value ->
                    (value as? String)?.toIntOrNull()?.let { it in 1024..65535 } == true
                }
            }
        }


        /** The Anki row says how many cards wait for Anki, while any do. */
        private fun showWaitingCards() {
            val row = findPreference<Preference>("reader_open_anki") ?: return
            val count = org.readers.app.reader.mining.Miner.queue(requireContext()).count()
            row.summary = if (count == 0) null else resources.getQuantityString(R.plurals.reader_anki_waiting_count, count, count)
        }

        override fun onResume() {
            super.onResume()
            showWaitingCards()
        }

        override fun onPause() {
            super.onPause()
        }

        companion object {
            /** The row that opens and closes a page's group of further settings. */
            const val MORE_KEY = "reader_settings_more"

            fun of(section: Section, focus: String? = null) = SectionPage().apply {
                arguments = Bundle().apply {
                    putString(SECTION, section.name)
                    putString(FOCUS, focus)
                }
            }
        }
    }

    companion object {
        private const val SECTION = "section"
        private const val FOCUS = "focus"

        /** Asks for the search of settings at once ([findIntent]). */
        const val FIND = "find"

        /** Opens the screen with "Search settings" already asked. */
        fun findIntent(context: Context): Intent = Intent(context, ReaderSettingsActivity::class.java).putExtra(FIND, true)

        /** A setting as "Find a setting" lists it: its name, and the page it is on. */
        data class Found(val section: Section, val key: String, val title: String)

        /**
         * Every setting of every page whose name holds [text] (a word of it beginning so first),
         * those the app does not show left out.
         */
        fun find(context: Context, text: String): List<Found> {
            val wanted = text.trim()
            if (wanted.isEmpty()) return emptyList()
            val starts = ArrayList<Found>()
            val holds = ArrayList<Found>()
            for (found in all(context)) {
                when {
                    found.title.split(' ').any { it.startsWith(wanted, ignoreCase = true) } -> starts += found
                    found.title.contains(wanted, ignoreCase = true) -> holds += found
                }
            }
            return starts + holds
        }

        /** Every setting of every page, in the pages' order, those the app does not show left out. */
        fun all(context: Context): List<Found> {
            // Inflating a page stores each row's default value. The rows are only read for their
            // names here, so that goes to a file of its own: in the app's own settings it would
            // look like a choice and outlive a changed default.
            val manager = androidx.preference.PreferenceManager(context).apply { sharedPreferencesName = "reader_settings_search" }
            val every = ArrayList<Found>()
            val hidden = hiddenHere(context)
            for (section in Section.values()) {
                if (section == Section.CONSOLE && !org.readers.app.reader.Console.CONSOLE_PAGE) continue
                val screen = manager.inflateFromResource(context, section.preferences, null)
                fun collect(group: androidx.preference.PreferenceGroup) {
                    for (index in 0 until group.preferenceCount) {
                        val preference = group.getPreference(index)
                        if (preference is androidx.preference.PreferenceGroup) {
                            collect(preference)
                            continue
                        }
                        val key = preference.key ?: continue
                        val title = preference.title?.toString().orEmpty()
                        if (key in hidden) continue
                        if (title.isNotEmpty()) every += Found(section, key, title)
                    }
                }
                collect(screen)
            }
            return every
        }


        /**
         * The rows this device has no use for, left off the pages and out of the search: the
         * on-screen buttons where there is a second display (which never shows them), the second
         * display's rows where there is none, and the pointer's where no controller is in reach
         * (the pointer is held on a controller's button).
         */
        fun hiddenHere(context: Context): Set<String> {
            val hidden = HashSet<String>()
            if (ReaderSettings.hasSecondDisplay(context)) {
                hidden += ReaderSettings.KEY_TOUCH_BUTTONS
            } else {
                hidden += listOf(ReaderSettings.KEY_SECOND_SCREEN, ReaderSettings.KEY_PANEL_DISPLAY)
            }
            if (!ReaderSettings.hasController(context)) {
                hidden += listOf(
                    ReaderSettings.KEY_CURSOR_TOGGLE, ReaderSettings.KEY_READ_MARK, ReaderSettings.KEY_READ_HINTS, ReaderSettings.KEY_READ_INPUT_SHOWN,
                    ReaderSettings.KEY_READ_SKIP_RANK, ReaderSettings.KEY_READ_STEP_SKIP_RANK, ReaderSettings.KEY_READ_MIN_REVIEWS,
                    ReaderSettings.KEY_CURSOR_SPEED, ReaderSettings.KEY_CURSOR_FRAME,
                    ReaderSettings.KEY_CURSOR_HOME, ReaderSettings.KEY_POPUP_HIDE_ON_EXIT,
                )
            }
            return hidden
        }

        private fun section(name: String?): Section? = Section.values().firstOrNull { it.name == name }

        /** Opens the screen at one section's page instead of its first page. */
        fun intent(context: Context, section: Section, focus: String? = null): Intent =
            Intent(context, ReaderSettingsActivity::class.java).putExtra(SECTION, section.name).putExtra(FOCUS, focus)
    }
}
