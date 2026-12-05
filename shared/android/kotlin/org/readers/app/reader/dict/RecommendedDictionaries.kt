// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import java.io.File
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL

/**
 * The dictionaries the app offers to download for a user who has none: a words dictionary and a
 * kanji dictionary, both free to share (CC BY-SA 4.0). The setup's dictionary step and the
 * dictionaries screen download them, in this order, and import them with [DictionaryImporter].
 * **The addresses and sizes are here and nowhere else.**
 */
object RecommendedDictionaries {
    data class Entry(
        /** As the screens call it. */
        val name: String,
        /** What it is for, in a word: "words", "kanji". */
        val kind: String,
        /** Where its newest Yomitan archive is; a release's "latest" address, which redirects. */
        val url: String,
        /** The file it is kept as while it is downloaded and imported. */
        val file: String,
        /** About how large the download is, for what is said before it starts. */
        val downloadBytes: Long,
        /** About how much free space the download and its import need together. */
        val spaceBytes: Long,
        /** How an installed dictionary's title begins when it is this one ("Jitendex.org [2025-06-01]"). */
        val titleStart: String,
    )

    private const val MB = 1024L * 1024

    val ALL = listOf(
        // Jitendex, by Stephen Kraus, from JMdict's data (EDRDG): CC BY-SA 4.0.
        Entry(
            name = "Jitendex", kind = "words",
            url = "https://github.com/stephenmk/stephenmk.github.io/releases/latest/download/jitendex-yomitan.zip",
            file = "jitendex-yomitan.zip", downloadBytes = 39 * MB, spaceBytes = 220 * MB, titleStart = "Jitendex",
        ),
        // KANJIDIC for Yomitan (yomidevs/jmdict-yomitan), from KANJIDIC2's data (EDRDG): CC BY-SA 4.0.
        Entry(
            name = "KANJIDIC", kind = "kanji",
            url = "https://github.com/yomidevs/jmdict-yomitan/releases/latest/download/KANJIDIC_english.zip",
            file = "KANJIDIC_english.zip", downloadBytes = 1 * MB, spaceBytes = 12 * MB, titleStart = "KANJIDIC",
        ),
    )

    /** Whether [entry] is among the installed dictionaries' [titles]: by how its title begins, whatever its date. */
    fun installed(entry: Entry, titles: Collection<String>): Boolean =
        titles.any { it.trim().startsWith(entry.titleStart, ignoreCase = true) }

    /** The recommended dictionaries not installed yet, in the order they are downloaded. */
    fun missing(titles: Collection<String>, all: List<Entry> = ALL): List<Entry> = all.filter { !installed(it, titles) }

    /** The download's size in round megabytes, at least 1 ("about 40 MB" is said from it). */
    fun megabytes(entries: List<Entry>): Int {
        val whole = entries.sumOf { it.downloadBytes }
        val exact = ((whole + MB / 2) / MB).toInt().coerceAtLeast(1)
        // To the nearest ten above ten: the files grow a little with each release.
        return if (exact > 10) (exact + 5) / 10 * 10 else exact
    }

    /** What downloads a file ([download]'s arguments): the network on a device, something else in tests. */
    @Volatile
    var downloader: (url: String, to: File, keepGoing: () -> Boolean, progress: (Long, Long) -> Unit) -> Unit = ::download

    /** Opens an HTTP(S) connection for a URL: the network on a device, a stub in tests. */
    @Volatile
    internal var connectionOpener: (URL) -> HttpURLConnection = { it.openConnection() as HttpURLConnection }

    private val REDIRECT_CODES = setOf(
        HttpURLConnection.HTTP_MOVED_PERM,
        HttpURLConnection.HTTP_MOVED_TEMP,
        HttpURLConnection.HTTP_SEE_OTHER,
        307,
        308,
    )

