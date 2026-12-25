// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.mining

import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import java.security.MessageDigest
import org.readers.app.reader.ReaderLog
import org.readers.app.reader.anki.AnkiClient

/**
 * Fetches word pronunciation audio for Anki cards using `{word-audio}` or when the popup speaker
 * button is tapped.
 *
 * Sources are configured as an ordered list ([sourcesOf], via the "Audio sources" setting) and
 * tried in sequence: `"jpod"` queries JapanesePod101 (filtering out its "no such word" clip by
 * SHA-256 hash), and custom URL templates with `{term}` and `{reading}` return audio directly or
 * a Yomitan-style `{"type":"audioSourceList","audioSources":[{"url":...}]}` response (such as a
 * local audio server). Fetched recordings are cached on disk ([recording]).
 *
 * A source may also be a local database (`"local:PATH"`) for offline audio, reading the Anki
 * Local Audio Server add-on's `android.db` (embedded blobs) or `entries.db` (sibling folders)
 * read-only. The "Offline word audio" setting is checked before network sources. Mirrors the
 * desktop implementation in `word_audio.h`.
 */
object WordAudio {
    private const val ADDRESS = "https://assets.languagepod101.com/dictionary/japanese/audiomp3.php"

    /** SHA-256 of the recording that says the dictionary has no such word. */
    const val MISSING = "ae6398b5a27bc8c0a771df6c907ade794be15518174773c58c7c7ddd17098906"
    private const val LARGEST = 2 * 1024 * 1024
    private const val CONNECT_TIMEOUT_MS = 5_000
    private const val READ_TIMEOUT_MS = 8_000

    /** The source asked where the setting names none. */
    const val JPOD = "jpod"
    private const val KEPT = 600
    private const val LISTED = 6

    /**
     * The sources of the setting's lines, in order; JapanesePod101 where it names none. A source
     * behind "#" is turned off: with every one of them off, there is none.
     */
    fun sourcesOf(setting: String): List<String> {
        val lines = setting.lines().map { it.trim() }.filter { it.isNotEmpty() }
        val on = lines.filter { !it.startsWith("#") }
        return if (on.isEmpty() && lines.none { AudioSources.off(it) != null }) listOf(JPOD) else on
    }

    /** The same, with the local audio file [local] (a path, blank for none) asked first. */
    fun sourcesOf(setting: String, local: String): List<String> =
        if (local.isBlank()) sourcesOf(setting) else listOf(LOCAL + local.trim()) + sourcesOf(setting)

    /** A source that is a file on this device. */
    const val LOCAL = "local:"

    private fun openLocal(path: String): android.database.sqlite.SQLiteDatabase? {
        if (path.isBlank() || !File(path).isFile) return null
        return runCatching {
            android.database.sqlite.SQLiteDatabase.openDatabase(
                path, null,
                android.database.sqlite.SQLiteDatabase.OPEN_READONLY or android.database.sqlite.SQLiteDatabase.NO_LOCALIZED_COLLATORS
            )
        }.getOrNull()
    }

    /**
     * How many recordings the local audio file at [path] lists; -1 when it is not one that can be
     * read (missing, not SQLite, or without the add-on's "entries" table).
     */
    fun localCount(path: String): Long {
        val db = openLocal(path) ?: return -1
        return try {
            db.rawQuery("SELECT COUNT(*) FROM entries", null).use { if (it.moveToFirst()) it.getLong(0) else -1 }
        } catch (_: Exception) {
            -1
        } finally {
            db.close()
        }
    }

    /**
     * The recording of the word in the local audio file at [path], or null: the add-on's own query
     * (the written word, and its reading where the entry has one), its sets in the order it lists
     * them by default (NHK, Shinmeikai, Forvo, JapanesePod101...).
     */
    fun fromLocal(path: String, expression: String, reading: String): ByteArray? {
        val term = expression.ifEmpty { reading }
        val kana = reading.ifEmpty { expression }
        if (term.isEmpty()) return null
        val db = openLocal(path) ?: return null
        try {
            val inside = db.rawQuery("SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'android'", null).use { it.moveToFirst() }
            val found = ArrayList<Pair<String, String>>()
            db.rawQuery(
                "SELECT source, file FROM entries WHERE expression = ? AND (reading IS NULL OR reading = ?) " +
                    "ORDER BY CASE source WHEN 'nhk16' THEN 0 WHEN 'shinmeikai8' THEN 1 WHEN 'forvo' THEN 2 " +
                    "WHEN 'jpod' THEN 3 WHEN 'jpod_alternate' THEN 4 WHEN 'ozk5' THEN 5 ELSE 6 END, speaker, reading LIMIT $LISTED",
                arrayOf(term, kana)
            ).use { while (it.moveToNext()) found += it.getString(0) to it.getString(1) }
            val folder = File(path).absoluteFile.parentFile
            for ((source, file) in found) {
                val bytes = if (inside) {
                    db.rawQuery("SELECT data FROM android WHERE file = ? AND source = ? LIMIT 1", arrayOf(file, source))
                        .use { if (it.moveToFirst()) it.getBlob(0) else null }
                } else if (folder != null && !file.contains("..") && !file.startsWith("/") && !source.contains("/") && !source.contains("..")) {
                    File(folder, "${source}_files/$file").takeIf { it.isFile && it.length() <= LARGEST }?.readBytes()
                } else {
                    null
                }
                if (isRecording(bytes)) return bytes
            }
        } catch (e: Exception) {
            ReaderLog.warning("Word audio: the offline file couldn't be read: ${e.javaClass.simpleName}: ${e.message}")
        } finally {
            db.close()
        }
        return null
    }

