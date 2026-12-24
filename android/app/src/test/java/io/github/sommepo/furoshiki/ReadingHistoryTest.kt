// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.store.ReaderDatabase.ReadingRecord
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** The lists that recorded reading is deleted from (history.js). */
@RunWith(RobolectricTestRunner::class)
class ReadingHistoryTest {
    private val own = listOf(
        ReadingRecord(3, "2026-12-21", "A", 300, 400, 500, 60_000),
        ReadingRecord(2, "2026-12-21", "A", 200, 250, 300, 60_000),
        ReadingRecord(1, "2026-12-20", "A", 100, 150, 90_000, 60_000),
        ReadingRecord(4, "2026-12-20", "B", 110, 160, 40, 60_000),
    )
    private val others = listOf(SharedStats.Day("2026-12-21", "A", "Alpha", 70, 1000), SharedStats.Day("2026-12-21", "C", "Gamma", 9, 1000))
    private fun rows(view: String, key: String = "", from: String = "") =
        ReadingHistory.rows(view, key, from, own, others, mapOf("A" to "", "B" to "Beta")).getJSONArray("rows").let { all -> List(all.length()) { all.getJSONObject(it) } }
    private fun JSONObject.brief() = "${getInt("kind")} ${getString("title").ifEmpty { getString("key") }} ${getLong("chars")} ${getJSONArray("own").length()}"

    @Test
    fun aPeriodsGamesTheMostReadFirst() {
        assertEquals(listOf("3 Alpha 90870 3", "3 Beta 40 1", "3 Gamma 9 0"), rows("games").map { it.brief() })
        assertEquals(listOf("3 Alpha 870 2", "3 Gamma 9 0"), rows("games", from = "2026-12-21").map { it.brief() })
    }

    @Test
    fun aPeriodsDaysTheLastFirstWithTheirGames() {
        assertEquals(listOf("4 Alpha, Gamma 879 2", "4 Alpha, Beta 90040 2"), rows("days").map { it.brief() })
        assertEquals(listOf("2026-12-21"), rows("days", from = "2026-12-21").map { it.getString("key") })
    }

    @Test
    fun theGraphsMonthsAndTheDaysOfOne() {
        fun graph(month: String) = ReadingHistory.rows("graph", month, "", own, others, mapOf("B" to "Beta"), "2026-12-23")
        val months = graph("")
        assertEquals(12, months.getJSONArray("rows").length())
        assertEquals(120_000, months.getLong("top"))
        val december = months.getJSONArray("rows").getJSONObject(11)
        assertEquals("2026-12 90919 2 23", december.run { "${getString("key")} ${getLong("chars")} ${getInt("days")} ${getInt("dots")}" })
        assertEquals("[\"Alpha\",\"Beta\",\"Gamma\"]", december.getJSONArray("games").let { all -> List(all.length()) { "\"${all.getJSONObject(it).getString("title")}\"" } }.joinToString(",", "[", "]"))
        assertEquals(0, months.getJSONArray("rows").getJSONObject(0).getInt("dots"))
        val days = graph("2026-12").getJSONArray("rows")
        assertEquals(31, days.length())
        assertEquals("2026-12-21 879 1", days.getJSONObject(20).run { "${getString("key")} ${getLong("chars")} ${getInt("dots")}" })
    }

    @Test
    fun aGamesDaysWithTheirSessionsAndOtherDevicesApart() {
        val rows = rows("game", "A")
        assertEquals(listOf(0, 1, 1, 2, 1), rows.map { it.getInt("kind") })
        assertEquals(listOf(false, true, true, false, false), rows.map { it.getBoolean("under") })
        assertEquals(800, rows[0].getLong("chars"))
        assertEquals("[[3,\"2026-12-21\"],[2,\"2026-12-21\"]]", rows[0].getJSONArray("own").toString())
        assertEquals(0, rows[3].getJSONArray("own").length())
        assertTrue(rows[4].getBoolean("fast"))
        assertFalse(rows[0].getBoolean("fast"))
    }

    @Test
    fun aDaysGames() {
        assertEquals(listOf("0 Alpha 90000 1", "1 Alpha 90000 1", "0 Beta 40 1", "1 Beta 40 1"), rows("day", "2026-12-20").map { it.brief() })
    }
}
