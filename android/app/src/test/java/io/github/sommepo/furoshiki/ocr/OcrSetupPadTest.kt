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
@org.robolectric.annotation.GraphicsMode(org.robolectric.annotation.GraphicsMode.Mode.NATIVE)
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
    private val asked = java.util.Collections.synchronizedList(ArrayList<List<OcrArea>>())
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

    private fun open(start: OcrGame = OcrGame(), scripted: Boolean = false, layout: OcrLayout = OcrLayout(640, 360, Rect(0, 0, 640, 360))) {
        val activity = Robolectric.buildActivity(Activity::class.java).setup().get()
        setup = OcrSetup(
            activity, Bitmap.createBitmap(640, 360, Bitmap.Config.ARGB_8888), layout, start,
            read = { asked.add(it); "読んだ" }, onSave = { saved = it }, onClosed = { closed = true },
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

    /** The dialog's page, laid out over the whole screen as a device has it. */
    private fun page(): android.view.View {
        val root = ShadowDialog.getLatestDialog().findViewById<android.view.ViewGroup>(android.R.id.content).getChildAt(0)
        val metrics = root.resources.displayMetrics
        fun exactly(size: Int) = android.view.View.MeasureSpec.makeMeasureSpec(size, android.view.View.MeasureSpec.EXACTLY)
        root.measure(exactly(metrics.widthPixels), exactly(metrics.heightPixels))
        root.layout(0, 0, metrics.widthPixels, metrics.heightPixels)
        return root
    }

    private fun board(): android.view.View {
        fun find(view: android.view.View): android.view.View? {
            if (view.javaClass.simpleName == "Board") return view
            val group = view as? android.view.ViewGroup ?: return null
            return (0 until group.childCount).firstNotNullOfOrNull { find(group.getChildAt(it)) }
        }
        return find(page())!!
    }

    private fun drag(fromX: Float, fromY: Float, toX: Float, toY: Float) {
        val now = SystemClock.uptimeMillis()
        val view = board()
        fun send(action: Int, x: Float, y: Float) = view.dispatchTouchEvent(MotionEvent.obtain(now, now, action, x * view.width, y * view.height, 0))
        send(MotionEvent.ACTION_DOWN, fromX, fromY)
        send(MotionEvent.ACTION_MOVE, toX, toY)
        send(MotionEvent.ACTION_UP, toX, toY)
        ShadowLooper.idleMainLooper(400, TimeUnit.MILLISECONDS)
        Thread.sleep(100)
        ShadowLooper.idleMainLooper()
    }

    private fun picture(name: String) {
        val dir = System.getenv("READER_PREVIEW_DIR") ?: return
        val root = page()
        val bitmap = Bitmap.createBitmap(root.width, root.height, Bitmap.Config.ARGB_8888)
        root.draw(android.graphics.Canvas(bitmap))
        java.io.File(dir).mkdirs()
        java.io.File(dir, "$name.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    @Test
    fun aBoxDrawnByAFingerIsReadAsItIsLetGo() {
        open()
        asked.clear()
        drag(.2f, .7f, .8f, .9f)
        assertEquals(1, asked.size)
        val box = asked[0].single()
        assertTrue(box.width in .4f..<.8f && box.height < .3f)
    }

    /** An area taken away, or another added, by a button while a finger is on it. */
    @Test
    fun anAreaChangedUnderAFingerIsLeftAlone() {
        open(OcrGame(on = true, areas = listOf(OcrArea(.1f, .7f, .8f, .2f))))
        val now = SystemClock.uptimeMillis()
        val view = board()
        fun send(action: Int, x: Float, y: Float) = view.dispatchTouchEvent(MotionEvent.obtain(now, now, action, x * view.width, y * view.height, 0))
        for (change in listOf(KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_X)) {
            send(MotionEvent.ACTION_DOWN, .5f, .8f)
            send(MotionEvent.ACTION_MOVE, .5f, .7f)
            press(change)
            send(MotionEvent.ACTION_MOVE, .5f, .5f)
            send(MotionEvent.ACTION_UP, .5f, .5f)
        }
        press(KeyEvent.KEYCODE_BUTTON_START)
        // The one a finger began to draw, and the new one where it was put.
        assertEquals(2, saved!!.areas.size)
        assertEquals(.06f, saved!!.areas[1].y, .001f)
    }

    @Test
    fun aTapDrawsNothingAndKeepsTheLowerThird() {
        open()
        asked.clear()
        drag(.5f, .8f, .5f, .8f)
        assertEquals(listOf(listOf(OcrArea.LOWER_THIRD)), asked.toList())
    }

    /** The whole picture can be drawn on: no key lies over it, on a phone held either way. */
    @Test
    @Config(qualifiers = "w851dp-h393dp-land-440dpi")
    fun onALowScreenTheKeysAreBesideThePicture() {
        open()
        val root = page()
        assertEquals(root.height, board().height)
        assertTrue(board().width in root.width / 2 until root.width)
        picture("ocr-setup-side")
    }

    @Test
    @Config(qualifiers = "w393dp-h851dp-port-440dpi")
    fun onAnUprightPhoneTheKeysAreUnderThePicture() {
        open()
        val root = page()
        assertEquals(root.width, board().width)
        assertTrue(board().height in root.height / 3 until root.height)
        picture("ocr-setup-upright")
    }

    /** A console with two screens: a box belongs to the screen it is drawn on. */
    @Test
    fun aBoxOnTheLowerScreenIsKeptForIt() {
        open(layout = OcrLayout(640, 360, Rect(0, 0, 300, 360), Rect(340, 0, 640, 360)))
        drag(.7f, .6f, .9f, .8f)
        picture("ocr-setup-two")
        press(KeyEvent.KEYCODE_BUTTON_START)
        val box = saved!!.areas.single()
        assertEquals(1, box.screen)
        assertTrue(box.right <= 1f && box.x > .1f)
    }

    private companion object {
        val MOVED = OcrArea(.2f, .3f, .4f, .25f)
    }
}
