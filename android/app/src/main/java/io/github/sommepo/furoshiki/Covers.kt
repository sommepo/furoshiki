// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.net.Uri
import android.util.Log
import java.io.File
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL
import org.json.JSONObject

/**
 * Resolves and caches game box art locally, matching the desktop lookup order.
 *
 * Custom local images take priority (in the console covers folder by game ID, or beside the
 * game file by filename or inside a local `covers/` folder). Otherwise, covers are fetched
 * once from enabled sources in [ArtSources] (ScreenScraper and VNDB via [ArtFinder]), then
 * account-free public collections ([collectionCovers]), and finally embedded game art (PSP
 * disc assets, Vita bubbles, or Switch icons).
 */
object Covers {
    private const val TIMEOUT_MS = 10_000
    private val SYSTEMS = mapOf(
        "psp" to "Sony - PlayStation Portable", "dc" to "Sega - Dreamcast", "3ds" to "Nintendo - Nintendo 3DS",
        "nds" to "Nintendo - Nintendo DS",
        "ps1" to "Sony - PlayStation", "ps2" to "Sony - PlayStation 2", "psvita" to "Sony - PlayStation Vita",
    )
    private val BY_SERIAL = mapOf(
        "ps1" to "https://raw.githubusercontent.com/xlenore/psx-covers/main/covers/default/",
        "ps2" to "https://raw.githubusercontent.com/xlenore/ps2-covers/main/covers/default/",
    )
    private val TYPES = listOf("png", "jpg", "jpeg")

    /** Characters the thumbnails' names have in the place of those a file name cannot. */
    private val NOT_IN_NAMES = Regex("[&*/:`<>?\\\\|\"]")

    /** Safe single path segment for a game ID used in cover/spine file names. */
    fun safeId(id: String): String {
        val clean = id.replace('/', '_').replace('\\', '_').replace('\u0000', '_')
        return if (clean.isEmpty() || clean == "." || clean == ".." || clean.contains("..")) "_" else clean
    }

    /** The picture this game has now, or null: one chosen in the box art window (BoxArt.kt) first. */
    fun of(context: Context, key: String, id: String, game: File): File? {
        val safe = safeId(id)
        val own = Places.console(context, key, "covers")
        val folder = game.parentFile
        val base = game.nameWithoutExtension
        val places = TYPES.flatMap { type ->
            listOf(File(own, "$safe.$type"), File(folder, "$base.$type"), File(folder, "covers/$base.$type"), File(folder, "covers/$safe.$type"))
        }
        return listOf(File(own, "$safe.chosen.jpg")).plus(places).firstOrNull { it.isFile && isPicture(it) }
    }

    /** A spine found for this game (ScreenScraper's or VNDB's, ArtFinder), or null. */
    fun spineOf(context: Context, key: String, id: String): File? =
        File(Places.console(context, key, "spines"), "${safeId(id)}.jpg").takeIf { it.isFile && isPicture(it) }

    /** A game's title record's English name and VNDB entry (the app's titles.json), for the art's search. */
    fun recordOf(context: Context, id: String): Pair<String, String> = runCatching {
        val all = records ?: JSONObject(context.assets.open("front/titles.json").bufferedReader().use { it.readText() }).also { records = it }
        val one = all.optJSONObject(id) ?: return@runCatching "" to ""
        one.optString("english") to one.optString("vndb")
    }.getOrDefault("" to "")

    @Volatile private var records: JSONObject? = null

    /** A game's title record's GameTDB ID of its console (titles.json, "gametdb"), or "". */
    private fun gametdbOf(context: Context, id: String): String = runCatching {
        recordOf(context, id) // reads the records once
        records?.optJSONObject(id)?.optString("gametdb").orEmpty()
    }.getOrDefault("")

    @Volatile private var catalogues: JSONObject? = null

    /** shared/art/catalogues.json (tools/art-index.py), in the app as front/catalogues.json. */
    private fun catalogue(context: Context, console: String): JSONObject = runCatching {
        val all = catalogues ?: JSONObject(context.assets.open("front/catalogues.json").bufferedReader().use { it.readText() }).also { catalogues = it }
        all.optJSONObject(console)
    }.getOrNull() ?: JSONObject()

