// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.util.Log
import androidx.preference.PreferenceManager
import io.github.sommepo.furoshiki.reader.replaceText
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import kotlin.random.Random

/**
 * The CRT filter preview's picture: a screenshot VNDB has of a game in the library on its own
 * console, or the one shared/art/preview.json names. It is downloaded when the page asks for it, kept in
 * files/preview, one for all consoles and one for each console asked for, and only while VNDB is on
 * among the box art sources. The desktop has the same
 * rules in home/src/preview_shots.cpp.
 */
object PreviewShots {
    /**
     * A game that may lend its screenshot, the last read first. [platform] is VNDB's name of its console;
     * [strict]: only screenshots of that console, not of the game's other releases.
     */
    data class Game(val title: String, val english: String, val vndb: String, val platform: String, val strict: Boolean = false)

    data class Pick(val url: String, val platform: String, val nsfw: Boolean = false)

    /** An entry's screenshots of one platform: how good they are, and those of them not rated safe. */
    internal class Shots(val kind: Int, val urls: List<String>, val unsafe: Set<String>)

    /** A picture that is kept, and how its platform's are drawn. */
    class Shot(val file: File, val lines: Int, val square: Boolean)

    private const val MOST_GAMES = 12
    private const val MOST_POOL = 100
    private const val MOST_PAGES = 4
    private const val MOST_NAMED = 3
    private const val ALLOW_NSFW = "crt_allow_nsfw"
    private const val MOST_WIDE = 1280
    internal const val FIELDS = "screenshots{url,sexual,violence,release{platforms,languages.lang}}"

    /**
     * An entry's screenshots of [platform], of the best kind it has: 3 from a release in Japanese
     * alone, 2 from one with Japanese in it, 1 from any other. Only those rated safe without [nsfw].
     * With an empty [platform], of any release but the two-screen handhelds'.
     */
    internal fun shotsOf(entry: JSONObject, platform: String, nsfw: Boolean): Shots {
        var best = 0
        var urls = ArrayList<String>()
        val flagged = HashSet<String>()
        val shots = entry.optJSONArray("screenshots") ?: return Shots(0, urls, flagged)
        for (i in 0 until shots.length()) {
            val shot = shots.optJSONObject(i) ?: continue
            val release = shot.optJSONObject("release") ?: continue
            // A picture without a rating counts as flagged.
            val unsafe = shot.optDouble("sexual", 1.0) > 0 || shot.optDouble("violence", 1.0) > 0
            if (unsafe && !nsfw) continue
            val platforms = release.optJSONArray("platforms") ?: continue
            val on = (0 until platforms.length()).map { platforms.optString(it) }
            if (if (platform.isEmpty()) on.isEmpty() || "n3d" in on || "nds" in on else platform !in on) continue
            val languages = release.optJSONArray("languages") ?: JSONArray()
            val japanese = (0 until languages.length()).any { languages.optJSONObject(it)?.optString("lang") == "ja" }
            val kind = if (!japanese) 1 else if (languages.length() > 1) 2 else 3
            if (kind > best) { best = kind; urls = ArrayList() }
            if (unsafe) flagged.add(shot.optString("url"))
            if (kind == best) urls.add(shot.optString("url"))
        }
        return Shots(best, urls, flagged)
    }

    /**
     * The screenshot shown at first, always a safe one: one of the game's console before one of its other
     * releases, Japanese before another language, then a game with several before one with a single one (often its title screen), then the games' own order.
     */
    internal fun pick(games: List<Game>, entries: JSONArray): Pick? {
        var best: Pick? = null
        var bestRank = 0
        for (game in games) {
            if (game.vndb.isEmpty()) continue
            for (i in 0 until entries.length()) {
                val entry = entries.optJSONObject(i)?.takeIf { it.optString("id") == game.vndb } ?: continue
                var shots = shotsOf(entry, game.platform, nsfw = false)
                val own = shots.urls.isNotEmpty()
                if (!own && !game.strict) shots = shotsOf(entry, "", nsfw = false)
                val rank = if (shots.urls.isEmpty()) 0 else (if (own) 10 else 0) + shots.kind * 2 + (if (shots.urls.size > 1) 1 else 0)
                if (rank > bestRank) { bestRank = rank; best = Pick(shots.urls[shots.urls.size / 2], game.platform) }
            }
        }
        return best
    }

