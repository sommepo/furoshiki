// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import io.github.sommepo.furoshiki.reader.Console
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** The supported games that are not in the library, from the lists as they are kept. */
@RunWith(RobolectricTestRunner::class)
class MissingGamesTest {
    private val context: Context = ApplicationProvider.getApplicationContext()

    private fun list(vararg games: Pair<String, String>): ByteArray {
        val scripts = JSONArray()
        for ((id, title) in games) {
            scripts.put(
                JSONObject().put("id", id).put("title", title).put("reads", "").put("version", "1").put("api", 1)
                    .put("file", "$id.lua").put("sha256", "0".repeat(64)).put("size", 1)
            )
        }
        return JSONObject().put("format", 1).put("scripts", scripts).toString().toByteArray()
    }

    private fun library(key: String, vararg ids: String) {
        val games = JSONArray()
        for (id in ids) games.put(JSONObject().put("id", id).put("title", id).put("path", "/g/$id.iso").put("console", key))
        Places.gamesFile(context, key).writeText(games.toString())
    }

    private fun missing() = MissingGames.list(context).let { all -> List(all.length()) { all.getJSONObject(it).getString("path") } }

    @Before
    fun theLists() {
        Console.useNone() // the library's process plays no game
        MissingGames.keep(context, "ps2", list("AAAA-00001" to "一つ目", "AAAA-00002" to "二つ目 (Disc 1)", "AAAA-00003" to "二つ目 (Disc 2)"))
        MissingGames.keep(context, "psp", list("BBBB00001" to "一つ目"))
    }

    @Test
    fun aGameInTheLibraryIsNotMissing() {
        assertEquals(setOf("missing://ps2/AAAA-00001", "missing://ps2/AAAA-00002", "missing://psp/BBBB00001"), missing().toSet())
        library("ps2", "AAAA-00003")
        assertEquals(setOf("missing://ps2/AAAA-00001", "missing://psp/BBBB00001"), missing().toSet())
        library("psp", "BBBB00001")
        assertEquals(listOf("missing://ps2/AAAA-00001"), missing())
    }

    @Test
    fun anEntryIsAsTheShelfTakesOne() {
        val games = MissingGames.list(context)
        val second = List(games.length()) { games.getJSONObject(it) }.single { it.getString("id") == "AAAA-00002" }
        assertEquals("二つ目", second.getString("title"))
        assertEquals("ps2", second.getString("console"))
        assertEquals(Places.fullName("ps2"), second.getString("system"))
        assertTrue(second.getBoolean(MissingGames.MISSING))
    }

    /** A list that cannot be read shows no games of that console and leaves the others. */
    @Test
    fun aBrokenListIsPassedOver() {
        MissingGames.keep(context, "psp", "<html>".toByteArray())
        assertEquals(setOf("missing://ps2/AAAA-00001", "missing://ps2/AAAA-00002"), missing().toSet())
    }

    @Test
    fun theListsAreFetchedOnceADay() {
        val hour = 60L * 60 * 1000
        val now = 1000L * 24 * hour
        assertTrue(MissingGames.due(now, oldest = 0, tried = 0))
        assertFalse(MissingGames.due(now, oldest = now - 23 * hour, tried = 0))
        assertTrue(MissingGames.due(now, oldest = now - 24 * hour, tried = 0))
        // A fetch that failed is tried again after an hour.
        assertFalse(MissingGames.due(now, oldest = 0, tried = now - hour / 2))
        assertTrue(MissingGames.due(now, oldest = 0, tried = now - hour))
        // A clock set back does not stop it for good.
        assertTrue(MissingGames.due(now, oldest = now + 48 * hour, tried = now + hour))
    }
}