    /**
     * The addresses a cover is looked for at in the public collections that need no account, best
     * first, as on the desktop (`home/src/art_fetch.cpp`, CollectionCovers): a PS1 or PS2 game's by
     * its serial in xlenore's covers, a PSP or Dreamcast disc's in libretro's thumbnails (its
     * serial's name there from catalogues.json, else the file's own name), a DS, 3DS or Switch
     * game's on GameTDB (its game code; a 3DS cartridge's product code from its file, else its
     * record's or its name's; a Switch title's GameTDB ID from its record).
     */
    fun collectionCovers(context: Context, key: String, id: String, game: File, names: List<String>): List<String> {
        val out = ArrayList<String>()
        val serial = id.uppercase().filter { it in '0'..'9' || it in 'A'..'Z' }
        fun discs(console: String) {
            val repository = SYSTEMS.getValue(console).replace(' ', '_')
            val named = catalogue(context, console).optString(serial)
            if (named.isNotEmpty()) out.add(libretroCover(repository, named))
            val file = game.nameWithoutExtension
            if (file.isNotEmpty() && file != named) out.add(libretroCover(repository, file))
        }
        when (key) {
            "ps1", "ps2" -> if (SONY_SERIAL.matches(id)) out.add("${BY_SERIAL.getValue(key)}$id.jpg")
            "psp", "dc" -> discs(key)
            "nds" -> out.addAll(gameTdbCovers("ds", id.uppercase()))
            "3ds" -> {
                val codes = linkedSetOf(productCode3ds(game), gametdbOf(context, id).uppercase())
                names.forEach { codes.add(catalogue(context, "3ds").optString(ArtFinder.plainName(it))) }
                codes.filter { it.isNotEmpty() }.forEach { out.addAll(gameTdbCovers("3ds", it)) }
            }
            "switch" -> out.addAll(gameTdbCovers("switch", gametdbOf(context, id).uppercase()))
        }
        return out
    }

    private val SONY_SERIAL = Regex("^[A-Z]{4}-\\d{5}$")
    private val GAMETDB_CODE = Regex("^[A-Z0-9]{4,6}$")
    private val REGION_LANGUAGE = mapOf('J' to "JA", 'E' to "US", 'P' to "EN", 'D' to "DE", 'F' to "FR", 'S' to "ES", 'I' to "IT", 'K' to "KO", 'U' to "AU")

    private fun libretroCover(repository: String, name: String): String =
        "https://raw.githubusercontent.com/libretro-thumbnails/$repository/master/Named_Boxarts/" + Uri.encode(name.replace(NOT_IN_NAMES, "_")) + ".png"

    /** GameTDB's covers of a game, the large before the small, in its region's language first. */
    private fun gameTdbCovers(console: String, code: String): List<String> {
        if (!GAMETDB_CODE.matches(code)) return emptyList()
        // The last letter of a DS or 3DS game code is its region.
        val languages = linkedSetOf<String>()
        if (console != "switch") REGION_LANGUAGE[code.last()]?.let { languages.add(it) }
        languages.addAll(listOf("JA", "US", "EN"))
        return languages.flatMap { language -> listOf("coverHQ", "coverM").map { "https://art.gametdb.com/$console/$it/$language/$code.jpg" } }
    }

