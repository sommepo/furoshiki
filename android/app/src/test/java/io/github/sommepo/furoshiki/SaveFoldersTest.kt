// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class SaveFoldersTest {
    @get:Rule
    val folder = TemporaryFolder()

    private fun file(path: String, text: String, time: Long) = File(folder.root, path).apply {
        parentFile!!.mkdirs()
        writeText(text)
        setLastModified(time)
    }

    @Test
    fun copiesEverySaveWithItsTimeAndReplacesNone() {
        file("app/PSP/SAVEDATA/A/DATA.BIN", "old", 1_700_000_000_000)
        file("app/card.ps2", "card", 1_700_000_100_000)
        file("out/card.ps2", "kept", 1_600_000_000_000)

        val copied = SaveFolders.copy(File(folder.root, "app"), File(folder.root, "out"))

        assertEquals(1, copied.made.size)
        assertEquals(0, copied.failed)
        assertEquals("old", File(folder.root, "out/PSP/SAVEDATA/A/DATA.BIN").readText())
        assertEquals(1_700_000_000_000, File(folder.root, "out/PSP/SAVEDATA/A/DATA.BIN").lastModified())
        assertEquals("a save already there stays", "kept", File(folder.root, "out/card.ps2").readText())
        assertEquals("the old folder keeps its files", "card", File(folder.root, "app/card.ps2").readText())
        assertTrue(File(folder.root, "out").walkTopDown().none { it.name.endsWith(".part") })

        copied.undo()
        assertEquals("kept", File(folder.root, "out/card.ps2").readText())
        assertTrue(!File(folder.root, "out/PSP/SAVEDATA/A/DATA.BIN").exists())
    }

    /** The app closed in the middle of a copy, the game was played on, and the copy is asked for again. */
    @Test
    fun aCopyThatWasCutOffIsTakenUpAgain() {
        val files = File(folder.root, "files")
        val from = File(folder.root, "app")
        val to = File(folder.root, "out")
        file("app/a.sav", "a", 1_700_000_000_000)
        file("app/b.sav", "b", 1_700_000_000_000)
        file("out/other.sav", "kept", 1_600_000_000_000)
        file("app/other.sav", "not taken", 1_700_000_000_000)
        SaveFolders.journal(files, "ps2", to).let { cut ->
            cut.start()
            SaveFolders.copy(from, to, cut)
        }
        file("out/.furoshiki-copy-1.part", "half", 1_700_000_000_000)
        // Never closed. The game writes one save, and the other copy is played from elsewhere.
        file("app/a.sav", "a, later", 1_700_000_500_000)
        file("out/b.sav", "b, changed there", 1_700_000_600_000)
        assertEquals("Copying the PS2 saves was interrupted. The old save folder is still used.", SaveFolders.cutOffSaid(files))
        assertNull("said once", SaveFolders.cutOffSaid(files))

        val journal = SaveFolders.journal(files, "ps2", to)
        journal.start()
        val copied = SaveFolders.copy(from, to, journal)
        journal.close()

        assertEquals(0, copied.failed)
        assertEquals("a, later", File(to, "a.sav").readText())
        assertEquals("b, changed there", File(to, "b.sav").readText())
        assertEquals("kept", File(to, "other.sav").readText())
        assertTrue(to.walkTopDown().none { it.name.endsWith(".part") })
        assertNull(SaveFolders.cutOffSaid(files))
    }

    /** A folder called PSP is itself the core's PSP folder; any other has one inside. */
    @Test
    fun pspSavesGoWhereTheCoreLooks() {
        val from = File(folder.root, "psp/saves")
        file("psp/saves/PSP/SAVEDATA/ULJS00001/DATA.BIN", "save", 1_700_000_000_000)
        for ((name, at) in listOf("card/PSP" to "SAVEDATA", "card/other" to "PSP/SAVEDATA")) {
            val to = File(folder.root, name)
            val place = { path: String -> io.github.sommepo.furoshiki.reader.NativeLogic.pspCopyPath(from.path, to.path, path) }
            assertEquals(1, SaveFolders.copy(from, to, null, place).made.size)
            assertEquals("save", File(to, "$at/ULJS00001/DATA.BIN").readText())
        }
    }

    @Test
    fun noGameStartsWhileACopyRuns() {
        assertTrue(SaveFolders.begin())
        assertTrue(SaveFolders.copying)
        assertTrue("one at a time", !SaveFolders.begin())
        SaveFolders.end()
        assertTrue(!SaveFolders.copying)
    }

    @Test
    fun aFolderInsideTheOldOneIsNotCopiedIntoItself() {
        file("app/a.sav", "a", 1_700_000_000_000)
        file("app/new/b.sav", "b", 1_700_000_000_000)
        val copied = SaveFolders.copy(File(folder.root, "app"), File(folder.root, "app/new"))
        assertEquals(listOf("a.sav"), copied.made.map { it.name })
        assertTrue(!File(folder.root, "app/new/new").exists())
    }

    @Test
    fun aFileThatCannotBeCopiedIsCounted() {
        file("app/a/save.bin", "a", 1_700_000_000_000)
        file("out/a", "a file where the folder should be", 1_700_000_000_000)
        val copied = SaveFolders.copy(File(folder.root, "app"), File(folder.root, "out"))
        assertEquals(1, copied.failed)
        assertTrue(copied.made.isEmpty())
    }
}
