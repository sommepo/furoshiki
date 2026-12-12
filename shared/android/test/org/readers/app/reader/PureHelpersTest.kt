// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.readers.app.reader.mining.Letterbox
import org.readers.app.reader.mining.PcmTools
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class PureHelpersTest {
    @Test
    fun resamplesKeepingDurationAndChannels() {
        // One second of stereo at the console rate: left ramps up, right is constant.
        val rate = 32728
        val input = ShortArray(rate * 2) { i -> if (i % 2 == 0) (i / 2 % 1000).toShort() else 777 }
        val out = PcmTools.resample(input, 2, rate, 48000)
        assertEquals(48000 * 2, out.size)
        assertEquals(0, out[0].toInt())
        for (i in 1 until out.size step 2) assertEquals(777, out[i].toInt())
        // Same rate: an identical copy.
        assertArrayEquals(input, PcmTools.resample(input, 2, rate, rate))
    }

    @Test
    fun trimsTrailingSilenceWithPadding() {
        val samples = ShortArray(2000) // 1000 stereo frames
        samples[2 * 300] = 5000 // last loud frame is frame 300
        samples[2 * 100 + 1] = -4000
        samples[2 * 900] = 50 // below the threshold: still silence
        val trimmed = PcmTools.trimTrailingSilence(samples, 2, threshold = 180, paddingFrames = 20)
        assertEquals((301 + 20) * 2, trimmed.size)
        assertEquals(0, PcmTools.trimTrailingSilence(ShortArray(400), 2, 180, 20).size)
        // Padding never reads past the end.
        val short = ShortArray(20).also { it[18] = 9000 }
        assertEquals(20, PcmTools.trimTrailingSilence(short, 2, 180, 500).size)
    }

    @Test
    fun cutsAClipToWhatIsSaid() {
        val rate = 48000
        fun tone(samples: ShortArray, fromMs: Int, toMs: Int, level: Int) {
            for (i in fromMs * rate / 1000 until toMs * rate / 1000) {
                val value = (level * kotlin.math.sin(i * 2.0 * Math.PI * 300 / rate)).toInt().toShort()
                samples[i * 2] = value
                samples[i * 2 + 1] = value
            }
        }
        // Four seconds: a hiss all through, a click at 0.2 s, a voice from 1.0 to 2.5 s.
        val clip = ShortArray(rate * 4 * 2) { ((it.toLong() * 7919) % 41 - 20).toInt().toShort() }
        tone(clip, 200, 220, 9000)
        tone(clip, 1000, 2500, 6000)
        val seconds = PcmTools.trimToVoice(clip, 2, rate, 180, 150).size / 2 / rate.toDouble()
        assertTrue(seconds > 1.75 && seconds < 1.9)
        // Music under the whole line stays whole; hiss alone is nothing.
        val music = ShortArray(rate * 2 * 2).also { tone(it, 0, 2000, 5000) }
        assertEquals(music.size, PcmTools.trimToVoice(music, 2, rate, 180, 150).size)
        val hiss = ShortArray(rate * 2 * 2) { ((it.toLong() * 7919) % 41 - 20).toInt().toShort() }
        assertEquals(0, PcmTools.trimToVoice(hiss, 2, rate, 180, 150).size)
    }

    @Test
    fun recoversLateStartsSoftEdgesShortLinesBgmAndCleanCutoffs() {
        val rate = 48000
        fun addTone(samples: ShortArray, fromMs: Int, toMs: Int, freqHz: Double, leftLevel: Int, rightLevel: Int) {
            for (i in fromMs * rate / 1000 until toMs * rate / 1000) {
                val s = kotlin.math.sin(i * 2.0 * kotlin.math.PI * freqHz / rate)
                val l = (samples[i * 2].toInt() + (leftLevel * s).toInt()).coerceIn(-32768, 32767)
                val r = (samples[i * 2 + 1].toInt() + (rightLevel * s).toInt()).coerceIn(-32768, 32767)
                samples[i * 2] = l.toShort()
                samples[i * 2 + 1] = r.toShort()
            }
        }

        // 1. Late start recovery via anchor lookback (voice began 350 ms before anchor at 600 ms).
        run {
            val clip = ShortArray(rate * 4 * 2)
            addTone(clip, 250, 1800, 600.0, 6000, 6000)
            val out = PcmTools.trimToVoice(clip, 2, rate, PcmTools.VoiceTrimOptions(anchorFrame = rate * 600 / 1000))
            val ms = out.size / 2 * 1000.0 / rate
            assertTrue("expected ~2030 ms, got $ms", ms > 1900.0 && ms < 2200.0)
        }

        // 2. Unvoiced line after a voiced line in lookback returns empty.
        run {
            val clip = ShortArray(rate * 3 * 2)
            addTone(clip, 50, 450, 500.0, 6000, 6000)
            val out = PcmTools.trimToVoice(clip, 2, rate, PcmTools.VoiceTrimOptions(anchorFrame = rate * 600 / 1000))
            assertEquals(0, out.size)
        }

        // 3. Short 0.5 s voice inside a 20 s clip is preserved instead of dropped by 95th percentile.
        run {
            val clip = ShortArray(rate * 20 * 2)
            addTone(clip, 400, 900, 600.0, 7000, 7000)
            val out = PcmTools.trimToVoice(clip, 2, rate, PcmTools.VoiceTrimOptions())
            val ms = out.size / 2 * 1000.0 / rate
            assertTrue("expected ~980 ms, got $ms", ms > 850.0 && ms < 1250.0)
        }

        // 4. Voice over continuous BGM trims off trailing BGM.
        run {
            val clip = ShortArray(rate * 10 * 2)
            addTone(clip, 0, 10000, 80.0, 2500, 2500)
            addTone(clip, 0, 10000, 500.0, 1500, -1500)
            addTone(clip, 0, 10000, 440.0, 1000, 1000)
            addTone(clip, 500, 2500, 700.0, 2600, 2600)
            val out = PcmTools.trimToVoice(clip, 2, rate, PcmTools.VoiceTrimOptions())
            val ms = out.size / 2 * 1000.0 / rate
            assertTrue("expected ~2500 ms, got $ms", ms > 2100.0 && ms < 3100.0)
        }

        // 5. Bounded end drops short next-line bleed after a pause.
        run {
            val clip = ShortArray(rate * 3400 / 1000 * 2)
            addTone(clip, 200, 2100, 600.0, 6000, 6000)
            addTone(clip, 3100, 3400, 650.0, 6000, 6000)
            val out = PcmTools.trimToVoice(clip, 2, rate, PcmTools.VoiceTrimOptions(boundedEnd = true))
            val ms = out.size / 2 * 1000.0 / rate
            assertTrue("expected ~2380 ms, got $ms", ms > 2150.0 && ms < 2600.0)
        }

        // 6. Fixed lead-in (trimStart = false) keeps frame 0 and still trims the end.
        run {
            val clip = ShortArray(rate * 6 * 2)
            addTone(clip, 800, 2200, 600.0, 6000, 6000)
            val out = PcmTools.trimToVoice(clip, 2, rate, PcmTools.VoiceTrimOptions(trimStart = false, trimEnd = true))
            val ms = out.size / 2 * 1000.0 / rate
            assertTrue("expected ~2480 ms, got $ms", ms > 2350.0 && ms < 2700.0)
        }
    }

    @Test
    fun fadesBothEnds() {
        val samples = ShortArray(200) { 1000 }
        PcmTools.fadeEdges(samples, 2, 10)
        assertEquals(0, samples[0].toInt())
        assertEquals(0, samples[199].toInt())
        assertEquals(1000, samples[100].toInt())
    }

    private fun picture(width: Int, height: Int, left: Int, top: Int, right: Int, bottom: Int): IntArray {
        val pixels = IntArray(width * height) { 0xFF000000.toInt() }
        for (y in top until bottom) for (x in left until right) pixels[y * width + x] = 0xFF336699.toInt()
        return pixels
    }

    @Test
    fun findsThePictureInsideBlackBars() {
        // A 5:3 picture pillarboxed in 16:9, as on a wide display.
        val bounds = Letterbox.bounds(picture(160, 90, 5, 0, 155, 90), 160, 90)
        assertEquals(Letterbox.Bounds(5, 0, 155, 90), bounds)
        val both = Letterbox.bounds(picture(100, 100, 10, 20, 90, 70), 100, 100)
        assertEquals(Letterbox.Bounds(10, 20, 90, 70), both)
    }

    @Test
    fun leavesDarkPicturesWhole() {
        // Entirely black, and a picture that is nearly all black: neither is cropped.
        assertEquals(Letterbox.Bounds(0, 0, 100, 100), Letterbox.bounds(picture(100, 100, 0, 0, 0, 0), 100, 100))
        assertEquals(Letterbox.Bounds(0, 0, 100, 100), Letterbox.bounds(picture(100, 100, 40, 40, 50, 50), 100, 100))
        // Nothing to remove.
        assertEquals(Letterbox.Bounds(0, 0, 8, 8), Letterbox.bounds(picture(8, 8, 0, 0, 8, 8), 8, 8))
    }

    @Test
    fun cropsToARatioFromTheMiddle() {
        // A 20:9 phone screen with a 16:9 game in the middle: the sides go.
        assertEquals(Letterbox.Bounds(240, 0, 2160, 1080), Letterbox.cropTo(Letterbox.Bounds(0, 0, 2400, 1080), 16, 9))
        // A 4:3 picture cut to 16:9: the top and bottom go.
        assertEquals(Letterbox.Bounds(10, 80, 650, 440), Letterbox.cropTo(Letterbox.Bounds(10, 20, 650, 500), 16, 9))
        // Already that shape, within a pixel, or no ratio: left as it is.
        assertEquals(Letterbox.Bounds(0, 0, 1281, 720), Letterbox.cropTo(Letterbox.Bounds(0, 0, 1281, 720), 16, 9))
        assertEquals(Letterbox.Bounds(0, 0, 800, 600), Letterbox.cropTo(Letterbox.Bounds(0, 0, 800, 600), 0, 9))
        assertEquals(Pair(16, 10), Letterbox.parseRatio("16:10"))
        assertEquals(null, Letterbox.parseRatio("bars"))
        // The black bars first, then the ratio: a 16:9 game letterboxed in 4:3, asked for 4:3.
        val pixels = picture(400, 300, 0, 37, 400, 262)
        assertEquals(Letterbox.Bounds(0, 37, 400, 262), Letterbox.forCard(pixels, 400, 300, "bars"))
        assertEquals(Letterbox.Bounds(50, 37, 350, 262), Letterbox.forCard(pixels, 400, 300, "4:3"))
    }
}