    /**
     * A 3DS game file's product code on its cartridge ("AVSJ" of CTR-P-AVSJ): a .3ds/.cci's first
     * partition, a .cxi's own header, or a .cia's first content where it is not encrypted; "" where
     * the file says none.
     */
    fun productCode3ds(game: File): String = try {
        RandomAccessFile(game, "r").use { file ->
            fun ncch(at: Long): String {
                if (at < 0 || at + 0x200 > file.length()) return ""
                val header = ByteArray(0x200)
                file.seek(at)
                file.readFully(header)
                if (String(header, 0x100, 4, Charsets.ISO_8859_1) != "NCCH") return ""
                val code = String(header, 0x150, 16, Charsets.ISO_8859_1).substringBefore('\u0000').trim()
                return PRODUCT_CODE.matchEntire(code)?.groupValues?.get(1).orEmpty()
            }
            if (file.length() < 0x200) return ""
            val head = ByteArray(0x200)
            file.readFully(head)
            when {
                String(head, 0x100, 4, Charsets.ISO_8859_1) == "NCSD" -> ncch(int32(head, 0x120) * 0x200)
                String(head, 0x100, 4, Charsets.ISO_8859_1) == "NCCH" -> ncch(0)
                // A CIA: its header (0x2020 bytes), certificates, ticket and TMD, each from a
                // multiple of 64 bytes; then its first content.
                int32(head, 0) == 0x2020L -> {
                    fun align(value: Long) = (value + 63) and 63L.inv()
                    var at = align(0x2020)
                    for (size in listOf(0x8, 0xC, 0x10)) at = align(at + int32(head, size))
                    ncch(at)
                }
                else -> ""
            }
        }
    } catch (_: Exception) {
        ""
    }

    private val PRODUCT_CODE = Regex("^[A-Z]{3}-[A-Z]-([A-Z0-9]{4})$")

    /**
     * Whether a picture is GameTDB's stand-in for a Switch game sold only on the eShop: a card of
     * Nintendo's red (nearly three parts in four), not a box.
     */
    private fun eshopCard(file: File): Boolean {
        val picture = android.graphics.BitmapFactory.decodeFile(file.path) ?: return false
        val small = android.graphics.Bitmap.createScaledBitmap(picture, 24, 24, false)
        var red = 0
        for (y in 0 until 24) for (x in 0 until 24) {
            val c = small.getPixel(x, y)
            if ((c shr 16 and 0xFF) > 170 && (c shr 8 and 0xFF) < 70 && (c and 0xFF) < 80) red++
        }
        if (small !== picture) small.recycle()
        picture.recycle()
        return red * 2 > 24 * 24
    }

    /**
     * Fetches cover art (and optional spine art) into the console's covers/spines directories
     * and returns the saved cover file, or null if none is found. Checks enabled [ArtSources]
     * (ScreenScraper and VNDB) first, then public cover collections, then embedded game art.
     */
    fun fetch(context: Context, key: String, id: String, game: File, title: String = "", wantCover: Boolean = true, wantSpine: Boolean = true): File? {
        val safe = safeId(id)
        val own = File(Places.console(context, key, "covers"))
        val sources = ArtSources.load(context)
        if ((sources.vndb || sources.screenScraperReady) && title.isNotBlank()) {
            val (english, vndb) = recordOf(context, id)
            val found = ArtFinder.find(sources, ArtFinder.Want(
                key, id, title, english, vndb,
                cover = if (wantCover) File(own, "$safe.jpg") else null,
                spine = if (wantSpine) File(Places.console(context, key, "spines"), "$safe.jpg") else null,
            ))
            if (found.problem.isNotEmpty()) Log.i("Furoshiki", found.problem)
            if (found.cover) return File(own, "$safe.jpg")
        }
        if (!wantCover) return null
        if (sources.collections) {
            for (address in collectionCovers(context, key, id, game, listOf(title, recordOf(context, id).first))) {
                val type = address.substringAfterLast('.')
                download(address, File(own, "$safe.$type"), eshopCheck = address.contains("art.gametdb.com/switch/"))?.let { return it }
            }
        }
        if (key == "psp" && game.extension.equals("iso", ignoreCase = true)) return fromPspDisc(game, File(own, "$safe.png"))
        if (key == "psvita") return fromVitaGame(context, id, File(own, "$safe.png"))
        return null
    }

