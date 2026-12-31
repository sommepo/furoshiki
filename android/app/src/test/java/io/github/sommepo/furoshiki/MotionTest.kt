// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.ui.Motion
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Test

/** The page and what is drawn outside it move alike: the numbers of front.css are those of [Motion]. */
class MotionTest {
    private val css = File("src/main/assets/front/front.css").readText()

    private fun value(name: String): String {
        val found = Regex("--$name\\s*:\\s*([^;}]+)").find(css)
        assertNotNull("front.css has no --$name", found)
        return found!!.groupValues[1].trim()
    }

    private fun ms(name: String): Long = value(name).let {
        if (it.endsWith("ms")) it.dropLast(2).toFloat() else it.removeSuffix("s").toFloat() * 1000
    }.let { Math.round(it).toLong() }

    @Test
    fun theCurveIsThePages() {
        val curve = value("ease").substringAfter('(').substringBefore(')').split(',').map { it.trim().toFloat() }
        assertEquals(Motion.EASE.toList(), curve)
    }

    @Test
    fun theTimesAndTheRiseAreThePages() {
        assertEquals(Motion.IN_MS, ms("in"))
        assertEquals(Motion.OUT_MS, ms("out"))
        assertEquals(Motion.RISE_DP, value("rise").toFloat(), 0f)
    }
}
