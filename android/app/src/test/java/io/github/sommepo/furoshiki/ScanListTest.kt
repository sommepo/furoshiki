// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import java.io.File
import java.nio.file.Files
import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.TestData
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** A console's list of games: what a scan keeps of the one before, and how it walks the folders. */
@RunWith(RobolectricTestRunner::class)
class ScanListTest {
    @Test
    fun engineHintsRequireTheSharedReadersCheck() {
        assertTrue(ScanService.engineCandidate("system4", File("Demo.AIN"), "unknown"))
        assertTrue(ScanService.engineCandidate("bgi", File("BGI.exe"), "unknown"))
        assertFalse(ScanService.engineCandidate("bgi", File("setup.exe"), "none"))
        assertFalse(ScanService.engineCandidate("bgi", File("setup.exe"), "error"))
        assertFalse(ScanService.engineCandidate("system4", File("BGI.exe"), "unknown"))
    }

    private val card = "/storage/1A2B-3C4D/Games"
    private val inside = "/storage/emulated/0/Games"

    private fun entry(path: String, id: String = "ULJM00001") = JSONObject().put("path", path).put("title", File(path).name).put("id", id)
    private fun paths(list: JSONArray) = List(list.length()) { list.getJSONObject(it).getString("path") }
    private fun onCard(path: String) = path.startsWith("/storage/1A2B-3C4D/")

    /** The cases of shared/testdata/scan_rules.json. */
    @Test
    fun fileTypesAndCueSheets() {
        val cases = TestData.read("scan_rules")
        val types = cases.getJSONArray("types")
        assertTrue(types.length() > 0)
        for (i in 0 until types.length()) {
            val c = types.getJSONArray(i)
            assertEquals("$c", c.getBoolean(2), c.getString(1) in NativeLogic.gameTypes(c.getString(0)))
        }
        val sheets = cases.getJSONArray("sheets")
        fun strings(list: JSONArray) = List(list.length()) { list.getString(it) }
        for (i in 0 until sheets.length()) {
            val c = sheets.getJSONArray(i)
            val taken = strings(c.getJSONArray(1)).toTypedArray()
            assertEquals("$c", strings(c.getJSONArray(2)), NativeLogic.sheetsFor(c.getString(0), taken).toList())
        }
    }

    @Test
    fun withoutACoreOnlyNewlyIdentifiedGamesAreAdded() {
        val last = JSONArray().put(entry("$card/a.cso")).put(entry("$inside/b.iso", "ULJM00002"))
        val found = JSONArray().put(entry("$inside/copy.iso", "ULJM00002")).put(entry("$inside/new.iso", "ULJM00003"))
        val merged = ScanService.addIdentified(last, found)
        assertEquals(listOf("$card/a.cso", "$inside/b.iso", "$inside/new.iso"), paths(merged))
        assertEquals(paths(merged), paths(ScanService.addIdentified(merged, found)))
    }

    @Test
    fun anEntryWithoutAnIdDoesNotStopTheList() {
        val damaged = JSONObject().put("path", "$inside/old.iso").put("title", "old.iso")
        val last = JSONArray().put(damaged).put(entry("$inside/b.iso", "ULJM00002")).put("not an entry")
        val found = JSONArray().put(JSONObject().put("path", "$inside/unnamed.iso")).put(entry("$inside/new.iso", "ULJM00003"))
        assertEquals(listOf("$inside/old.iso", "$inside/b.iso", "$inside/new.iso"), paths(ScanService.addIdentified(last, found)))
    }

    @Test
    fun gamesOnACardThatIsNotThereStayListed() {
        val last = JSONArray().put(entry("$inside/a.iso")).put(entry("$inside/deleted.iso")).put(entry("$card/b.iso"))
        val found = JSONArray().put(entry("$inside/a.iso")).put(entry("$inside/new.iso"))
        val list = ScanService.withUnavailable(found, last, { true }, ::onCard)
        assertEquals(listOf("$inside/a.iso", "$inside/new.iso", "$card/b.iso"), paths(list))
        assertFalse(list.getJSONObject(0).optBoolean(ScanService.UNAVAILABLE))
        assertTrue(list.getJSONObject(2).optBoolean(ScanService.UNAVAILABLE))
        // The card is back: what the scan finds is the list.
        val back = JSONArray().put(entry("$inside/a.iso")).put(entry("$card/b.iso"))
        val after = ScanService.withUnavailable(back, list, { true }, { false })
        assertEquals(listOf("$inside/a.iso", "$card/b.iso"), paths(after))
        assertFalse(after.getJSONObject(1).optBoolean(ScanService.UNAVAILABLE))
    }

    @Test
    fun aFolderTakenOutOfTheSettingsTakesItsGamesWithIt() {
        val last = JSONArray().put(entry("$card/b.iso")).put(entry("/storage/1A2B-3C4D/Other/c.iso"))
        val list = ScanService.withUnavailable(JSONArray(), last, { it.startsWith("$card/") }, ::onCard)
        assertEquals(listOf("$card/b.iso"), paths(list))
    }

    @Test
    fun discsOnTheCardComeBackToTheGameTheyAreOf() {
        // Both discs were on the card: one entry again, unavailable, with both of its files.
        val cardDiscs = JSONArray().put(entry("$card/FF7 (Disc 1).cue")).put(entry("$card/FF7 (Disc 2).cue"))
        val kept = ScanService.oneEntryAGame(ScanService.withUnavailable(JSONArray(), ScanService.oneEntryAGame(cardDiscs), { true }, ::onCard))
        assertEquals(1, kept.length())
        assertEquals(2, kept.getJSONObject(0).getJSONArray("paths").length())
        assertTrue(kept.getJSONObject(0).optBoolean(ScanService.UNAVAILABLE))
    }

    @Test
    fun aFileThatCanBeReadAgainLosesItsMarkWhenTheListIsRead() {
        val file = File.createTempFile("game", ".iso")
        try {
            val list = JSONArray().put(entry(file.path).put(ScanService.UNAVAILABLE, true)).put(entry("$card/b.iso").put(ScanService.UNAVAILABLE, true))
            val read = ScanService.oneEntryAGame(list)
            assertFalse(read.getJSONObject(0).optBoolean(ScanService.UNAVAILABLE))
            assertTrue(read.getJSONObject(1).optBoolean(ScanService.UNAVAILABLE))
        } finally {
            file.delete()
        }
    }

    @Test
    fun consolesOfOneScanShareAWalkAndTheNextScanMakesItsOwn() {
        val root = Files.createTempDirectory("games").toFile()
        try {
            File(root, "PSP").mkdirs()
            File(root, "PSP/a.iso").writeText("")
            val first = ScanService.filesUnder(listOf(root), "psp", 1_000)
            assertEquals(listOf("a.iso"), first.map { it.name })
            File(root, "b.iso").writeText("")
            assertSame(first, ScanService.filesUnder(listOf(root), "ps2", 2_000))
            assertEquals(2, ScanService.filesUnder(listOf(root), "psp", 3_000).size) // asked again: a new scan
            File(root, "c.iso").writeText("")
            assertEquals(3, ScanService.filesUnder(listOf(root), "nds", 40_000).size) // too old
            // A folder inside another one is looked through once.
            assertEquals(3, ScanService.filesUnder(listOf(root, File(root, "PSP")), "dc", 41_000).size)
        } finally {
            root.deleteRecursively()
        }
    }
}
