// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.TestData
import java.io.File
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/** Share log (LogReport): what it takes out of the log and how it tells of the game folders. */
class LogReportTest {
    @get:Rule
    val folder = TemporaryFolder()

    /** The cases of shared/testdata/log_rules.json. */
    @Test
    fun secretsAreFoundAndHidden() {
        val cases = TestData.read("log_rules")
        cases.getJSONArray("secrets").forEachCase { case ->
            assertEquals(case.getString("text"), case.strings("found").toSet(), NativeLogic.logSecrets(case.getString("text")).toSet())
        }
        cases.getJSONArray("redacted").forEachCase { case ->
            assertEquals(case.getString("out"), NativeLogic.logRedact(case.getString("text"), case.strings("secrets").toTypedArray()))
        }
    }

    @Test
    fun aLongLogIsShortened() {
        val cases = TestData.read("log_rules")
        cases.getJSONArray("folded").forEachCase { case ->
            assertEquals(case.getString("out"), NativeLogic.logShortened(case.getString("text"), case.getInt("keep"), 1000))
        }
        cases.getJSONArray("last_lines").forEachCase { case ->
            assertEquals(case.getString("out"), NativeLogic.logShortened(case.getString("text"), 5, case.getInt("count")))
        }
    }

    private fun JSONArray.forEachCase(check: (JSONObject) -> Unit) {
        assertTrue(length() > 0)
        for (i in 0 until length()) check(getJSONObject(i))
    }

    private fun JSONObject.strings(name: String): List<String> = getJSONArray(name).let { list -> List(list.length()) { list.getString(it) } }

    @Test
    fun onlyAConsolesFolderIsNamed() {
        assertEquals("PS2", LogReport.folderName("PS2"))
        assertEquals("PS Vita", LogReport.folderName("PS Vita"))
        assertEquals("Nintendo 3DS", LogReport.folderName("Nintendo 3DS"))
        assertEquals("(a folder)", LogReport.folderName("CLANNAD (Japan)"))
        assertEquals("(a folder)", LogReport.folderName("Steins;Gate"))
    }

    @Test
    fun aConsoleFolderIsToldByItsKindsOfFiles() {
        val ps2 = folder.newFolder("PS2")
        File(ps2, "CLANNAD.iso").writeText("x")
        File(ps2, "Kanon").mkdirs()
        File(ps2, "Kanon/Kanon.bin").writeText("x")
        File(ps2, "Kanon/Kanon.cue").writeText("x")
        File(ps2, "Air.ISO").writeText("x")
        assertEquals("4 files: .iso 2, .bin 1, .cue 1", LogReport.kinds(ps2))
        assertEquals("empty", LogReport.kinds(folder.newFolder("PS1")))
    }
}
