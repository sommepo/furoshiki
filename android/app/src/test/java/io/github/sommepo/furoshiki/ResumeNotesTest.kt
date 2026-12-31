// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.replaceText
import java.nio.file.Files
import java.io.File
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** The rule for offering a resume state, and the note it is decided from. */
@RunWith(RobolectricTestRunner::class)
class ResumeNotesTest {
    @Test
    fun aStateIsOfferedOnlyWhenItsNoteStillHolds() {
        val offer = ResumeNotes.Resume.OFFER
        val manual = ResumeNotes.Resume.MANUAL
        assertEquals(offer, ResumeNotes.decide(true, "/games/a.iso", 100, "/games/a.iso", true, 100))
        assertEquals(ResumeNotes.Resume.NONE, ResumeNotes.decide(true, "/games/a.iso", 100, "/games/a.iso", false, 100))
        assertEquals(manual, ResumeNotes.decide(false, "", 0, "/games/a.iso", true, 100))
        assertEquals(manual, ResumeNotes.decide(true, "/games/disc2.iso", 100, "/games/a.iso", true, 100))
        assertEquals(manual, ResumeNotes.decide(true, "/games/a.iso", 100, "/games/a.iso", true, 250))
        for ((saves, expected) in listOf(99L to offer, 101L to offer, 98L to manual, 102L to manual)) {
            assertEquals(expected, ResumeNotes.decide(true, "/games/a.iso", 100, "/games/a.iso", true, saves))
        }
    }

    /** A DS note from before the DS core said where a game's save is: no spots, and the time of the whole saves folder. */
    @Test
    fun aDsNoteWithoutItsSaveIsStillOffered() {
        val context = org.robolectric.RuntimeEnvironment.getApplication()
        val path = "/games/v1.2/Trial (v1.1).nds"
        val game = JSONObject().put("console", "nds").put("id", "ATRJ").put("path", path)
        val spots = ResumeNotes.dsSave("/saves", path)
        assertEquals("1\t\t/saves/Trial (v1.1).sav\n", spots)
        val old = JSONObject(ResumeNotes.text(path, 5000, 4000, ""))
        assertFalse(ResumeNotes.measured(old, spots))
        assertTrue(ResumeNotes.measured(old, ""))
        assertTrue(ResumeNotes.measured(JSONObject(ResumeNotes.text(path, 5000, 4000, spots)), spots))
        fun decide(saves: Long) = ResumeNotes.decide(true, path, 4000, path, true, saves, 5000, false)
        assertEquals(ResumeNotes.Resume.OFFER, decide(1000))
        assertEquals(ResumeNotes.Resume.OFFER, decide(0))
        assertEquals(ResumeNotes.Resume.MANUAL, decide(9000))

        // The library's mark goes by the same.
        val held = listOf(ResumeNotes.newest, ResumeNotes.listStates, ResumeNotes.bootsFirstDisc, ResumeNotes.discGroup)
        val note = ResumeNotes.file(context, "nds", "ATRJ", path)
        try {
            var asked = ""
            var saved = 1000L
            ResumeNotes.newest = { asked = it; saved }
            ResumeNotes.listStates = { """[{"game":"Trial (v1.1).nds","id":"ATRJ","slot":99}]""".toByteArray() }
            ResumeNotes.bootsFirstDisc = { false }
            ResumeNotes.discGroup = { it }
            note.replaceText(old.toString())
            assertEquals(mapOf("ATRJ" to 5000L), ResumeNotes.offered(context, listOf(game)))
            assertTrue(asked.endsWith("/Trial (v1.1).sav\n"))
            saved = 9000L
            assertEquals(emptyMap<String, Long>(), ResumeNotes.offered(context, listOf(game)))
        } finally {
            note.delete()
            @Suppress("UNCHECKED_CAST")
            run {
                ResumeNotes.newest = held[0] as (String) -> Long
                ResumeNotes.listStates = held[1] as (String) -> ByteArray
                ResumeNotes.bootsFirstDisc = held[2] as (String) -> Boolean
                ResumeNotes.discGroup = held[3] as (String) -> String
            }
        }
    }

    /** Home, or another app in front: the place is saved by itself, unless there is a reason not to. */
    @Test
    fun aGameLeftWithoutBeingQuitKeepsItsPlace() {
        fun left(
            away: Boolean = true, ending: Boolean = false, undecided: Boolean = false, busy: Boolean = false,
            older: Boolean = false, played: Long = 5 * 60_000L,
        ) = ResumeNotes.left(away, ending, undecided, busy, older, played)
        assertEquals(ResumeNotes.Left.SAVE, left())
        assertEquals("one of the app's own screens, or back already", ResumeNotes.Left.LEAVE, left(away = false))
        assertEquals("quitting saves it itself", ResumeNotes.Left.LEAVE, left(ending = true))
        assertEquals("the kept place is not decided on", ResumeNotes.Left.LEAVE, left(undecided = true))
        assertEquals("the core is at another state", ResumeNotes.Left.WAIT, left(busy = true))
        assertEquals("nothing played yet", ResumeNotes.Left.LEAVE, left(played = 10_000))
        assertEquals("a look at the title costs no kept place", ResumeNotes.Left.LEAVE, left(older = true))
        assertEquals("but an evening's play replaces it", ResumeNotes.Left.SAVE, left(older = true, played = 60 * 60_000L))
    }

