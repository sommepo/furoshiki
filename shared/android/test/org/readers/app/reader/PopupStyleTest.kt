// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import androidx.preference.PreferenceManager
import androidx.test.core.app.ApplicationProvider
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.dict.LookupResult
import org.readers.app.reader.ui.LookupPopupView
import org.readers.app.reader.ui.PopupModel
import org.readers.app.reader.ui.PopupStyle
import org.robolectric.RobolectricTestRunner

/** Tests popup style JSON import/export compatibility with the desktop format (home/src/popup_style.h). */
@RunWith(RobolectricTestRunner::class)
class PopupStyleTest {
    private val context = ApplicationProvider.getApplicationContext<Context>()
    private val preferences = PreferenceManager.getDefaultSharedPreferences(context)

    @Test
    fun aStyleGoesOutAndComesBackIn() {
        // Sample desktop-exported popup style JSON.
        val furoshiki = JSONObject(
            """{"format":1,"kind":"reader-popup-style","theme":"yomitan-dark","markUnknown":false,
               "lookups":"where","css":".popup { border-radius: 9px; }"}"""
        )
        assertNull(PopupStyle.import(furoshiki, preferences))
        val settings = ReaderSettings(context)
        assertEquals("yomitan-dark", settings.popupTheme)
        assertFalse(settings.popupMarkUnknown)
        assertEquals("where", settings.popupLookups)
        assertEquals(".popup { border-radius: 9px; }", settings.popupCss)
        val out = PopupStyle.export(settings)
        assertEquals("reader-popup-style", out.getString("kind"))
        assertEquals(furoshiki.getString("css"), out.getString("css"))
        assertEquals(false, out.getBoolean("markUnknown"))
        // Invalid documents are rejected; unknown theme names preserve the existing theme.
        assertNotNull(PopupStyle.import(JSONObject("""{"theme":"paper"}"""), preferences))
        assertNull(PopupStyle.import(JSONObject("""{"format":1,"kind":"reader-popup-style","theme":"neon"}"""), preferences))
        assertEquals("yomitan-dark", settings.popupTheme)
    }

    /** The definitions come after the words, and the entries are made again: Anki's answers stay. */
    @Test
    fun whatAnkiSaidStaysWhenTheDefinitionsComeIn() {
        val words = listOf("今日", "今").map {
            LookupResult(expression = it, reading = "", matchedText = it, reasons = emptyList(), entries = emptyList(),
                frequencies = emptyList(), pitches = emptyList())
        }
        val popup = LookupPopupView(android.view.ContextThemeWrapper(context, androidx.appcompat.R.style.Theme_AppCompat))
        popup.theme = "classic"
        popup.showResults(words)
        popup.setAnkiStates(listOf(
            LookupPopupView.StateUpdate(words[0], state = LookupPopupView.CardState.IN_DECK, unknown = false),
            LookupPopupView.StateUpdate(words[1], state = LookupPopupView.CardState.ADD, unknown = true)))
        popup.fillIn()
        assertEquals(LookupPopupView.CardState.IN_DECK, popup.cardState(words[0]))
        assertEquals(LookupPopupView.CardState.ADD, popup.cardState(words[1]))
        assertFalse(popup.isUnknown(words[0]))
        assertTrue(popup.isUnknown(words[1]))
    }

    /** Verifies that visual appearance settings (opacity, corner radius, compact count, etc.) round-trip in style JSON. */
    @Test
    fun theLooksSettingsTravelWithTheStyle() {
        val settings = ReaderSettings(context)
        // Verify default popup and pointer settings before any overrides are applied.
        assertEquals(80, settings.popupOpacity)
        // Pointer defaults: free cursor over text, keep position across lines, close popup on cursor exit.
        assertFalse(settings.cursorFrame)
        assertFalse(settings.cursorHome)
        assertTrue(settings.popupHideOnCursorExit)
        assertEquals(12, settings.popupRadius) // Rounded corners (default preset)
        assertEquals("small", settings.popupPortrait)
        val style = JSONObject(
            """{"format":1,"kind":"reader-popup-style","theme":"glass","css":"",
               "look":{"opacity":70,"radius":24,"compact":2,"hideTags":true,"portrait":"large"}}"""
        )
        assertNull(PopupStyle.import(style, preferences))
        assertEquals("glass", settings.popupTheme)
        assertEquals(70, settings.popupOpacity)
        assertEquals(24, settings.popupRadius)
        assertEquals(2, settings.popupCompact)
        assertTrue(settings.popupHideTags)
        assertEquals("large", settings.popupPortrait)
        val look = PopupStyle.export(settings).getJSONObject("look")
        assertEquals(70, look.getInt("opacity"))
        assertEquals("large", look.getString("portrait"))
        // Out-of-range numeric values are clamped; unrecognized portrait values are ignored.
        assertNull(PopupStyle.import(JSONObject(
            """{"format":1,"kind":"reader-popup-style","look":{"opacity":7,"radius":90,"portrait":"huge"}}"""), preferences))
        assertEquals(20, settings.popupOpacity)
        assertEquals(28, settings.popupRadius)
        assertEquals("large", settings.popupPortrait)
        // Older style files omitting the "look" object leave existing appearance settings unchanged.
        assertNull(PopupStyle.import(JSONObject("""{"format":1,"kind":"reader-popup-style","theme":"paper"}"""), preferences))
        assertEquals(2, settings.popupCompact)
    }
}
