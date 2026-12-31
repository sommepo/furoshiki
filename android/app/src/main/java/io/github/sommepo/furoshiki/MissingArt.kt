// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.util.Log
import kotlin.concurrent.thread
import org.json.JSONArray
import org.json.JSONObject

/**
 * Settings › Library, *Set box art for supported games not in library* › *Find automatically*: the
 * covers and spines of those games looked for one after another, as the Game scripts page does. Only when it is
 * chosen: nothing else looks for the box art of a game that is not in the library.
 */
object MissingArt {
    private var run = 0
    private var done = 0
    private var total = 0

    /** How far it is, as the page's row says it: `{done, total}`, a total of 0 while nothing is looked for. */
    @Synchronized
    fun work(): String = JSONObject().put("done", done).put("total", total).toString()

    @Synchronized
    fun stop() {
        run++
        done = 0
        total = 0
    }

    /** Looks for the art of [games] (`[{id, console, title}]`). [step] is called after each, [ended] with how many got a cover. */
    fun find(context: Context, games: JSONArray, step: () -> Unit, ended: (Int, Int) -> Unit) {
        val app = context.applicationContext
        val mine = synchronized(this) {
            if (total > 0 || games.length() == 0) return
            done = 0
            total = games.length()
            ++run
        }
        thread(name = "MissingArt") {
            var found = 0
            for (i in 0 until games.length()) {
                val game = games.optJSONObject(i) ?: continue
                val key = game.optString("console")
                val id = game.optString("id")
                runCatching {
                    val spine = Covers.spineOf(app, key, id) == null
                    if (Covers.fetch(app, key, id, java.io.File("/$id"), game.optString("title"), wantSpine = spine) != null) found++
                }.onFailure { Log.w("Furoshiki", "box art of $id was not looked for", it) }
                synchronized(this) {
                    if (run != mine) return@thread
                    done = i + 1
                }
                step()
            }
            synchronized(this) {
                if (run != mine) return@thread
                done = 0
                total = 0
            }
            ended(found, games.length())
        }
    }
}
