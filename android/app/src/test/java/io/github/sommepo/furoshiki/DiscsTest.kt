// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.TestData
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** A game on several discs is one title: the cases of shared/testdata/discs.json. */
@RunWith(RobolectricTestRunner::class)
class DiscsTest {
    private val cases = TestData.read("discs")

    private fun each(name: String, run: (JSONObject) -> Unit) {
        val list = cases.getJSONArray(name)
        assertTrue("$name has cases", list.length() > 0)
        for (i in 0 until list.length()) run(list.getJSONObject(i))
    }

    @Test
    fun theDiscsNumberAndTheNameWithoutIt() {
        each("names") {
            val name = it.getString("name")
            assertEquals(name, it.getInt("number"), NativeLogic.discNumber(name))
            assertEquals(name, it.getString("without"), NativeLogic.withoutDisc(name))
        }
        each("keys") { assertEquals(it.getString("key"), NativeLogic.discGroupKey(it.getString("path"))) }
    }

    @Test
    fun aGamesDiscsAreOneEntry() = each("join") { case ->
        val files = case.getJSONArray("files")
        val records = HashMap<String, String>()
        val found = JSONArray()
        for (i in 0 until files.length()) {
            val file = files.getJSONObject(i)
            file.getString("record").takeIf { it.isNotEmpty() }?.let { records["ID$i"] = it }
            found.put(JSONObject().put("id", "ID$i").put("title", "T").put("path", file.getString("path")))
        }
        val listed = ScanService.oneEntryAGame(found, records)
        val games = case.getJSONArray("games")
        assertEquals(case.getString("what"), games.length(), listed.length())
        for (g in 0 until games.length()) {
            val want = games.getJSONArray(g).let { game -> List(game.length()) { files.getJSONObject(game.getInt(it)).getString("path") } }
            val first = listed.getJSONObject(g).getString("path")
            assertEquals(case.getString("what"), want[0], first)
            assertEquals(case.getString("what"), want, ScanService.discsOf(listed, first))
        }
    }

    /** The entry is the first disc's, without the disc in its title, and takes the art any disc has. */
    @Test
    fun theEntryOfAJoinedGame() {
        fun entry(name: String, title: String) = JSONObject().put("path", "/g/$name").put("title", title).put("id", "X")
        val one = ScanService.oneEntryAGame(
            JSONArray()
                .put(entry("Aconcagua (Japan) (Disc 2).cue", "Aconcagua (Disc 2)").put("cover", "/c/2.jpg"))
                .put(entry("Aconcagua (Japan) (Disc 1).cue", "Aconcagua (Disc 1)"))
        )
        assertEquals(1, one.length())
        val aconcagua = one.getJSONObject(0)
        assertEquals("Aconcagua", aconcagua.getString("title"))
        assertEquals("/g/Aconcagua (Japan) (Disc 1).cue", aconcagua.getString("path"))
        assertEquals("/c/2.jpg", aconcagua.getString("cover"))
        assertEquals(2, aconcagua.getInt("discs"))
    }
}
