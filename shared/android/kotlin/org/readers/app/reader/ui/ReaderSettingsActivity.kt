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
 * per page of settings, the pages Furoshiki has on a computer (Reading, Popup, Cards, Sources,
 * Controller). A page shows its few most changed settings and keeps the rest behind "More";
 * "Find a setting" on the first page finds any of them by its name. Back returns to the first.
 */
class ReaderSettingsActivity : ReaderScreen() {
    override val titleRes = R.string.reader_title

    /** A page of settings: the entry of the first page that opens it, its heading, its content. */
    enum class Section(val key: String, val title: Int, val preferences: Int) {
        READING("reader_section_reading", R.string.reader_section_reading, R.xml.reader_prefs_reading),
        POPUP("reader_section_popup", R.string.reader_section_popup, R.xml.reader_prefs_popup),
        CARDS("reader_section_cards", R.string.reader_section_cards, R.xml.reader_prefs_cards),
        SOURCES("reader_section_sources", R.string.reader_section_sources, R.xml.reader_prefs_sources),
        CONTROLLER("reader_section_controller", R.string.reader_section_controller, R.xml.reader_prefs_controller),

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
            ReaderSettings.KEY_POPUP_AUTOHIDE to " s",
            ReaderSettings.KEY_POPUP_HEIGHT to "%",
            ReaderSettings.KEY_HOVER_DELAY to " ms",
            ReaderSettings.KEY_CURSOR_SPEED to "%",
            ReaderSettings.KEY_PANEL_HEIGHT to "%",
            ReaderSettings.KEY_PANEL_OPACITY to "%",
            ReaderSettings.KEY_IDLE_MINUTES to " min",
            ReaderSettings.KEY_AUDIO_MAX to " s",
            ReaderSettings.KEY_AUDIO_LEAD to " ms",
            ReaderSettings.KEY_SCREENSHOT_WIDTH to " px",
        )

        override fun onViewCreated(view: android.view.View, savedInstanceState: Bundle?) {
            super.onViewCreated(view, savedInstanceState)
            val list = listView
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
            val section = section(requireArguments().getString(SECTION)) ?: Section.READING
            if (section == Section.POPUP) {
                // Migrate legacy SeekBarPreference Int values to ListPreference preset Strings.
                val prefs = androidx.preference.PreferenceManager.getDefaultSharedPreferences(requireContext())
                val edit = prefs.edit()
                var changed = false
                (prefs.all[ReaderSettings.KEY_POPUP_OPACITY] as? Number)?.toInt()?.let { v ->
                    val snapped = when { v >= 90 -> "100"; v >= 70 -> "80"; v >= 50 -> "60"; else -> "40" }
                    edit.putString(ReaderSettings.KEY_POPUP_OPACITY, snapped)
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
            // Come to from "Find a setting": the whole page, at that setting.
            requireArguments().getString(FOCUS)?.let { focus ->
                preferenceScreen.initialExpandedChildrenCount = Int.MAX_VALUE
                scrollToPreference(focus)
            }
            // Rows for what this device does not have: no on-screen controls where there is a second
            // display (the maintainer, 2026-11-24), no second display's rows without one, no
            // pointer's rows without a controller.
            for (key in hiddenHere(requireContext())) findPreference<Preference>(key)?.isVisible = false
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
            findPreference<EditTextPreference>("reader_texthook_port")?.apply {
                setOnBindEditTextListener { it.inputType = InputType.TYPE_CLASS_NUMBER }
                setOnPreferenceChangeListener { _, value ->
                    (value as? String)?.toIntOrNull()?.let { it in 1024..65535 } == true
                }
            }
        }


        override fun onResume() {
            super.onResume()
        }

        override fun onPause() {
            super.onPause()
        }

        companion object {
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
            val manager = androidx.preference.PreferenceManager(context)
            val every = ArrayList<Found>()
            val hidden = hiddenHere(context)
            for (section in Section.values()) {
                if (section == Section.CONSOLE && !org.readers.app.reader.Console.CONSOLE_PAGE) continue
                val screen = manager.inflateFromResource(context, section.preferences, null)
                for (index in 0 until screen.preferenceCount) {
                    val preference = screen.getPreference(index)
                    val key = preference.key ?: continue
                    val title = preference.title?.toString().orEmpty()
                    if (key in hidden) continue
                    if (title.isNotEmpty()) every += Found(section, key, title)
                }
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
                    ReaderSettings.KEY_CURSOR_TOGGLE, ReaderSettings.KEY_CURSOR_SPEED, ReaderSettings.KEY_CURSOR_FRAME,
                    ReaderSettings.KEY_CURSOR_HOME, ReaderSettings.KEY_HOVER_DELAY, ReaderSettings.KEY_POPUP_HIDE_ON_EXIT,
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
