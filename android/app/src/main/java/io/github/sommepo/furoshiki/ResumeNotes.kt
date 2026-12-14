// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import java.io.File
import org.json.JSONArray
import org.json.JSONObject

/**
 * The note written when a game is saved and quit (GameActivity): which file it was, when, the
 * newest time of the game's own saves then, and where those saves are. The game's start and the
 * shelf's marks both decide with [decide], the rule the desktop program has too
 * (Saves::DecideResume in shared/saves).
 */
object ResumeNotes {
    const val RESUME_SLOT = 99

    fun file(context: Context, console: String, gameId: String, path: String): File {
        val name = gameId.ifEmpty { File(path).name }.replace(Regex("[^A-Za-z0-9._-]"), "_")
        return File(Places.console(context, console, "states"), "resume/$name.json")
    }

    /** The newest time any save of this console was written: used where a core names no saves of the game's own. */
    fun newestSave(context: Context, console: String): Long =
        File(Places.savedata(context, console)).walkTopDown().filter { it.isFile }.maxOfOrNull { it.lastModified() } ?: 0L

    /**
     * The newest time a save of the game's own was written. [spots] are the lines the core
     * gives of where they are (GameNative.saveSpots); with none, the console's whole save folder.
     */
    fun newestSave(context: Context, console: String, spots: String): Long =
        if (spots.isBlank()) newestSave(context, console) else newest(spots)

    /** Tests replace this: the native library is not there in a unit test. */
    var newest: (String) -> Long = { GameNative.newestSave(it) }

    enum class Resume { NONE, OFFER, MANUAL }

    /**
     * The one rule. No state: the game starts as usual. A state with no note, another file's
     * note or saves that changed since is not offered by itself; the player may still ask for it.
     */
    fun decide(note: Boolean, notePath: String, noteSaves: Long, gamePath: String, state: Boolean, saves: Long): Resume = when {
        !state -> Resume.NONE
        !note || notePath != gamePath || noteSaves != saves -> Resume.MANUAL
        else -> Resume.OFFER
    }

    /** The note's text: [spots] as the core gave them, kept so that the shelf can look without the core. */
    fun text(path: String, savedMs: Long, savesMs: Long, spots: String): String {
        val saves = JSONArray()
        for (line in spots.lines()) {
            val parts = line.split('\t', limit = 3)
            if (parts.size == 3) saves.put(JSONObject().put("kind", parts[0].toIntOrNull() ?: 0).put("label", parts[1]).put("path", parts[2]))
        }
        return JSONObject().put("path", path).put("saved_ms", savedMs).put("saves_ms", savesMs).put("saves", saves).toString()
    }

    /** The spots a note names, as the lines [newest] takes; null for a note written before they were kept. */
    fun spotsOf(note: JSONObject): String? {
        val saves = note.optJSONArray("saves") ?: return null
        return (0 until saves.length()).mapNotNull { saves.optJSONObject(it) }
            .joinToString("") { "${it.optInt("kind")}\t${it.optString("label")}\t${it.optString("path")}\n" }
    }

    /** Written beside the note and moved over it: a note cut off would read as no note. */
    fun write(note: File, text: String) {
        note.parentFile?.mkdirs()
        val part = File.createTempFile("note-", ".part", note.parentFile)
        try {
            part.writeText(text)
            java.nio.file.Files.move(part.toPath(), note.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING)
        } finally {
            part.delete()
        }
    }

    /**
     * Whether a state is in the resume slot for the game: [states] is the console's states as
     * GameNative.listStates gives them. A state that names a game's ID is that game's; one named
     * after a file alone is the game's when the file's name is.
     */
    fun stateKept(states: JSONArray, gameId: String, path: String): Boolean {
        val name = File(path).name
        for (i in 0 until states.length()) {
            val one = states.optJSONObject(i) ?: continue
            if (one.optInt("slot") != RESUME_SLOT) continue
            val id = one.optString("id")
            val game = one.optString("game")
            if (id.isNotEmpty()) {
                if (id.equals(gameId, ignoreCase = true) || id == gameId.replace(Regex("[^A-Za-z0-9._-]"), "_")) return true
            } else if (game == name || (gameId.isNotEmpty() && game.equals(gameId, ignoreCase = true))) {
                return true
            }
        }
        return false
    }

    /**
     * When the state the next start of each game will offer was saved, by game id, for the
     * library's [games] (JSON objects with id, path and console). Games without one are left out.
     */
    fun offered(context: Context, games: List<JSONObject>): Map<String, Long> {
        val out = HashMap<String, Long>()
        val newestOfConsole = HashMap<String, Long>()
        val statesOfConsole = HashMap<String, JSONArray>()
        for (game in games) {
            val console = game.optString("console")
            if (console.isEmpty() || console == "switch" || console == "app") continue
            val note = file(context, console, game.optString("id"), game.optString("path"))
            if (!note.isFile) continue
            val json = runCatching { JSONObject(note.readText()) }.getOrNull() ?: continue
            val spots = spotsOf(json)
            val saves = if (spots.isNullOrBlank()) newestOfConsole.getOrPut(console) { newestSave(context, console) } else newest(spots)
            val states = statesOfConsole.getOrPut(console) {
                runCatching { JSONArray(String(listStates(Places.console(context, console, "states")), Charsets.UTF_8)) }.getOrDefault(JSONArray())
            }
            val kept = stateKept(states, game.optString("id"), game.optString("path"))
            if (decide(true, json.optString("path"), json.optLong("saves_ms"), game.optString("path"), kept, saves) == Resume.OFFER) {
                out[game.optString("id")] = json.optLong("saved_ms")
            }
        }
        return out
    }

    /** Tests replace this, as [newest]. */
    var listStates: (String) -> ByteArray = { GameNative.listStates(it) }
}