    /**
     * Any other screenshot than [now]: a game at random, then one of its console, or of its other
     * releases where its console has none. Null when none is left.
     */
    internal fun pickAnother(games: List<Game>, entries: JSONArray, nsfw: Boolean, now: String, random: Random): Pick? {
        val byId = (0 until entries.length()).mapNotNull { entries.optJSONObject(it) }.associateBy { it.optString("id") }
        return games.mapNotNull { game ->
            val entry = byId[game.vndb] ?: return@mapNotNull null
            (if (game.strict) listOf(game.platform) else listOf(game.platform, "")).firstNotNullOfOrNull { platform ->
                val shots = shotsOf(entry, platform, nsfw)
                shots.urls.filter { it != now }.map { Pick(it, game.platform, it in shots.unsafe) }.takeIf { it.isNotEmpty() }
            }
        }.randomOrNull(random)?.random(random)
    }

    private fun prefs(context: Context) = PreferenceManager.getDefaultSharedPreferences(context)

    /** Whether another screenshot may be one that is not rated safe. */
    fun nsfw(context: Context): Boolean = prefs(context).getBoolean(ALLOW_NSFW, false)

    /** Switched off, a kept screenshot that is not rated safe goes. True when one went. */
    fun setNsfw(context: Context, on: Boolean): Boolean {
        prefs(context).edit().putBoolean(ALLOW_NSFW, on).apply()
        // Without the lock, which a download holds: kept() passes over such a one that comes late.
        if (on) return false
        var gone = false
        for (file in folder(context).listFiles { file -> file.extension == "json" }.orEmpty()) {
            val platform = file.nameWithoutExtension.let { if (it == "index") "" else it }
            if (!index(context, platform).optBoolean("nsfw")) continue
            file.delete()
            picture(context, platform).delete()
            gone = true
        }
        return gone
    }

    private fun folder(context: Context) = File(context.filesDir, "preview")

    private fun table(context: Context) =
        JSONObject(context.assets.open("front/preview.json").bufferedReader().use { it.readText() })

    /** The files of a platform's picture; an empty [platform]: the one for all consoles. */
    private fun picture(context: Context, platform: String) = File(folder(context), platform.ifEmpty { "all" } + ".jpg")
    private fun indexFile(context: Context, platform: String) = File(folder(context), platform.ifEmpty { "index" } + ".json")
    private fun index(context: Context, platform: String) =
        runCatching { JSONObject(indexFile(context, platform).readText()) }.getOrDefault(JSONObject())

    // The number goes up when the rules above change, so that a kept picture is looked for again.
    private fun nameOf(games: List<Game>) = "2\n" + games.joinToString("\n") { it.platform + " " + it.vndb.ifEmpty { it.title } }

    /** The picture kept from before, or null. */
    @Synchronized
    fun kept(context: Context, platform: String = ""): Shot? {
        val file = picture(context, platform).takeIf { it.isFile } ?: return null
        val index = index(context, platform)
        if (index.optBoolean("nsfw") && !nsfw(context)) return null
        val how = table(context).getJSONObject("platforms").optJSONObject(index.optString("platform")) ?: return null
        return Shot(file, how.optInt("lines", 480), how.optBoolean("square"))
    }

    /** Looks for a picture where none is kept for these [games], the last read first. True when another is kept now. */
    @Synchronized
    fun look(context: Context, games: List<Game>, platform: String = ""): Boolean {
        if (!ArtSources.load(context).vndb || !hasOne(context, platform)) return false
        val wanted = usable(context, games, platform).take(MOST_GAMES)
        if (kept(context, platform) != null && index(context, platform).optString("games") == nameOf(wanted)) return false
        val answer = runCatching { find(wanted) }.onFailure { Log.i("Furoshiki", "CRT preview: VNDB: ${it.message}") }
        val found = answer.getOrNull()
        if (found != null && keep(context, found, nameOf(wanted), platform)) return true
        val table = table(context)
        val first = platform.ifEmpty { table.getString("first") }
        return keep(context, Pick(table.getJSONObject("platforms").getJSONObject(first).getString("url"), first),
            // Where VNDB did not answer, the games are looked for again next time.
            if (answer.isSuccess) nameOf(wanted) else "?", platform)
    }

    /** Whether the table has a screenshot for that platform, or for all of them. */
    fun hasOne(context: Context, platform: String) =
        platform.isEmpty() || table(context).getJSONObject("platforms").optJSONObject(platform)?.has("url") == true

    /**
     * The games of consoles that take screenshots (the two-screen handhelds take none); with a
     * [platform], its own games, and only its own screenshots of them.
     */
    private fun usable(context: Context, games: List<Game>, platform: String): List<Game> {
        val platforms = table(context).getJSONObject("platforms")
        if (platform.isNotEmpty()) return games.filter { it.platform == platform }.map { it.copy(strict = true) }
        return games.filter { platforms.optJSONObject(it.platform)?.has("url") == true }
    }

    /** What VNDB said for [another], kept while the app runs. */
    private class Found(val games: String, var pool: List<Game>, var entries: JSONArray, var wellKnown: Int)

