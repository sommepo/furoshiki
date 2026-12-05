// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import android.content.SharedPreferences
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.util.zip.ZipFile
import org.json.JSONObject

/**
 * Newer revisions of the installed dictionaries, from inside the app. A Yomitan dictionary that
 * can be updated says so in its index.json (isUpdatable, indexUrl, downloadUrl), which the
 * dictionary engine keeps with it. [check] asks each one's index address what its revision is
 * now; [apply] downloads the newer archive and puts it in the old one's place: the same place in
 * the lookup order, on or off as it was, with the name, CSS, tab and card category the user gave
 * it, also where the new revision has another title. The old one is taken out only once the
 * download is a whole dictionary of another revision. The same on the desktop (dictionary_shelf).
 */
object DictionaryUpdates {
    /** A dictionary with a newer revision than the one installed. */
    data class Update(val id: Long, val title: String, val revision: String, val newRevision: String, val downloadUrl: String)

    /** What reads an address as text, or null: the network on a device, something else in tests. */
    @Volatile
    var fetcher: (url: String) -> String? = ::fetch

    /** Whether [dictionary] says where its updates are. */
    fun updatable(dictionary: DictionaryInfo): Boolean = allowed(dictionary.indexUrl)

    /** Only web addresses are asked: an index names its own, and must not name a file of the device. */
    fun allowed(url: String): Boolean = url.startsWith("https://") || url.startsWith("http://")

    /** Result of parsing one remote index.json answer. */
    data class ParsedIndex(val validJson: Boolean, val update: Update?)

    /** Result of checking all updatable dictionaries: available updates, answered count and failed count. */
    data class CheckResult(val updates: List<Update>, val checked: Int, val failed: Int)

    private val REVISION_PATTERN = Regex("""^(?:([vVrR])|([A-Za-z][A-Za-z0-9]*[._\-\s]))?(\d+(?:[.\-_T:]\d+)*)Z?$""")
    private val REVISION_SEP = Regex("""[.\-_T:]""")

    private fun parseRevision(text: String): Pair<String, List<String>>? {
        val match = REVISION_PATTERN.matchEntire(text.trim()) ?: return null
        val prefix = match.groupValues[1].takeIf { it.isNotEmpty() }?.lowercase() ?: match.groupValues[2]
        var parts = match.groupValues[3].split(REVISION_SEP).filter { it.isNotEmpty() }
        if (parts.size == 1 && parts[0].length == 8) {
            val year = parts[0].substring(0, 4).toIntOrNull() ?: 0
            val month = parts[0].substring(4, 6).toIntOrNull() ?: 0
            val day = parts[0].substring(6, 8).toIntOrNull() ?: 0
            if (year in 1900..2999 && month in 1..12 && day in 1..31) {
                parts = listOf(parts[0].substring(0, 4), parts[0].substring(4, 6), parts[0].substring(6, 8))
            }
        }
        return prefix to parts
    }

    private fun compareNumericPart(a: String, b: String): Int {
        val sa = a.trimStart('0').ifEmpty { "0" }
        val sb = b.trimStart('0').ifEmpty { "0" }
        if (sa.length != sb.length) return sa.length.compareTo(sb.length)
        return sa.compareTo(sb)
    }

    /**
     * True when [candidate] is a newer revision than [current]: compares date and dotted numeric
     * revisions semantically so an older server response never offers a downgrade, falling back
     * to string inequality for opaque revisions such as hashes.
     */
    fun isNewerRevision(current: String, candidate: String): Boolean {
        val cur = current.trim()
        val cand = candidate.trim()
        if (cand.isEmpty() || cand == cur) return false
        if (cur.isEmpty()) return true
        val pa = parseRevision(cur)
        val pb = parseRevision(cand)
        if (pa != null && pb != null && pa.first == pb.first) {
            val count = maxOf(pa.second.size, pb.second.size)
            for (i in 0 until count) {
                val cmp = compareNumericPart(pa.second.getOrElse(i) { "0" }, pb.second.getOrElse(i) { "0" })
                if (cmp != 0) return cmp < 0
            }
            return false
        }
        return cand != cur
    }

    /**
     * Parses [indexJson] (what the index address answered) for a dictionary of [revision].
     * [validJson] is false when [indexJson] is null, not a JSON object (such as HTML from a
     * captive portal) or has no revision field.
     */
    fun parseIndex(id: Long, title: String, revision: String, indexJson: String?, fallbackDownload: String): ParsedIndex {
        val index = runCatching { JSONObject(indexJson ?: return ParsedIndex(false, null)) }.getOrNull()
            ?: return ParsedIndex(false, null)
        val now = if (index.isNull("revision")) "" else index.optString("revision").trim()
        if (now.isEmpty()) return ParsedIndex(false, null)
        if (!isNewerRevision(revision, now)) return ParsedIndex(true, null)
        val download = index.optString("downloadUrl").trim().ifEmpty { fallbackDownload.trim() }
        if (!allowed(download)) return ParsedIndex(true, null)
        return ParsedIndex(true, Update(id, title, revision, now, download))
    }

    /**
     * The update [indexJson] (what the index address answered) is for a dictionary of
     * [revision], or null: when it is no index, has the same revision, or names no archive
     * ([fallbackDownload] is the address the installed one named).
     */
    fun newer(id: Long, title: String, revision: String, indexJson: String?, fallbackDownload: String): Update? =
        parseIndex(id, title, revision, indexJson, fallbackDownload).update

