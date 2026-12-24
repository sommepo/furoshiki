// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL

/**
 * The app's requests over http and https: a text, some bytes or a file. One rule for redirects,
 * limits and errors. Call it off the main thread. AnkiConnect, OCR and word audio have clients of
 * their own, with stricter rules for the addresses they may ask.
 */
object Net {
    /** The server answered with something other than 2xx. */
    class HttpException(val code: Int) : IOException("HTTP $code")

    /** Why a download did not come: what the screen says, each with what to do. */
    enum class Problem { NO_CONNECTION, NO_SPACE, REFUSED, OTHER }

    class DownloadException(val problem: Problem, message: String) : IOException(message)

    /** Thrown when a download is cancelled before completion. */
    class Cancelled : IOException("cancelled")

    /** Opens a connection for a URL: the network on a device, a stub in tests. */
    @Volatile
    internal var connectionOpener: (URL) -> HttpURLConnection = { it.openConnection() as HttpURLConnection }

    private val REDIRECT_CODES = setOf(
        HttpURLConnection.HTTP_MOVED_PERM,
        HttpURLConnection.HTTP_MOVED_TEMP,
        HttpURLConnection.HTTP_SEE_OTHER,
        307,
        308,
    )
    private const val MAX_REDIRECTS = 8
    private const val MB = 1024L * 1024

    /**
     * The answer of [address], whatever its status; the caller disconnects it. Sends [body] as a
     * POST when there is one.
     *
     * Redirects are followed here, since HttpURLConnection does not go from http to https. Only to
     * http and https, never from https to http, and an Authorization header stays with the host it
     * was meant for. A POST is not sent on: its redirect is the answer.
     */
    fun open(
        address: String,
        headers: Map<String, String> = emptyMap(),
        body: ByteArray? = null,
        connectMs: Int = 15_000,
        readMs: Int = 30_000,
    ): HttpURLConnection {
        val first = URL(address)
        var current = first
        if (!web(first)) throw IOException("Unsupported address: ${first.protocol}")
        repeat(MAX_REDIRECTS + 1) {
            val connection = connectionOpener(current).apply {
                connectTimeout = connectMs
                readTimeout = readMs
                instanceFollowRedirects = false
                for ((name, value) in headers) {
                    if (sameHost(first, current) || !name.equals("Authorization", ignoreCase = true)) setRequestProperty(name, value)
                }
            }
            val code = try {
                if (body != null) {
                    connection.requestMethod = "POST"
                    connection.doOutput = true
                    connection.outputStream.use { it.write(body) }
                }
                connection.responseCode
            } catch (e: IOException) {
                connection.disconnect()
                throw e
            }
            if (body != null || code !in REDIRECT_CODES) return connection
            val location = connection.getHeaderField("Location")?.trim().orEmpty()
            connection.disconnect()
            if (location.isEmpty()) throw IOException("Redirect without Location (HTTP $code)")
            val next = URL(current, location)
            if (!web(next)) throw IOException("Refused redirect to ${next.protocol}")
            if (current.protocol.equals("https", ignoreCase = true) && !next.protocol.equals("https", ignoreCase = true)) {
                throw IOException("Refused redirect from https to ${next.protocol}")
            }
            current = next
        }
        throw IOException("Too many redirects")
    }

    /** The bytes of [address]. Throws [HttpException] when it is not a 2xx, IOException past [limit] bytes. */
    fun bytes(
        address: String,
        headers: Map<String, String> = emptyMap(),
        body: ByteArray? = null,
        connectMs: Int = 15_000,
        readMs: Int = 30_000,
        limit: Int = 64 shl 20,
    ): ByteArray {
        val connection = open(address, headers, body, connectMs, readMs)
        try {
            if (connection.responseCode !in 200..299) throw HttpException(connection.responseCode)
            return connection.inputStream.use { read(it, limit) }
        } finally {
            connection.disconnect()
        }
    }

    /** [bytes] as text. */
    fun text(
        address: String,
        headers: Map<String, String> = emptyMap(),
        body: ByteArray? = null,
        connectMs: Int = 15_000,
        readMs: Int = 30_000,
        limit: Int = 64 shl 20,
    ): String = bytes(address, headers, body, connectMs, readMs, limit).decodeToString()

    /** All of [input]; an IOException when it is more than [limit] bytes. */
    fun read(input: InputStream, limit: Int): ByteArray {
        val out = ByteArrayOutputStream()
        val buffer = ByteArray(16 * 1024)
        while (true) {
            val got = input.read(buffer)
            if (got < 0) return out.toByteArray()
            if (got > limit - out.size()) throw IOException("the answer is larger than expected")
            out.write(buffer, 0, got)
        }
    }

    /**
     * Downloads [address] into [to] (through "<to>.part", so a file that is there is whole).
     * [progress] is told the bytes so far and the whole (0 where the server does not say). Throws
     * [DownloadException], or [Cancelled] once [keepGoing] says no.
     */
    fun download(
        address: String,
        to: File,
        keepGoing: () -> Boolean = { true },
        headers: Map<String, String> = emptyMap(),
        progress: (Long, Long) -> Unit = { _, _ -> },
    ) {
        val part = File(to.path + ".part")
        to.parentFile?.mkdirs()
        var connection: HttpURLConnection? = null
        try {
            connection = network { open(address, headers) }
            val code = network { connection.responseCode }
            if (code != HttpURLConnection.HTTP_OK) throw DownloadException(Problem.REFUSED, "HTTP $code")
            val whole = connection.contentLengthLong.coerceAtLeast(0)
            var got = 0L
            network { connection.inputStream }.use { stream ->
                part.outputStream().use { out ->
                    val buffer = ByteArray(64 * 1024)
                    var told = 0L
                    while (true) {
                        if (!keepGoing()) throw Cancelled()
                        val read = network { stream.read(buffer) }
                        if (read < 0) break
                        out.write(buffer, 0, read)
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
        } catch (e: IOException) {
            part.delete()
            if (e is DownloadException || e is Cancelled) throw e
            throw DownloadException(if (noSpace(e, to)) Problem.NO_SPACE else Problem.OTHER, e.message ?: e.javaClass.simpleName)
        } finally {
            connection?.disconnect()
        }
    }

    private inline fun <T> network(ask: () -> T): T = try {
        ask()
    } catch (e: IOException) {
        throw DownloadException(Problem.NO_CONNECTION, e.message ?: e.javaClass.simpleName)
    }

    private fun web(url: URL) = url.protocol.lowercase().let { it == "http" || it == "https" }

    private fun sameHost(a: URL, b: URL) = a.host.equals(b.host, ignoreCase = true)

    private fun noSpace(e: IOException, to: File): Boolean =
        e.message?.contains("ENOSPC") == true || e.message?.contains("No space left", ignoreCase = true) == true ||
            (to.parentFile?.usableSpace ?: Long.MAX_VALUE) < 1 * MB
}
