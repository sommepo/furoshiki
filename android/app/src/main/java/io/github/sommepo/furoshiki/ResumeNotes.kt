// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import io.github.sommepo.furoshiki.reader.NativeLogic
import java.io.File
import org.json.JSONArray
import org.json.JSONObject

/**
 * The note written when a game is saved and quit (GameActivity): which file it was (of a game on
 * several discs, the disc that was in, which the next start is with), when, the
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
     * [measured] is false for a note written when the core did not say where the game's saves are
     * and it says so now ([measured] below): [noteSaves] is then of other files than [saves], and
     * the saves must not be newer than the note itself ([noteSaved]), to two seconds. Notes of
     * versions before 0.8 can hold the saves' time one millisecond off.
     */
    fun decide(
        note: Boolean, notePath: String, noteSaves: Long, gamePath: String, state: Boolean, saves: Long,
        noteSaved: Long = 0, measured: Boolean = true,
    ): Resume = when {
        !state -> Resume.NONE
        !note || notePath != gamePath -> Resume.MANUAL
        if (measured) kotlin.math.abs(noteSaves - saves) > 1 else saves > noteSaved + 2000 -> Resume.MANUAL
        else -> Resume.OFFER
    }

    /** What to do about the place in a game that has gone out of sight without being quit ([left]). */
    enum class Left { SAVE, WAIT, LEAVE }

    /** Played less than this since the start, there is no place to keep yet. */
    const val LEAST_PLAYED_MS = 30_000L

    /** Played less than this, a place kept before that the player did not take is not replaced unasked. */
    const val REPLACES_AFTER_MS = 10 * 60_000L

    /**
     * Whether the place is saved without being asked for, as Android may end a game that is out of
     * sight and take everything since its last save with it. [away]: nothing of the game is to be
     * seen and none of the app's own screens is in front of it. [ending]: it is being quit, which
     * saves the place itself. [undecided]: the place kept before is still to be offered or loaded.
     * [busy]: the core is at another state, which the player asked for. [older]: a place is kept that
     * the player went on without; a look at a game's title must not cost it, so [playedMs] decides.
     */
    fun left(away: Boolean, ending: Boolean, undecided: Boolean, busy: Boolean, older: Boolean, playedMs: Long): Left = when {
        !away || ending || undecided -> Left.LEAVE
        playedMs < (if (older) REPLACES_AFTER_MS else LEAST_PLAYED_MS) -> Left.LEAVE
        busy -> Left.WAIT
        else -> Left.SAVE
    }

    /**
     * The saves' time a note written with the game still running has: as measured [before] the state
     * was written, unless the game stood still all along ([still]) and the core has only written
     * down since what the state has too ([after]). A game played on meanwhile may have made a save
     * that the state is older than, and the note must not vouch for it.
     */
    fun savesAsLeft(before: Long, after: Long, still: Boolean): Long = if (still) after else before

    /** Whether the note's saves were found as they are now, with [spots] (as [newestSave] takes them). */
    fun measured(note: JSONObject, spots: String): Boolean = spotsOf(note).isNullOrBlank() == spots.isBlank()

    /**
     * Where a DS game's save is, as a line of [newest]: the game file's name with ".sav", in
     * [saves]. For a note that does not say it (Saves::DsSave in shared/saves).
     */
    fun dsSave(saves: String, path: String): String = "1\t\t$saves/${File(path).nameWithoutExtension}.sav\n"

    /**
     * The note's text: [spots] as the core gave them, kept so that the shelf can look without the
     * core, and [id], the ID of the disc that was in, which the state is named by.
     */
    fun text(path: String, savedMs: Long, savesMs: Long, spots: String, id: String = ""): String {
        val saves = JSONArray()
        for (line in spots.lines()) {
            val parts = line.split('\t', limit = 3)
            if (parts.size == 3) saves.put(JSONObject().put("kind", parts[0].toIntOrNull() ?: 0).put("label", parts[1]).put("path", parts[2]))
        }
        return JSONObject().put("path", path).put("saved_ms", savedMs).put("saves_ms", savesMs).put("saves", saves).put("id", id).toString()
    }

    /** The spots a note names, as the lines [newest] takes; null for a note written before they were kept. */
    fun spotsOf(note: JSONObject): String? {
        val saves = note.optJSONArray("saves") ?: return null
        return (0 until saves.length()).mapNotNull { saves.optJSONObject(it) }
            .joinToString("") { "${it.optInt("kind")}\t${it.optString("label")}\t${it.optString("path")}\n" }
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
            var spots = spotsOf(json)
            if (spots.isNullOrBlank() && console == "nds") spots = dsSave(Places.savedata(context, console), json.optString("path"))
            val saves = if (spots.isNullOrBlank()) newestOfConsole.getOrPut(console) { newestSave(context, console) } else newest(spots)
            val states = statesOfConsole.getOrPut(console) {
                runCatching { JSONArray(String(listStates(Places.console(context, console, "states")), Charsets.UTF_8)) }.getOrDefault(JSONArray())
            }
            // The file the next start is with: of a game on several discs, the disc that was in.
            val listed = game.optString("path")
            val discs = game.optJSONArray("paths")?.let { all -> (0 until all.length()).map { all.optString(it) } }.orEmpty()
            val start = if (discs.size > 1) startDisc(discs, keptDisc(context, listed), game.optString("id")) else listed
            // A state is named by the ID of the disc it was saved on.
            val id = json.optString("id").takeIf { start != listed && it.isNotEmpty() } ?: game.optString("id")
            val decided = decide(
                true, json.optString("path"), json.optLong("saves_ms"), start, stateKept(states, id, start), saves,
                json.optLong("saved_ms"), measured(json, spots.orEmpty()),
            )
            if (decided == Resume.OFFER) {
                out[game.optString("id")] = json.optLong("saved_ms")
            }
        }
        return out
    }

    private const val DISCS = "discs"

    private fun discKey(path: String) = "disc:" + discGroup(path)

    /**
     * Keeps [disc] for the next start of its game. Written now, in a file only the game's process
     * writes: the process is ended as the game is quit (an apply() never reached the disk), and
     * the home page's process keeps its own settings in memory and writes them back whole.
     */
    fun keepDisc(context: Context, disc: String) {
        context.getSharedPreferences(DISCS, Context.MODE_PRIVATE).edit().putString(discKey(disc), disc).commit()
    }

    /** The disc kept for the game that [path] is a disc of, or null; read again when the game's process wrote it. */
    @Suppress("DEPRECATION")
    fun keptDisc(context: Context, path: String): String? =
        context.getSharedPreferences(DISCS, Context.MODE_MULTI_PROCESS).getString(discKey(path), null)

    /** The disc of [discs] a game starts with: the one kept, but the first for a game that always boots its install disc. */
    fun startDisc(discs: List<String>, kept: String?, gameId: String): String =
        kept?.takeIf { it in discs && !bootsFirstDisc(gameId) } ?: discs[0]

    /** Tests replace this, as [newest]. */
    var discGroup: (String) -> String = { NativeLogic.discGroupKey(it) }

    /** Tests replace this, as [newest]. */
    var bootsFirstDisc: (String) -> Boolean = { GameNative.requiresBootDisc(it) }

    /** Tests replace this, as [newest]. */
    var listStates: (String) -> ByteArray = { GameNative.listStates(it) }
}