    private var found: Found? = null

    /** Another screenshot at random, of a game of the library or else of a well-known one. True when it is kept. */
    @Synchronized
    fun another(context: Context, games: List<Game>, platform: String = ""): Boolean {
        if (!ArtSources.load(context).vndb || !hasOne(context, platform)) return false
        val usable = usable(context, games, platform)
        val name = nameOf(usable.take(MOST_GAMES))
        return runCatching {
            val have = found?.takeIf { it.games == platform + name } ?: run {
                val pool = usable.filter { it.vndb.isNotEmpty() }.take(MOST_POOL)
                val entries = if (pool.isEmpty()) JSONArray() else ArtFinder.vndbEntries(idsOf(pool), FIELDS)
                Found(platform + name, pool, entries, 0).also { found = it }
            }
            val now = index(context, platform).optString("url")
            // Few of VNDB's entries have a screenshot of a given console: well-known games are taken in
            // a hundred at a time, another hundred with each screenshot asked for, so that they vary.
            var pick = if (have.wellKnown in 1 until MOST_PAGES) null else pickAnother(have.pool, have.entries, nsfw(context), now, Random.Default)
            while (pick == null && have.wellKnown < MOST_PAGES) {
                val platforms = table(context).getJSONObject("platforms")
                val from = platform.ifEmpty { platforms.keys().asSequence().filter { platforms.getJSONObject(it).has("url") }.toList().random() }
                fun so(what: String, value: Any) = JSONArray().put(what).put("=").put(value)
                val filters = JSONArray().put("and").put(so("olang", "ja")).put(so("platform", from)).put(so("has_screenshot", 1))
                val more = ArtFinder.vndbEntries(filters, FIELDS, sort = "votecount", page = have.wellKnown + 1)
                val ids = (0 until more.length()).map { more.getJSONObject(it) }
                have.pool += ids.map { Game("", "", it.optString("id"), from, strict = true) }
                have.entries = JSONArray().also { all ->
                    for (i in 0 until have.entries.length()) all.put(have.entries.get(i))
                    ids.forEach { all.put(it) }
                }
                have.wellKnown++
                pick = pickAnother(have.pool, have.entries, nsfw(context), now, Random.Default)
            }
            pick != null && keep(context, pick, name, platform)
        }.onFailure { Log.i("Furoshiki", "CRT preview: VNDB: ${it.message}") }.getOrDefault(false)
    }

    private fun idsOf(games: List<Game>) = JSONArray().put("or").also { all ->
        for (game in games) all.put(JSONArray().put("id").put("=").put(game.vndb))
    }

    private fun find(wanted: List<Game>): Pick? {
        val known = wanted.filter { it.vndb.isNotEmpty() }
        if (known.isNotEmpty()) {
            pick(known, ArtFinder.vndbEntries(idsOf(known), FIELDS))?.let { return it }
        }
        for (game in wanted.filter { it.vndb.isEmpty() && it.title.isNotBlank() }.take(MOST_NAMED)) {
            val (id, entries) = ArtFinder.vndbNamed(game.title, game.english, FIELDS)
            if (id.isNotEmpty()) pick(listOf(game.copy(vndb = id)), entries)?.let { return it }
        }
        return null
    }

    private fun keep(context: Context, pick: Pick, games: String, platform: String): Boolean {
        folder(context).mkdirs()
        val file = picture(context, platform)
        val partial = File(file.path + ".new")
        return try {
            val (code, bytes) = ArtFinder.get(pick.url)
            var picture = if (code == 200) BitmapFactory.decodeByteArray(bytes, 0, bytes.size) else null
            if (picture == null || picture.width < 100 || picture.height < 100) return false
            // A picture of two screens one above the other shows the upper one.
            if (picture.height > picture.width) picture = Bitmap.createBitmap(picture, 0, 0, picture.width, picture.height / 2)
            if (picture.width > MOST_WIDE) {
                picture = Bitmap.createScaledBitmap(picture, MOST_WIDE, maxOf(1, picture.height * MOST_WIDE / picture.width), true)
            }
            if (pick.nsfw && !nsfw(context)) return false // switched off while it was on its way
            val written = partial.outputStream().use { picture.compress(Bitmap.CompressFormat.JPEG, 95, it) }
            if (!written || !partial.renameTo(file)) return false
            indexFile(context, platform).replaceText(
                JSONObject().put("platform", pick.platform).put("games", games).put("url", pick.url).put("nsfw", pick.nsfw).toString()
            )
            true
        } catch (e: Exception) {
            Log.i("Furoshiki", "CRT preview: no picture: ${e.message}")
            false
        } finally {
            partial.delete()
        }
    }
}
