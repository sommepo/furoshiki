// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.view.KeyEvent
import androidx.test.core.app.ApplicationProvider
import org.json.JSONArray
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.dict.DictionaryCategories
import org.readers.app.reader.dict.DictionaryKinds
import org.readers.app.reader.dict.LookupResult
import org.readers.app.reader.dict.TermEntry
import org.readers.app.reader.ui.PopupKeys
import org.readers.app.reader.ui.PopupModel
import org.robolectric.RobolectricTestRunner

/**
 * Tests popup category classification (words, grammar, kanji, names), structured grammar
 * glossary serialization, and L1/R1 controller tab navigation.
 */
@RunWith(RobolectricTestRunner::class)
class PopupKindsTest {
    private fun term(dictionary: String, glossary: String, expression: String = "くらい", scoped: Boolean = false) = TermEntry(
        dictionaryId = 1, dictionary = dictionary, priority = 0, expression = expression, reading = "くらい",
        definitionTags = "", rules = "", score = 0, glossaryJson = glossary, sequence = 0, termTags = "",
        scoped = scoped
    )

    private fun result(entries: List<TermEntry>) =
        LookupResult(entries.first().expression, "くらい", entries.first().expression, emptyList(), entries, emptyList(), emptyList())

    @Test
    fun aDictionarysKindIsSaidByItsTitle() {
        assertEquals(DictionaryKinds.GRAMMAR, DictionaryKinds.of(term("日本語文法辞典(全集)", "[]")))
        assertEquals(DictionaryKinds.GRAMMAR, DictionaryKinds.of(term("Dictionary of Japanese Grammar", "[]")))
        assertEquals(DictionaryKinds.GRAMMAR, DictionaryKinds.of(term("Bunpro N4", "[]")))
        assertEquals(DictionaryKinds.NAME, DictionaryKinds.of(term("JMnedict", "[]")))
        assertEquals(DictionaryKinds.WORD, DictionaryKinds.of(term("JMdict", "[]")))
        assertEquals(DictionaryKinds.WORD, DictionaryKinds.of(term("大辞林", "[]")))
        // Regression cases for title-based category classification.
        assertEquals(null, DictionaryKinds.ofTitle("Kanjium Pitch Accents"))
        assertEquals(DictionaryKinds.KANJI, DictionaryKinds.ofTitle("角川新字源 改訂新版"))
        assertEquals(DictionaryKinds.KANJI, DictionaryKinds.ofTitle("旺文社漢字典 第四版"))
        assertEquals(DictionaryKinds.GRAMMAR, DictionaryKinds.ofTitle("[画像付き] 絵でわかる日本語"))
        assertEquals(DictionaryKinds.GRAMMAR, DictionaryKinds.ofTitle("毎日のんびり日本語教師"))
        // Single characters in kanji dictionaries classify as kanji; multi-character compounds classify as words.
        assertEquals(DictionaryKinds.KANJI, DictionaryKinds.of(term("漢字辞典", "[]", expression = "位")))
        assertEquals(DictionaryKinds.WORD, DictionaryKinds.of(term("漢字辞典", "[]", expression = "位置")))
        // Scoped per-game names dictionaries always classify as names regardless of title.
        assertEquals(DictionaryKinds.NAME, DictionaryKinds.of(term("名前 · Danganronpa V3", "[]", scoped = true)))
    }

    /** The cases of shared/testdata/dictionary_titles.json. */
    @Test
    fun aTitleSaysTheKindAndTheCategory() {
        val cases = TestData.read("dictionary_titles").getJSONArray("titles")
        for (i in 0 until cases.length()) {
            val case = cases.getJSONArray(i)
            val title = case.getString(0)
            assertEquals(title, case.getString(1).ifEmpty { null }, DictionaryKinds.ofTitle(title))
            assertEquals(title, case.getString(2).ifEmpty { null }, DictionaryCategories.ofTitle(title))
        }
    }

    @Test
    fun theUsersKindWins() {
        val chosen = DictionaryKinds.parse(DictionaryKinds.with(emptyMap(), "大辞林", DictionaryKinds.GRAMMAR))
        assertEquals(DictionaryKinds.GRAMMAR, DictionaryKinds.of(term("大辞林", "[]"), chosen))
        val back = DictionaryKinds.parse(DictionaryKinds.with(chosen, "大辞林", null))
        assertNull(back["大辞林"])
        assertTrue(DictionaryKinds.parse("""{"JMdict":"nonsense"}""").isEmpty())
        assertTrue(DictionaryKinds.parse("not json").isEmpty())
    }

    @Test
    fun eachSenseSaysItsKindAndGrammarKeepsItsLayout() {
        val structured = """[{"type":"structured-content","content":[{"tag":"div","data":{"content":"formation"},"content":"Number + くらい"}]}]"""
        val senses = PopupModel.senses(
            result(listOf(term("JMdict", """["approximately","about"]"""), term("Bunpro", structured)))
        )
        assertEquals(2, senses.length())
        val word = senses.getJSONObject(0)
        assertEquals("word", word.getString("kind"))
        // Word glossaries also include content for full-layout rendering.
        assertEquals("approximately", word.getJSONArray("content").getString(0))
        val grammar = senses.getJSONObject(1)
        assertEquals("grammar", grammar.getString("kind"))
        assertEquals("Bunpro", grammar.getString("heading"))
        // Structured grammar glossaries are passed through verbatim for client-side DOM rendering.
        val content = grammar.getJSONArray("content")
        assertEquals(JSONArray(structured).toString(), content.toString())
    }

