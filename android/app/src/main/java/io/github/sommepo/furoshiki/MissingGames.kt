// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.util.Log
import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.ScriptStore
import io.github.sommepo.furoshiki.reader.replaceText
import java.io.File
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.concurrent.thread
import org.json.JSONArray
import org.json.JSONObject

/**
 * The games with a published script that are not in the library, for the shelf to show beside those
 * that are (Settings › Library, off at first). Which they are is `shared/library/missing_games.h`'s
 * rule. The published lists are kept in `script-lists/<console>.json` as they were last fetched, by
 * this and by the Game scripts screen, and fetched again after a day.
 */
object MissingGames {
    private const val KEY = "missing_games"
    private const val DAY_MS = 24L * 60 * 60 * 1000
    private const val RETRY_MS = 60L * 60 * 1000

    /** On a game of [list]: it is not in the library. */
    const val MISSING = "missing"

    fun shown(context: Context): Boolean = context.getSharedPreferences("home", Context.MODE_PRIVATE).getBoolean(KEY, false)

    fun show(context: Context, on: Boolean) =
        context.getSharedPreferences("home", Context.MODE_PRIVATE).edit().putBoolean(KEY, on).apply()

    private fun kept(context: Context, key: String) = File(context.filesDir, "script-lists/$key.json")

    /** The published list of [key]'s scripts, just fetched, kept for the next look. */
    fun keep(context: Context, key: String, list: ByteArray) {
        runCatching {
            val file = kept(context, key)
            file.parentFile?.mkdirs()
            file.replaceText(list.toString(Charsets.UTF_8))
        }.onFailure { Log.w("Furoshiki", "$key: the script list was not kept: ${it.message}") }
    }

    private class Read(val at: Long, val entries: List<ScriptStore.Entry>)
    private val read = HashMap<String, Read>()

    /** [key]'s list as kept, read again only when its file changed. */
    private fun entries(context: Context, key: String): List<ScriptStore.Entry> = synchronized(read) {
        val file = kept(context, key)
        val at = file.lastModified()
        if (at == 0L) return emptyList()
        read[key]?.takeIf { it.at == at }?.let { return it.entries }
        val entries = runCatching { ScriptStore.parseIndex(file.readBytes()) }.getOrDefault(emptyList())
        read[key] = Read(at, entries)
        entries
    }

    private val fetching = AtomicBoolean(false)
    @Volatile private var triedAt = 0L

    /** Whether lists last fetched at [oldest] (0: never) are fetched again at [now], after a try at [tried]. */
    internal fun due(now: Long, oldest: Long, tried: Long): Boolean =
        now - oldest !in 0 until DAY_MS && now - tried !in 0 until RETRY_MS

    /**
     * Fetches the lists again when they are a day old, and calls [changed] when that brought other
     * lists. Unless [asked] for by the user, only where [UnaskedDownloads] says so.
     */
    fun refresh(context: Context, asked: Boolean = false, changed: () -> Unit) {
        val app = context.applicationContext
        val keys = GameScriptsActivity.LISTS.keys.filter { it in Places.CORES }
        val oldest = keys.map { kept(app, it).lastModified() }.filter { it > 0 }.minOrNull() ?: 0L
        if (!due(System.currentTimeMillis(), oldest, if (asked) 0L else triedAt)) return
        if (!asked && !UnaskedDownloads.allowed(app)) return
        if (!fetching.compareAndSet(false, true)) return
        triedAt = System.currentTimeMillis()
        thread(name = "ScriptLists") {
            var news = false
            try {
                for (key in keys) {
                    val address = "${GameScriptsActivity.ROOT}/${GameScriptsActivity.LISTS.getValue(key)}/index.json"
                    runCatching {
                        val list = ScriptStore.fetcher(address)
                        ScriptStore.parseIndex(list) // throws on what is not a list
                        val before = runCatching { kept(app, key).readBytes() }.getOrNull()
                        keep(app, key, list)
                        if (before == null || !before.contentEquals(list)) news = true
                    }.onFailure {
                        // A console whose scripts the repository does not have (yet).
                        if (it is ScriptStore.NotThere) news = kept(app, key).delete() || news
                        else Log.w("Furoshiki", "$key: no script list: ${it.message}")
                    }
                }
            } finally {
                fetching.set(false)
            }
            if (news) changed()
        }
    }

    /** All PC engines' games are PC games, whichever core plays them. */
    private fun placeOf(key: String) = if (Places.isPcEngine(key)) "pc" else key

    /** The missing games as [ScanService] writes a console's games, each with [MISSING]. */
    fun list(context: Context): JSONArray {
        val records = ScanService.records(context)
        val published = GameScriptsActivity.LISTS.keys.filter { it in Places.CORES }.flatMap { key -> entries(context, key).map { key to it } }
        val held = ArrayList<Pair<String, String>>()
        for (key in Places.libraryKeys(context)) {
            // The lists still have the games that the user took off the shelf, which stay off it.
            val games = runCatching { JSONArray(Places.gamesFile(context, key).readText()) }.getOrNull() ?: continue
            for (i in 0 until games.length()) games.optJSONObject(i)?.optString("id")?.let { held.add(placeOf(key) to it) }
        }
        val out = JSONArray()
        for (at in NativeLogic.missingGames(
            Array(published.size) { placeOf(published[it].first) },
            Array(published.size) { published[it].second.id },
            Array(published.size) { published[it].second.title },
            Array(published.size) { records[published[it].second.id].orEmpty() },
            Array(held.size) { held[it].first },
            Array(held.size) { held[it].second },
            Array(held.size) { records[held[it].second].orEmpty() },
        )) {
            val (key, entry) = published[at]
            val title = NativeLogic.withoutDisc(entry.title)
            val game = JSONObject().put("id", entry.id).put("title", title).put("path", "missing://$key/${entry.id}")
                .put("script", true).put(MISSING, true).put("console", key)
                .put("system", Places.ENGINES[key] ?: Places.fullName(key)).put("short", Places.ENGINES[key] ?: Places.shortName(key))
            Covers.of(context, key, entry.id, File(Places.console(context, key, "covers"), "-"))?.let { game.put("cover", it.path) }
            val spine = Covers.spineOf(context, key, entry.id)
            if (spine != null) game.put("spine", spine.path)
            else if (!hasSpine(context, entry.id)) Spines.drawn(context, key, entry.id, title)?.let { game.put("drawn", it.path) }
            out.put(game)
        }
        return out
    }

    @Volatile private var withSpine: Set<String>? = null

    /** Whether the app has a picture of the game's spine built in (titles.json). */
    private fun hasSpine(context: Context, id: String): Boolean {
        val ids = withSpine ?: runCatching {
            val all = JSONObject(context.assets.open("front/titles.json").bufferedReader().use { it.readText() })
            all.keys().asSequence().filter { all.getJSONObject(it).optString("spine").isNotEmpty() }.toSet()
        }.getOrDefault(emptySet()).also { withSpine = it }
        return id in ids
    }
}
