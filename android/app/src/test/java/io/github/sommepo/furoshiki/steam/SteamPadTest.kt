// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.steam

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.json.JSONObject
import org.junit.Test
import io.github.sommepo.furoshiki.reader.TestData

/** The Steam Controller's reports as Android gets them from the shared decoder: the cases of shared/testdata/steam_pad.json. */
class SteamPadTest {
    private class Heard : SteamPad.Sink {
        val said = ArrayList<String>()
        var x = 0
        var y = 0
        var turned = 0
        private fun way(down: Boolean) = if (down) "down" else "up"
        override fun button(button: SteamPad.Button, down: Boolean) { said += "$button ${way(down)}" }
        override fun axis(axis: SteamPad.Axis, value: Int) { said += "$axis $value" }
        override fun pointerTouch(touching: Boolean) { said += if (touching) "touch" else "touch ends" }
        override fun pointerMove(dx: Int, dy: Int) { x += dx; y += dy }
        override fun pointerClick(left: Boolean, down: Boolean) { said += "click ${if (left) "left" else "right"} ${way(down)}" }
        override fun wheel(amount: Int) { turned += amount }

        fun all(): List<String> = said + listOfNotNull("move $x $y".takeIf { x != 0 || y != 0 }, "wheel $turned".takeIf { turned != 0 })
    }

    private fun report(step: JSONObject): ByteArray {
        val data = ByteArray(46)
        data[0] = 0x42
        val buttons = step.optLong("buttons")
        for (i in 0..3) data[2 + i] = (buttons shr (8 * i)).toByte()
        for ((key, at) in listOf("lt" to 6, "rt" to 8, "lx" to 10, "ly" to 12, "rx" to 14, "ry" to 16, "leftY" to 20, "padX" to 24, "padY" to 26)) {
            data[at] = step.optInt(key).toByte()
            data[at + 1] = (step.optInt(key) shr 8).toByte()
        }
        return data
    }

    @Test
    fun everyCaseSaysWhatItShould() {
        val wrong = ArrayList<String>()
        val cases = TestData.read("steam_pad").getJSONArray("cases")
        assertTrue(cases.length() >= 11)
        for (at in 0 until cases.length()) {
            val case = cases.getJSONObject(at)
            val given = case.optJSONObject("tuning") ?: JSONObject()
            val usual = SteamPad.Tuning()
            val pad = SteamPad(
                usual.copy(
                    swipePixels = given.optDouble("swipe", usual.swipePixels),
                    acceleration = given.optDouble("acceleration", usual.acceleration),
                    smoothing = given.optDouble("smoothing", usual.smoothing),
                    trackball = given.optBoolean("trackball", true),
                    friction = given.optDouble("friction", usual.friction),
                    haptics = given.optBoolean("haptics", true),
                    tickMicros = given.optInt("tick", usual.tickMicros),
                    clickMicros = given.optInt("click", usual.clickMicros),
                ),
            )
            val steps = case.getJSONArray("steps")
            for (number in 0 until steps.length()) {
                val step = steps.getJSONObject(number)
                val heard = Heard()
                repeat(step.optInt("repeat", 1)) {
                    if (step.optBoolean("gone")) pad.release(heard) else assertTrue(pad.report(report(step), sink = heard))
                    while (true) {
                        val pulse = pad.takePulse() ?: break
                        heard.said += "tick ${if (pulse.side == 0) "right" else "left"} ${pulse.micros}"
                    }
                }
                val says = step.getJSONArray("says").let { list -> List(list.length()) { list.getString(it) } }
                if (says != heard.all()) wrong += "${case.getString("what")}, step $number: $says, not ${heard.all()}"
            }
        }
        assertEquals(emptyList<String>(), wrong)
    }

    @Test
    fun aReportThatIsNotStateIsPassedOver() {
        val heard = Heard()
        val pad = SteamPad()
        assertFalse(pad.report(byteArrayOf(0x79, 1), sink = heard))
        assertFalse(pad.report(ByteArray(10).also { it[0] = 0x42 }, sink = heard))
        assertTrue(heard.said.isEmpty())
    }

    @Test
    fun theDescriptorWithTheStateReportIsKnown() {
        assertTrue(SteamUsb.hasStateReport(byteArrayOf(0x06, 0x00, 0xFF.toByte(), 0x85.toByte(), 0x42, 0x09)))
        assertFalse(SteamUsb.hasStateReport(byteArrayOf(0x06, 0x00, 0xFF.toByte(), 0x85.toByte(), 0x01)))
    }
}
