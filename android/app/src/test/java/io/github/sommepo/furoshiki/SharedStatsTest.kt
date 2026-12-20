// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import java.io.File
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/** The other devices' reading in the shared statistics folder, each device counted once. */
class SharedStatsTest {
    @get:Rule
    val folder = TemporaryFolder()

    private fun write(name: String, device: String, chars: Long, install: String? = null) {
        val root = JSONObject().put("format", "furoshiki.stats").put("version", 1).put("device", device)
            .put("games", JSONObject().put("G", "Game"))
            .put("days", JSONArray().put(JSONObject().put("day", "2026-11-30").put("game", "G").put("chars", chars)))
        if (install != null) root.put("install", install)
        File(folder.root, name).writeText(root.toString())
    }

    @Test
    fun eachDeviceIsCountedOnce() {
        val dir = folder.root
        write("own-uuid.json", "own-uuid", 1, install = "0000111122223333")
        // A desktop wrote this device as the service has it.
        write("service-0000111122223333.json", "service-0000111122223333", 2)
        // A device with its own file, and the same device from the service: its own file only.
        write("deck-uuid.json", "deck-uuid", 10, install = "aaaabbbbccccdddd")
        write("service-aaaabbbbccccdddd.json", "service-aaaabbbbccccdddd", 20)
        // A device only the service knows.
        write("service-eeeeffff00001111.json", "service-eeeeffff00001111", 100)
        // Syncthing's copy of a file two devices changed.
        write("deck-uuid.sync-conflict-20261130-101010-ABCDEFG.json", "deck-uuid", 10, install = "aaaabbbbccccdddd")
        // The same device under another name.
        write("deck-copy.json", "deck-uuid", 10)

        val (days, devices) = SharedStats.others(dir, "own-uuid", "0000111122223333")
        assertEquals(2, devices)
        assertEquals(110L, days.sumOf { it.chars })
    }

    @Test
    fun theServiceRecordsAreAddedWithoutTheFolder() {
        val service = folder.newFolder("stats-service")
        val stats = JSONObject().put("devices", JSONArray()
            // The Z13's Furoshiki.
            .put(JSONObject().put("id", "7d4ba24f3fe0777d").put("app", "reader-home").put("device", "JT").put("platform", "windows")
                .put("sent", 5L).put("games", JSONObject().put("AOKANA", "Aokana"))
                .put("days", JSONArray().put(JSONObject().put("day", "2026-12-17").put("game", "AOKANA").put("chars", 900).put("active_ms", 60000))))
            // This install itself.
            .put(JSONObject().put("id", "7c6b315c6df73fa3").put("app", "furoshiki-android").put("device", "SM-F971B")
                .put("days", JSONArray().put(JSONObject().put("day", "2026-12-17").put("game", "G").put("chars", 50))))
            // A retired reader app: its reading is in the library already.
            .put(JSONObject().put("id", "9b718b67ac0ca34b").put("app", "pcsx2-reader").put("device", "JT")
                .put("days", JSONArray().put(JSONObject().put("day", "2026-10-23").put("game", "G").put("chars", 7)))))
            .toString()
        assertEquals(1, SharedStats.takeFromService(service, stats, "7c6b315c6df73fa3"))
        // Nothing new: nothing written again.
        assertEquals(0, SharedStats.takeFromService(service, stats, "7c6b315c6df73fa3"))

        val (days, devices) = SharedStats.others(listOf(service), "own-uuid", "7c6b315c6df73fa3")
        assertEquals(1, devices)
        assertEquals(900L, days.single().chars)
        assertEquals(60000L, days.single().activeMs)
        assertEquals("Aokana", days.single().title)
    }

    @Test
    fun aDeviceInBothPlacesIsCountedOnce() {
        val shared = folder.newFolder("shared")
        val service = folder.newFolder("stats-service")
        val stats = JSONObject().put("devices", JSONArray()
            .put(JSONObject().put("id", "aaaabbbbccccdddd").put("app", "reader-home").put("device", "steamdeck")
                .put("days", JSONArray().put(JSONObject().put("day", "2026-12-01").put("game", "G").put("chars", 20)))))
            .toString()
        SharedStats.takeFromService(service, stats, "")
        // The Deck's own file in the synced folder, and a desktop's copy of its service record.
        File(shared, "deck-uuid.json").writeText(JSONObject().put("format", "furoshiki.stats").put("version", 1)
            .put("device", "deck-uuid").put("install", "aaaabbbbccccdddd")
            .put("days", JSONArray().put(JSONObject().put("day", "2026-12-01").put("game", "G").put("chars", 25))).toString())
        File(shared, "service-aaaabbbbccccdddd.json").writeText(File(service, "service-aaaabbbbccccdddd.json").readText())

        val (days, devices) = SharedStats.others(listOf(shared, service), "own-uuid", "")
        assertEquals(1, devices)
        assertEquals(25L, days.sumOf { it.chars })
    }
}
