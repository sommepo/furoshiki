// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.app.Activity
import android.graphics.Bitmap
import android.graphics.Rect
import android.os.SystemClock
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import io.github.sommepo.furoshiki.reader.TestSupport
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
import org.robolectric.shadows.ShadowChoreographer
import org.robolectric.shadows.ShadowDialog
import org.robolectric.shadows.ShadowLooper
import java.time.Duration
import java.util.concurrent.TimeUnit

/** Setting text areas up with a controller; how the area moves is `shared/ocr`'s own test. */
@RunWith(RobolectricTestRunner::class)
@Config(qualifiers = "w1280dp-h800dp-land-xhdpi")
class OcrSetupPadTest {
    /** The area goes where [to] says while the stick or d-pad is held; keeps what it was asked. */
    private class Logic : OcrPadLogic {
        val seen = ArrayList<OcrPadInput>()
        override fun open() = Unit
        override fun step(input: OcrPadInput, seconds: Float, aspect: Float, area: OcrArea): OcrArea? {
            seen.add(input)
            return if (input == OcrPadInput()) null else MOVED.copy(ask = area.ask)
        }
    }

    private val logic = Logic()
    private var saved: OcrGame? = null
    private var closed = false
    private lateinit var setup: OcrSetup

    @Before
    fun setUp() {
        TestSupport.installApplication()
        TestSupport.resetStores()
        // Frames come with the clock: the pointer asks for another at each one.
        ShadowChoreographer.setPaused(true)
        ShadowChoreographer.setFrameDelay(Duration.ofMillis(15))
    }

    private fun open(start: OcrGame = OcrGame(), scripted: Boolean = false) {
        val activity = Robolectric.buildActivity(Activity::class.java).setup().get()
        setup = OcrSetup(
            activity, Bitmap.createBitmap(640, 360, Bitmap.Config.ARGB_8888), Rect(0, 0, 640, 360), start,
            read = { throw IllegalStateException("not read here") }, onSave = { saved = it }, onClosed = { closed = true },
            scripted = scripted, padLogic = logic,
        )
        setup.show()
        TestSupport.idle()
    }

    private fun stick(x: Float, y: Float = 0f) {
        val now = SystemClock.uptimeMillis()
        val event = MotionEvent.obtain(
            now, now, MotionEvent.ACTION_MOVE, 1, arrayOf(MotionEvent.PointerProperties().apply { id = 0 }),
            arrayOf(MotionEvent.PointerCoords().apply { setAxisValue(MotionEvent.AXIS_X, x); setAxisValue(MotionEvent.AXIS_Y, y) }),
            0, 0, 1f, 1f, 7, 0, InputDevice.SOURCE_JOYSTICK, 0
        )
        setup.sendMotion(event)
        frames()
    }

    private fun key(code: Int, down: Boolean): Boolean {
        val now = SystemClock.uptimeMillis()
        return setup.sendKey(KeyEvent(now, now, if (down) KeyEvent.ACTION_DOWN else KeyEvent.ACTION_UP, code, 0, 0, 7, 0, 0, InputDevice.SOURCE_GAMEPAD))
            .also { frames() }
    }

    private fun frames() = ShadowLooper.idleMainLooper(40, TimeUnit.MILLISECONDS)

    private fun press(code: Int) {
        key(code, true)
        key(code, false)
    }

    @Test
    fun theStickMovesTheBoxThatIsThereAndASaves() {
        open()
        stick(1f)
        stick(0f)
        press(KeyEvent.KEYCODE_BUTTON_A)
        val game = saved
        assertNotNull(game)
        assertEquals(listOf(MOVED), game!!.areas)
        assertTrue(game.on)
        assertTrue(closed)
    }

    @Test
    fun besideAScriptTheBoxIsReadOnRequest() {
        open(scripted = true)
        stick(1f)
        key(KeyEvent.KEYCODE_DPAD_UP, true)
        assertTrue(logic.seen.any { it.padY == -1 })
        key(KeyEvent.KEYCODE_DPAD_UP, false)
        press(KeyEvent.KEYCODE_BUTTON_START)
        assertEquals(listOf(MOVED.copy(ask = true)), saved!!.areas)
    }

    @Test
    fun buttonsAddSwitchAndRemoveAreas() {
        val first = OcrArea(.1f, .7f, .8f, .2f)
        open(OcrGame(on = true, areas = listOf(first)))
        press(KeyEvent.KEYCODE_BUTTON_X) // another
        press(KeyEvent.KEYCODE_BUTTON_Y) // read on request
        press(KeyEvent.KEYCODE_BUTTON_X)
        press(KeyEvent.KEYCODE_BUTTON_SELECT) // the third taken away again
        press(KeyEvent.KEYCODE_BUTTON_START)
        val areas = saved!!.areas
        assertEquals(2, areas.size)
        assertEquals(first, areas[0])
        assertTrue(areas[1].ask)
    }

    @Test
    fun bGivesTheKeysBackBeforeItLeaves() {
        open()
        stick(1f)
        stick(0f)
        press(KeyEvent.KEYCODE_BUTTON_B)
        assertNotNull(ShadowDialog.getLatestDialog())
        assertFalse(closed)
        // The keys along the foot have the d-pad and A again.
        val steps = logic.seen.size
        press(KeyEvent.KEYCODE_DPAD_RIGHT)
        press(KeyEvent.KEYCODE_BUTTON_A)
        assertEquals(steps, logic.seen.size)
        assertNull(saved)
    }

    private companion object {
        val MOVED = OcrArea(.2f, .3f, .4f, .25f)
    }
}
