// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import kotlin.math.hypot
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.readers.app.reader.ui.TouchKeyFace

class TouchLabelTest {
    @Test
    fun aLabelThatFitsKeepsItsSize() {
        assertEquals(1f, TouchKeyFace.labelScale(30f, 18f, 100f, 100f, true))
        assertEquals(1f, TouchKeyFace.labelScale(60f, 18f, 100f, 60f, false))
    }

    @Test
    fun aLongLabelLiesInsideTheCircle() {
        val scale = TouchKeyFace.labelScale(105f, 18f, 103f, 103f, true)
        assertTrue(scale < 1f)
        assertTrue(hypot(105f * scale, 18f * scale) < 103f)
    }

    @Test
    fun aLongLabelLiesInsideTheBox() {
        assertTrue(200f * TouchKeyFace.labelScale(200f, 18f, 100f, 60f, false) < 100f)
    }

    @Test
    fun anEmptyLabelIsLeftAlone() {
        assertEquals(1f, TouchKeyFace.labelScale(0f, 0f, 100f, 100f, true))
    }
}