    /** Checks each updatable dictionary. Asks the network: off the main thread. */
    fun check(dictionaries: List<DictionaryInfo>): CheckResult {
        val updates = ArrayList<Update>()
        var checked = 0
        var failed = 0
        for (one in dictionaries.filter(::updatable)) {
            val parsed = parseIndex(one.id, one.title, one.revision, fetcher(one.indexUrl), one.downloadUrl)
            if (parsed.validJson) {
                checked++
                parsed.update?.let { updates.add(it) }
            } else {
                failed++
            }
        }
        return CheckResult(updates, checked, failed)
    }

    class Failed(message: String) : Exception(message)

    /**
     * Downloads [update] into [folder] and puts it in the old dictionary's place. [progress]
     * says the share done, 0 to 1 (the download is the first half). Returns the new title.
     * Throws [Failed] with what to tell the user, or [RecommendedDictionaries.Cancelled] when
     * cancelled; the old dictionary is only replaced once the new revision imports cleanly, and
     * the temporary download is always deleted afterwards.
     */
    fun apply(
        database: DictionaryDatabase,
        preferences: SharedPreferences,
        update: Update,
        folder: File,
        keepGoing: () -> Boolean = { true },
        progress: (Double) -> Unit = {}
    ): String {
        val archive = File(folder, "update-${update.id}.zip")
        folder.mkdirs()
        try {
            try {
                RecommendedDictionaries.downloader(update.downloadUrl, archive, keepGoing) { got, whole ->
                    if (whole > 0) progress(got.toDouble() / whole / 2)
                }
            } catch (e: RecommendedDictionaries.Cancelled) {
                throw e
            } catch (e: Exception) {
                throw Failed("Couldn't download ${update.title}: ${e.message ?: e.javaClass.simpleName}")
            }
            // A whole dictionary of another revision, before the old one is touched.
            val index = runCatching {
                ZipFile(archive).use { zip ->
                    val entry = zip.entries().toList().filter { it.name == "index.json" || it.name.endsWith("/index.json") }
                        .minByOrNull { it.name.length } ?: return@use null
                    JSONObject(zip.getInputStream(entry).use { it.readBytes().decodeToString() })
                }
            }.getOrNull()
            val title = index?.optString("title")?.trim().orEmpty()
            if (index == null || title.isEmpty()) {
                throw Failed("The download for ${update.title} is not a dictionary")
            }
            val downloadedRevision = if (index.isNull("revision")) "" else index.optString("revision").trim()
            if (downloadedRevision.isNotEmpty() && !isNewerRevision(update.revision, downloadedRevision)) {
                throw Failed("${update.title} is already the newest revision")
            }
            val before = database.dictionaries()
            val old = before.firstOrNull { it.id == update.id }
                ?: throw Failed("${update.title} is no longer installed")
            if (title != old.title && before.any { it.title == title }) {
                throw Failed("$title is already installed")
            }
            try {
                DictionaryImporter(database).import(
                    archive,
                    progress = { done, total, _ -> if (total > 0) progress(0.5 + done.toDouble() / total / 2) },
                    keepGoing = keepGoing,
                    replaceId = old.id
                )
            } catch (e: Exception) {
                if (!keepGoing()) throw RecommendedDictionaries.Cancelled()
                throw Failed("Couldn't import the new ${update.title}: ${e.message ?: e.javaClass.simpleName}")
            }
            if (title != old.title) carry(preferences, old.title, title)
            progress(1.0)
            return title
        } finally {
            archive.delete()
        }
    }

    /** What the user set for the dictionary titled [from], by its title, given to [to] too. */
    fun carry(preferences: SharedPreferences, from: String, to: String) {
        val editor = preferences.edit()
        for (key in KEYED_BY_TITLE) {
            val kept = runCatching { JSONObject(preferences.getString(key, null) ?: "{}") }.getOrNull() ?: continue
            if (!kept.has(from) || kept.has(to)) continue
            kept.put(to, kept.get(from))
            kept.remove(from)
            editor.putString(key, kept.toString())
        }
        editor.apply()
    }

    private val KEYED_BY_TITLE = listOf(
        "reader_dictionary_names", "reader_dictionary_css", "reader_dictionary_kinds",
        "reader_dictionary_categories", "reader_dictionary_folds"
    )

    /** Reads at most [limit] bytes from [input] without API 33's InputStream.readNBytes (minSdk is 29). */
    internal fun readBounded(input: java.io.InputStream, limit: Int): ByteArray {
        val out = java.io.ByteArrayOutputStream()
        val buffer = ByteArray(8192)
        var left = limit
        while (left > 0) {
            val got = input.read(buffer, 0, minOf(buffer.size, left))
            if (got <= 0) break
            out.write(buffer, 0, got)
            left -= got
        }
        return out.toByteArray()
    }

    internal fun fetch(url: String): String? = runCatching {
        val connection = RecommendedDictionaries.openFollowingRedirects(url, 10_000, 15_000)
        try {
            if (connection.responseCode != HttpURLConnection.HTTP_OK) return@runCatching null
            // An index is small: one that is not is no index.
            connection.inputStream.use { readBounded(it, 1024 * 1024).decodeToString() }
        } finally {
            connection.disconnect()
        }
    }.getOrNull()
}
