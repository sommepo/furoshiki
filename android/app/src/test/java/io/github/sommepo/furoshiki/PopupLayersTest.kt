// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import io.github.sommepo.furoshiki.ocr.OcrLine
import io.github.sommepo.furoshiki.ocr.OcrRead
import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.dict.LookupResult
import io.github.sommepo.furoshiki.reader.ui.PopupStyle
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** The popup editor's settings for all consoles, a console and a game ([PopupLayers]), and its words ([PopupWords]). */
@RunWith(RobolectricTestRunner::class)
class PopupLayersTest {
    private val context = ApplicationProvider.getApplicationContext<Context>()
    private lateinit var layers: PopupLayers

    @Before
    fun open() {
        layers = PopupLayers.of(context)
    }

    @After
    fun forget() {
        ReaderSettings.popupLayer = null
        PopupStyle.designs = null
    }

    private fun css(console: String = "", game: String = "") =
        layers.style(console, game).let { PopupLayers.css(context, it, layers.custom(it, console, game)) }

    @Test
    fun aConsoleAndAGameHaveTheirOwn() {
        assertEquals("kon", layers.style("ps2", "SLPM65550"))
        assertTrue(layers.setStyle("paper", "", ""))
        assertTrue(layers.setStyle("glass", "ps2", ""))
        assertTrue(layers.setScale(130, "ps2", "SLPM65550"))
        assertTrue(layers.setOpacity(55, "", ""))
        assertEquals(listOf("paper", "glass", "glass", "paper"),
            listOf(layers.style(), layers.style("ps2"), layers.style("ps2", "SLPM65550"), layers.style("psp")))
        assertEquals(listOf(100, 130, 100), listOf(layers.scale("ps2"), layers.scale("ps2", "SLPM65550"), layers.scale()))
        assertEquals(55, layers.opacity("ps2", "SLPM65550"))
        // The reader's own settings are all consoles'.
        assertEquals("paper", ReaderSettings(context).popupTheme)
        assertEquals("ps2" to "SLPM65550", layers.target("ps2", "SLPM65550"))
        assertEquals("ps2" to "", layers.target("ps2", "SLPM00000"))
        assertEquals("" to "", layers.target("psp", "ULJM05887"))
        assertTrue(layers.clear("ps2", ""))
        assertFalse(layers.hasOwn("ps2", ""))
        assertEquals("paper", layers.style("ps2"))
    }

    @Test
    fun aGamesPopupIsDrawnWithItsOwn() {
        layers.setStyle("glass", "ps2", "")
        layers.setCustom(PopupLayers.FONT, "dot", "ps2", "")
        layers.setOpacity(40, "ps2", "SLPM65550")
        val settings = ReaderSettings(context)
        PopupLayers.load(context, "ps2", "SLPM65550")
        assertEquals("glass", settings.popupTheme)
        assertEquals(40, settings.popupOpacity)
        assertTrue(settings.popupCss.contains("fonts/DotGothic16-Regular.ttf") && settings.popupCss.contains("font-family: \"DotGothic16\""))
        PopupLayers.load(context, "psp", "ULJM05887")
        assertEquals("kon", settings.popupTheme)
        assertEquals("", settings.popupCss)
    }

    @Test
    fun eachStyleKeepsItsChanges() {
        assertEquals("", css())
        layers.setCustom(PopupLayers.GROUND, "#fbf8f1", "", "")
        assertTrue(css().contains("--ground: #fbf8f1 !important"))
        // Kon's cream would not show on it.
        assertTrue(css().contains("--text: #1c2026 !important"))
        assertEquals(css(), css("ps2", "SLPM65550"))
        layers.setStyle("paper", "", "")
        assertEquals("", css())
        layers.setStyle("kon", "", "")
        assertTrue(css().contains("--ground: #fbf8f1"))
    }

    @Test
    fun textThatABackgroundHidesGoesBack() {
        layers.setCustom(PopupLayers.GROUND, "#08080a", "", "")
        layers.setCustom(PopupLayers.TEXT, "#f2c97a", "", "")
        assertTrue(css().contains("--text: #f2c97a"))
        layers.setCustom(PopupLayers.GROUND, "#ffffff", "", "")
        assertFalse(layers.custom("kon").has(PopupLayers.TEXT))
    }

