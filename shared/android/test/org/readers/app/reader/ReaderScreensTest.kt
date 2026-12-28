// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.view.View
import android.widget.Button
import android.widget.EditText
import android.widget.Spinner
import android.widget.TextView
import androidx.preference.Preference
import androidx.preference.PreferenceFragmentCompat
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceManager
import androidx.preference.SeekBarPreference
import androidx.preference.SwitchPreferenceCompat
import androidx.recyclerview.widget.RecyclerView
import androidx.test.core.app.ApplicationProvider
import com.google.android.material.appbar.MaterialToolbar
import org.readers.app.reader.ui.SquareSwitch
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.readers.app.R
import org.readers.app.reader.anki.CardBuilder
import org.readers.app.reader.dict.DictionaryImporter
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.model.RubySpan
import org.readers.app.reader.model.TextLine
import org.readers.app.reader.stats.LineAccounting
import org.readers.app.reader.stats.ReadingCounters
import org.readers.app.reader.stats.ReadingRules
import org.readers.app.reader.ui.AnkiSetupActivity
import org.readers.app.reader.ui.DictionaryManagerActivity
import org.readers.app.reader.ui.LookupPopupView
import org.readers.app.reader.ui.ReaderBacklogActivity
import org.readers.app.reader.ui.ReaderGamesActivity
import org.readers.app.reader.ui.ReaderSettingsActivity
import org.readers.app.reader.ui.ReaderStartActivity
import org.readers.app.reader.ui.ReaderStatsActivity
import org.readers.app.reader.ui.ReaderTextView
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import org.robolectric.shadows.ShadowDialog

