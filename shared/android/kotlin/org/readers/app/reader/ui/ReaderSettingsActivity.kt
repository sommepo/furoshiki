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
 * A page's groups (a nested PreferenceScreen of its XML) open as pages of their own; "Search
 * settings" finds any setting by its name or by other words for it. Back goes one page up.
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
            val first = directSection?.let { SectionPage.of(it, intent?.getStringExtra(FOCUS), groupOf(this, it, intent?.getStringExtra(FOCUS))) } ?: FirstPage()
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
            if (backStackEntryCount == 0) directSection else section(getBackStackEntryAt(backStackEntryCount - 1).name?.substringBefore('/'))
        }

    /** Opens a page, or the group of it that [focus] is in, at that setting. */
    fun open(section: Section, focus: String? = null, group: String? = groupOf(this, section, focus)) {
        supportFragmentManager.beginTransaction()
            .replace(R.id.reader_fragment_container, SectionPage.of(section, focus, group))
            .addToBackStack(section.name + (group?.let { "/$it" } ?: ""))
            .commit()
    }

    /** The name of the page open: its section's, with the group's after it. */
    fun showTitle() {
        val section = openSection
        val page = supportFragmentManager.findFragmentById(R.id.reader_fragment_container) as? SectionPage
        val group = page?.groupTitle
        toolbar.title = if (section == null) getString(titleRes) else getString(section.title) + (group?.let { " \u00b7 $it" } ?: "")
    }

    internal fun sheet(sheet: ReaderSheet) = showSheet(sheet)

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
            val screen = activity as? ReaderSettingsActivity ?: return
            val sheet = ReaderSheet(screen, getString(R.string.reader_find_setting))
            val field = sheet.edit("", getString(R.string.reader_find_setting))
            var went = false
            fun draw() {
                sheet.clearRows()
                val found = find(screen, field.text.toString())
                for (each in found) sheet.row(each.title, getString(each.section.title)) {
                    went = true
                    screen.open(each.section, each.key)
                }
                if (found.isEmpty() && field.text.isNotBlank()) sheet.row(getString(R.string.reader_search_none), stay = true) { field.requestFocus() }
            }
            field.addTextChangedListener(object : android.text.TextWatcher {
                override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
                override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) = Unit
                override fun afterTextChanged(s: android.text.Editable?) = draw()
            })
            sheet.button(getString(R.string.reader_dict_cancel))
            sheet.onDismiss = { if (leaveIfNone && !went) screen.finish() }
            screen.sheet(sheet)
        }

        /** The row [key] opens [screen]. An app whose manifest does not have the screen has no such row. */
        private fun link(key: String, screen: Class<*>) {
            val row = findPreference<Preference>(key) ?: return
            val intent = Intent(requireContext(), screen)
            if (requireContext().packageManager.resolveActivity(intent, 0) == null) {
                row.parent?.removePreference(row)
                return
            }
            row.setOnPreferenceClickListener {
                startActivity(intent)
                true
            }
        }
    }

    /** One section's settings. */
    class SectionPage : PreferenceFragmentCompat() {
        private val screen get() = requireActivity() as ReaderSettingsActivity

        /** The name of the group this page is, null for a section's own page. */
        var groupTitle: CharSequence? = null
            private set

        // Every value is asked in the app's own panel (ReaderSheet), never in a stock dialog.
        override fun onDisplayPreferenceDialog(preference: Preference) {
            when {
                // The popup's style with the popup drawn in it (ThemeChooser).
                preference is ListRow && preference.key == ReaderSettings.KEY_POPUP_THEME && PopupPage.available ->
                    screen.sheet(ThemeChooser.sheet(screen, preference))
                preference is ListRow -> screen.sheet(preference.sheet(screen))
                preference is EditTextPreference -> {
                    val css = preference.key == ReaderSettings.KEY_POPUP_CSS
                    screen.sheet(ReaderSheet.type(
                        screen, preference.title ?: "", preference.text.orEmpty(), lines = if (css) 6 else 1,
                        type = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS or
                            (if (css) InputType.TYPE_TEXT_FLAG_MULTI_LINE else InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD),
                    ) { typed -> if (preference.callChangeListener(typed)) preference.text = typed })
                }
                else -> super.onDisplayPreferenceDialog(preference)
            }
        }

        /** A number typed: one out of range becomes the nearest that is allowed. */
        private fun typeNumber(row: NumberRow) {
            val steps = row.steps
            screen.sheet(ReaderSheet.type(
                screen, row.title ?: "", row.value.toString(),
                note = getString(R.string.reader_number_range, row.say(steps.apart ?: steps.low), row.say(steps.high)),
                type = InputType.TYPE_CLASS_NUMBER,
            ) { typed -> typed.trim().toLongOrNull()?.let { row.value = steps.nearest(it) } })
        }

        override fun onNavigateToScreen(preferenceScreen: androidx.preference.PreferenceScreen) =
            screen.open(shownSection, null, preferenceScreen.key)

        private val shownSection: Section get() = section(requireArguments().getString(SECTION)) ?: Section.POPUP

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
                onCreatePreferences(null, requireArguments().getString(ARG_PREFERENCE_ROOT))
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
            }.onFailure {
                Toast.makeText(context, R.string.reader_popup_style_not_exported, Toast.LENGTH_LONG).show()
            }
        }

        private val changes = android.content.SharedPreferences.OnSharedPreferenceChangeListener { _, _ -> showIdle() }

        /** Greys out the rows that nothing uses as the other settings are now. */
        private fun showIdle() {
            if (preferenceManager?.preferenceScreen == null || context == null) return
            val idle = idleRows(requireContext())
            for ((key, on) in idle) findPreference<Preference>(key)?.isEnabled = !on
        }

        /** The page's last row, which takes its settings (and its groups') back to their defaults. */
        private fun addReset() {
            val keys = resettable(preferenceScreen)
            if (keys.isEmpty()) return
            preferenceScreen.addPreference(Preference(requireContext()).apply {
                key = RESET_KEY
                order = Int.MAX_VALUE - 1
                isPersistent = false
                isIconSpaceReserved = false
                widgetLayoutResource = 0
                title = getString(R.string.reader_reset_page)
                setOnPreferenceClickListener { askReset(keys); true }
            })
        }

        private fun askReset(keys: List<String>) {
            val section = shownSection
            val page = groupTitle ?: getString(section.title)
            val note = when {
                section == Section.CARDS -> R.string.reader_reset_page_note_anki
                KEPT_IN_RESET.any { findPreference<Preference>(it) != null } -> R.string.reader_reset_page_note_lists
                else -> R.string.reader_reset_page_note
            }
            screen.sheet(ReaderSheet.ask(screen, getString(R.string.reader_reset_page_ask, page), getString(note), getString(R.string.reader_reset)) {
                val prefs = preferenceManager.sharedPreferences ?: return@ask
                prefs.edit().apply { for (each in keys) remove(each) }.apply()
                onCreatePreferences(null, requireArguments().getString(ARG_PREFERENCE_ROOT))
                Toast.makeText(screen, getString(R.string.reader_reset_done, page), Toast.LENGTH_SHORT).show()
            })
        }

        override fun onViewCreated(view: android.view.View, savedInstanceState: Bundle?) {
            super.onViewCreated(view, savedInstanceState)
            // The rows draw their own hairlines, and a row that is made again must not blink.
            setDivider(null)
            listView.itemAnimator = null
            listView.clipToPadding = false
            listView.setPadding(0, 0, 0, (24 * resources.displayMetrics.density).toInt())
        }

        override fun onStart() {
            super.onStart()
            preferenceManager.sharedPreferences?.registerOnSharedPreferenceChangeListener(changes)
            showIdle()
            (activity as? ReaderSettingsActivity)?.showTitle()
            markFocus()
        }

        override fun onStop() {
            preferenceManager.sharedPreferences?.unregisterOnSharedPreferenceChangeListener(changes)
            super.onStop()
        }

        /** The setting a search went to: scrolled to, in hand for a controller and tinted for a moment. */
        private fun markFocus() {
            val key = requireArguments().getString(FOCUS) ?: return
            requireArguments().remove(FOCUS)
            scrollToPreference(key)
            val list = listView
            list.postDelayed({
                val adapter = list.adapter as? androidx.preference.PreferenceGroupAdapter ?: return@postDelayed
                val at = adapter.getPreferenceAdapterPosition(key)
                val row = list.findViewHolderForAdapterPosition(at)?.itemView ?: return@postDelayed
                row.requestFocus()
                row.isActivated = true
                row.postDelayed({ row.isActivated = false }, 1600)
            }, 120)
        }

        override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
            val section = section(requireArguments().getString(SECTION)) ?: Section.POPUP
            if (section == Section.POPUP) {
                // An opacity kept as text is converted to the number that its readers expect.
                val prefs = androidx.preference.PreferenceManager.getDefaultSharedPreferences(requireContext())
                val edit = prefs.edit()
                var changed = false
                (prefs.all[ReaderSettings.KEY_POPUP_OPACITY] as? String)?.let { v ->
                    edit.putInt(ReaderSettings.KEY_POPUP_OPACITY, v.toIntOrNull() ?: ReaderSettings.POPUP_OPACITY_DEFAULT)
                    changed = true
                }
                if (changed) edit.apply()
            }
            // Play by touch's first value depends on the device: kept before its switch shows it.
            ReaderSettings(requireContext()).keepTouchPlayDefault()
            setPreferencesFromResource(section.preferences, rootKey)
            groupTitle = if (rootKey == null) null else preferenceScreen.title
            // Hide settings unsupported on this hardware: on-screen controls on dual-screen
            // devices, second-display options on single-screen devices, and pointer options
            // without a controller.
            for (key in hiddenHere(requireContext())) findPreference<Preference>(key)?.isVisible = false
            for (i in 0 until preferenceScreen.preferenceCount) {
                val group = preferenceScreen.getPreference(i) as? androidx.preference.PreferenceGroup ?: continue
                if (group.key != "reader_savesync_conflicts") group.isVisible = (0 until group.preferenceCount).any { group.getPreference(it).isVisible }
            }
            fun numbers(group: androidx.preference.PreferenceGroup) {
                for (i in 0 until group.preferenceCount) when (val row = group.getPreference(i)) {
                    is NumberRow -> row.onType = ::typeNumber
                    is androidx.preference.PreferenceGroup -> numbers(row)
                }
            }
            numbers(preferenceScreen)
            addReset()
            showIdle()
            // Until it is chosen, this one follows two others: shown as it is, without choosing it.
            findPreference<SwitchRow>(ReaderSettings.KEY_LOWER_LINE)?.apply {
                isPersistent = false
                isChecked = ReaderSettings(requireContext()).lowerLine
                isPersistent = true
            }
            findPreference<Preference>("reader_popup_editor")?.apply {
                val editor = popupEditor
                isVisible = editor != null
                setOnPreferenceClickListener { editor?.invoke(screen); true }
            }
            findPreference<Preference>(ReaderSettings.KEY_SCAN_REPLACEMENTS)?.apply {
                fun say(kept: String) {
                    val rules = org.readers.app.reader.dict.FindReplace.of(kept).pairs.size
                    summary = if (rules == 0) "" else resources.getQuantityString(R.plurals.reader_pref_scan_replacements_count, rules, rules)
                }
                say(text(key))
                setOnPreferenceClickListener {
                    ListEditors.replacements(screen, text(key), { screen.sheet(it) }) { kept -> keep(key, kept); say(kept) }
                    true
                }
            }
            findPreference<Preference>(ReaderSettings.KEY_WORD_AUDIO_SOURCES)?.apply {
                summary = ListEditors.summary(text(key))
                setOnPreferenceClickListener {
                    ListEditors.audioSources(screen, text(key), { screen.sheet(it) }) { kept -> keep(key, kept); summary = ListEditors.summary(kept) }
                    true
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
                        val sheet = ReaderSheet(screen, getString(R.string.reader_pref_word_audio_local))
                        sheet.row(getString(R.string.reader_word_audio_local_choose)) { chooseLocalAudio.launch(arrayOf("*/*")) }
                        sheet.row(getString(R.string.reader_word_audio_local_turn_off)) {
                            androidx.preference.PreferenceManager.getDefaultSharedPreferences(requireContext()).edit()
                                .remove(ReaderSettings.KEY_WORD_AUDIO_LOCAL).remove(LocalAudioFile.KEY_COUNT).apply()
                            showLocalAudio()
                        }
                        screen.sheet(sheet)
                    }
                    true
                }
            }
            // Rows that do something at once have no sign.
            for (key in listOf("reader_popup_import", "reader_popup_export", "reader_savesync_status")) findPreference<Preference>(key)?.widgetLayoutResource = 0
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
        }

        private fun text(key: String): String = preferenceManager.sharedPreferences?.getString(key, "").orEmpty()

        private fun keep(key: String, value: String) {
            preferenceManager.sharedPreferences?.edit()?.putString(key, value)?.apply()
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
            /** The row that takes a page back to its defaults. */
            const val RESET_KEY = "reader_reset_page"

            fun of(section: Section, focus: String? = null, group: String? = null) = SectionPage().apply {
                arguments = Bundle().apply {
                    putString(SECTION, section.name)
                    putString(FOCUS, focus)
                    putString(ARG_PREFERENCE_ROOT, group)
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

        /** Opens the app's popup editor from the Popup page; null in an app without one, whose page has no such row. */
        var popupEditor: ((android.app.Activity) -> Unit)? = null

        /** What a reset leaves: what the user wrote or connected, which no default replaces. */
        private val KEPT_IN_RESET = setOf(
            ReaderSettings.KEY_POPUP_CSS, ReaderSettings.KEY_SCAN_REPLACEMENTS, ReaderSettings.KEY_WORD_AUDIO_SOURCES,
            ReaderSettings.KEY_WORD_AUDIO_LOCAL,
        )

        /** The settings of a page that "Reset this page" takes back: those with a value that is chosen, not written. */
        internal fun resettable(group: androidx.preference.PreferenceGroup): List<String> =
            (0 until group.preferenceCount).map { group.getPreference(it) }.flatMap { row ->
                when {
                    row is androidx.preference.PreferenceGroup -> resettable(row)
                    row is NumberRow || row is ListRow || row is SwitchRow -> listOf(row.key).filter { it !in KEPT_IN_RESET }
                    else -> emptyList()
                }
            }

        /**
         * The rows that have no effect as other settings are now, each with whether that is so.
         * Rows within one page's reach of their switch say it with `app:dependency` instead.
         */
        fun idleRows(context: Context): Map<String, Boolean> {
            val settings = ReaderSettings(context)
            val noAnki = settings.ankiTransport == ReaderSettings.ANKI_NONE
            return mapOf(
                ReaderSettings.KEY_SCREEN_TEXT_OUTLINE to !settings.screenText,
                ReaderSettings.KEY_POPUP_HEIGHT to settings.popupFitEntry,
                ReaderSettings.KEY_WORD_MARK_COLOUR to (settings.wordMark == ReaderSettings.WORD_MARK_NONE),
                ReaderSettings.KEY_POPUP_MARK_UNKNOWN to noAnki,
                ReaderSettings.KEY_CARD_CORNER to noAnki,
                ReaderSettings.KEY_AUDIO_VOICE_TRIM to !settings.captureAudio,
                ReaderSettings.KEY_AUDIO_MAX to !settings.captureAudio,
                ReaderSettings.KEY_AUDIO_LEAD to !settings.captureAudio,
                ReaderSettings.KEY_CARD_AUDIO to !settings.captureAudio,
            )
        }

        /** The group of [section]'s page that the setting [key] is in, or null for the page itself. */
        fun groupOf(context: Context, section: Section, key: String?): String? =
            if (key == null) null else all(context).firstOrNull { it.section == section && it.key == key }?.group

        /** A setting as "Find a setting" lists it: its name, and the page it is on. */
        data class Found(val section: Section, val key: String, val title: String, val group: String? = null)

        /**
         * Every setting found by [text]: each typed word begins a word of the setting's name, of
         * its page's or group's name, or of the other words for it (SearchWords). Names come first.
         */
        fun find(context: Context, text: String): List<Found> {
            val wanted = SearchWords.split(text)
            if (wanted.isEmpty()) return emptyList()
            val names = groupNames(context)
            val (named, others) = all(context).mapNotNull { found ->
                val place = context.getString(found.section.title) + " " + names[found.group].orEmpty()
                when {
                    SearchWords.matches(wanted, found.title) -> found to true
                    SearchWords.matches(wanted, found.title + " " + place + " " + SearchWords.of(context, found.title, context.getString(found.section.title))) -> found to false
                    else -> null
                }
            }.partition { it.second }
            return (named + others).map { it.first }
        }

        /** The groups' names by their keys. */
        fun groupNames(context: Context): Map<String, String> = every(context).second

        /** Every setting of every page, in the pages' order, those the app does not show left out. */
        fun all(context: Context): List<Found> = every(context).first

        private fun every(context: Context): Pair<List<Found>, Map<String, String>> {
            // The rows are only read for their names here, so whatever a row stores as it is made
            // goes to a file of its own, not to the app's settings.
            val manager = androidx.preference.PreferenceManager(context).apply { sharedPreferencesName = "reader_settings_search" }
            val every = ArrayList<Found>()
            val groups = HashMap<String, String>()
            val hidden = hiddenHere(context)
            for (section in Section.values()) {
                if (section == Section.CONSOLE && !org.readers.app.reader.Console.CONSOLE_PAGE) continue
                fun collect(group: androidx.preference.PreferenceGroup, inside: String?) {
                    for (index in 0 until group.preferenceCount) {
                        val preference = group.getPreference(index)
                        val key = preference.key
                        val title = preference.title?.toString().orEmpty()
                        if (preference is androidx.preference.PreferenceGroup) {
                            if (preference is androidx.preference.PreferenceScreen) groups[key] = title
                            collect(preference, if (preference is androidx.preference.PreferenceScreen) key else inside)
                        } else if (key != null && key !in hidden && title.isNotEmpty()) every += Found(section, key, title, inside)
                    }
                }
                collect(manager.inflateFromResource(context, section.preferences, null), null)
            }
            return every to groups
        }


        /**
         * The rows this device has no use for, left off the pages and out of the search: the
         * on-screen buttons and the volume buttons' row where there is a second display, the second
         * display's rows where there is none, and the pointer's where no controller is in reach
         * (the pointer is held on a controller's button).
         */
        fun hiddenHere(context: Context): Set<String> {
            val hidden = HashSet<String>()
            if (ReaderSettings.hasSecondDisplay(context)) {
                hidden += listOf(ReaderSettings.KEY_TOUCH_BUTTONS, ReaderSettings.KEY_VOLUME_ADVANCE)
            } else {
                hidden += listOf(ReaderSettings.KEY_SECOND_SCREEN, ReaderSettings.KEY_PANEL_DISPLAY, ReaderSettings.KEY_LOWER_LINE, ReaderSettings.KEY_LOWER_DIM,
                    ReaderSettings.KEY_READ_LOWER)
            }
            if (!ReaderSettings.hasController(context)) {
                hidden += listOf(
                    ReaderSettings.KEY_CURSOR_TOGGLE, ReaderSettings.KEY_READ_MARK, ReaderSettings.KEY_READ_HINTS, ReaderSettings.KEY_READ_INPUT_SHOWN,
                    ReaderSettings.KEY_READ_LOWER,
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