    private fun download(address: String, to: File, eshopCheck: Boolean = false): File? {
        val partial = File(to.path + ".new")
        return try {
            val connection = URL(address).openConnection() as HttpURLConnection
            connection.connectTimeout = TIMEOUT_MS
            connection.readTimeout = TIMEOUT_MS
            connection.setRequestProperty("User-Agent", "Furoshiki")
            try {
                if (connection.responseCode != HttpURLConnection.HTTP_OK) return null
                to.parentFile?.mkdirs()
                connection.inputStream.use { input -> partial.outputStream().use { input.copyTo(it) } }
            } finally {
                connection.disconnect()
            }
            if (isPicture(partial) && !(eshopCheck && eshopCard(partial)) && partial.renameTo(to)) {
                to
            } else {
                partial.delete()
                null
            }
        } catch (e: Exception) {
            Log.i("Furoshiki", "No cover from ${address.substringBefore('?')}: ${e.message}")
            partial.delete()
            null
        }
    }

    /**
     * The art a Vita game carries for its bubble, from its installed copy: a dumped game's own
     * files are encrypted until the core has installed it at its first start, so a game has its
     * art from the look after that.
     */
    private fun fromVitaGame(context: Context, id: String, to: File): File? {
        val safe = safeId(id)
        if (safe != id) return null
        val game = File(Places.console(context, "psvita", "data"), "fs/ux0/app/$safe/sce_sys")
        val art = listOf("pic0.png", "livearea/contents/bg.png", "icon0.png").map { File(game, it) }
            .firstOrNull { isPicture(it) } ?: return null
        to.parentFile?.mkdirs()
        return art.copyTo(to, overwrite = true)
    }

    /** Whether a file begins as a PNG or a JPEG does. */
    private fun isPicture(file: File): Boolean = try {
        file.inputStream().use { input ->
            val head = ByteArray(3)
            input.read(head) == 3 && (head.contentEquals(byteArrayOf(0x89.toByte(), 0x50, 0x4E)) ||
                head.contentEquals(byteArrayOf(0xFF.toByte(), 0xD8.toByte(), 0xFF.toByte())))
        }
    } catch (_: Exception) {
        false
    }

    /** The art a PSP disc carries for its menu: its large picture, else its icon. */
    private fun fromPspDisc(disc: File, to: File): File? = try {
        RandomAccessFile(disc, "r").use { file ->
            val sector = ByteArray(SECTOR)
            file.seek(16L * SECTOR)
            file.readFully(sector)
            val root = entry(sector, 156)
            val game = find(file, root, "PSP_GAME") ?: return null
            val art = find(file, game, "PIC1.PNG") ?: find(file, game, "ICON0.PNG") ?: return null
            if (art.size <= 0 || art.size > MAX_ISO_READ) return null
            val bytes = ByteArray(art.size)
            file.seek(art.sector * SECTOR.toLong())
            file.readFully(bytes)
            to.writeBytes(bytes)
            to
        }
    } catch (e: Exception) {
        Log.i("Furoshiki", "No art on ${disc.name}: ${e.message}")
        null
    }

    private class Entry(val sector: Long, val size: Int, val name: String)

    private fun int32(bytes: ByteArray, at: Int): Long =
        (0..3).fold(0L) { value, i -> value or ((bytes[at + i].toLong() and 0xFF) shl (8 * i)) }

    /** An ISO 9660 directory record. */
    private fun entry(bytes: ByteArray, at: Int): Entry {
        val length = bytes[at + 32].toInt() and 0xFF
        val name = String(bytes, at + 33, length, Charsets.ISO_8859_1).substringBefore(';')
        return Entry(int32(bytes, at + 2), int32(bytes, at + 10).toInt(), name)
    }

    private fun find(file: RandomAccessFile, folder: Entry, name: String): Entry? {
        if (folder.size <= 0 || folder.size > MAX_ISO_READ) return null
        val bytes = ByteArray(folder.size)
        file.seek(folder.sector * SECTOR.toLong())
        file.readFully(bytes)
        var at = 0
        while (at < bytes.size) {
            val length = bytes[at].toInt() and 0xFF
            if (length == 0) {
                at = (at / SECTOR + 1) * SECTOR // records do not cross a sector
                continue
            }
            val found = entry(bytes, at)
            if (found.name == name) return found
            at += length
        }
        return null
    }

    private const val SECTOR = 2048
    private const val MAX_ISO_READ = 8 * 1024 * 1024
}
