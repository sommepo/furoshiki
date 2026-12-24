// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.steam

import io.github.sommepo.furoshiki.reader.NativeLogic

/**
 * Valve's Steam Controller (2026) without Steam: one state report at a time goes in, what it amounts
 * to goes out to a [Sink]. The reports are read by the desktop's decoder
 * (shared/reader/desktop/steam_bridge.h): the right pad moves the pointer as a trackball does,
 * pressed it is a click; the left one is a wheel, pressed the other button.
 */
class SteamPad(var tuning: Tuning = Tuning()) {
    /** In the order of the decoder's buttons, then the reader's own: the four grips and the "..." button. */
    enum class Button {
        A, B, X, Y, BACK, GUIDE, START, LEFT_STICK, RIGHT_STICK, LEFT_SHOULDER, RIGHT_SHOULDER,
        DPAD_UP, DPAD_DOWN, DPAD_LEFT, DPAD_RIGHT,
        GRIP1, GRIP2, GRIP3, GRIP4, DOTS,
    }

    /** Sticks from -32768 to 32767 (right and down positive), triggers from 0 to 32767. */
    enum class Axis { LEFT_X, LEFT_Y, RIGHT_X, RIGHT_Y, LEFT_TRIGGER, RIGHT_TRIGGER }

    interface Sink {
        fun button(button: Button, down: Boolean)
        fun axis(axis: Axis, value: Int)
        /** The right pad touched or let go (the pointer's to show). */
        fun pointerTouch(touching: Boolean) {}
        /** The pointer moves by whole pixels of [Tuning.swipePixels]' scale (right and down positive). */
        fun pointerMove(dx: Int, dy: Int)
        /** A pad pressed down: the right one is the left button ([left] true). */
        fun pointerClick(left: Boolean, down: Boolean)
        /** The wheel: 120 a notch, up positive. */
        fun wheel(amount: Int) {}
        /** Everything one report said has been said (a moment to send the sticks at once). */
        fun reportDone() {}
    }

    /** How the pads feel (the decoder's Tuning, whose defaults these are). */
    data class Tuning(
        val swipePixels: Double = USUAL[0],
        val acceleration: Double = USUAL[1],
        val smoothing: Double = USUAL[2],
        val scrollNotches: Double = USUAL[3],
        val trackball: Boolean = USUAL[4] != 0.0,
        val friction: Double = USUAL[5],
        val haptics: Boolean = USUAL[6] != 0.0,
        val tickPixels: Double = USUAL[7],
        val tickMicros: Int = USUAL[8].toInt(),
        val clickMicros: Int = USUAL[9].toInt(),
    ) {
        internal fun numbers() = doubleArrayOf(
            swipePixels, acceleration, smoothing, scrollNotches, if (trackball) 1.0 else 0.0, friction,
            if (haptics) 1.0 else 0.0, tickPixels, tickMicros.toDouble(), clickMicros.toDouble(),
        )
    }

    /** A tick for one pad's motor: [side] 0 the right pad, 1 the left. */
    data class Pulse(val side: Int, val micros: Int)

    /** The decoder's memory of this controller between two reports. */
    private val state = NativeLogic.steamPad()
    private val events = IntArray(EVENTS * 3)
    private val pulses = ArrayDeque<Pulse>()

    /** A tick the last reports asked for, or null. */
    fun takePulse(): Pulse? = pulses.removeFirstOrNull()

    /** One report: false for anything but a whole state report. */
    fun report(data: ByteArray, size: Int = data.size, sink: Sink): Boolean {
        val count = NativeLogic.steamReport(state, data, size, tuning.numbers(), events)
        if (count < 0) return false
        say(count, sink)
        return true
    }

    /** The controller is gone: everything is let go. */
    fun release(sink: Sink) {
        pulses.clear()
        say(NativeLogic.steamRelease(state, events), sink)
    }

    /** Hands on what the decoder wrote: a kind and two numbers for each event (logic_jni.cpp). */
    private fun say(count: Int, sink: Sink) {
        for (at in 0 until count) {
            val a = events[3 * at + 1]
            val b = events[3 * at + 2]
            when (events[3 * at]) {
                0 -> sink.button(BUTTONS[a], b != 0)
                1 -> sink.axis(AXES[a], b)
                2 -> sink.pointerTouch(b != 0)
                3 -> sink.pointerMove(a, b)
                4 -> sink.pointerClick(left = a == 0, down = b != 0)
                5 -> sink.wheel(b)
                6 -> pulses.addLast(Pulse(a, b))
            }
        }
        sink.reportDone()
    }

    companion object {
        /** More than one report can say: every button, stick, click and tick. */
        private const val EVENTS = 48
        private val USUAL = NativeLogic.steamTuning()
        private val BUTTONS = Button.entries
        private val AXES = Axis.entries

        /** The report with the controller's state. */
        const val STATE_REPORT = 0x42
        /** A puck's report that a controller has gone (its second byte 1). */
        const val WIRELESS_REPORT = 0x79
        /** The output report that makes a pad tick ([hapticMessage]). */
        const val HAPTIC_REPORT = 0x81

        fun isSteamController(vendor: Int, product: Int): Boolean = NativeLogic.steamController(vendor, product)

        /**
         * The feature report that switches the controller's own keyboard and mouse ("lizard mode")
         * off. The firmware switches it back on after a few seconds without it.
         */
        fun lizardOff(): ByteArray = NativeLogic.steamLizardOff()

        /** A pad's tick as an output report, filled up to [length]. */
        fun hapticMessage(pulse: Pulse, length: Int): ByteArray = NativeLogic.steamHaptic(pulse.side, pulse.micros, length)
    }
}
