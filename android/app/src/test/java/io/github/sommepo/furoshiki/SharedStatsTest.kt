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
}
