// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import java.io.File

/** The CRT filter's values for all consoles, a console and a game ([CrtLayers]). */
@RunWith(RobolectricTestRunner::class)
class CrtLayersTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val first = mapOf("screen" to 0f, "strength" to 0.6f, "curvature" to 0.25f)
    private val names = listOf("Off", "Scan lines", "Television")
    private lateinit var play: PlaySettings

    @Before
    fun open() {
        play = PlaySettings(File(folder.root, "settings.json"))
    }

    private fun store(change: Map<String, Float>, console: String = "", game: String = "") =
        CrtLayers.store(play, first, CrtLayers.resolved(play, first, console, game) + change, console, game)

    @Test
    fun aLayerKeepsOnlyWhatDiffers() {
        assertTrue(store(mapOf("screen" to 2f)))
        assertTrue(store(mapOf("curvature" to 0.5f), "ps2"))
        assertEquals("screen=2.000", play.raw(CrtLayers.KEY))
        assertEquals("curvature=0.500", play.raw(CrtLayers.KEY, "ps2"))
        // The console still follows all consoles' strength.
        store(mapOf("strength" to 0.9f))
        assertEquals(mapOf("screen" to 2f, "strength" to 0.9f, "curvature" to 0.5f), CrtLayers.resolved(play, first, "ps2"))
        assertEquals(0.25f, CrtLayers.resolved(play, first, "ps1")["curvature"])
        // Put back to what is under it, the layer has nothing of its own.
        store(mapOf("curvature" to 0.25f), "ps2")
        assertFalse(play.isSet(CrtLayers.KEY, "ps2"))
    }

    @Test
    fun aConsoleCanHaveItOffAndAGameOn() {
        store(mapOf("screen" to 2f))
        store(mapOf("screen" to 0f), "psp")
        store(mapOf("screen" to 1f), "psp", "ULJM05887")
        assertEquals(0f, CrtLayers.resolved(play, first, "psp")["screen"])
        assertEquals(1f, CrtLayers.resolved(play, first, "psp", "ULJM05887")["screen"])
        assertEquals(0f, CrtLayers.resolved(play, first, "psp", "ULJM00000")["screen"])
        assertEquals("psp" to "ULJM05887", CrtLayers.target(play, "psp", "ULJM05887"))
        assertEquals("psp" to "", CrtLayers.target(play, "psp", "ULJM00000"))
        assertEquals("" to "", CrtLayers.target(play, "ps2", "SLPS25088"))
    }

    @Test
    fun aDesktopsOwnKeysStayInTheFile() {
        play.set(CrtLayers.KEY, "screen=2.000;frame=1.000", "ps2")
        assertFalse("frame" in CrtLayers.resolved(play, first, "ps2"))
        store(mapOf("strength" to 0.8f), "ps2")
        assertEquals(mapOf("frame" to 1f, "screen" to 2f, "strength" to 0.8f), CrtLayers.parse(play.raw(CrtLayers.KEY, "ps2")))
    }

    @Test
    fun theRowSaysHowManyConsolesHaveIt() {
        val consoles = listOf("ps1", "ps2", "psp")
        fun said() = CrtLayers.summary(play, first, consoles, names)
        assertEquals("Off", said())
        store(mapOf("screen" to 2f), "ps2", "SLPS25088")
        assertEquals("On · 1 game", said())
        store(mapOf("screen" to 2f), "ps1")
        assertEquals("On · 1 console", said())
        store(mapOf("screen" to 1f), "ps2")
        assertEquals("On · 2 consoles", said())
        play.set(CrtLayers.KEY, "", "ps1")
        play.set(CrtLayers.KEY, "", "ps2")
        store(mapOf("screen" to 2f))
        assertEquals("Television", said())
    }

    @Test
    fun aBrokenLineIsPassedBy() {
        assertEquals(mapOf("screen" to 2f), CrtLayers.parse("screen=2.000;strength=;=1;x;curvature=a"))
        assertEquals("screen=2.000;strength=0.600", CrtLayers.join(mapOf("screen" to 2f, "strength" to 0.6f)))
        assertTrue(CrtLayers.isOn("screen=1.000"))
        assertFalse(CrtLayers.isOn("screen=0.000;strength=0.600"))
    }
}