    @Test
    fun aNameIsNamesAndKindsGoIntoTheEntry() {
        val entry = PopupModel.entry(
            result(listOf(term("名前 · Game", """["牧瀬 紅莉栖"]""", scoped = true), term("JMdict", """["Chris"]"""))), null
        )
        val senses = entry.getJSONArray("senses")
        assertEquals("name", senses.getJSONObject(0).getString("kind"))
        assertEquals("word", senses.getJSONObject(1).getString("kind"))
        // Explicit dictionary category overrides apply to popup entries.
        val chosen = mapOf("JMdict" to DictionaryKinds.GRAMMAR)
        val again = PopupModel.entry(result(listOf(term("JMdict", """["Chris"]"""))), null, chosen)
        assertEquals("grammar", again.getJSONArray("senses").getJSONObject(0).getString("kind"))
    }

    @Test
    fun konIsIndependentOfTheShelfUntilMatchThemeIsChosen() {
        val settings = ReaderSettings(ApplicationProvider.getApplicationContext())
        settings.preferences.edit().clear().commit()
        settings.preferences.edit().putString(ReaderSettings.KEY_SHELF_THEME, "paper").commit()
        assertEquals("kon", settings.popupTheme)
        assertEquals(80, settings.popupOpacity)
        assertEquals(12, settings.popupRadius)
        assertEquals("white", settings.wordMarkColour)
        settings.preferences.edit().putString(ReaderSettings.KEY_WORD_MARK_COLOUR, "blue")
            .putString(ReaderSettings.KEY_POPUP_THEME, "auto")
            .putString(ReaderSettings.KEY_POPUP_RADIUS, "0")
            .putString(ReaderSettings.KEY_POPUP_OPACITY, "90")
            .putInt(ReaderSettings.KEY_HOVER_DELAY, 450).commit()
        assertEquals("blue", settings.wordMarkColour)
        assertEquals(0, settings.popupRadius)
        assertEquals(90, settings.popupOpacity)
        assertEquals(450, settings.hoverDelayMs)
        for ((shelf, popup) in listOf("kon" to "kon", "solarized" to "solarized-dark", "paper" to "paper", "mono" to "kumihan")) {
            settings.preferences.edit().putString(ReaderSettings.KEY_SHELF_THEME, shelf).commit()
            assertEquals(popup, settings.popupTheme)
        }
        settings.preferences.edit().putString(ReaderSettings.KEY_POPUP_THEME, "auto").commit()
        assertEquals("kumihan", settings.popupTheme)
        settings.preferences.edit().putString(ReaderSettings.KEY_POPUP_THEME, "glass").commit()
        assertEquals("glass", settings.popupTheme)
        settings.preferences.edit().putString(ReaderSettings.KEY_POPUP_THEME, "console").commit()
        assertEquals("console", settings.popupTheme)
    }

    @Test
    fun everyPopupThemeCanBeChosen() {
        val context = ApplicationProvider.getApplicationContext<android.content.Context>()
        val files = context.assets.list("reader/popup/themes")!!.map { it.removeSuffix(".css") }.toSet()
        // "auto" follows the shelf and "console" the running game; neither has a file.
        assertEquals(files, ReaderSettings.POPUP_THEMES.toSet() - setOf("auto", "console"))
    }

    @Test
    fun aLookTheAppNoLongerHasIsTheClosestOfTodays() {
        val context = ApplicationProvider.getApplicationContext<android.content.Context>()
        val before = ReaderSettings(context).preferences
        before.edit().clear().putString(ReaderSettings.KEY_POPUP_THEME, "inaba")
            .putString(ReaderSettings.KEY_STATS_STYLE, "kon-neo").commit()
        val settings = ReaderSettings(context)
        assertEquals("kumihan", settings.popupTheme)
        assertEquals("kumihan", settings.preferences.getString(ReaderSettings.KEY_POPUP_THEME, null))
        assertEquals("kon", settings.statsStyle)
        for (old in listOf("kon-neo", "inaba", "obsidian", "bunko", "notebook", "ki")) {
            assertFalse(old in ReaderSettings.POPUP_THEMES)
            assertTrue(settings.themeOf(old) in ReaderSettings.POPUP_THEMES)
        }
        org.readers.app.reader.ui.PopupStyle.import(org.json.JSONObject("""{"kind":"reader-popup-style","format":1,"theme":"notebook"}"""), settings.preferences)
        assertEquals("paper", settings.popupTheme)
        // The popup drawn without a web page is never chosen: a saved one opens as Kon.
        settings.preferences.edit().putString(ReaderSettings.KEY_POPUP_THEME, "classic").commit()
        assertEquals("kon", ReaderSettings(context).popupTheme)
        // A published build has no FF7 look: one from another build opens as Kon.
        assertEquals(if ("ff7" in ReaderSettings.POPUP_THEMES) "ff7" else "kon", ReaderSettings.currentPopupTheme("ff7"))
        org.readers.app.reader.ui.PopupStyle.import(org.json.JSONObject("""{"kind":"reader-popup-style","format":1,"theme":"classic"}"""), settings.preferences)
        assertEquals("kon", settings.popupTheme)
        val offered = context.resources.getStringArray(org.readers.app.R.array.reader_popup_theme_values)
        assertFalse("classic" in offered)
    }

    @Test
    fun withNoPopupOpenTheShouldersAreNotThePopups() {
        assertFalse(PopupKeys.isOpen)
        assertFalse(PopupKeys.onKey(KeyEvent.KEYCODE_BUTTON_L1, true))
        assertFalse(PopupKeys.onKey(KeyEvent.KEYCODE_BUTTON_R1, true))
    }

    @Test
    fun theInputIsAControllerOrAFinger() {
        PopupKeys.inputFrom(pad = true)
        assertTrue(PopupKeys.padInUse)
        PopupKeys.inputFrom(pad = false)
        assertFalse(PopupKeys.padInUse)
    }
}
