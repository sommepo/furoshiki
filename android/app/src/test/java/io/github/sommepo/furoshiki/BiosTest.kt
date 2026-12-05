// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import java.io.File
import java.io.RandomAccessFile
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/**
 * A console's BIOS looked for before a game starts (Bios): missing, only a zip, present. Before,
 * a folder with anything in it counted as a BIOS, a zip too, and the game then failed at its start.
 */
class BiosTest {
    @get:Rule
    val folder = TemporaryFolder()

    private fun biosFolder(system: String): File = File(folder.root, "Games/BIOS/$system").apply { mkdirs() }

    /** A file of [length] bytes, without writing them. */
    private fun file(inFolder: File, name: String, length: Long): File =
        File(inFolder, name).also { RandomAccessFile(it, "rw").use { made -> made.setLength(length) } }

    @Test
    fun noFolderAndAnEmptyFolderAreMissing() {
        assertEquals(Bios.State.MISSING, Bios.state("ps1", emptyList()))
        assertEquals(Bios.State.MISSING, Bios.state("ps1", listOf(biosFolder("PS1"))))
        assertEquals(Bios.State.MISSING, Bios.state("ps2", listOf(File(folder.root, "not/there"))))
    }

    @Test
    fun aFolderWithOnlyAZipIsZippedNotPresent() {
        for ((key, system) in listOf("ps1" to "PS1", "ps2" to "PS2", "psvita" to "Vita")) {
            val bios = biosFolder(system)
            // As large as a real one would be: a zip is never taken for the file inside it.
            file(bios, "bios.zip", 2L * 1024 * 1024)
            assertEquals(key, Bios.State.ZIPPED, Bios.state(key, listOf(bios)))
            assertEquals(bios, Bios.zippedFolder(key, listOf(bios)))
        }
    }

    @Test
    fun thePlayStationTakesAFileByItsSize() {
        val bios = biosFolder("PS1")
        file(bios, "readme.txt", 300)
        assertEquals("a text file is no BIOS", Bios.State.MISSING, Bios.state("ps1", listOf(bios)))
        file(bios, "scph5500.bin", 512L * 1024)
        assertEquals(Bios.State.PRESENT, Bios.state("ps1", listOf(bios)))
        // Whatever it is called: DuckStation goes by the size alone.
        assertTrue(Bios.usable("ps1", "anything", 0x80000))
        assertFalse(Bios.usable("ps1", "scph5500.bin", 0x80000 - 1))
    }

    @Test
    fun thePs2TakesAFileOfABiossSizeAndTheVitaItsFirmwareFile() {
        val ps2 = biosFolder("PS2")
        file(ps2, "scph-70000.nvm", 1024)
        assertEquals("its settings file alone is no BIOS", Bios.State.MISSING, Bios.state("ps2", listOf(ps2)))
        file(ps2, "scph-70000.bin", 4L * 1024 * 1024)
        assertEquals(Bios.State.PRESENT, Bios.state("ps2", listOf(ps2)))

        val vita = biosFolder("Vita")
        file(vita, "notes.txt", 10)
        assertEquals(Bios.State.MISSING, Bios.state("psvita", listOf(vita)))
        file(vita, "PSP2UPDAT.PUP", 1024)
        assertEquals(Bios.State.PRESENT, Bios.state("psvita", listOf(vita)))
    }

    @Test
    fun aBiosInAnyOfTheFoldersCounts() {
        // A zip on the device and the file itself on the card: present.
        val device = File(folder.root, "device/Games/BIOS/PS1").apply { mkdirs() }
        val card = File(folder.root, "card/Games/BIOS/PS1").apply { mkdirs() }
        file(device, "bios.zip", 300_000)
        assertEquals(Bios.State.ZIPPED, Bios.state("ps1", listOf(device, card)))
        file(card, "scph1001.bin", 512L * 1024)
        assertEquals(Bios.State.PRESENT, Bios.state("ps1", listOf(device, card)))
    }

    @Test
    fun aFolderIsSaidWithoutTheDevicesOwnRoot() {
        assertEquals("Games/BIOS/PS1", Bios.shown("/storage/emulated/0/Games/BIOS/PS1"))
        assertEquals("SD card: Games/BIOS/PS2", Bios.shown("/storage/1A2B-3C4D/Games/BIOS/PS2"))
        assertEquals("/data/elsewhere", Bios.shown("/data/elsewhere"))
    }
}
