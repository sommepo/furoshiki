// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Color
import android.net.Uri
import android.util.Log
import java.io.File
import java.util.concurrent.atomic.AtomicInteger
import org.json.JSONArray
import org.json.JSONObject

/**
 * The box art window's work (front/boxart.js), as the desktop's (`home/src/box_art_box.cpp`):
 * every picture each enabled source has for a game, and keeping the one chosen, or a picture
 * brought from the browser, framed, as the game's own cover.
 */
object BoxArt {
    /** A search's number: a reply to an older one is dropped. */
    private val searches = AtomicInteger()

    /**
     * Every source's pictures for a game, each sent as it is known (`found`), with each source's
     * state (`state`: its name and what it says). `name`, when not the game's: looked for by it alone.
     */
    fun list(
        context: Context, key: String, id: String, path: String, title: String, name: String,
        found: (Int, JSONObject) -> Unit, state: (Int, String, String) -> Unit,
    ): Int {
        val search = searches.incrementAndGet()
        val sources = ArtSources.load(context)
        val own = name.isBlank() || name == title
        val (english, vndb) = if (own) Covers.recordOf(context, id) else "" to ""
        val want = ArtFinder.Want(key, if (own) id else "", if (own) title else name, english, vndb, cover = null, spine = null)
        val current = { searches.get() == search }
        fun send(candidate: ArtFinder.Candidate) {
            if (!current()) return
            found(search, JSONObject().put("source", candidate.source).put("label", candidate.label).put("meta", candidate.meta)
                .put("url", candidate.url).put("rank", candidate.rank))
        }
        fun run(source: String, on: Boolean, off: String, work: () -> Pair<List<ArtFinder.Candidate>, String>) {
            if (!on) {
                state(search, source, off)
                return
            }
            state(search, source, "Searching")
            Thread {
                val said = runCatching { work() }.fold({ (list, problem) ->
                    list.forEach(::send)
                    when {
                        list.isNotEmpty() -> if (list.size == 1) "1 found" else "${list.size} found"
                        problem.isNotEmpty() -> problem
                        else -> "Nothing found"
                    }
                }, {
                    Log.i("Furoshiki", "Box art from $source: ${it.message}")
                    "Couldn't be reached"
                })
                if (current()) state(search, source, said)
            }.apply { isDaemon = true }.start()
        }
        // A title another app plays: Steam's pictures (by the game's number from its export, and
        // a store search for the name) and VNDB's Windows releases; no console collection has it.
        if (key == io.github.sommepo.furoshiki.companion.AppTitles.CONSOLE) {
            val steamId = AppArt.steamIdOf(io.github.sommepo.furoshiki.companion.AppTitles.find(context, id))
            run("Steam", true, "Off") { AppArt.steamCovers(steamId, if (own) title else name) to "" }
            run("VNDB", sources.vndb, "Off") { ArtFinder.vndbCovers(want, anyMatch = !own) to "" }
            return search
        }
        run("ScreenScraper", sources.screenScraperReady, if (sources.screenScraper) "Needs an account" else "Off") {
            ArtFinder.screenScraperCovers(sources, want)
        }
        run("VNDB", sources.vndb, "Off") { ArtFinder.vndbCovers(want, anyMatch = !own) to "" }
        // The collections are found by the game's ID and file: not for another name.
        run("Collections", sources.collections && own, if (own) "Off" else "By the game's ID only") {
            val names = listOf(title, english).filter(String::isNotBlank)
            Covers.collectionCovers(context, key, id, File(path), names).mapIndexed { at, url ->
                ArtFinder.Candidate(collectionName(url), "By the game's ID", "", url, at)
            } to ""
        }
        return search
    }

    private fun collectionName(url: String): String = when {
        "xlenore/ps2" in url -> "PS2 cover collection"
        "xlenore/psx" in url -> "PS1 cover collection"
        "libretro-thumbnails" in url -> "libretro thumbnails"
        "gametdb" in url -> "GameTDB"
        else -> "Collections"
    }

    /** A picture from another app (a share, a file chosen, the clipboard) copied where the page can show it. */
    fun take(context: Context, uri: Uri): String? = runCatching {
        val folder = File(context.cacheDir, "boxart").apply { mkdirs() }
        folder.listFiles()?.filter { System.currentTimeMillis() - it.lastModified() > 24 * 3600_000L }?.forEach { it.delete() }
        val to = File(folder, "picture-${System.currentTimeMillis()}.img")
        context.contentResolver.openInputStream(uri)?.use { input -> to.outputStream().use { input.copyTo(it) } } ?: return null
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(to.path, bounds)
        if (bounds.outWidth < 20 || bounds.outHeight < 20) {
            to.delete()
            return null
        }
        to.path
    }.getOrNull()

