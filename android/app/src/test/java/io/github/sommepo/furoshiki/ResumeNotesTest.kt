// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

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
        ResumeNotes.write(note, "first")
        ResumeNotes.write(note, "second")
        assertEquals("second", note.readText())
        assertEquals(listOf("AAAA00001.json"), note.parentFile!!.list()!!.toList())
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
}
