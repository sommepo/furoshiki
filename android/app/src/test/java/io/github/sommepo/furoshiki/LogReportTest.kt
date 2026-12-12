// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/** Share log (LogReport): what it takes out of the log and how it tells of the game folders. */
class LogReportTest {
    @get:Rule
    val folder = TemporaryFolder()

    @Test
    fun theAppsPasswordsTokensAndKeysAreFoundInItsFiles() {
        val prefs = """<map>
            <string name="reader_ankiconnect_key">abcdef0123456789</string>
            <string name="ss_password">hunter2hunter2</string>
            <string name="look">solarized-dark</string>
            <string name="games_folder">/storage/emulated/0/Games</string>
        </map>"""
        val json = """{"achievements.user":"duarte","achievements.token":"Zq81KpX0aa77","ocr":{"token":"short"},"sync":"https://example.org:8642"}"""
        val found = LogReport.secretsIn(prefs) + LogReport.secretsIn(json)
        assertEquals(setOf("abcdef0123456789", "hunter2hunter2", "Zq81KpX0aa77"), found) // "sync" is no address's name
    }

    @Test
    fun secretsAndWhatReadsAsOneAreHidden() {
        val log = """
            12-01 21:07 I Furoshiki: RetroAchievements: logged in with Zq81KpX0aa77
            12-01 21:07 I Furoshiki: GET https://sync.example/v1/pair?id=7&code=99887766 done
            12-01 21:07 W Furoshiki: Authorization: Bearer eyJhbGciOiJIUzI1NiJ9
            12-01 21:07 I Furoshiki: PCSX2: BIOS scph39001.bin, Japan v1.60
        """.trimIndent()
        val out = LogReport.redact(log, setOf("Zq81KpX0aa77"))
        assertFalse(out.contains("Zq81KpX0aa77"))
        assertFalse(out.contains("99887766"))
        assertFalse(out.contains("eyJhbGciOiJIUzI1NiJ9"))
        assertTrue(out.contains("logged in with [hidden]"))
        assertTrue(out.contains("code=[hidden]"))
        // What is no secret stays as it was.
        assertTrue(out.contains("PCSX2: BIOS scph39001.bin, Japan v1.60"))
        assertTrue(out.contains("id=7&"))
    }

    @Test
    fun hostsOfKeptAddressesAndEscapedValuesAreFound() {
        val prefs = """<map>
            <string name="reader_stats_server">192.168.7.9:8642, box.example.net:8642</string>
            <string name="ocr_address">http://127.0.0.1:8794/</string>
            <string name="ss_password">a&amp;b&lt;c9</string>
        </map>"""
        assertEquals(setOf("192.168.7.9", "box.example.net", "a&b<c9"), LogReport.secretsIn(prefs))
        val out = LogReport.redact(
            "W Furoshiki: OCR: failed to connect to box.example.net/10.0.0.7 (port 8794)\n" +
                "W Furoshiki: GET https://api.example/x?devid=me&devpassword=Pq7xx1&ssid=duarte&sspassword=w0rdw0rd failed",
            LogReport.secretsIn(prefs))
        assertFalse(out.contains("box.example.net"))
        assertFalse(out.contains("Pq7xx1"))
        assertFalse(out.contains("w0rdw0rd"))
        assertTrue(out.contains("ssid=duarte"))
    }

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

    @Test
    fun onlyTheLastLinesAreKept() {
        val text = (1..10).joinToString("\n") { "line $it" }
        assertEquals(text, LogReport.lastLines(text, 10))
        assertEquals("(the first 7 lines left out)\nline 8\nline 9\nline 10", LogReport.lastLines(text, 3))
    }

    @Test
    fun aLineThatKeepsComingKeepsItsLastTwoNotedAndCounted() {
        val text = listOf(
            "12-10 21:00:00.001  4242  4250 I Furoshiki: start",
            "12-10 21:00:00.002  4242  4251 W PPSSPP: frame late",
            "12-10 21:00:00.003  4242  4251 W PPSSPP: frame late",
            "12-10 21:00:00.004  4242  4250 I Furoshiki: a key",
            "12-10 21:00:00.005  4242  4251 W PPSSPP: frame late",
            "12-10 21:00:00.006  4242  4252 W PPSSPP: frame late",
            "12-10 21:00:00.007  4242  4250 I Furoshiki: end",
        ).joinToString("\n")
        assertEquals(
            listOf(
                "12-10 21:00:00.001  4242  4250 I Furoshiki: start",
                "(this line keeps coming; the earlier ones are left out and counted at the end: W PPSSPP: frame late)",
                "12-10 21:00:00.004  4242  4250 I Furoshiki: a key",
                "12-10 21:00:00.005  4242  4251 W PPSSPP: frame late",
                "12-10 21:00:00.006  4242  4252 W PPSSPP: frame late",
                "12-10 21:00:00.007  4242  4250 I Furoshiki: end",
                "(lines left out because they repeat)",
                "  2 more: W PPSSPP: frame late",
            ).joinToString("\n"),
            LogReport.folded(text, keep = 2),
        )
        assertEquals("a\nb", LogReport.folded("a\nb\n"))
    }
}
