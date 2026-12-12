// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.view.KeyEvent
import androidx.preference.PreferenceManager
import androidx.test.core.app.ApplicationProvider
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.cursor.ReadMode
import org.readers.app.reader.screen.Area
import org.readers.app.reader.screen.WordWalk
import org.robolectric.RobolectricTestRunner

@RunWith(RobolectricTestRunner::class)
class ReadModeTest {
    private val context = ApplicationProvider.getApplicationContext<android.content.Context>()
    private val preferences get() = PreferenceManager.getDefaultSharedPreferences(context)

    private val armedBefore = ReadMode.armed
    private val choicesBefore = ReadMode.choicesUp

    @Before
    fun setUp() {
        preferences.edit().clear().commit()
        ReaderSettings.console = null
        ReadMode.stop()
        ReadMode.configure(KeyEvent.KEYCODE_BUTTON_SELECT, showMark = true, showHints = true)
        ReadMode.armed = { true }
        ReadMode.choicesUp = { false }
        ReadMode.onMenuChord = {}
        ReadMode.onGuideChord = { false }
    }

    @After
    fun tearDown() {
        ReadMode.stop()
        ReadMode.armed = armedBefore
        ReadMode.choicesUp = choicesBefore
        ReadMode.onMenuChord = {}
        ReadMode.onGuideChord = { false }
        ReaderSettings.console = null
    }

    @Test
    fun wordWalkSplitsLandsStepsAndResizes() {
        val text = "今日は、いい天気！"
        val lengths = mapOf(0 to 2, 2 to 1, 4 to 2, 6 to 2)
        val spans = WordWalk.words(text, { lengths[it] ?: 0 })
        assertEquals(
            listOf(WordWalk.Span(0, 1), WordWalk.Span(2, 2), WordWalk.Span(4, 5), WordWalk.Span(6, 7)),
            spans,
        )

        val words = listOf(
            WordWalk.Word(0, spans[0], Area(0f, 0f, 40f, 20f), unknown = false),
            WordWalk.Word(0, spans[1], Area(42f, 0f, 60f, 20f), unknown = false),
            WordWalk.Word(0, spans[2], Area(0f, 30f, 40f, 50f), unknown = true),
            WordWalk.Word(0, spans[3], Area(42f, 30f, 82f, 50f), unknown = false),
        )
        // A new word: not in Anki, and not passed over as common (rank 1 to the limit).
        assertTrue(WordWalk.isNew(true, null, 1000))
        assertFalse(WordWalk.isNew(false, null, 1000))
        assertFalse(WordWalk.isNew(true, 1, 1000))
        assertFalse(WordWalk.isNew(true, 1000, 1000))
        assertTrue(WordWalk.isNew(true, 1001, 1000))
        assertTrue(WordWalk.isNew(true, 1, 0))
        assertFalse(WordWalk.isNew(false, 5000, 0))
        assertTrue(WordWalk.isNew(true, 0, 1000))
        // Lands on first unknown word.
        assertEquals(2, WordWalk.landing(words))
        // Step right/left and move up/down between rows.
        assertEquals(3, WordWalk.move(words, 2, WordWalk.Way.RIGHT, vertical = false))
        assertEquals(1, WordWalk.move(words, 2, WordWalk.Way.LEFT, vertical = false))
        assertEquals(0, WordWalk.move(words, 2, WordWalk.Way.UP, vertical = false))
        assertEquals(2, WordWalk.move(words, 0, WordWalk.Way.DOWN, vertical = false))
        // Unknown stepping.
        assertEquals(2, WordWalk.stepUnknown(words, 0, 1))
        assertEquals(2, WordWalk.stepUnknown(words, 3, -1))
        // Resize longer and shorter.
        assertEquals(WordWalk.Span(0, 2), WordWalk.resized(text, spans[0], 1, 16))
        assertEquals(WordWalk.Span(0, 0), WordWalk.resized(text, spans[0], -1, 16))
        assertEquals(WordWalk.Span(0, 0), WordWalk.resized(text, WordWalk.Span(0, 0), -1, 16))
    }

    @Test
    fun selectTapTogglesAndSelectStartOpensMenu() {
        var menuOpened = false
        ReadMode.onMenuChord = { menuOpened = true }

        // Solo Select tap toggles on release.
        assertTrue(ReadMode.onKey(KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BUTTON_SELECT), inGame = true))
        assertFalse("Select toggles on release, not press", ReadMode.active)
        assertTrue(ReadMode.onKey(KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BUTTON_SELECT), inGame = true))
        assertTrue(ReadMode.active)
        assertFalse(menuOpened)

        // Select + Start fires menu chord without toggling reading mode.
        assertTrue(ReadMode.onKey(KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BUTTON_SELECT), inGame = true))
        assertTrue(ReadMode.onKey(KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BUTTON_START), inGame = true))
        assertTrue(menuOpened)
        assertTrue(ReadMode.onKey(KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BUTTON_START), inGame = true))
        assertTrue(ReadMode.onKey(KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BUTTON_SELECT), inGame = true))
        assertTrue("Reading mode stayed active after Select+Start", ReadMode.active)

        // South button is NOT consumed so dialogue can advance.
        assertFalse(ReadMode.onKey(KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BUTTON_A), inGame = true))

        // D-pad IS consumed while reading.
        val seen = ArrayList<ReadMode.Key>()
        val host = object : ReadMode.Host {
            override fun onReadModeChanged() {}
            override fun onReadKey(key: ReadMode.Key): Boolean { seen.add(key); return true }
            override fun onReadScroll(dy: Int) {}
            override fun hasReadableText(): Boolean = true
        }
        ReadMode.attach(host)
        try {
            assertTrue(ReadMode.onKey(KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_DPAD_RIGHT), inGame = true))
            assertEquals(listOf(ReadMode.Key.RIGHT), seen)
            assertTrue(ReadMode.onKey(KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_DPAD_RIGHT), inGame = true))
        } finally {
            ReadMode.detach(host)
        }
    }

    @Test
    fun readButtonLivesInButtonMapBesidePointerWithSelectDefault() {
        val values = HashMap<String, Any?>()
        assertEquals(
            ButtonMap.Binding(KeyEvent.KEYCODE_BUTTON_SELECT, true),
            ButtonMap.binding(values, ButtonMap.READ, null),
        )
        assertTrue(ButtonMap.assign(values, ButtonMap.READ, KeyEvent.KEYCODE_BUTTON_THUMBL, null))
        assertEquals(KeyEvent.KEYCODE_BUTTON_THUMBL, ButtonMap.setting(values, ReaderSettings.KEY_READ_BUTTON, null))
        ButtonMap.clear(values, ButtonMap.READ, null)
        assertEquals(-1, ButtonMap.setting(values, ReaderSettings.KEY_READ_BUTTON, null))
    }
}