/**
 * The reader's own screens, started as real activities off-device with data seeded for the
 * test: each must come up, show what is stored and carry out its actions. PNGs are written
 * when READER_PREVIEW_DIR is set.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(qualifiers = "w768dp-h432dp-400dpi")
class ReaderScreensTest {
    private val context: Context get() = ApplicationProvider.getApplicationContext()
    private val game = "0004000000088A00"
    private var stub: AnkiConnectStub? = null

    @Before
    fun setUp() {
        TestSupport.installApplication()
        TestSupport.resetStores()
    }

    @After
    fun tearDown() {
        stub?.close()
        TestSupport.resetStores()
    }

    private fun root(activity: Activity): View = activity.findViewById(android.R.id.content)

    private fun text(activity: Activity) = TestSupport.allText(root(activity))

    private fun button(activity: Activity, label: String): View =
        TestSupport.find(root(activity), TextView::class.java) { it.text.toString() == label }
            ?: throw AssertionError("no \"$label\" on screen:\n${text(activity)}")

    /** Agrees to the question of the open panel: its last button. */
    private fun confirmDialog() {
        var last: View? = null
        fun look(view: View) {
            if (view is TextView && view.isClickable) last = view
            if (view is android.view.ViewGroup) for (i in 0 until view.childCount) look(view.getChildAt(i))
        }
        look(TestSupport.sheet().window!!.decorView)
        last!!.performClick()
        TestSupport.idle()
    }

    private fun installDictionary(title: String = "Test Dict") {
        DictionaryImporter(DictionaryStore.get(context).database).import(dictionaryZip(title))
    }

    private fun dictionaryZip(title: String): File {
        val zip = File(context.cacheDir, "$title.zip")
        ZipOutputStream(zip.outputStream()).use { out ->
            out.putNextEntry(ZipEntry("index.json"))
            out.write("""{"title":"$title","revision":"2026-10","format":3}""".toByteArray())
            out.closeEntry()
            out.putNextEntry(ZipEntry("term_bank_1.json"))
            out.write(
                """[["見張る","みはる","v5","v5",10,["to keep watch"],1,""],
                    ["道","みち","n","",5,["road"],2,""]]""".toByteArray()
            )
            out.closeEntry()
        }
        return zip
    }

    @Test
    fun statisticsShowTotalsAndDeleteASession() {
        val db = ReaderSession.database(context)
        val today = ReadingRules.readingDay(System.currentTimeMillis())
        db.setGameTitle(game, "真・女神転生IV")
        val older = db.createSession(game, 1_758_000_000_000)
        db.addActivity(older, game, "2026-09-16", ReadingCounters(1_800_000, 6000, 5500, 500, 210, 40), 1_758_003_600_000)
        db.closeSession(older, 1_758_003_600_000)
        val current = db.createSession(game, System.currentTimeMillis() - 600_000)
        db.addActivity(current, game, today, ReadingCounters(600_000, 2468, 2468, 0, 80, 0), System.currentTimeMillis())

        val activity = Robolectric.buildActivity(ReaderStatsActivity::class.java).setup().get()
        TestSupport.await("statistics") { text(activity).contains("真・女神転生IV") }
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-statistics")
        val shown = text(activity)
        assertTrue(shown, shown.contains("2,468")) // today
        assertTrue(shown, shown.contains("8,468")) // all games
        assertTrue(shown, shown.contains("40m")) // 30 + 10 minutes
        assertTrue(shown, shown.contains("12,702")) // 8468 characters in 40 minutes, per hour
        assertTrue(shown, shown.contains("2026/09/16"))

        // Deleting the older session removes exactly its share.
        val row = TestSupport.find(root(activity), TextView::class.java) { it.text.startsWith("2025/09/16 ") }
        assertNotNull(shown, row)
        // A tap does nothing: only a held finger asks to delete (the screen says so).
        assertTrue(shown, shown.contains("Hold a session to delete it"))
        (row!!.parent as View).performLongClick()
        confirmDialog()
        TestSupport.await("totals after deletion") { !text(activity).contains("8,468") }
        assertEquals(2468L, db.totals(game).characters)
        assertEquals(listOf(current), db.sessions(game).map { it.id })
    }

    @Test
    fun statisticsSayWhenThereIsNothingYet() {
        val activity = Robolectric.buildActivity(ReaderStatsActivity::class.java).setup().get()
        TestSupport.await("empty message") { text(activity).contains("No reading yet") }
    }

    @Test
    fun dictionaryManagerListsReordersAndDeletes() {
        installDictionary("Test Dict")
        installDictionary("Second Dict")
        val store = DictionaryStore.get(context)
        val activity = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup().get()
        TestSupport.await("dictionary list") { text(activity).contains("Second Dict") }
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-dictionaries")
        // Grouped under the popup's tabs: the Words heading says how many are on, each row its entries.
        assertTrue(text(activity), text(activity).contains("2 of 2 on"))
        assertTrue(text(activity), text(activity).contains("2 entries"))
        // Revision and term breakdown live in the dictionary's sheet, opened by a tap on its row.
        fun openSheet(title: String) {
            TestSupport.find(root(activity), TextView::class.java) { it.text.toString() == title }!!.let {
                var row: View = it
                while (!row.isClickable && row.parent is View) row = row.parent as View
                row.performClick()
            }
            TestSupport.idle()
        }
        fun pick(label: String) = TestSupport.press(label)
        openSheet("Test Dict")
        val sheet = ShadowDialog.getLatestDialog()!!
        val sheetText = TestSupport.allText(sheet.window!!.decorView)
        assertTrue(sheetText, sheetText.contains("2 terms"))
        assertTrue(sheetText, sheetText.contains("2026-10"))
        sheet.dismiss()
        TestSupport.idle()

        // Two imports at a time is not a switch on this screen; the stored preference is still read.
        val settings = androidx.preference.PreferenceManager.getDefaultSharedPreferences(context)
        settings.edit().putBoolean(DictionaryImporter.KEY_FASTER_IMPORTS, false).commit()
        assertEquals(1, DictionaryImporter.sideBySide(context))
        settings.edit().remove(DictionaryImporter.KEY_FASTER_IMPORTS).commit()

        // Switch the first one off (a row's switch has no words of its own); its heading counts it.
        // By touch: performClick would also work on a switch that takes no taps.
        val use = TestSupport.find(root(activity), SquareSwitch::class.java)!!
        val touched = android.os.SystemClock.uptimeMillis()
        for (action in listOf(android.view.MotionEvent.ACTION_DOWN, android.view.MotionEvent.ACTION_UP)) {
            use.dispatchTouchEvent(android.view.MotionEvent.obtain(touched, touched, action, 5f, 5f, 0))
        }
        TestSupport.idle()
        TestSupport.await("switch stored") { !store.database.dictionaries().first { it.title == "Test Dict" }.enabled }
        TestSupport.await("heading recounted") { text(activity).contains("1 of 2 on") }

        // Select the second (from its sheet, as a long press does) and send it to the top under ⋮; undo it, and redo it.
        openSheet("Second Dict")
        pick("Select")
        TestSupport.await("the selected one's foot") { text(activity).contains("1 selected") }
        TestSupport.find(root(activity), View::class.java) { it.contentDescription == "More…" }!!.performClick()
        TestSupport.idle()
        TestSupport.press(TestSupport.sheetRows().first().first)
        TestSupport.await("new order") { store.database.dictionaries().map { it.title } == listOf("Second Dict", "Test Dict") }
        fun button(text: String) = TestSupport.find(root(activity), android.widget.Button::class.java) { it.text == text }
            ?: throw AssertionError("no \"$text\" on screen:\n${text(activity)}")
        button("Undo").performClick()
        TestSupport.await("order put back") { store.database.dictionaries().map { it.title } == listOf("Test Dict", "Second Dict") }
        button("Redo").performClick()
        TestSupport.await("order again") { store.database.dictionaries().map { it.title } == listOf("Second Dict", "Test Dict") }
        TestSupport.await("list redrawn") { text(activity).indexOf("Second Dict") < text(activity).indexOf("Test Dict") }

        // A row moved into another section takes that tab: Test Dict to Kanji, after the move's landing line.
        openSheet("Test Dict")
        pick("Select")
        button("Move…").performClick()
        TestSupport.idle()
        activity.landAt(org.readers.app.reader.dict.DictionaryKinds.KANJI, null)
        button("Done").performClick()
        TestSupport.await("kind stored") { ReaderSettings(context).dictionaryKinds["Test Dict"] == "kanji" }
        TestSupport.await("under Kanji") { text(activity).contains("Kanji") }
        button("Undo").performClick()
        TestSupport.await("kind put back") { ReaderSettings(context).dictionaryKinds["Test Dict"] == null }

        // Delete asks first.
        openSheet("Second Dict")
        pick("Delete…")
        confirmDialog()
        TestSupport.await("deletion") { store.database.dictionaries().map { it.title } == listOf("Test Dict") }
    }

    @Test
    fun theSetupScreensReaderPagesKnowWhenTheyAreDone() {
        // A dictionary: one is installed.
        assertFalse(ReaderSetup.hasDictionary(context))
        installDictionary("Test Dict")
        assertTrue(ReaderSetup.hasDictionary(context))

        // Anki: a deck and a note type are chosen, and cards are not switched off.
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        assertFalse(ReaderSetup.hasAnki(context))
        prefs.edit().putString(ReaderSettings.KEY_ANKI_DECK, "Mining").commit()
        assertFalse(ReaderSetup.hasAnki(context))
        prefs.edit().putString(ReaderSettings.KEY_ANKI_MODEL, "Lapis").commit()
        assertTrue(ReaderSetup.hasAnki(context))
        prefs.edit().putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_NONE).commit()
        assertFalse(ReaderSetup.hasAnki(context))

        // What the pages say fits a page of the setup screen.
        for (id in listOf(
            R.string.reader_setup_dictionaries_description,
            R.string.reader_setup_anki_description
        )) {
            assertTrue(context.getString(id), context.getString(id).length <= 240)
        }
    }

    @Test
    fun theFirstStartOffersTheReadersStepsOnceAndSaysWhatIsDone() {
        val app = Robolectric.buildActivity(Activity::class.java).setup().get()
        assertTrue("offered at the first start", ReaderStartActivity.offerOnce(app))
        assertEquals(
            ReaderStartActivity::class.java.name,
            org.robolectric.Shadows.shadowOf(app).nextStartedActivity.component!!.className
        )
        assertFalse("and only then", ReaderStartActivity.offerOnce(app))

        val controller = Robolectric.buildActivity(ReaderStartActivity::class.java).setup()
        val activity = controller.get()
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-start")
        assertEquals(
            listOfNotNull("Save sync".takeIf { org.readers.app.BuildConfig.READER_SAVE_SYNC }, "Dictionaries", "Anki cards"),
            activity.stepsShown().map { it.first }
        )
        assertTrue(activity.stepsShown().none { it.second })
        assertTrue(text(activity), text(activity).contains("Import dictionaries"))
        // Back from the dictionaries' screen with one installed: that step says it is done.
        installDictionary()
        controller.pause().resume()
        assertTrue(text(activity), text(activity).contains("Dictionaries: Done"))
        activity.findViewById<Button>(R.id.reader_start_done).performClick()
        assertTrue(activity.isFinishing)

        // An install that reads already is not asked at all.
        PreferenceManager.getDefaultSharedPreferences(context).edit().remove("reader_start_offered").commit()
        assertFalse(ReaderStartActivity.offerOnce(app))
    }

    @Test
    fun anImportShowsItsDictionariesAndSaysWhatCameOfIt() {
        // Each imported dictionary appears in the list with a "New" badge, and a completion
        // summary card stays visible until dismissed with OK.
        installDictionary("Old Dict")
        val activity = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup().get()
        TestSupport.await("dictionary list") { text(activity).contains("Old Dict") }
        activity.import(listOf(android.net.Uri.fromFile(dictionaryZip("明鏡国語辞典 第三版"))))
        TestSupport.await("confirmation") { text(activity).contains("Import finished") }
        assertTrue(text(activity), text(activity).contains("Imported 明鏡国語辞典 第三版 (2 entries)"))
        assertTrue(text(activity), text(activity).contains("明鏡国語辞典 第三版  New"))
        assertFalse(text(activity), text(activity).contains("Old Dict  New"))
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-dictionaries-imported")
        button(activity, "OK").performClick()
        TestSupport.await("put away") {
            TestSupport.find(root(activity), TextView::class.java) { it.text.toString() == "Import finished" }?.isShown != true
        }
        assertFalse(text(activity), text(activity).contains("  New"))

        // Multiple imports report imported, already-installed, and failed counts separately.
        val broken = File(context.cacheDir, "broken.zip").apply { writeText("not a zip") }
        activity.import(listOf("Second Dict", "Third Dict", "Old Dict").map { android.net.Uri.fromFile(dictionaryZip(it)) } +
            android.net.Uri.fromFile(broken))
        TestSupport.await("confirmation of several") { text(activity).contains("Import finished with errors") }
        assertTrue(text(activity), text(activity).contains("Imported 2 dictionaries · 1 already installed · 1 error"))
    }

    @Test
    fun dictionaryManagerExplainsAnEmptyList() {
        val activity = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup().get()
        TestSupport.await("empty hint") { text(activity).contains("No dictionaries yet") }
    }

    @Test
    fun ankiSetupDoesNotSaveANoteTypeWithNoFieldFilled() {
        // A note type whose field names the app does not know got an empty mapping saved without a
        // word, and a game then only said to set up Anki. Now Save says what to do, and saves nothing.
        val server = AnkiConnectStub().also { stub = it }
        server.decks = listOf("Default", "日本語::Vocab")
        server.models = mapOf("Basic" to listOf("Front", "Back"), "Vokabeln" to listOf("Wort", "Satz", "Bild"))
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, server.url)
            .apply()
        val activity = Robolectric.buildActivity(AnkiSetupActivity::class.java).setup().get()
        TestSupport.await("connection") { text(activity).contains("Connected") }
        fun tapRow(label: String) {
            val view = TestSupport.find(root(activity), TextView::class.java) { it.text.toString() == label }
                ?: throw AssertionError("no row \"$label\" on screen:\n${text(activity)}")
            (view.parent as View).performClick()
            TestSupport.idle()
        }
        fun pickFromSheet(label: String) {
            val dialog = ShadowDialog.getLatestDialog() ?: throw AssertionError("no sheet open for \"$label\"")
            val view = TestSupport.find(dialog.window!!.decorView, TextView::class.java) { it.text.toString().equals(label, ignoreCase = true) }
                ?: throw AssertionError("no \"$label\" in sheet:\n${TestSupport.allText(dialog.window!!.decorView)}")
            var target: View = view
            while (!target.isClickable && target.parent is View) target = target.parent as View
            target.performClick()
            TestSupport.idle()
        }
        tapRow("Deck")
        pickFromSheet("日本語::Vocab")
        tapRow("Note type")
        pickFromSheet("Vokabeln")
        TestSupport.await("fields of the note type") { text(activity).contains("Bild") }

        button(activity, "Save").performClick()
        TestSupport.idle()
        val warning = ShadowDialog.getLatestDialog()!!
        assertTrue(warning.isShowing)
        val warningText = TestSupport.allText(warning.window!!.decorView)
        assertTrue(
            warningText,
            warningText.contains("Map at least one field first. Tap a field and choose {expression}, then tap Save.")
        )
        assertEquals("nothing saved", "", ReaderSettings(context).ankiModel)
        assertFalse(activity.isFinishing)
        pickFromSheet("OK")

        // The field for the word filled in: saved.
        tapRow("Wort")
        val editorDialog = ShadowDialog.getLatestDialog()!!
        TestSupport.find(editorDialog.window!!.decorView, EditText::class.java)!!.setText("{expression}")
        pickFromSheet("Done")
        button(activity, "Save").performClick()
        TestSupport.idle()
        val settings = ReaderSettings(context)
        assertEquals("Vokabeln", settings.ankiModel)
        assertEquals("日本語::Vocab", settings.ankiDeck)
        assertEquals("{expression}", CardBuilder.parseMapping(settings.ankiFieldMap)["Wort"])
        assertTrue(activity.isFinishing)
    }

    @Test
    fun ankiSetupPreviewsTheCardAndWritesNothing() {
        val server = AnkiConnectStub().also { stub = it }
        server.cardTypes = org.json.JSONObject()
            .put("Card 1", org.json.JSONObject().put("Front", "{{Expression}}").put("Back", "{{FrontSide}}<hr>{{Sentence}}{{Picture}}<script>x()</script>"))
            .put("Card 2", org.json.JSONObject().put("Front", "{{Sentence}}").put("Back", "{{Expression}}"))
        server.models = mapOf("Lapis" to listOf("Expression", "Sentence", "Picture"))
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, server.url)
            .apply()
        val activity = Robolectric.buildActivity(AnkiSetupActivity::class.java).setup().get()
        TestSupport.await("the fields") { text(activity).contains("Sentence") }
        button(activity, "Preview").performClick()
        val screen = ShadowDialog.getLatestDialog().window!!.decorView
        val pages = ArrayList<android.webkit.WebView>()
        fun look(view: View) {
            if (view is android.webkit.WebView) pages += view
            if (view is android.view.ViewGroup) for (i in 0 until view.childCount) look(view.getChildAt(i))
        }
        look(screen)
        fun shown(index: Int) = org.robolectric.Shadows.shadowOf(pages[index]).lastLoadDataWithBaseURL?.data.orEmpty()
        TestSupport.await("the card") { shown(1).isNotEmpty() }
        assertTrue(shown(0), shown(0).contains(">降る</div>"))
        assertTrue(shown(1), shown(1).contains("降る<hr>明日は雨が<b>降る</b>らしい。<span class=\"furoshiki-picture\"></span>"))
        assertTrue(shown(1), shown(1).contains(".card { color: teal; }"))
        assertTrue(TestSupport.allText(screen).contains("Card scripts don't run in the preview"))
        assertTrue(pages.none { it.settings.javaScriptEnabled || it.settings.allowFileAccess || !it.settings.blockNetworkLoads })
        for (action in listOf("addNote", "storeMediaFile", "updateNoteFields", "createDeck")) assertEquals(0, server.received(action).size)
        activity.finish()
    }

    @Test
    fun ankiSetupConnectsSuggestsFieldsAndSaves() {
        val server = AnkiConnectStub().also { stub = it }
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        prefs.edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, server.url)
            .apply()

        val activity = Robolectric.buildActivity(AnkiSetupActivity::class.java).setup().get()
        TestSupport.await("connection") { text(activity).contains("Connected") }
        fun tapRow(label: String) {
            val view = TestSupport.find(root(activity), TextView::class.java) { it.text.toString() == label }
                ?: throw AssertionError("no row \"$label\" on screen:\n${text(activity)}")
            (view.parent as View).performClick()
            TestSupport.idle()
        }
        fun pickFromSheet(label: String) {
            val dialog = ShadowDialog.getLatestDialog() ?: throw AssertionError("no sheet open for \"$label\"")
            val view = TestSupport.find(dialog.window!!.decorView, TextView::class.java) { it.text.toString().equals(label, ignoreCase = true) }
                ?: throw AssertionError("no \"$label\" in sheet:\n${TestSupport.allText(dialog.window!!.decorView)}")
            var target: View = view
            while (!target.isClickable && target.parent is View) target = target.parent as View
            target.performClick()
            TestSupport.idle()
        }
        tapRow("Deck")
        pickFromSheet("日本語::Mining")
        tapRow("Note type")
        pickFromSheet("Lapis")
        TestSupport.await("fields of the note type") { text(activity).contains("Picture") }
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-anki-setup")

        // Fields come pre-filled from their names; one is edited by hand.
        val shown = text(activity)
        assertTrue(shown, shown.contains("{expression}"))
        assertTrue(shown, shown.contains("{sentence}"))
        assertTrue(shown, shown.contains("{screenshot}"))
        tapRow("Sentence")
        val editorDialog = ShadowDialog.getLatestDialog()!!
        TestSupport.find(editorDialog.window!!.decorView, EditText::class.java)!!.setText("{sentence}<br>{audio}")
        pickFromSheet("Done")

        button(activity, "Save").performClick()
        TestSupport.idle()
        val settings = ReaderSettings(context)
        assertEquals(ReaderSettings.ANKI_ANKICONNECT, settings.ankiTransport)
        assertEquals("日本語::Mining", settings.ankiDeck)
        assertEquals("Lapis", settings.ankiModel)
        assertEquals(
            mapOf("Expression" to "{expression}", "Sentence" to "{sentence}<br>{audio}", "Picture" to "{screenshot}"),
            CardBuilder.parseMapping(settings.ankiFieldMap)
        )
        // The note type's first field is what a word is recognised by in Anki later on.
        assertEquals("Expression", settings.ankiKeyField("Lapis"))
        assertEquals("it belongs to that note type alone", null, settings.ankiKeyField("Basic"))
        assertFalse("a word in another deck is not there, unless asked for", settings.ankiDuplicatesAnywhere)
        assertTrue(activity.isFinishing)
    }

    @Test
    fun ankiSetupSaysWhenAnkiDroidIsMissing() {
        val activity = Robolectric.buildActivity(AnkiSetupActivity::class.java).setup().get()
        TestSupport.await("AnkiDroid status") { text(activity).contains("AnkiDroid is not installed.") }
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-anki-no-ankidroid")
    }

    // ---- The reader's page: statistics, the supported games, a page per section ----

    private fun settingsPage(activity: ReaderSettingsActivity): PreferenceFragmentCompat {
        activity.supportFragmentManager.executePendingTransactions()
        TestSupport.idle()
        return activity.supportFragmentManager.findFragmentById(R.id.reader_fragment_container)
            as PreferenceFragmentCompat
    }

    /** Everything on a page in its order; an entry of a group follows the group's heading. */
    private fun entries(group: PreferenceGroup): List<Preference> =
        // What the page shows: a setting this app does not have is hidden.
        (0 until group.preferenceCount).map(group::getPreference).filter { it.isVisible }.flatMap {
            if (it is PreferenceGroup) listOf(it) + entries(it) else listOf(it)
        }

    private fun heading(activity: Activity) =
        TestSupport.find(root(activity), MaterialToolbar::class.java)!!.title.toString()

    @Test
    fun theReadersPageHasStatisticsAndTheGamesFirstThenAnEntryPerSection() {
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        val page = settingsPage(activity)
        TestSupport.await("what was read today") { text(activity).contains("Nothing read today") }
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-settings")
        assertEquals("Settings", heading(activity))
        assertEquals(
            listOf(
                "Statistics", "Game scripts", "Settings", "Search settings", "Popup",
                "Dictionaries", "Anki", "Touch & pointer", "Text panel", "Reading stats over the game", "Reading clock",
                "Text output"
            ) + listOfNotNull("Save sync".takeIf { org.readers.app.BuildConfig.READER_SAVE_SYNC }) + listOf("CRT filter") +
                listOfNotNull(context.getString(R.string.reader_pref_category_console).takeIf { Console.CONSOLE_PAGE }),
            entries(page.preferenceScreen).map { it.title.toString() }
        )
        val count = ReaderCatalog.games(context).size
        assertEquals(
            context.resources.getQuantityString(R.plurals.reader_games_count, count, count),
            page.findPreference<Preference>("reader_open_games")!!.summary.toString()
        )
        // No setting is on this page: each is one tap further, on its section's page.
        assertTrue(entries(page.preferenceScreen).none { it is SwitchPreferenceCompat || it is SeekBarPreference })
    }

    @Test
    fun theReadersPageSaysWhatWasReadToday() {
        val db = ReaderSession.database(context)
        val now = System.currentTimeMillis()
        db.setGameTitle(game, "Made-up Game")
        db.addActivity(
            db.createSession(game, now - 600_000), game, ReadingRules.readingDay(now),
            ReadingCounters(activeMs = 600_000, characters = 1234, uniqueCharacters = 1234, lines = 40), now
        )
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        TestSupport.await("what was read today") { text(activity).contains("Today: 1,234字 · 7,400/h · 10m") }
    }

    @Test
    fun aSectionOpensAsAPageOfItsOwnAndBackReturnsToTheFirst() {
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        val first = settingsPage(activity)
        val entry = first.findPreference<Preference>("reader_section_controller")!!
        entry.onPreferenceClickListener!!.onPreferenceClick(entry)

        val controller = settingsPage(activity)
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-settings-controller")
        assertEquals(ReaderSettingsActivity.Section.CONTROLLER, activity.openSection)
        assertEquals("Touch & pointer", heading(activity))
        // Under the test there is no controller and no second display: the pointer's rows and the
        // second display's are not shown, and Haptics is the app's Settings page's (one row).
        assertEquals(
            listOf("reader_touch_buttons", "reader_touch_play", ReaderSettings.KEY_SCREEN_TEXT_OUTLINE, ReaderSettings.KEY_VOLUME_ADVANCE,
                ReaderSettingsActivity.SectionPage.RESET_KEY),
            entries(controller.preferenceScreen).mapNotNull { it.key }
        )
        assertTrue(text(activity), text(activity).contains("Volume buttons advance text"))
        assertFalse(text(activity), text(activity).contains("Pointer button toggles"))

        activity.onBackPressedDispatcher.onBackPressed()
        settingsPage(activity)
        assertNull(activity.openSection)
        assertEquals("Settings", heading(activity))
        assertFalse("still open", activity.isFinishing)
    }

    /** Verifies that obsolete "Next line button" preference keys are removed on settings initialization. */
    @Test
    fun aGoneSettingsValueIsTakenOut() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val prefs = ReaderSettings.fresh(context)
        prefs.edit().putString("reader_advance_button", "97").putBoolean("reader_advance_button_fixed", true).commit()
        ReaderSettings(context)
        assertFalse(prefs.contains("reader_advance_button"))
        assertFalse(prefs.contains("reader_advance_button_fixed"))
    }

    /**
     * Verifies the one-time migration that re-enables "Tap to advance" if previously stored as off;
     * disabling it again afterward persists.
     */
    @Test
    fun tapToAdvanceKeptOffIsOnAgainOnce() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val prefs = ReaderSettings.fresh(context)
        prefs.edit().clear().putBoolean(ReaderSettings.KEY_TOUCH_PLAY, false).commit()
        assertTrue(ReaderSettings(context).touchPlay)
        prefs.edit().putBoolean(ReaderSettings.KEY_TOUCH_PLAY, false).commit()
        assertFalse(ReaderSettings(context).touchPlay)
    }

    /** The Popup page lists its groups; each opens as a page of its own, and back returns to the list. */
    @Test
    fun aGroupOfThePopupPageOpensAsAPageOfItsOwn() {
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        activity.open(ReaderSettingsActivity.Section.POPUP)
        val list = settingsPage(activity)
        val group = list.findPreference<Preference>("reader_group_lookups")!!
        list.preferenceManager.onNavigateToScreenListener!!.onNavigateToScreen(group as androidx.preference.PreferenceScreen)
        val page = settingsPage(activity)
        assertTrue(heading(activity), heading(activity).startsWith("Popup \u00b7 "))
        assertTrue(entries(page.preferenceScreen).any { it.key == ReaderSettings.KEY_HOVER_DELAY })
        activity.onBackPressedDispatcher.onBackPressed()
        settingsPage(activity)
        assertEquals("Popup", heading(activity))
        // A setting found in a search opens on its group.
        activity.open(ReaderSettingsActivity.Section.POPUP, ReaderSettings.KEY_POPUP_AUTOHIDE)
        assertTrue(entries(settingsPage(activity).preferenceScreen).any { it.key == ReaderSettings.KEY_POPUP_AUTOHIDE })
    }

    /** A page's reset takes back what is chosen there and leaves what was written or connected. */
    @Test
    fun aResetLeavesWhatWasWrittenOrConnected() {
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        val keys = ReaderSettingsActivity.Section.values().flatMap { section ->
            activity.open(section)
            ReaderSettingsActivity.resettable(settingsPage(activity).preferenceScreen)
        }
        assertTrue(keys.toString(), ReaderSettings.KEY_AUDIO_MAX in keys)
        for (kept in listOf(
            ReaderSettings.KEY_ANKI_DECK, ReaderSettings.KEY_ANKI_MODEL, ReaderSettings.KEY_ANKI_FIELDS, ReaderSettings.KEY_ANKICONNECT_URL,
            ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.KEY_SCAN_REPLACEMENTS, ReaderSettings.KEY_WORD_AUDIO_SOURCES,
            ReaderSettings.KEY_POPUP_CSS,
        )) assertFalse(kept, kept in keys)
    }

    /** A row that nothing uses now is greyed out, and comes back with what uses it. */
    @Test
    fun aRowWithoutAnEffectIsIdle() {
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        prefs.edit().putString(ReaderSettings.KEY_WORD_MARK, ReaderSettings.WORD_MARK_NONE).putBoolean(ReaderSettings.KEY_POPUP_FIT, true).commit()
        assertTrue(ReaderSettingsActivity.idleRows(context)[ReaderSettings.KEY_WORD_MARK_COLOUR]!!)
        assertTrue(ReaderSettingsActivity.idleRows(context)[ReaderSettings.KEY_POPUP_HEIGHT]!!)
        prefs.edit().remove(ReaderSettings.KEY_WORD_MARK).putBoolean(ReaderSettings.KEY_POPUP_FIT, false).commit()
        assertFalse(ReaderSettingsActivity.idleRows(context)[ReaderSettings.KEY_WORD_MARK_COLOUR]!!)
        assertFalse(ReaderSettingsActivity.idleRows(context)[ReaderSettings.KEY_POPUP_HEIGHT]!!)
    }

    /** The rows of [activity]'s settings page as they are on the screen, all of them laid out, with their settings. */
    private fun rows(activity: ReaderSettingsActivity): List<Pair<Preference, View>> {
        val page = settingsPage(activity)
        TestSupport.snapshot(root(activity), 1600, 8000, "screen-rows")
        val list = page.listView
        val adapter = list.adapter as androidx.preference.PreferenceGroupAdapter
        return (0 until adapter.itemCount).mapNotNull { at ->
            list.findViewHolderForAdapterPosition(at)?.let { adapter.getItem(at)!! to it.itemView }
        }
    }

    /** A switch that is changed is drawn again: nothing else on the screen has to change for it. */
    @Test
    fun aChangedSwitchIsDrawnAgain() {
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        val switch = SquareSwitch(activity)
        for (on in listOf(true, false)) {
            org.robolectric.Shadows.shadowOf(switch).clearWasInvalidated()
            switch.isChecked = on
            assertTrue("not drawn again as it became $on", org.robolectric.Shadows.shadowOf(switch).wasInvalidated())
        }
    }

    /** Every switch of every settings page: a tap on its row is kept, and the switch shows it; so does the next tap. */
    @Test
    fun everySwitchKeepsAndShowsATap() {
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        val tapped = HashSet<String>()
        for (section in ReaderSettingsActivity.Section.values()) {
            val groups = ReaderSettingsActivity.all(context).filter { it.section == section }.map { it.group }.distinct()
            for (group in groups) {
                activity.open(section, null, group)
                val keys = rows(activity).filter { (row, _) -> row is org.readers.app.reader.ui.SwitchRow && row.isEnabled }.map { it.first.key }
                for (key in keys) repeat(2) {
                    fun shown() = rows(activity).first { it.first.key == key }.let { (row, view) -> row as SwitchPreferenceCompat to view }
                    val (row, view) = shown()
                    val before = row.isChecked
                    view.performClick()
                    TestSupport.idle()
                    if (ShadowDialog.getLatestDialog()?.isShowing == true) throw AssertionError("$key asks something first")
                    val (after, now) = shown()
                    assertEquals("$key is not changed", !before, after.isChecked)
                    assertEquals("$key is not kept", !before, prefs.getBoolean(key, before))
                    assertEquals("$key does not show it", !before, TestSupport.find(now, SquareSwitch::class.java)!!.isChecked)
                    tapped += key
                }
            }
        }
        assertTrue(tapped.toString(), ReaderSettings.KEY_POPUP_FIT in tapped && tapped.size > 12)
    }

    /** On the page, a row that has no effect is faint, and is not once it has one again. */
    @Test
    fun aRowWithoutAnEffectLooksIdle() {
        PreferenceManager.getDefaultSharedPreferences(context).edit().remove(ReaderSettings.KEY_POPUP_FIT).commit()
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        activity.open(ReaderSettingsActivity.Section.POPUP)
        fun row(key: String) = rows(activity).first { it.first.key == key }.second
        assertTrue(row(ReaderSettings.KEY_POPUP_HEIGHT).alpha < .5f)
        row(ReaderSettings.KEY_POPUP_FIT).performClick()
        TestSupport.idle()
        assertEquals(1f, row(ReaderSettings.KEY_POPUP_HEIGHT).alpha)
    }

    /** Search settings finds what the pages show, and not the rows this device has no use for. */
    @Test
    fun theSearchLeavesOutWhatTheDeviceCannotUse() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val keys = ReaderSettingsActivity.all(context).map { it.key }
        assertTrue(ReaderSettings.KEY_VOLUME_ADVANCE in keys)
        // No controller, no second display under the test.
        assertFalse(ReaderSettings.KEY_CURSOR_SPEED in keys)
        assertTrue(ReaderSettings.KEY_HOVER_DELAY in keys)
        assertEquals(1, ReaderSettingsActivity.find(context, "Pointer hover delay").size)
        assertFalse(ReaderSettings.KEY_SECOND_SCREEN in keys)
        assertFalse(ReaderSettings.KEY_PANEL_DISPLAY in keys)
        assertTrue(ReaderSettings.KEY_TOUCH_BUTTONS in keys)
        assertEquals(1, ReaderSettingsActivity.find(context, "Volume buttons").size)
    }

    @Test
    fun everySettingIsOnOnePageAndNothingIsExplainedAtLength() {
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        val keys = ArrayList<String>()
        // The app's own page has settings of its own (its ConsoleTest knows them).
        val own = ArrayList<String>()
        val pages = ReaderSettingsActivity.Section.values().map { section ->
            activity.open(section)
            settingsPage(activity).also { page ->
                (if (section == ReaderSettingsActivity.Section.CONSOLE) own else keys) +=
                    entries(page.preferenceScreen).filter { it !is androidx.preference.PreferenceGroup }.mapNotNull { it.key }
            }
        } + run {
            repeat(ReaderSettingsActivity.Section.values().size) { activity.onBackPressedDispatcher.onBackPressed() }
            settingsPage(activity)
        }
        assertEquals(
            listOfNotNull(
                // Popup: Appearance, Lookups, Highlights, Definitions, Entry details, Word audio, Files
                "reader_popup_editor", ReaderSettings.KEY_POPUP_THEME, ReaderSettings.KEY_POPUP_RADIUS, ReaderSettings.KEY_POPUP_OPACITY,
                ReaderSettings.KEY_POPUP_SCALE, ReaderSettings.KEY_POPUP_FIT, ReaderSettings.KEY_POPUP_HEIGHT,
                ReaderSettings.KEY_POPUP_WIDTH, ReaderSettings.KEY_CARD_CORNER,
                ReaderSettings.KEY_SCREEN_TEXT, ReaderSettings.KEY_HOVER_DELAY, ReaderSettings.KEY_POPUP_AUTOHIDE,
                ReaderSettings.KEY_SCAN_REPLACEMENTS,
                ReaderSettings.KEY_WORD_MARK, ReaderSettings.KEY_WORD_MARK_COLOUR, ReaderSettings.KEY_POPUP_MARK_UNKNOWN,
                ReaderSettings.KEY_POPUP_GLOSSARY, ReaderSettings.KEY_POPUP_COMPACT, ReaderSettings.KEY_POPUP_FOLD,
                ReaderSettings.KEY_POPUP_RECALL, ReaderSettings.KEY_POPUP_HIDE_TAGS,
                ReaderSettings.KEY_POPUP_PITCH, ReaderSettings.KEY_POPUP_FREQUENCY, ReaderSettings.KEY_POPUP_LOOKUPS,
                ReaderSettings.KEY_POPUP_PORTRAIT,
                ReaderSettings.KEY_POPUP_AUDIO, ReaderSettings.KEY_WORD_AUDIO_LOCAL, ReaderSettings.KEY_WORD_AUDIO_SOURCES,
                ReaderSettings.KEY_POPUP_CSS, "reader_popup_import", "reader_popup_export",
                // Cards
                "reader_open_anki", ReaderSettings.KEY_CARD_AUDIO, ReaderSettings.KEY_AUDIO_VOICE_TRIM,
                ReaderSettings.KEY_CAPTURE_AUDIO, ReaderSettings.KEY_AUDIO_MAX, ReaderSettings.KEY_AUDIO_LEAD,
                "reader_often_words", ReaderSettings.KEY_CARD_CONTEXT_LINES, ReaderSettings.KEY_SCREENSHOT_CACHE,
                ReaderSettings.KEY_SCREENSHOT_WIDTH, ReaderSettings.KEY_PICTURE_FORMAT, ReaderSettings.KEY_PICTURE_CROP,
                // Controller
                ReaderSettings.KEY_TOUCH_BUTTONS, ReaderSettings.KEY_TOUCH_PLAY, ReaderSettings.KEY_SCREEN_TEXT_OUTLINE,
                ReaderSettings.KEY_VOLUME_ADVANCE,
                // (the buttons' own settings are the controller mapping screen's: ButtonMap; the
                // pointer's and the second display's only where the device has them)
                // Text panel
                ReaderSettings.KEY_PANEL_ENABLED, ReaderSettings.KEY_FURIGANA, ReaderSettings.KEY_FONT_SIZE,
                ReaderSettings.KEY_PANEL_AUTO_HIDE,
                // (the panel's display only where there is a second one)
                ReaderSettings.KEY_PANEL_POSITION, ReaderSettings.KEY_PANEL_HEIGHT,
                ReaderSettings.KEY_PANEL_OPACITY, ReaderSettings.KEY_SHOW_CHOICES, ReaderSettings.KEY_REREAD_COLOUR,
                // Statistics in game
                ReaderSettings.KEY_SESSION_HUD, ReaderSettings.KEY_STATS_STYLE,
                ReaderSettings.KEY_STATS_SCOPE, ReaderSettings.KEY_STATS_GOAL, ReaderSettings.KEY_STATS_SCALE,
                // Reading clock
                ReaderSettings.KEY_STATS_PAUSED, ReaderSettings.KEY_IDLE_SECONDS,
                // Lines to other apps (the text server is the dev line's)
                ReaderSettings.KEY_CLIPBOARD_AUTO,
            ),
            keys.filter { it != ReaderSettingsActivity.SectionPage.RESET_KEY }
        )
        assertEquals(Console.CONSOLE_PAGE, own.isNotEmpty())

        // A summary says a thing in a line or two; what needs more belongs in the guide.
        for (page in pages) {
            for (entry in entries(page.preferenceScreen)) {
                val summary = entry.summary?.toString().orEmpty()
                assertTrue("${entry.key ?: entry.title}: $summary", summary.length <= 120)
            }
        }
    }

    @Test
    fun aSettingIsFoundByItsNameAndOpenedOnItsPage() {
        val activity = Robolectric.buildActivity(ReaderSettingsActivity::class.java).setup().get()
        val found = ReaderSettingsActivity.find(activity, "furigana")
        assertEquals(listOf(ReaderSettings.KEY_FURIGANA), found.map { it.key })
        assertEquals(ReaderSettingsActivity.Section.TEXT_PANEL, found.first().section)
        assertTrue(ReaderSettingsActivity.find(activity, "  ").isEmpty())
        assertTrue(ReaderSettingsActivity.find(activity, "no such setting").isEmpty())
        // A setting behind its page's "More": the page comes whole.
        val behind = ReaderSettingsActivity.find(activity, "screenshot").first()
        assertEquals(ReaderSettingsActivity.Section.CARDS, behind.section)
        activity.open(behind.section, behind.key)
        val page = settingsPage(activity)
        assertEquals(Int.MAX_VALUE, page.preferenceScreen.initialExpandedChildrenCount)
        assertEquals(ReaderSettingsActivity.Section.CARDS, activity.openSection)
    }

    @Test
    fun aScriptFromThePublishedListIsInstalledAndRemoved() {
        // The published list, served by a stand-in: a made-up game's script the app does not have.
        val id = Console.Test.SCRIPT_GAME
        val madeUp = "-- reader: no hooks\n-- reader: title 作り話\n-- reader: reads The message window\nlocal x = 1\n"
            .toByteArray()
        val list = org.json.JSONObject().put("format", 1).put("system", "test").put(
            "scripts", org.json.JSONArray().put(
                org.json.JSONObject()
                    .put("id", id).put("title", "作り話").put("reads", "").put("version", "").put("api", 1)
                    .put("file", "$id.lua").put("size", madeUp.size).put("sha256", ScriptStore.sha256(madeUp))
            )
        )
        val served = mapOf(
            "https://example.invalid/scripts/index.json" to list.toString().toByteArray(),
            "https://example.invalid/scripts/$id.lua" to madeUp,
        )
        val fetched = ArrayList<String>()
        ReaderCatalog.forget()
        ScriptStore.indexUrl = "https://example.invalid/scripts/index.json"
        ScriptStore.fetcher = { url -> fetched.add(url); served[url] ?: throw ScriptStore.ScriptException("404 $url") }
        try {
            val activity = Robolectric.buildActivity(ReaderGamesActivity::class.java).setup().get()
            TestSupport.await("the list") { text(activity).contains("$id · Not installed") }
            val shown = text(activity)
            assertTrue(shown, shown.contains("1 game script in the published list"))

            val install = TestSupport.find(root(activity), android.widget.Button::class.java) { it.text == "Install" }!!
            install.performClick()
            TestSupport.await("installed") { text(activity).contains("Installed the game script for 作り話") && text(activity).contains("$id · Installed") }
            val file = java.io.File(context.getExternalFilesDir(null), "reader/profiles/$id.lua")
            assertTrue(file.readBytes().contentEquals(madeUp))
            assertTrue(fetched.contains("https://example.invalid/scripts/$id.lua"))
            assertTrue(ReaderCatalog.covers(context, id))

            // An installed script has a Remove button; removing it leaves the list's to install.
            TestSupport.find(root(activity), android.widget.Button::class.java) { it.text == "Remove" }!!.performClick()
            TestSupport.idle()
            confirmDialog()
            TestSupport.await("removed") { text(activity).contains("$id · Not installed") }
            assertFalse(file.exists())
        } finally {
            ScriptStore.indexUrl = ScriptStore.DEFAULT_INDEX_URL
            ScriptStore.fetcher = { throw ScriptStore.ScriptException("no network in tests") }
            java.io.File(context.getExternalFilesDir(null), "reader/profiles").deleteRecursively()
            ReaderCatalog.forget()
        }
    }

    @Test
    fun theSupportedGamesAreListedWithWhatIsReadOfThem() {
        // Seed a custom game profile in the app's external profiles directory.
        val folder = java.io.File(context.getExternalFilesDir(null), "reader/profiles").apply { mkdirs() }
        java.io.File(folder, "${Console.Test.GAME}.lua").writeText(
            "-- reader: title 作り話 (A Made-up Game)\n-- reader: reads The story's text and choices\n" +
                "-- reader: version ${Console.Test.GAME}, disc version 1.001\n"
        )
        ReaderCatalog.forget()
        // No published list here: a stand-in that has none.
        ScriptStore.fetcher = { throw ScriptStore.ScriptException("no network in tests") }
        val activity = Robolectric.buildActivity(ReaderGamesActivity::class.java).setup().get()
        TestSupport.await("the games") { text(activity).contains("作り話") }
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-games")
        val shown = text(activity)
        assertTrue(shown, shown.contains("Game scripts"))
        assertTrue(shown, shown.contains("作り話 (A Made-up Game)"))
        assertTrue(shown, shown.contains("The story's text and choices"))
        assertTrue(shown, shown.contains("${Console.Test.GAME}, disc version 1.001"))
        assertTrue(shown, shown.contains("A game without one is read by OCR"))
        ReaderCatalog.forget()
    }

    @Test
    fun backlogListsLinesOldestFirstAndLooksWordsUp() {
        installDictionary()
        val db = ReaderSession.database(context)
        val lines = listOf(
            Triple("声", "…君は旅人だ？\n道を見張れ", listOf(RubySpan(1, 1, "きみ"), RubySpan(3, 2, "たびびと"), RubySpan(8, 1, "みち"), RubySpan(10, 2, "みは"))),
            Triple("少年", "私の名前は　まだない…", emptyList()),
            Triple("", "太郎は花子と共に\n港の朝市にやってきた", emptyList())
        )
        lines.forEachIndexed { index, (speaker, body, ruby) ->
            db.insertLine(
                game,
                TextLine(0, 0, -1, "dialogue", speaker, body, ruby, "s$index", emptyMap(), 1_759_000_000_000 + index * 60_000),
                LineAccounting(ReadingRules.countCharacters(body), index == 1, true, null)
            )
        }

        val intent = Intent(context, ReaderBacklogActivity::class.java).putExtra(ReaderBacklogActivity.EXTRA_GAME, game)
        val activity = Robolectric.buildActivity(ReaderBacklogActivity::class.java, intent).setup().get()
        val list = TestSupport.find(root(activity), RecyclerView::class.java)!!
        assertTrue("the lines have the focus", list.isFocused)
        TestSupport.await("backlog rows") { list.adapter!!.itemCount == 3 }
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-backlog")
        val shown = text(activity)
        assertTrue(shown, shown.indexOf("道を見張れ") < shown.indexOf("私の名前は"))
        assertTrue(shown, shown.indexOf("私の名前は") < shown.indexOf("港の朝市"))
        assertTrue(shown, shown.contains("声 · "))

        // A tap on 見張れ in the first row opens the popup with the dictionary entry.
        val first = TestSupport.find(list, ReaderTextView::class.java) { it.text.toString().contains("見張れ") }!!
        first.onCharacterTap!!.invoke(10, android.graphics.Rect())
        TestSupport.await("popup") {
            TestSupport.find(root(activity), LookupPopupView::class.java) { it.visibility == View.VISIBLE } != null
        }
        TestSupport.snapshot(root(activity), 1920, 1080, "screen-backlog-lookup")
        val popup = TestSupport.find(root(activity), LookupPopupView::class.java)!!
        assertTrue(TestSupport.allText(popup).contains("to keep watch"))

        // A controller: the d-pad goes from word to word of the chosen line, the popup with it.
        fun press(code: Int) {
            for (action in listOf(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.ACTION_UP)) {
                activity.dispatchKeyEvent(android.view.KeyEvent(action, code))
            }
        }
        fun marked() = TestSupport.find(list, ReaderTextView::class.java) { it.markedRange != null }
            ?.let { it.text.toString().substring(it.markedRange!!) }
        assertFalse("no tint over the whole list", list.defaultFocusHighlightEnabled)
        press(android.view.KeyEvent.KEYCODE_DPAD_DOWN)
        assertEquals("another line closes the popup", View.GONE, popup.visibility)
        press(android.view.KeyEvent.KEYCODE_DPAD_UP)
        TestSupport.idle()
        press(android.view.KeyEvent.KEYCODE_DPAD_LEFT) // back from the start: the line's last word
        TestSupport.await("the last word") { popup.visibility == View.VISIBLE && marked() == "見張れ" }
        press(android.view.KeyEvent.KEYCODE_DPAD_LEFT) // を, which the dictionary does not have
        press(android.view.KeyEvent.KEYCODE_DPAD_LEFT)
        TestSupport.await("two words back") { popup.visibility == View.VISIBLE && marked() == "道" }
        press(android.view.KeyEvent.KEYCODE_DPAD_RIGHT)
        press(android.view.KeyEvent.KEYCODE_DPAD_RIGHT)
        press(android.view.KeyEvent.KEYCODE_DPAD_RIGHT) // stays at the last
        TestSupport.await("and on again") { popup.visibility == View.VISIBLE && marked() == "見張れ" }

        // Searching narrows the list; clearing the search brings everything back.
        val search = TestSupport.find(root(activity), EditText::class.java)!!
        search.setText("朝市")
        TestSupport.await("search result") { list.adapter!!.itemCount == 1 }
        search.setText("")
        TestSupport.await("full list again") { list.adapter!!.itemCount == 3 }
    }

    @Test
    fun backlogOfAGameWithNoLinesSaysSo() {
        val intent = Intent(context, ReaderBacklogActivity::class.java).putExtra(ReaderBacklogActivity.EXTRA_GAME, game)
        val activity = Robolectric.buildActivity(ReaderBacklogActivity::class.java, intent).setup().get()
        TestSupport.await("empty backlog message") {
            TestSupport.find(root(activity), TextView::class.java) {
                it.text.toString() == "No lines yet" && it.visibility == View.VISIBLE
            } != null
        }
    }

    @Test
    fun dictionariesAndAnkiSetupHandleFoldResizeWithoutRestartAndDismissDialogsOnDestroy() {
        val pm = context.packageManager
        val required = android.content.pm.ActivityInfo.CONFIG_ORIENTATION or
            android.content.pm.ActivityInfo.CONFIG_SCREEN_SIZE or
            android.content.pm.ActivityInfo.CONFIG_SMALLEST_SCREEN_SIZE or
            android.content.pm.ActivityInfo.CONFIG_SCREEN_LAYOUT
        for (cls in listOf(DictionaryManagerActivity::class.java, AnkiSetupActivity::class.java)) {
            val info = pm.getActivityInfo(android.content.ComponentName(context, cls), 0)
            assertEquals(
                "${cls.simpleName} must handle fold/split-screen configChanges without restarting",
                required,
                info.configChanges and required
            )
        }

        // DictionaryManagerActivity: open a dialog, resize via configurationChange without restart, then destroy and verify dialog dismissed.
        val dictController = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup()
        val dictActivity = dictController.get()
        TestSupport.await("dictionaries screen ready") { text(dictActivity).contains("No dictionaries yet") }
        dictActivity.offerSetup()
        TestSupport.idle()
        val dictDialog = ShadowDialog.getLatestDialog()
        assertNotNull("setup dialog should open", dictDialog)
        assertTrue(dictDialog!!.isShowing)
        val folded = android.content.res.Configuration(dictActivity.resources.configuration).apply {
            screenWidthDp = 360
            screenHeightDp = 740
            smallestScreenWidthDp = 360
            screenLayout = (screenLayout and android.content.res.Configuration.SCREENLAYOUT_SIZE_MASK.inv()) or
                android.content.res.Configuration.SCREENLAYOUT_SIZE_NORMAL
        }
        dictController.configurationChange(folded)
        assertFalse("activity must not recreate on fold resize", dictActivity.isDestroyed)
        dictController.destroy()
        assertFalse("open dialog in DictionaryManagerActivity must be dismissed in onDestroy", dictDialog.isShowing)

        // AnkiSetupActivity: open a ReaderSheet, resize via configurationChange without restart, then destroy and verify sheet dismissed.
        val ankiController = Robolectric.buildActivity(AnkiSetupActivity::class.java).setup()
        val ankiActivity = ankiController.get()
        TestSupport.await("anki setup ready") { text(ankiActivity).contains("Add cards to") }
        (button(ankiActivity, "Add cards to").parent as View).performClick()
        TestSupport.idle()
        val sheetDialog = ShadowDialog.getLatestDialog()
        assertNotNull("Anki target sheet should open", sheetDialog)
        assertTrue(sheetDialog!!.isShowing)
        ankiController.configurationChange(folded)
        assertFalse("AnkiSetupActivity must not recreate on fold resize", ankiActivity.isDestroyed)
        ankiController.destroy()
        assertFalse("open sheet in AnkiSetupActivity must be dismissed in onDestroy", sheetDialog.isShowing)
    }

    @Test
    fun dictionaryManagerImportSetupReadsOffMainThreadAndSurvivesDestroy() {
        installDictionary("SampleDict")
        val controller = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup()
        val activity = controller.get()
        TestSupport.await("dictionary row loaded") { text(activity).contains("SampleDict") }

        val setupJson = org.readers.app.reader.dict.DictionarySetup.write(
            listOf(org.readers.app.reader.dict.DictionarySetup.Installed(1L, "SampleDict", "2026-10", true, false)),
            { org.readers.app.reader.dict.DictionarySetup.Own() },
            "2026-12-05T00:00:00Z"
        )
        val uri = android.net.Uri.parse("content://test/setup.json")
        val readCalled = java.util.concurrent.atomic.AtomicBoolean(false)
        val readOnMainThread = java.util.concurrent.atomic.AtomicBoolean(false)
        val raw = setupJson.toByteArray(Charsets.UTF_8)
        val stream = object : java.io.ByteArrayInputStream(raw) {
            override fun read(b: ByteArray, off: Int, len: Int): Int {
                if (readCalled.compareAndSet(false, true)) {
                    readOnMainThread.set(Thread.currentThread() == android.os.Looper.getMainLooper().thread)
                }
                return super.read(b, off, len)
            }
        }
        org.robolectric.Shadows.shadowOf(activity.contentResolver).registerInputStream(uri, stream)

        val importSetup = DictionaryManagerActivity::class.java.getDeclaredMethod("importSetup", android.net.Uri::class.java)
        importSetup.isAccessible = true
        importSetup.invoke(activity, uri)

        TestSupport.await("setup file read") { readCalled.get() }
        assertFalse("importSetup must read its file off the main thread", readOnMainThread.get())
        val expected = context.getString(R.string.reader_dict_setup_imported_one)
        TestSupport.await("setup status updated") { text(activity).contains(expected) }
        controller.destroy()
    }
}