    private fun encodePart(text: String): String = URLEncoder.encode(text, "UTF-8").replace("+", "%20")

    private fun firstNonSpace(bytes: ByteArray): Int {
        var i = if (bytes.size >= 3 && bytes[0] == 0xEF.toByte() && bytes[1] == 0xBB.toByte() && bytes[2] == 0xBF.toByte()) 3 else 0
        while (i < bytes.size && (bytes[i] == ' '.code.toByte() || bytes[i] == '\t'.code.toByte() ||
                bytes[i] == '\r'.code.toByte() || bytes[i] == '\n'.code.toByte())) {
            i++
        }
        return if (i < bytes.size) bytes[i].toInt() and 0xFF else -1
    }

    /** Where [source] is asked for the word, or null for a source that is not one. */
    fun addressOf(source: String, expression: String, reading: String): String? = when {
        source == JPOD -> address(expression, reading)
        allowed(source) -> source
            .replace("{term}", encodePart(expression.ifEmpty { reading }))
            .replace("{reading}", encodePart(reading.ifEmpty { expression }))
        else -> null
    }

    /** https anywhere; plain http only on this device or the network it is on (a local audio server). */
    fun allowed(address: String): Boolean {
        if (address.startsWith("https://")) return true
        if (!address.startsWith("http://")) return false
        val host = address.removePrefix("http://").substringBefore('/').substringBefore(':')
        return host == "localhost" || host.startsWith("127.") || host.startsWith("10.") || host.startsWith("192.168.") ||
            host.endsWith(".local") || Regex("""172\.(1[6-9]|2\d|3[01])\..*""").matches(host)
    }

    /** What kind of sound [bytes] are, as a page or Anki is told: by how they begin. */
    fun typeOf(bytes: ByteArray): String = when {
        bytes.size > 4 && bytes[0] == 'O'.code.toByte() && bytes[1] == 'g'.code.toByte() -> "audio/ogg"
        bytes.size > 4 && bytes[0] == 'R'.code.toByte() && bytes[1] == 'I'.code.toByte() -> "audio/wav"
        bytes.size > 8 && bytes[4] == 'f'.code.toByte() && bytes[5] == 't'.code.toByte() -> "audio/mp4"
        else -> "audio/mpeg"
    }

    /**
     * The recording of the word from the first of [sources] that has one, or null. The sources
     * are asked in their order, so a local file listed first answers before the network. One had
     * from a network source before comes from [cache] (a folder of this app's, or null for none)
     * without that source being asked again; it is kept per source.
     * Blocks for as long as the answers take: not for the main thread.
     */
    fun recording(expression: String, reading: String, sources: List<String>, cache: File?): ByteArray? {
        if (expression.isBlank() && reading.isBlank()) return null
        // First what can be had without the network, in the sources' order. A local file listed
        // after a network source waits for that source to be asked.
        var networkBefore = false
        for (source in sources) {
            if (source.startsWith(LOCAL)) {
                if (!networkBefore) fromLocal(source.removePrefix(LOCAL), expression, reading)?.let { return it }
                continue
            }
            if (addressOf(source, expression, reading) == null) continue
            networkBefore = true
            val kept = cacheFile(cache, source, expression, reading) ?: continue
            if (kept.isFile && kept.length() >= 256) {
                runCatching { kept.readBytes() }.getOrNull()?.let {
                    kept.setLastModified(System.currentTimeMillis())
                    return it
                }
            }
        }
        // Then every source in its order, the network asked.
        for (source in sources) {
            if (source.startsWith(LOCAL)) {
                // On this device already: nothing is kept in the cache for it.
                fromLocal(source.removePrefix(LOCAL), expression, reading)?.let { return it }
                continue
            }
            val bytes = try {
                from(addressOf(source, expression, reading) ?: continue)
            } catch (_: Exception) {
                null
            } ?: continue
            val kept = cacheFile(cache, source, expression, reading)
            if (kept != null) runCatching {
                cache?.mkdirs()
                kept.writeBytes(bytes)
                val all = cache?.listFiles().orEmpty()
                if (all.size > KEPT) all.sortedBy { it.lastModified() }.take(all.size - KEPT).forEach { it.delete() }
            }
            return bytes
        }
        return null
    }

    /**
     * Where a recording fetched from [source] is kept in [cache]: the source is part of the name,
     * so that one fetched from another source is not taken for it.
     */
    private fun cacheFile(cache: File?, source: String, expression: String, reading: String): File? =
        cache?.let { File(it, sha256(source.toByteArray(Charsets.UTF_8)).take(8) + "-" + fileName(expression, reading)) }

