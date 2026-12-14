// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Activity
import android.content.Context
import android.view.View
import android.widget.TextView
import androidx.test.core.app.ApplicationProvider
import io.github.sommepo.furoshiki.reader.ScriptStore
import io.github.sommepo.furoshiki.reader.TestSupport
import io.github.sommepo.furoshiki.reader.dict.DictionaryImporter
import io.github.sommepo.furoshiki.reader.dict.DictionaryStore
import io.github.sommepo.furoshiki.reader.ui.DictionaryManagerActivity
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.junit.After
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
 * Dictionaries and Game scripts on a phone held upright: grouped, folding sections, marking and
 * the foot. PNGs of each state are written when READER_PREVIEW_DIR is set.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(qualifiers = "w411dp-h891dp-port-420dpi")
class PhoneListScreensTest {
    private val context: Context get() = ApplicationProvider.getApplicationContext()
    private val width = 1079
    private val height = 2339
    private val fetcher = ScriptStore.fetcher

    @Before
    fun setUp() {
        TestSupport.installApplication()
        TestSupport.resetStores()
    }

    @After
    fun tearDown() {
        ScriptStore.fetcher = fetcher
        TestSupport.resetStores()
    }

    private fun root(activity: Activity): View = activity.findViewById(android.R.id.content)
    private fun text(activity: Activity) = TestSupport.allText(root(activity))

    private fun zip(title: String, files: Map<String, String>): File {
        val zip = File(context.cacheDir, "$title.zip")
        ZipOutputStream(zip.outputStream()).use { out ->
            out.putNextEntry(ZipEntry("index.json"))
            out.write("""{"title":"$title","revision":"2026-10","format":3}""".toByteArray())
            out.closeEntry()
            for ((name, body) in files) {
                out.putNextEntry(ZipEntry(name))
                out.write(body.toByteArray())
                out.closeEntry()
            }
        }
        return zip
    }

    private fun install(title: String, files: Map<String, String>) {
        DictionaryImporter(DictionaryStore.get(context).database).import(zip(title, files))
    }

    private val terms = mapOf("term_bank_1.json" to """[["読む","よむ","","",0,["to read"],1,""],["本","ほん","","",0,["book"],2,""]]""")

    @Test
    fun dictionariesAreGroupedByThePopupsTabs() {
        for (title in listOf("Jitendex", "明鏡国語辞典 第三版", "大辞林 第四版", "新明解国語辞典 第八版")) install(title, terms)
        install("日本語文法辞典", terms)
        install("KANJIDIC", terms + ("kanji_bank_1.json" to """[["読","ドク","よ.む","",["read"],{}]]"""))
        install("JMnedict", terms)
        install("JPDB Frequency", mapOf("term_meta_bank_1.json" to """[["読む","freq",120],["本","freq",40]]"""))
        val activity = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup().get()
        TestSupport.await("list") { text(activity).contains("Jitendex") }
        val all = text(activity)
        for (heading in listOf("Words", "Grammar", "Kanji", "Names", "Frequency and pitch")) assertTrue(all, all.contains(heading))
        assertTrue(all, all.contains("4 of 4 on"))
        // Names is folded at first: its heading shows, its rows do not.
        assertTrue(all, !all.contains("JMnedict"))
        TestSupport.snapshot(root(activity), width, height, "phone-dictionaries")

        // Marking: from a row's sheet (as a long press does); the foot and the header change.
        TestSupport.find(root(activity), TextView::class.java) { it.text.toString() == "大辞林 第四版" }!!.let {
            var row: View = it
            while (!row.isClickable && row.parent is View) row = row.parent as View
            row.performClick()
        }
        TestSupport.idle()
        val sheet = ShadowDialog.getLatestDialog()!!
        TestSupport.snapshot(sheet.window!!.decorView, width, height, "phone-dictionaries-sheet")
        TestSupport.find(sheet.window!!.decorView, TextView::class.java) { it.text.toString() == "Select" }!!.performClick()
        TestSupport.idle()
        TestSupport.await("selected") { text(activity).contains("1 selected") }
        assertTrue(text(activity), text(activity).contains("Move…"))
        TestSupport.snapshot(root(activity), width, height, "phone-dictionaries-marked")

        // Move…: the line over the list says where they will land.
        TestSupport.find(root(activity), android.widget.Button::class.java) { it.text == "Move…" }!!.performClick()
        TestSupport.idle()
        TestSupport.snapshot(root(activity), width, height, "phone-dictionaries-moving")
        assertTrue(text(activity), text(activity).contains("Moving 1"))
        // The line's label: after the row above it, or before the first row of a section.
        assertTrue(text(activity), Regex("(?m)^(After|Before) ").containsMatchIn(text(activity)))
    }

    @Test
    fun gameScriptsPutTheLibraryFirstAndFoldTheRest() {
        ScriptStore.fetcher = { """{"format":1,"scripts":[]}""".toByteArray() }
        Places.gamesFile(context, "psp").writeText(
            """[{"id":"ULJM05732","title":"シュタインズ・ゲート","path":"/sdcard/Games/PSP/sg.iso"},
                {"id":"NPJH50505","title":"428 〜封鎖された渋谷で〜","path":"/sdcard/Games/PSP/428.iso"}]"""
        )
        val activity = Robolectric.buildActivity(GameScriptsActivity::class.java).setup().get()
        TestSupport.await("library") { text(activity).contains("Your games") }
        TestSupport.idle()
        val all = text(activity)
        assertTrue(all, all.contains("シュタインズ・ゲート"))
        assertTrue(all, Regex("Set up \\d+ games?").containsMatchIn(all))
        assertTrue(all, Regex("Your games").findAll(all).count() == 1)
        // Other consoles' games are folded at first: their rows do not show until opened.
        assertTrue(all, all.contains("PSP"))
        TestSupport.snapshot(root(activity), width, height, "phone-game-scripts")
    }
}
