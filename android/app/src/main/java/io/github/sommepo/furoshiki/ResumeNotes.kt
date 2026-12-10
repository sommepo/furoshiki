// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import java.io.File
import org.json.JSONObject

/**
 * The note written when a game is saved and quit (GameActivity): which file it was, when, and
 * the newest time of the console's saves then. The game page and the shelf mark a game whose
 * state the next start will offer.
 */
object ResumeNotes {
    fun file(context: Context, console: String, gameId: String, path: String): File {
        val name = gameId.ifEmpty { File(path).name }.replace(Regex("[^A-Za-z0-9._-]"), "_")
        return File(Places.console(context, console, "states"), "resume/$name.json")
    }

    /** The newest time any save of this console was written: a save newer than the state forbids the state. */
    fun newestSave(context: Context, console: String): Long =
        File(Places.savedata(context, console)).walkTopDown().filter { it.isFile }.maxOfOrNull { it.lastModified() } ?: 0L

    /**
     * When the state the next start of each game will offer was saved, by game id, for the
     * library's [games] (JSON objects with id, path and console). Games without one are left out.
     */
    fun offered(context: Context, games: List<JSONObject>): Map<String, Long> {
        val out = HashMap<String, Long>()
        val newest = HashMap<String, Long>()
        for (game in games) {
            val console = game.optString("console")
            if (console.isEmpty() || console == "switch" || console == "app") continue
            val note = file(context, console, game.optString("id"), game.optString("path"))
            if (!note.isFile) continue
            val json = runCatching { JSONObject(note.readText()) }.getOrNull() ?: continue
            if (json.optString("path") != game.optString("path")) continue
            val saves = newest.getOrPut(console) { newestSave(context, console) }
            if (json.optLong("saves_ms") != saves) continue
            out[game.optString("id")] = json.optLong("saved_ms")
        }
        return out
    }
}
