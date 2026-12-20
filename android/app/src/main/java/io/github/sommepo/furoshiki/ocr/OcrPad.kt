// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.view.KeyEvent
import android.view.MotionEvent
import io.github.sommepo.furoshiki.GameNative
import kotlin.math.abs

/** The controller as it is now: the sticks and the d-pad -1 to 1, right and down positive. */
data class OcrPadInput(
    val moveX: Float = 0f, val moveY: Float = 0f,
    val sizeX: Float = 0f, val sizeY: Float = 0f,
    val padX: Int = 0, val padY: Int = 0,
)

/** Moving and sizing a text area with a controller: the desktop's, in `shared/ocr/area_pad.h`. */
interface OcrPadLogic {
    fun open()

    /** The area after [seconds] more, or null when it has not changed. */
    fun step(input: OcrPadInput, seconds: Float, aspect: Float, area: OcrArea): OcrArea?
}

object NativeOcrPad : OcrPadLogic {
    override fun open() = GameNative.areaPadOpen()

    override fun step(input: OcrPadInput, seconds: Float, aspect: Float, area: OcrArea): OcrArea? =
        GameNative.areaPadStep(
            input.moveX, input.moveY, input.sizeX, input.sizeY, input.padX, input.padY,
            seconds, aspect, area.x, area.y, area.width, area.height
        )?.let { OcrArea(it[0], it[1], it[2], it[3], area.ask) }
}

/**
 * What the controller holds while text areas are set up. Until a stick is pushed the d-pad and A
 * work the screen's keys; from then on ([adjusting]) the d-pad moves the area and A saves, and B
 * gives the keys back.
 */
class OcrPadState {
    var adjusting = false
        private set
    private var sticks = FloatArray(4)
    private var hatX = 0
    private var hatY = 0
    private val held = HashSet<Int>()

    val input: OcrPadInput
        get() {
            fun along(less: Int, more: Int, hat: Int) =
                ((if (more in held) 1 else 0) - (if (less in held) 1 else 0) + hat).coerceIn(-1, 1)
            return OcrPadInput(
                sticks[0], sticks[1], sticks[2], sticks[3],
                along(KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT, hatX),
                along(KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, hatY)
            )
        }

    /** The sticks and the d-pad of a joystick's event; true when it is the area's. */
    fun motion(event: MotionEvent): Boolean {
        sticks = floatArrayOf(
            event.getAxisValue(MotionEvent.AXIS_X), event.getAxisValue(MotionEvent.AXIS_Y),
            event.getAxisValue(MotionEvent.AXIS_Z), event.getAxisValue(MotionEvent.AXIS_RZ)
        )
        if (!adjusting && sticks.any { abs(it) > PUSHED }) adjusting = true
        hatX = if (adjusting) event.getAxisValue(MotionEvent.AXIS_HAT_X).toInt() else 0
        hatY = if (adjusting) event.getAxisValue(MotionEvent.AXIS_HAT_Y).toInt() else 0
        return adjusting
    }

    /** A d-pad key; true when it is the area's. */
    fun key(code: Int, down: Boolean): Boolean {
        if (code !in DPAD) return false
        if (!down) return held.remove(code) || adjusting
        if (!adjusting) return false
        held.add(code)
        return true
    }

    /** The screen's keys have the d-pad and A again. */
    fun leave() {
        adjusting = false
        held.clear()
        hatX = 0
        hatY = 0
    }

    private companion object {
        const val PUSHED = 0.3f
        val DPAD = setOf(KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN)
    }
}
