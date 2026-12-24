// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.store.ReaderDatabase
import org.json.JSONArray
import org.json.JSONObject

/**
 * Recorded reading as history.js lists it: a period's games or days, a game's days and sessions, or
 * one day's games. How records become rows is shared/stats/reading_history.h, which the desktop has too.
 */
object ReadingHistory {
    const val GAME = 3
    const val DAY = 4
    private const val DOTS = 30 // of a column of the graph

    private class Record(
        val day: String, val game: String, val session: Long, val started: Long, val last: Long,
        val chars: Long, val ms: Long, val other: Boolean,
    )

    /**
     * [view] is `games`, `days`, `game`, `day` or `graph`, [key] the game's ID or the day, [from] the period's first
     * day or empty. Each row has its kind (0 a group, 1 a session, 2 another device, 3 a game, 4 a day with
     * its games' names as its title, the most read first), its figures, and `own`: the sessions and days that deleting it takes out.
     * The graph's rows are its columns: the months, or the days of the month [key], each with the dots lit and its games.
     */
    fun rows(
        view: String, key: String, from: String, own: List<ReaderDatabase.ReadingRecord>,
        others: List<SharedStats.Day>, titles: Map<String, String>, today: String = java.time.LocalDate.now().toString(),
    ): JSONObject {
        val names = HashMap(titles)
        for (one in others) if (names[one.game].isNullOrEmpty()) names[one.game] = one.title
        // Another device's games by day; two devices' reading of the same day is one row.
        val elsewhere = others.groupBy { it.day to it.game }.map { (at, all) ->
            Record(at.first, at.second, 0, 0, 0, all.sumOf { it.chars }, all.sumOf { it.activeMs }, true)
        }
        val records = (own.map { Record(it.day, it.game, it.session, it.started, it.lastActivity, it.characters, it.activeMs, false) } + elsewhere)
            .filter {
                it.day >= from && when (view) {
                    "game" -> it.game == key
                    "day" -> it.day == key
                    else -> true
                }
            }
            .sortedByDescending { it.day }
        val out = JSONArray()
        if (view == "graph") {
            val first = records.lastOrNull()?.day ?: ""
            val last = maxOf(today, records.firstOrNull()?.day ?: "")
            val columns = NativeLogic.graphColumns(first, last, key)
            val by = records.groupBy { if (key.isEmpty()) it.day.take(7) else it.day }
            val top = NativeLogic.graphTop(columns.maxOfOrNull { by[it]?.sumOf { one -> one.chars } ?: 0L } ?: 0L)
            for (column in columns) {
                val all = by[column].orEmpty()
                val chars = all.sumOf { it.chars }
                val games = all.groupBy { it.game }.map { (game, of) -> game to of.sumOf { it.chars } }
                    .sortedWith(compareByDescending<Pair<String, Long>> { it.second }.thenBy { it.first })
                out.put(
                    JSONObject().put("key", column).put("chars", chars).put("ms", all.sumOf { it.ms })
                        .put("days", all.distinctBy { it.day }.size).put("dots", NativeLogic.graphDots(chars, top, DOTS))
                        .put("games", JSONArray().apply {
                            for ((game, read) in games) put(JSONObject().put("title", names[game].orEmpty().ifEmpty { game }).put("chars", read))
                        })
                )
            }
            return JSONObject().put("rows", out).put("top", top).put("tall", DOTS)
        }
        fun add(kind: Int, by: String, under: Boolean, all: List<Record>, title: String = names[by] ?: "") {
            val chars = all.sumOf { it.chars }
            val ms = all.sumOf { it.ms }
            val mine = all.filter { !it.other }
            out.put(
                JSONObject().put("kind", kind).put("key", by).put("title", title).put("under", under)
                    .put("chars", chars).put("ms", ms).put("fast", NativeLogic.isTooFast(chars, ms))
                    .put("ownChars", mine.sumOf { it.chars }).put("others", all.size > mine.size)
                    .put("day", all[0].day).put("started", all[0].started).put("last", all[0].last)
                    .put("own", JSONArray().apply { for (one in mine) put(JSONArray().put(one.session).put(one.day)) })
            )
        }
        if (view == "games") {
            for ((game, all) in records.groupBy { it.game }.entries.sortedByDescending { entry -> entry.value.sumOf { it.chars } }) {
                add(GAME, game, false, all)
            }
        } else if (view == "days") {
            for ((day, all) in records.groupBy { it.day }) {
                val read = all.groupBy { it.game }.entries.sortedByDescending { entry -> entry.value.sumOf { it.chars } }
                add(DAY, day, false, all, read.joinToString(", ") { names[it.key].orEmpty().ifEmpty { it.key } })
            }
        } else {
            val byGame = view == "day"
            val keys = Array(records.size) { if (byGame) records[it].game else records[it].day }
            for (row in NativeLogic.historyRows(keys, BooleanArray(records.size) { records[it].other }, byGame)) {
                add(row[0], keys[row[2]], row[1] == 1, row.drop(2).map { records[it] })
            }
        }
        return JSONObject().put("rows", out).put("title", names[key] ?: "").put("days", records.map { it.day }.distinct().size)
    }
}
