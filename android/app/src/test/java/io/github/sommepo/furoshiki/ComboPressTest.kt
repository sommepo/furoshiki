// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.os.Looper
import android.view.KeyEvent
import android.view.View
import android.widget.FrameLayout
import io.github.sommepo.furoshiki.reader.ButtonMap
import io.github.sommepo.furoshiki.reader.Console
import io.github.sommepo.furoshiki.reader.ReaderSession
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.TestSupport
import io.github.sommepo.furoshiki.reader.cursor.ReadMode
import io.github.sommepo.furoshiki.reader.ui.LookupLayer
import io.github.sommepo.furoshiki.reader.ui.LookupPopupView
import io.github.sommepo.furoshiki.reader.ui.PopupKeys
import java.time.Duration
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf

/**
 * A button of a combo, pressed by itself in Lookup mode: real key events through [GameActivity],
 * and what the game gets of them. The core is a list of the buttons it was given.
 */
@RunWith(RobolectricTestRunner::class)
class ComboPressTest {
    private lateinit var activity: GameActivity
    private val sent = ArrayList<Long>()
    private val armedBefore = ReadMode.armed
    private val choicesBefore = ReadMode.choicesUp
    private val consoleBefore = Console.KEY
    private var popup: View? = null

    @Before
    fun setUp() {
        Console.use("ps2")
        ReaderSettings.console = null
        // Its window is shown but onCreate is not run, which would start a core.
        activity = Robolectric.buildActivity(GameActivity::class.java).visible().get()
        TestSupport.idle()
        activity.padTo = { bits, _, _, _, _, _, _ -> if (sent.lastOrNull() != bits) sent.add(bits) }
        runningGame("made-up")
        ReadMode.configure(KeyEvent.KEYCODE_BUTTON_SELECT)
        ReadMode.armed = { true }
        ReadMode.choicesUp = { false }
    }

    @After
    fun tearDown() {
        popup?.visibility = View.GONE // else it is the open popup of the tests after this
        ReadMode.stop()
        ReadMode.configure(KeyEvent.KEYCODE_BUTTON_SELECT)
        ReadMode.armed = armedBefore
        ReadMode.choicesUp = choicesBefore
        runningGame("")
        Console.use(consoleBefore)
    }

    private fun runningGame(key: String) {
        ReaderSession::class.java.getDeclaredField("titleId").apply {
            isAccessible = true
            set(null, key)
        }
    }

    private fun lookupModeWithCombo(combo: String, action: String = "reader_next_choice") {
        val preferences = ReaderSettings.fresh(activity)
        assertTrue(ButtonMap.setCombo(preferences, action, combo, null))
        activity.loadPad()
        ReadMode.start()
        assertTrue(ReadMode.active)
        sent.clear()
    }

    private fun key(action: Int, code: Int) = activity.dispatchKeyEvent(KeyEvent(action, code))
    private fun down(code: Int) = key(KeyEvent.ACTION_DOWN, code)
    private fun up(code: Int) = key(KeyEvent.ACTION_UP, code)
    private fun pass(ms: Long) = shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(ms))
    private fun bit(place: String) = 1L shl Console.padBit(ButtonMap.PAD_PLACES.indexOf(place))

    private fun tapped(code: Int): List<Long> {
        down(code)
        pass(30)
        up(code)
        pass(300)
        return sent.toList()
    }

    @Test
    fun aShortPressTheReaderHasNoUseForIsTheGames() {
        lookupModeWithCombo("l3+r3")
        assertEquals(listOf(bit("l3"), 0L), tapped(KeyEvent.KEYCODE_BUTTON_THUMBL))
    }

    @Test
    fun aShortPressOfAIsTheGamesWithNoPopupOpen() {
        lookupModeWithCombo("select+south")
        assertEquals(listOf(bit("south"), 0L), tapped(KeyEvent.KEYCODE_BUTTON_A))
    }

    @Test
    fun aHeldPressIsTheGamesUntilLetGo() {
        lookupModeWithCombo("l3+r3")
        down(KeyEvent.KEYCODE_BUTTON_THUMBL)
        pass(60)
        assertEquals("held back while the combo can still come", emptyList<Long>(), sent)
        pass(200)
        assertEquals(listOf(bit("l3")), sent)
        up(KeyEvent.KEYCODE_BUTTON_THUMBL)
        assertEquals(listOf(bit("l3"), 0L), sent)
    }

    @Test
    fun theDpadMovesInAChoiceOnScreen() {
        lookupModeWithCombo("select+up")
        ReadMode.choicesUp = { true }
        assertEquals(listOf(bit("up"), 0L), tapped(KeyEvent.KEYCODE_DPAD_UP))
    }

    @Test
    fun aPressTheReaderTakesStaysFromTheGame() {
        lookupModeWithCombo("select+up")
        assertEquals(emptyList<Long>(), tapped(KeyEvent.KEYCODE_DPAD_UP).filter { it != 0L })
        down(KeyEvent.KEYCODE_DPAD_UP)
        pass(200)
        up(KeyEvent.KEYCODE_DPAD_UP)
        assertEquals(emptyList<Long>(), sent.filter { it != 0L })
    }

    @Test
    fun aButtonWithAShortcutDoesItAndTheGameHearsNothing() {
        lookupModeWithCombo("l3+r3")
        ButtonMap.assign(ReaderSettings.fresh(activity), "reader_close_popup", KeyEvent.KEYCODE_BUTTON_THUMBL, null)
        assertEquals(emptyList<Long>(), tapped(KeyEvent.KEYCODE_BUTTON_THUMBL).filter { it != 0L })
    }

    @Test
    fun theComboStillRunsAndNeitherButtonIsTheGames() {
        lookupModeWithCombo("l3+r3", ButtonMap.READ)
        down(KeyEvent.KEYCODE_BUTTON_THUMBL)
        pass(30)
        down(KeyEvent.KEYCODE_BUTTON_THUMBR)
        assertFalse("the combo ended Lookup mode", ReadMode.active)
        pass(200)
        up(KeyEvent.KEYCODE_BUTTON_THUMBL)
        up(KeyEvent.KEYCODE_BUTTON_THUMBR)
        pass(200)
        assertEquals(emptyList<Long>(), sent.filter { it != 0L })
    }

    @Test
    fun aClosesAnOpenPopupAndOnlyTheNextPressIsTheGames() {
        lookupModeWithCombo("select+south")
        val layer = LookupLayer(activity) {}
        val popup = TestSupport.find(FrameLayout(activity).apply { addView(layer) }, LookupPopupView::class.java)!!
        this.popup = popup
        for (heldFor in listOf(30L, 200L)) {
            sent.clear()
            popup.visibility = View.VISIBLE
            assertTrue(PopupKeys.isOpen)
            down(KeyEvent.KEYCODE_BUTTON_A)
            pass(heldFor)
            up(KeyEvent.KEYCODE_BUTTON_A)
            pass(300)
            assertFalse("closed by a press of $heldFor ms", PopupKeys.isOpen)
            assertEquals(emptyList<Long>(), sent.filter { it != 0L })
        }
        sent.clear()
        assertEquals(listOf(bit("south"), 0L), tapped(KeyEvent.KEYCODE_BUTTON_A))
    }
}