    /**
     * Keeps `source` (a picture's address, or a file taken here), its part from (x, y) of size
     * (w, h) in fractions of it, as the game's chosen cover: at most 1400 high, JPEG, in the
     * console's covers folder as `<ID>.chosen.<time>.jpg`, which Covers.of and the page take before any
     * other, a built-in one included. The games' list gets it at once.
     * Returns the cover's path, or null.
     */
    fun keep(context: Context, key: String, id: String, source: String, x: Double, y: Double, w: Double, h: Double, spine: Boolean = false): String? {
        val bytes = if (source.startsWith("/")) {
            File(source).takeIf { it.canonicalPath.startsWith(context.cacheDir.canonicalPath) }?.readBytes() ?: return null
        } else {
            val (code, body) = runCatching { ArtFinder.get(source) }.getOrElse { return null }
            if (code != 200) return null
            body
        }
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
        if (bounds.outWidth < 20 || bounds.outHeight < 20) return null
        var sample = 1
        while (bounds.outWidth / (sample * 2) >= 1400 && bounds.outHeight / (sample * 2) >= 1400) sample *= 2
        val picture = BitmapFactory.decodeByteArray(bytes, 0, bytes.size, BitmapFactory.Options().apply { inSampleSize = sample }) ?: return null
        val left = (x.coerceIn(0.0, 1.0) * picture.width).toInt().coerceIn(0, picture.width - 1)
        val top = (y.coerceIn(0.0, 1.0) * picture.height).toInt().coerceIn(0, picture.height - 1)
        val wide = (w.coerceIn(0.0, 1.0) * picture.width).toInt().coerceIn(1, picture.width - left)
        val tall = (h.coerceIn(0.0, 1.0) * picture.height).toInt().coerceIn(1, picture.height - top)
        val part = Bitmap.createBitmap(picture, left, top, wide, tall)
        val most = 1400
        val sized = if (part.height > most) Bitmap.createScaledBitmap(part, maxOf(1, part.width * most / part.height), most, true) else part
        // A picture with see-through parts on white, as JPEG keeps none.
        val flat = Bitmap.createBitmap(sized.width, sized.height, Bitmap.Config.ARGB_8888)
        android.graphics.Canvas(flat).apply {
            drawColor(Color.WHITE)
            drawBitmap(sized, 0f, 0f, null)
        }
        // A spine goes beside the found ones, where Covers.spineOf looks first.
        val folder = File(Places.console(context, key, if (spine) "spines" else "covers")).apply { mkdirs() }
        val safe = Covers.safeId(id)
        // A new name each time: the page loads pictures by their path, and a picture written over
        // an old one's path would be shown as the old one from the WebView's cache.
        val to = File(folder, "$safe.chosen.${System.currentTimeMillis()}.jpg")
        val partial = File(folder, to.name + ".new")
        val written = runCatching { partial.outputStream().use { flat.compress(Bitmap.CompressFormat.JPEG, 92, it) } }.getOrDefault(false)
        listOf(picture, part, sized, flat).distinct().forEach { it.recycle() }
        if (!written || !partial.renameTo(to)) {
            partial.delete()
            return null
        }
        Covers.chosenIn(folder, safe).filter { it != to }.forEach { it.delete() }
        setCover(context, key, id, to.path, if (spine) "spine" else "cover")
        Log.i("Furoshiki", "box art: $id: ${if (spine) "spine" else "cover"} chosen (${if (source.startsWith("/")) "a picture brought" else source.substringBefore('?')})")
        return to.path
    }

    /** The games' list of the console with the cover, so that the page shows it before the next look. */
    private fun setCover(context: Context, key: String, id: String, cover: String, field: String = "cover") {
        val file = Places.gamesFile(context, key)
        runCatching {
            val list = JSONArray(file.readText())
            for (i in 0 until list.length()) {
                val game = list.optJSONObject(i) ?: continue
                if (game.optString("id") == id) game.put(field, cover)
            }
            val partial = File(file.path + ".new")
            partial.writeText(list.toString())
            if (!partial.renameTo(file)) partial.delete()
        }
    }
}