    /** What [address] has: the recording itself, or the first that can be had of a list of them. */
    private fun from(address: String): ByteArray? {
        val bytes = fetcher(address) ?: return null
        if (bytes.size < 64 * 1024 && firstNonSpace(bytes) == '{'.code) {
            val offset = if (bytes.size >= 3 && bytes[0] == 0xEF.toByte() && bytes[1] == 0xBB.toByte() && bytes[2] == 0xBF.toByte()) 3 else 0
            val list = runCatching {
                org.json.JSONObject(String(bytes, offset, bytes.size - offset, Charsets.UTF_8)).optJSONArray("audioSources")
            }.getOrNull() ?: return null
            for (i in 0 until minOf(list.length(), LISTED)) {
                val url = list.optJSONObject(i)?.optString("url").orEmpty()
                if (!allowed(url)) continue
                val one = runCatching { fetcher(url) }.getOrNull()
                if (isRecording(one)) return one
            }
            return null
        }
        return bytes.takeIf { isRecording(it) }
    }

    /** Fetches what an address answers, following where it points to; null when it cannot be had. */
    var fetcher: (String) -> ByteArray? = ::download

    /**
     * Where the recording of [expression] read as [reading] is asked for. A word written in
     * kana alone is asked for by its reading only, as the dictionary lists it.
     */
    fun address(expression: String, reading: String): String {
        val kana = reading.ifEmpty { expression }
        val written = if (expression == kana || expression.isEmpty()) "" else expression
        val parts = ArrayList<String>()
        if (written.isNotEmpty()) parts += "kanji=" + encodePart(written)
        if (kana.isNotEmpty()) parts += "kana=" + encodePart(kana)
        return ADDRESS + "?" + parts.joinToString("&")
    }

    /** The name the recording is kept under in Anki: the same word gets the same file. */
    fun fileName(expression: String, reading: String): String {
        val digest = sha256("$expression\u0000$reading".toByteArray(Charsets.UTF_8)).take(16)
        return "reader_word_$digest.mp3"
    }

    /** True when [bytes] are a recording of a word: something, and not HTML, JSON or the "no such word" clip. */
    fun isRecording(bytes: ByteArray?): Boolean {
        if (bytes == null || bytes.size !in 256..LARGEST) return false
        val head = firstNonSpace(bytes)
        if (head == '<'.code || head == '{'.code) return false
        return sha256(bytes) != MISSING
    }

    /**
     * Writes the recording of the word into [into]. False when the dictionary has none or
     * cannot be reached: a card is then made without it.
     */
    fun fetch(expression: String, reading: String, into: File, sources: List<String> = listOf(JPOD), cache: File? = null): Boolean {
        val bytes = recording(expression, reading, sources, cache) ?: return false
        into.writeBytes(bytes)
        return true
    }

    /**
     * Stores the pronunciation recording in Anki and returns the stored media filename, or null if
     * unavailable or if Anki rejected the file (logged; the card is still created without audio).
     *
     * The temporary file is created in [folder], which must be exposed via FileProvider
     * (`res/xml/reader_file_paths.xml`) so AnkiDroid can read the shared file URI.
     */
    fun store(client: AnkiClient, expression: String, reading: String, folder: File,
              sources: List<String> = listOf(JPOD), cache: File? = null): String? {
        var file: File? = null
        return try {
            folder.mkdirs()
            file = File.createTempFile("word", ".mp3", folder)
            if (fetch(expression, reading, file, sources, cache)) {
                client.storeMedia(file, fileName(expression, reading))
            } else {
                ReaderLog.info("Word audio: no recording to be had for this card's word")
                null
            }
        } catch (e: Exception) {
            ReaderLog.warning("Word audio: not put on the card: ${e.javaClass.simpleName}: ${e.message}")
            null
        } finally {
            file?.delete()
        }
    }

    private fun sha256(bytes: ByteArray): String =
        MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }

    private fun download(address: String): ByteArray? {
        var at = address
        if (!allowed(at)) return null
        repeat(4) {
            val connection = URL(at).openConnection() as HttpURLConnection
            try {
                connection.connectTimeout = CONNECT_TIMEOUT_MS
                connection.readTimeout = READ_TIMEOUT_MS
                connection.instanceFollowRedirects = false
                val status = connection.responseCode
                if (status in 300..399) {
                    at = URL(URL(at), connection.getHeaderField("Location") ?: return null).toString()
                    if (!allowed(at)) return null
                    return@repeat
                }
                if (status != 200) return null
                return connection.inputStream.use { input ->
                    val out = java.io.ByteArrayOutputStream()
                    val buffer = ByteArray(16 * 1024)
                    while (true) {
                        val n = input.read(buffer)
                        if (n < 0) break
                        out.write(buffer, 0, n)
                        if (out.size() > LARGEST) return null
                    }
                    out.toByteArray()
                }
            } finally {
                connection.disconnect()
            }
        }
        return null
    }
}
