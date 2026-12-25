// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.util.Log
import io.github.sommepo.furoshiki.companion.AppTitles
import io.github.sommepo.furoshiki.reader.replaceText
import java.io.File
import java.net.URLEncoder
import org.json.JSONArray
import org.json.JSONObject

/**
 * Box art for the titles other apps play (AppTitles: GameNative's games, Winlator's shortcuts,
 * titles added by hand). Steam's own library picture (its portrait capsule, the Japanese one
 * where the store has it) found by the game's Steam number when its export gives one, otherwise
 * by a store search for its name; VNDB's Windows releases through ArtFinder.
 */
object AppArt {
    private const val STORE = "https://api.steampowered.com/IStoreBrowseService/GetItems/v1"
    private const val SEARCH = "https://store.steampowered.com/api/storesearch/"
    private const val ASSETS = "https://shared.akamai.steamstatic.com/store_item_assets/"

    /** A title looked for without a picture found is looked for again after this long. */
    private const val AGAIN_MS = 7 * 24 * 3600_000L

    /** The Steam number of a title from a GameNative export of a Steam game, or 0. */
    fun steamIdOf(title: JSONObject?): Int {
        val launch = title?.optJSONObject("launch") ?: return 0
        if (launch.optJSONObject("strings")?.optString("game_source") != "STEAM") return 0
        return launch.optJSONObject("ints")?.optInt("app_id") ?: 0
    }

    /** A Steam game's name and its library picture's address, in Japanese where the store has one. */
    data class SteamArt(val id: Int, val name: String, val url: String)

    /** The library pictures of [ids] (Steam's store, which needs no account); a game without one is left out. */
    fun steamArt(ids: List<Int>): List<SteamArt> {
        if (ids.isEmpty()) return emptyList()
        val input = JSONObject()
            .put("ids", JSONArray().apply { ids.forEach { put(JSONObject().put("appid", it)) } })
            .put("context", JSONObject().put("language", "japanese").put("country_code", "JP"))
            .put("data_request", JSONObject().put("include_assets", true))
        val (code, body) = ArtFinder.get(STORE + "?input_json=" + URLEncoder.encode(input.toString(), "UTF-8"))
        if (code != 200) return emptyList()
        val items = JSONObject(String(body)).optJSONObject("response")?.optJSONArray("store_items") ?: return emptyList()
        val out = ArrayList<SteamArt>()
        for (i in 0 until items.length()) {
            val item = items.optJSONObject(i) ?: continue
            // Games alone (type 0): a soundtrack or other add-on has no library picture of its own.
            if (item.optInt("type", -1) != 0) continue
            val assets = item.optJSONObject("assets") ?: continue
            fun text(key: String) = if (assets.isNull(key)) "" else assets.optString(key)
            val format = text("asset_url_format")
            val file = text("library_capsule_2x").ifEmpty { text("library_capsule") }
            if (format.isEmpty() || file.isEmpty()) continue
            out.add(SteamArt(item.optInt("appid"), item.optString("name"), ASSETS + format.replace("\${FILENAME}", file)))
        }
        return out
    }

    /** Steam's games a store search for [name] finds, best first (their numbers and names). */
    fun steamSearch(name: String): List<Pair<Int, String>> {
        if (name.isBlank()) return emptyList()
        val (code, body) = ArtFinder.get(SEARCH + "?term=" + URLEncoder.encode(name, "UTF-8") + "&l=japanese&cc=JP")
        if (code != 200) return emptyList()
        val items = JSONObject(String(body)).optJSONArray("items") ?: return emptyList()
        return (0 until items.length()).mapNotNull { items.optJSONObject(it) }
            .filter { it.optString("type") == "app" && it.optInt("id") > 0 }
            .map { it.optInt("id") to it.optString("name") }
    }

    /**
     * Every Steam picture for the box art window: the game's own by its number, then those of a
     * search for [name] (the title's, or one typed in the window).
     */
    fun steamCovers(steamId: Int, name: String): List<ArtFinder.Candidate> {
        val searched = runCatching { steamSearch(name) }.getOrDefault(emptyList()).take(6)
        val ids = (listOfNotNull(steamId.takeIf { it > 0 }) + searched.map { it.first }).distinct()
        return steamArt(ids).mapIndexed { at, art ->
            ArtFinder.Candidate("Steam", art.name, if (art.id == steamId) "This game" else "", art.url, at)
        }
    }

    /**
     * A cover for every app title without one, on the calling thread: Steam's picture by the
     * game's number, or by a search that finds the name exactly; then VNDB's by the name exactly.
     * A title nothing was found for is not looked for again for a week. Returns whether any came.
     */
    fun fetchMissing(context: Context): Boolean {
        if (!UnaskedDownloads.allowed(context)) return false
        val titles = AppTitles.list(context)
        val tried = triedFile(context)
        val before = runCatching { JSONObject(tried.readText()) }.getOrDefault(JSONObject())
        val now = System.currentTimeMillis()
        var any = false
        for (i in 0 until titles.length()) {
            val title = titles.optJSONObject(i) ?: continue
            val id = title.optString("id")
            if (id.isEmpty() || coverOf(context, id) != null) continue
            if (now - before.optLong(id) < AGAIN_MS) continue
            before.put(id, now)
            val found = runCatching { fetch(context, title) }
                .onFailure { Log.i("Furoshiki", "Box art for $id: ${it.message}") }.getOrDefault(false)
            if (found) {
                before.remove(id)
                any = true
            }
        }
        tried.replaceText(before.toString())
        return any
    }

    private fun fetch(context: Context, title: JSONObject): Boolean {
        val id = title.optString("id")
        val name = title.optString("title")
        val to = File(Places.console(context, AppTitles.CONSOLE, "covers"), Covers.safeId(id) + ".jpg")
        val steamId = steamIdOf(title).takeIf { it > 0 }
            ?: steamSearch(name).firstOrNull { ArtFinder.plainName(it.second) == ArtFinder.plainName(name) }?.first
        val steam = steamId?.let { steamArt(listOf(it)).firstOrNull() }
        if (steam != null && save(steam.url, to)) {
            Log.i("Furoshiki", "box art: $id: Steam's (${steam.id})")
            return true
        }
        val sources = ArtSources.load(context)
        if (!sources.vndb) return false
        val found = ArtFinder.find(sources, ArtFinder.Want(AppTitles.CONSOLE, id, name, cover = to, spine = null))
        if (found.cover) Log.i("Furoshiki", "box art: $id: ${found.from.joinToString()}")
        return found.cover
    }

    /** The picture an app title has: one chosen in the box art window first, then one found. */
    fun coverOf(context: Context, id: String): File? =
        Covers.of(context, AppTitles.CONSOLE, id, File(Places.console(context, AppTitles.CONSOLE, "covers"), "-"))

    private fun save(address: String, to: File): Boolean {
        val (code, bytes) = ArtFinder.get(address)
        if (code != 200 || bytes.size < 1024) return false
        val bounds = android.graphics.BitmapFactory.Options().apply { inJustDecodeBounds = true }
        android.graphics.BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
        if (bounds.outWidth < 100 || bounds.outHeight < 100) return false
        val partial = File(to.path + ".new")
        to.parentFile?.mkdirs()
        partial.writeBytes(bytes)
        return partial.renameTo(to).also { if (!it) partial.delete() }
    }

    private fun triedFile(context: Context) = File(context.filesDir, "app-art-tried.json")
}