    @Test
    fun aConsolesChangesAreMadeFromAllConsolesAndStay() {
        layers.setCustom(PopupLayers.GROUND, "#ffffff", "", "")
        layers.setCustom(PopupLayers.FONT, "dot", "ps2", "")
        assertTrue(css("ps2").contains("DotGothic16") && css("ps2").contains("--ground: #ffffff"))
        assertFalse(css().contains("DotGothic16"))
        layers.setStyle("paper", "", "")
        assertEquals("kon", layers.style("ps2"))
        // Reset there: the style as it is, though all consoles have changes to it.
        layers.reset("ps2", "")
        assertEquals("", css("ps2"))
        assertTrue(layers.hasOwn("ps2", ""))
        layers.clear("ps2", "")
        assertEquals("paper", layers.style("ps2"))
        layers.setStyle("kon", "", "")
        layers.reset("", "")
        assertEquals("", Places.playSettings(context).raw(PopupLayers.CUSTOM))
    }

    @Test
    fun whatIsOfferedCanBeRead() {
        val offered = PopupLayers.offered(context, "kon", JSONObject().put(PopupLayers.GROUND, "#ffffff"))
        val names = { list: String -> offered.getJSONArray(list).let { all -> List(all.length()) { all.getJSONObject(it).getString("name") } } }
        assertEquals("Default", names("grounds").first())
        assertEquals(12, names("grounds").size)
        assertTrue("Navy" in names("texts") && "White" !in names("texts") && "Amber" !in names("texts"))
        assertEquals(listOf("Default", "Gothic", "Mincho", "Rounded", "Zen Kaku", "DotGothic16"), names("fonts"))
        assertEquals("", offered.getJSONArray("texts").getJSONObject(0).getString("colour"))
        assertEquals("#1c2026", offered.getJSONArray("texts").getJSONObject(0).getString("shown"))
    }

    @Test
    fun aStyleFileHasTheChanges() {
        PopupStyle.designs = PopupLayers.files(context)
        val preferences = ReaderSettings(context).preferences
        preferences.edit().putString(ReaderSettings.KEY_POPUP_CSS, ".popup { border-width: 2px; }").commit()
        layers.setCustom(PopupLayers.GROUND, "#fbf8f1", "", "")
        val file = PopupStyle.export(ReaderSettings(context))
        assertEquals("#fbf8f1", file.getJSONObject("design").getJSONObject("values").getString("custom.ground"))
        assertTrue(file.getString("css").contains("border-width: 2px") && file.getString("css").contains("--ground: #fbf8f1"))
        layers.reset("", "")
        preferences.edit().remove(ReaderSettings.KEY_POPUP_CSS).commit()
        assertNull(PopupStyle.import(file, preferences))
        assertEquals("#fbf8f1", PopupLayers.of(context).custom("kon").getString(PopupLayers.GROUND))
        assertEquals(".popup { border-width: 2px; }", ReaderSettings(context).preferences.getString(ReaderSettings.KEY_POPUP_CSS, ""))
        // The desktop's: colours with their alpha, its stylesheet beside the design.
        val made = NativeLogic.popupCustomCss(PopupLayers.sheet(context, "paper"), "mincho", "#101a3a", "", "")
        val desktop = JSONObject().put("format", 1).put("kind", "reader-popup-style").put("theme", "paper").put("css", made)
            .put("design", JSONObject().put("base", "paper").put("values", JSONObject().put("custom.ground", "#ff101a3a").put("custom.font", "mincho")))
        assertNull(PopupStyle.import(desktop, preferences))
        val taken = PopupLayers.of(context).custom("paper")
        assertEquals("#101a3a" to "mincho", taken.getString(PopupLayers.GROUND) to taken.getString(PopupLayers.FONT))
        assertEquals("", preferences.getString(ReaderSettings.KEY_POPUP_CSS, ""))
    }

    @Test
    fun wordsAreFoundAlongTheLines() {
        fun line(text: String, top: Float) = OcrLine(text, List(text.length) { floatArrayOf(0.1f + it * 0.05f, top, 0.05f, 0.06f) })
        val known = listOf("ある", "昔話", "は")
        val read = OcrRead(listOf(line("ある、", 0.1f), line("「昔話は", 0.8f), OcrLine("昔話", null)))
        val words = PopupWords.words(read) { text ->
            known.filter { text.startsWith(it) }.map { LookupResult(it, it, it, emptyList(), emptyList(), emptyList(), emptyList()) }
        }
        assertEquals(known, words.map { it.results[0].matchedText })
        assertEquals(listOf(0.15f, 0.8f, 0.1f, 0.06f), words[1].box.map { Math.round(it * 100) / 100f })
        // In the text box, a word of kanji.
        assertEquals(1, PopupWords.best(words))
        assertEquals(-1, PopupWords.best(emptyList()))
    }
}