    /**
     * Opens [url], following 301/302/303/307/308 redirects by hand so http-to-https redirects work
     * (Java/Android HttpURLConnection refuses cross-protocol redirects). Refuses non-http(s) targets
     * and https-to-http downgrades, and caps the chain at [maxRedirects] hops.
     */
    internal fun openFollowingRedirects(
        url: String,
        connectTimeoutMs: Int,
        readTimeoutMs: Int,
        maxRedirects: Int = 8,
    ): HttpURLConnection {
        var current = URL(url)
        val initialProto = current.protocol.lowercase()
        if (initialProto != "http" && initialProto != "https") {
            throw IOException("Unsupported address: $initialProto")
        }
        repeat(maxRedirects + 1) { hop ->
            val connection = connectionOpener(current).apply {
                connectTimeout = connectTimeoutMs
                readTimeout = readTimeoutMs
                instanceFollowRedirects = false
            }
            val code = try {
                connection.responseCode
            } catch (e: IOException) {
                connection.disconnect()
                throw e
            }
            if (code !in REDIRECT_CODES) return connection
            val location = connection.getHeaderField("Location")?.trim().orEmpty()
            connection.disconnect()
            if (location.isEmpty()) throw IOException("Redirect without Location (HTTP $code)")
            if (hop >= maxRedirects) throw IOException("Too many redirects")
            val next = URL(current, location)
            val proto = next.protocol.lowercase()
            if (proto != "http" && proto != "https") {
                throw IOException("Refused redirect to $proto")
            }
            if (current.protocol.equals("https", ignoreCase = true) && proto != "https") {
                throw IOException("Refused redirect from https to $proto")
            }
            current = next
        }
        throw IOException("Too many redirects")
    }

    /** Why a download did not come: what the screen says, each with what to do. */
    enum class Problem { NO_CONNECTION, NO_SPACE, REFUSED, OTHER }

    class DownloadException(val problem: Problem, message: String) : IOException(message)

    /** A download the user called off. */
    class Cancelled : IOException("cancelled")

    /**
     * Downloads [url] into [to] (through "<to>.part", so a file that is there is whole), following
     * redirects including http-to-https. [progress] is told the bytes so far and the whole
     * (0 where the server does not say). Throws [DownloadException], or [Cancelled] once
     * [keepGoing] says no.
     */
    fun download(url: String, to: File, keepGoing: () -> Boolean = { true }, progress: (Long, Long) -> Unit = { _, _ -> }) {
        val part = File(to.path + ".part")
        to.parentFile?.mkdirs()
        var connection: HttpURLConnection? = null
        try {
            connection = try {
                openFollowingRedirects(url, 15_000, 30_000)
            } catch (e: IOException) {
                throw DownloadException(Problem.NO_CONNECTION, e.message ?: e.javaClass.simpleName)
            }
            val code = try {
                connection.responseCode
            } catch (e: IOException) {
                throw DownloadException(Problem.NO_CONNECTION, e.message ?: e.javaClass.simpleName)
            }
            if (code != HttpURLConnection.HTTP_OK) throw DownloadException(Problem.REFUSED, "HTTP $code")
            val whole = connection.contentLengthLong.coerceAtLeast(0)
            var got = 0L
            val input = try {
                connection.inputStream
            } catch (e: IOException) {
                throw DownloadException(Problem.NO_CONNECTION, e.message ?: e.javaClass.simpleName)
            }
            input.use { stream ->
                part.outputStream().use { out ->
                    val buffer = ByteArray(64 * 1024)
                    var told = 0L
                    while (true) {
                        if (!keepGoing()) throw Cancelled()
                        val read = try {
                            stream.read(buffer)
                        } catch (e: IOException) {
                            throw DownloadException(Problem.NO_CONNECTION, e.message ?: e.javaClass.simpleName)
                        }
                        if (read < 0) break
                        try {
                            out.write(buffer, 0, read)
                        } catch (e: IOException) {
                            throw DownloadException(if (noSpace(e, to)) Problem.NO_SPACE else Problem.OTHER, e.message ?: e.javaClass.simpleName)
                        }
                        got += read
                        if (got - told >= 256 * 1024) {
                            told = got
                            progress(got, whole)
                        }
                    }
                }
            }
            if (whole > 0 && got != whole) throw DownloadException(Problem.NO_CONNECTION, "the download stopped at $got of $whole bytes")
            progress(got, whole)
            if (!part.renameTo(to)) {
                to.delete()
                if (!part.renameTo(to)) throw DownloadException(Problem.OTHER, "the file could not be kept")
            }
        } catch (e: DownloadException) {
            part.delete()
            throw e
        } catch (e: Cancelled) {
            part.delete()
            throw e
        } catch (e: IOException) {
            part.delete()
            throw DownloadException(if (noSpace(e, to)) Problem.NO_SPACE else Problem.OTHER, e.message ?: e.javaClass.simpleName)
        } finally {
            connection?.disconnect()
        }
    }

    private fun noSpace(e: IOException, to: File): Boolean =
        e.message?.contains("ENOSPC") == true || e.message?.contains("No space left", ignoreCase = true) == true ||
            (to.parentFile?.usableSpace ?: Long.MAX_VALUE) < 1 * MB
}