    /**
     * The note of a game that was left and played on: a save made in the game since is newer than
     * the state, which is then not offered.
     */
    @Test
    fun aPlaceKeptAsTheGameWasLeftIsNotOfferedOverANewerSave() {
        val path = "/games/a.iso"
        fun offered(note: Long, saves: Long) = ResumeNotes.decide(true, path, note, path, true, saves, 9000)
        // Stood still: what the core wrote down just after belongs to the place.
        val still = ResumeNotes.savesAsLeft(before = 1000, after = 5000, still = true)
        assertEquals(ResumeNotes.Resume.OFFER, offered(still, 5000))
        // Played on while the note was written, and saved in the game.
        val played = ResumeNotes.savesAsLeft(before = 1000, after = 8000, still = false)
        assertEquals(ResumeNotes.Resume.MANUAL, offered(played, 8000))
        // Left, back, saved in the game, and ended by Android: the note is older than the save.
        assertEquals(ResumeNotes.Resume.MANUAL, offered(still, 20_000))
    }

    @Test
    fun aNoteKeepsWhereTheSavesAre() {
        val spots = "2\tULJM05887\t/saves/PSP/SAVEDATA\n1\t\t/saves/card.bin\n"
        val note = JSONObject(ResumeNotes.text("/games/a.iso", 5000, 100, spots))
        assertEquals("/games/a.iso", note.getString("path"))
        assertEquals(5000, note.getLong("saved_ms"))
        assertEquals(100, note.getLong("saves_ms"))
        assertEquals(spots, ResumeNotes.spotsOf(note))
        // A note written before the spots were kept says so, and the console's saves are used.
        assertNull(ResumeNotes.spotsOf(JSONObject().put("path", "/games/a.iso")))
        assertEquals("", ResumeNotes.spotsOf(JSONObject(ResumeNotes.text("/games/a.iso", 1, 1, ""))))
    }

    @Test
    fun aNoteIsWrittenWholeOverTheOldOne() {
        val folder = Files.createTempDirectory("resume-notes").toFile()
        val note = File(folder, "resume/AAAA00001.json")
        note.replaceText("first")
        note.replaceText("second")
        assertEquals("second", note.readText())
        assertEquals(listOf("AAAA00001.json"), note.parentFile!!.list()!!.toList())
        folder.deleteRecursively()
    }

    @Test
    fun aFileThatCannotBeWrittenSaysSo() {
        val folder = Files.createTempDirectory("replace-text").toFile()
        val inTheWay = File(folder, "file").apply { writeText("x") }
        assertFalse(File(inTheWay, "below.json").replaceText("{}"))
        assertEquals("x", inTheWay.readText())
        folder.deleteRecursively()
    }

    @Test
    fun theResumeStateIsTheGamesOwn() {
        fun state(game: String, id: String, slot: Int) = JSONObject().put("game", game).put("id", id).put("slot", slot)
        val states = JSONArray()
            .put(state("a.iso", "AAAA00001", 99))
            .put(state("a.iso", "BBBB00002", 3))
            .put(state("old.iso", "", 99))
            .put(state("SLPM-66302", "", 99))
        assertTrue(ResumeNotes.stateKept(states, "AAAA00001", "/games/one/a.iso"))
        // Another game whose file has the same name: its own ID has no resume state.
        assertFalse(ResumeNotes.stateKept(states, "BBBB00002", "/games/two/a.iso"))
        assertTrue(ResumeNotes.stateKept(states, "CCCC00003", "/games/old.iso"))
        assertTrue(ResumeNotes.stateKept(states, "SLPM-66302", "/games/disc.chd"))
        assertFalse(ResumeNotes.stateKept(states, "DDDD00004", "/games/none.iso"))
    }

    @Test
    fun aGameQuitOnItsSecondDiscIsMarkedAndStartsThere() {
        val context = org.robolectric.RuntimeEnvironment.getApplication()
        val one = "/games/Trial (Disc 1).chd"
        val two = "/games/Trial (Disc 2).chd"
        val game = JSONObject().put("console", "ps1").put("id", "SLPS-01000").put("path", one).put("paths", JSONArray().put(one).put(two))
        val held = listOf(ResumeNotes.newest, ResumeNotes.listStates, ResumeNotes.bootsFirstDisc, ResumeNotes.discGroup)
        val note = ResumeNotes.file(context, "ps1", "SLPS-01000", one)
        try {
            ResumeNotes.newest = { 100 }
            ResumeNotes.listStates = { """[{"game":"Trial (Disc 2).chd","id":"SLPS-01001","slot":99}]""".toByteArray() }
            ResumeNotes.bootsFirstDisc = { false }
            ResumeNotes.discGroup = { it.substringBefore(" (Disc") }
            note.replaceText(ResumeNotes.text(two, 5000, 100, "1\t\t/saves/card.mcd\n", "SLPS-01001"))
            fun marked() = ResumeNotes.offered(context, listOf(game))
            // The first disc would start: the note is the second's.
            assertEquals(emptyMap<String, Long>(), marked())
            ResumeNotes.keepDisc(context, two)
            assertEquals(two, ResumeNotes.startDisc(listOf(one, two), ResumeNotes.keptDisc(context, one), "SLPS-01000"))
            assertEquals(mapOf("SLPS-01000" to 5000L), marked())
            // A game that always boots its install disc never offers a later disc's state.
            ResumeNotes.bootsFirstDisc = { true }
            assertEquals(emptyMap<String, Long>(), marked())
            ResumeNotes.bootsFirstDisc = { false }
            // The first disc put back and the game quit without saving: its next start has no note.
            ResumeNotes.keepDisc(context, one)
            assertEquals(emptyMap<String, Long>(), marked())
        } finally {
            note.delete()
            @Suppress("UNCHECKED_CAST")
            run {
                ResumeNotes.newest = held[0] as (String) -> Long
                ResumeNotes.listStates = held[1] as (String) -> ByteArray
                ResumeNotes.bootsFirstDisc = held[2] as (String) -> Boolean
                ResumeNotes.discGroup = held[3] as (String) -> String
            }
        }
    }
}
