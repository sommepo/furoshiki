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
    fun wordWalkLandsStepsAndResizes() {
        val text = "今日は、いい天気！"
        val spans = listOf(WordWalk.Span(0, 1), WordWalk.Span(2, 2), WordWalk.Span(4, 5), WordWalk.Span(6, 7))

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
        // Begun a character later and earlier.
        assertEquals(WordWalk.Span(1, 1), WordWalk.startMoved(text, WordWalk.Span(0, 1), 1, 16))
        assertEquals(WordWalk.Span(0, 1), WordWalk.startMoved(text, WordWalk.Span(1, 1), -1, 16))
        assertEquals(WordWalk.Span(0, 0), WordWalk.startMoved(text, WordWalk.Span(0, 0), 1, 16))
    }

    @Test
    fun dpadPassesOverCommonWords() {
        // The d-pad's own threshold: a word ranked 1 to the limit is common, in Anki or not.
        assertTrue(WordWalk.isCommon(1, 500))
        assertTrue(WordWalk.isCommon(500, 500))
        assertFalse(WordWalk.isCommon(501, 500))
        assertFalse(WordWalk.isCommon(null, 500))
        assertFalse(WordWalk.isCommon(1, 0))
        assertFalse(WordWalk.isCommon(0, 500))
        assertEquals(250, ReaderSettings(context).readStepSkipRank) // the default
        preferences.edit().putString(ReaderSettings.KEY_READ_STEP_SKIP_RANK, "0").commit()
        assertEquals(0, ReaderSettings(context).readStepSkipRank) // 0 is allowed: off

        // Two rows: [w0][w1][w2] above [w3][w4][w5]; w1, w2 and w4 are common.
        fun row(y: Float, x: Float, width: Float = 20f) = Area(x, y, x + width, y + 20f)
        val base = listOf(
            WordWalk.Word(0, WordWalk.Span(0, 0), row(0f, 0f)),
            WordWalk.Word(0, WordWalk.Span(1, 1), row(0f, 22f), common = true),
            WordWalk.Word(0, WordWalk.Span(2, 2), row(0f, 44f), common = true),
            WordWalk.Word(0, WordWalk.Span(3, 3), row(30f, 0f)),
            WordWalk.Word(0, WordWalk.Span(4, 4), row(30f, 22f), common = true),
            WordWalk.Word(0, WordWalk.Span(5, 5), row(30f, 44f)),
        )
        // Left and right pass over the common words, also over the row's end.
        assertEquals(3, WordWalk.move(base, 0, WordWalk.Way.RIGHT, vertical = false))
        assertEquals(5, WordWalk.move(base, 3, WordWalk.Way.RIGHT, vertical = false))
        assertEquals(3, WordWalk.move(base, 5, WordWalk.Way.LEFT, vertical = false))
        // Up and down: the nearest word of that row that is not common, else the nearest.
        assertEquals(3, WordWalk.move(base, 1, WordWalk.Way.DOWN, vertical = false))
        assertEquals(0, WordWalk.move(base, 4, WordWalk.Way.UP, vertical = false))
        // Landing with no new word: the first that is not common.
        assertEquals(0, WordWalk.landing(base))
        assertEquals(3, WordWalk.landing(base.mapIndexed { i, w -> if (i == 0) w.copy(common = true) else w }))
        // A new word still comes first, common or not.
        assertEquals(2, WordWalk.landing(base.mapIndexed { i, w -> if (i == 2) w.copy(unknown = true) else w }))
        // Every word that way common: the next word all the same, so the d-pad never sticks.
        val allCommon = base.map { it.copy(common = true) }
        assertEquals(1, WordWalk.move(allCommon, 0, WordWalk.Way.RIGHT, vertical = false))
        assertEquals(4, WordWalk.move(allCommon, 1, WordWalk.Way.DOWN, vertical = false))
        assertEquals(0, WordWalk.landing(allCommon))
        assertEquals(5, WordWalk.move(allCommon, 5, WordWalk.Way.RIGHT, vertical = false))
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

        // With no popup open, south is not consumed, so dialogue can advance.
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
            assertTrue("the controller is the text's", ReadMode.hasController)

            // The left stick: once a push, and only after it has been in the middle.
            seen.clear()
            fun left(x: Float, y: Float) {
                val at = android.view.MotionEvent.PointerCoords().apply {
                    setAxisValue(android.view.MotionEvent.AXIS_X, x)
                    setAxisValue(android.view.MotionEvent.AXIS_Y, y)
                }
                val pointer = android.view.MotionEvent.PointerProperties().apply { id = 0 }
                val event = android.view.MotionEvent.obtain(0, 0, android.view.MotionEvent.ACTION_MOVE, 1, arrayOf(pointer), arrayOf(at),
                    0, 0, 1f, 1f, 0, 0, android.view.InputDevice.SOURCE_JOYSTICK, 0)
                ReadMode.onMotion(event, inGame = true)
                event.recycle()
            }
            left(-1f, 0f)
            assertEquals("held since before", emptyList<ReadMode.Key>(), seen)
            for ((x, y) in listOf(0f to 0f, -1f to 0f, -0.9f to 0.2f, 0f to 0f, 1f to 0f, 0f to 0f, 0f to 1f, 0f to 0f, 0f to -1f)) left(x, y)
            assertEquals(listOf(ReadMode.Key.START_BEFORE, ReadMode.Key.START_AFTER, ReadMode.Key.ENTRY_NEXT, ReadMode.Key.ENTRY_PREV), seen)
        } finally {
            ReadMode.detach(host)
        }
    }

    private class Heard(val said: ArrayList<ReadMode.Key> = ArrayList()) : ReadMode.Host {
        var changes = 0
        override fun onReadModeChanged() { changes++ }
        override fun onReadKey(key: ReadMode.Key): Boolean { said.add(key); return true }
        override fun onReadScroll(dy: Int) {}
        override fun hasReadableText(): Boolean = true
    }

    private fun trigger(axis: Int, value: Float, time: Long) {
        val at = android.view.MotionEvent.PointerCoords().apply { setAxisValue(axis, value) }
        val pointer = android.view.MotionEvent.PointerProperties().apply { id = 0 }
        val event = android.view.MotionEvent.obtain(time, time, android.view.MotionEvent.ACTION_MOVE, 1, arrayOf(pointer), arrayOf(at),
            0, 0, 1f, 1f, 0, 0, android.view.InputDevice.SOURCE_JOYSTICK, 0)
        ReadMode.onMotion(event, inGame = true)
        event.recycle()
    }

    private fun button(code: Int, down: Boolean, time: Long): Boolean =
        ReadMode.onKey(KeyEvent(time, time, if (down) KeyEvent.ACTION_DOWN else KeyEvent.ACTION_UP, code, 0), inGame = true)

    /** A trigger that is an axis and a button both: pressed half way or to the end, it is one press. */
    @Test
    fun aFullTriggerPressIsOneStep() {
        val gas = android.view.MotionEvent.AXIS_GAS
        val r2 = KeyEvent.KEYCODE_BUTTON_R2
        val host = Heard()
        ReadMode.attach(host)
        try {
            ReadMode.start()
            fun steps(): Int = host.said.count { it == ReadMode.Key.TAB_NEXT }.also { host.said.clear() }
            // Half way: the axis alone.
            trigger(gas, 0.7f, 1000)
            trigger(gas, 0f, 1100)
            assertEquals(1, steps())
            // To the end: the axis, the button on top of it, and both let go.
            trigger(gas, 0.7f, 2000)
            assertTrue(button(r2, true, 2040))
            trigger(gas, 1f, 2050)
            assertTrue(button(r2, false, 2100))
            trigger(gas, 0f, 2120)
            assertEquals(1, steps())
            // The button before the axis, whose movements come a frame late.
            assertTrue(button(r2, true, 3000))
            trigger(gas, 1f, 3010)
            assertTrue(button(r2, false, 3100))
            trigger(gas, 0f, 3110)
            assertEquals(1, steps())
            // A button of a combo comes late, here after the trigger was let go.
            trigger(gas, 1f, 4000)
            trigger(gas, 0f, 4040)
            assertTrue(button(r2, true, 4020))
            assertTrue(button(r2, false, 4050))
            assertEquals(1, steps())
            // Half a press takes nothing from the next, whole one.
            trigger(gas, 0.7f, 5000)
            trigger(gas, 0f, 5100)
            assertTrue(button(r2, true, 6000))
            trigger(gas, 1f, 6010)
            assertTrue(button(r2, false, 6100))
            trigger(gas, 0f, 6110)
            assertEquals(2, steps())
            // A controller whose trigger is a button only.
            for (at in listOf(7000L, 7200L)) {
                assertTrue(button(r2, true, at))
                assertTrue(button(r2, false, at + 60))
            }
            assertEquals(2, steps())
        } finally {
            ReadMode.detach(host)
        }
    }

    /** Lookup mode's own button may be a trigger: a full press turns it on, and the next one off. */
    @Test
    fun aFullTriggerPressTogglesOnce() {
        val brake = android.view.MotionEvent.AXIS_BRAKE
        val l2 = KeyEvent.KEYCODE_BUTTON_L2
        ReadMode.configure(l2)
        fun press(at: Long) {
            trigger(brake, 0.8f, at)
            assertTrue("the game does not get the button", button(l2, true, at + 30))
            assertTrue(button(l2, false, at + 90))
            trigger(brake, 0f, at + 100)
        }
        press(1000)
        assertTrue(ReadMode.active)
        press(2000)
        assertFalse(ReadMode.active)
    }

    /** With the line on a second display chosen, that has the controller and the game's text does not. */
    @Test
    fun theLineBelowTakesTheKeysFromTheGamesText() {
        val game = Heard()
        val line = Heard()
        ReadMode.attach(game)
        try {
            ReadMode.start()
            fun right() {
                button(KeyEvent.KEYCODE_DPAD_RIGHT, true, 1000)
                button(KeyEvent.KEYCODE_DPAD_RIGHT, false, 1010)
            }
            right()
            assertTrue(ReadMode.reads(game))
            ReadMode.below(line, true)
            assertTrue("both hear of it", game.changes > 1 && line.changes == 1)
            assertFalse(ReadMode.reads(game))
            assertTrue(ReadMode.reads(line))
            right()
            assertEquals(1, game.said.size)
            assertEquals(1, line.said.size)
            // The line was put away: the game's text again.
            ReadMode.below(line, false)
            assertEquals("the line lets go of its word", 2, line.changes)
            right()
            assertEquals(2, game.said.size)
            assertEquals(1, line.said.size)
        } finally {
            ReadMode.below(line, false)
            ReadMode.detach(game)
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
