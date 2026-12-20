// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.ui.CrtSettings
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** The games' CRT shader as the app's own screens take it ([CrtShaderText]), and the bent glass's touches. */
class CrtShaderTextTest {
    private val shared = generateSequence(File("").absoluteFile) { it.parentFile }
        .map { File(it, "shared/reader/core/crt_shader.glsl") }.first { it.isFile }.readText()

    @Test
    fun noDirectiveOrMacroIsLeft() {
        val text = CrtShaderText.forScreens(shared + "\n//----\nthe glow's copies")
        assertFalse(text.contains('#'))
        assertFalse(text.contains("CRT_"))
        assertFalse(text.contains("//"))
        assertFalse(text.contains("copies"))
        assertTrue(text.contains("vec3 ReaderCrt(vec2 p)"))
        assertEquals(text.count { it == '{' }, text.count { it == '}' })
        // The parts for HDR and the glow's copies are left out, the single pass is in.
        assertFalse(text.contains("crtHdr"))
        assertTrue(text.contains("gn /= wn"))
        // The lighter glow of the menus.
        assertTrue(text.contains("for (int j = -1; j <= 1; j++)"))
        assertFalse(text.contains("-2; "))
        assertTrue(text.contains("* 1.5;"))
        System.getenv("CRT_SHADER_OUT")?.let { File(it).writeText(text) }
    }

    @Test
    fun conditionsAndNamesAreWrittenOut() {
        val text = "#if Q >= 1\nhigh\n#else\n#define N 1 // a note\nlow N\n#endif\n#ifdef GLOW\nglow\n#endif\nend NN"
        assertEquals("low 1\nend NN\n", CrtShaderText.expand(text, mapOf("Q" to "0")))
        assertEquals("high\nend NN\n", CrtShaderText.expand(text, mapOf("Q" to "1")))
    }

    @Test
    fun aPlaceComesBackThroughTheGlass() {
        val by = floatArrayOf(0.03f, 0.05f)
        for (x in listOf(0.1f, 0.5f, 0.85f)) {
            for (y in listOf(0.1f, 0.5f, 0.9f)) {
                val point = floatArrayOf(x, y)
                CrtSettings.toScreen(point, by)
                CrtSettings.fromScreen(point, by)
                assertEquals(x, point[0], 0.001f)
                assertEquals(y, point[1], 0.001f)
            }
        }
    }
}
