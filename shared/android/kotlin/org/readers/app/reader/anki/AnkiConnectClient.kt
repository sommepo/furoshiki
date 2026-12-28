// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.anki

import java.io.BufferedInputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.InetSocketAddress
import java.net.Socket
import java.net.URI
import java.util.Base64
import org.json.JSONArray
import org.json.JSONObject

/**
 * AnkiConnect (version 6 protocol): Anki on a computer reached over the network, or AnkiConnect
 * Android on this device. Media is sent inline, so the other side does not need access to this
 * device. Only actions that AnkiConnect Android has as well are used.
 *
 * AnkiConnect uses plain HTTP, which Android blocks in its default HTTP client unless cleartext
 * traffic is enabled app-wide. Rather than enabling cleartext globally, plain HTTP requests to
 * the configured address are written directly over a socket; HTTPS addresses (e.g. behind a
 * reverse proxy) use the platform HTTP client as usual.
 */
class AnkiConnectClient(
    private val url: String,
    private val key: String = "",
    private val connectTimeoutMs: Int = CONNECT_TIMEOUT_MS,
    private val readTimeoutMs: Int = READ_TIMEOUT_MS
) : AnkiClient {

    override fun deckNames(): List<String> = strings(invoke("deckNames"))

    override fun createDeck(name: String) {
        invoke("createDeck", JSONObject().put("deck", name))
    }

    override fun modelNames(): List<String> = strings(invoke("modelNames"))

    override fun fieldNames(model: String): List<String> =
        strings(invoke("modelFieldNames", JSONObject().put("modelName", model)))

    override fun cardTypes(model: String): CardTypes {
        val name = JSONObject().put("modelName", model)
        val templates = invoke("modelTemplates", name) as? JSONObject ?: throw AnkiException("Unexpected reply from AnkiConnect")
        val types = templates.keys().asSequence().map { type ->
            val sides = templates.getJSONObject(type)
            CardType(type, sides.optString("Front"), sides.optString("Back"))
        }.toList()
        return CardTypes(types, (invoke("modelStyling", name) as? JSONObject)?.optString("css").orEmpty())
    }

    override fun storeMedia(file: File, preferredName: String): String {
        val data = Base64.getEncoder().encodeToString(file.readBytes())
        val result = invoke(
            "storeMediaFile",
            JSONObject().put("filename", preferredName).put("data", data)
        )
        return (result as? String)?.takeIf { it.isNotEmpty() } ?: preferredName
    }

    override fun addNote(
        deck: String,
        model: String,
        fields: Map<String, String>,
        tags: List<String>,
        duplicates: Duplicates
    ): Long {
        val options = JSONObject().put("allowDuplicate", duplicates == Duplicates.ALLOW)
        if (duplicates == Duplicates.REFUSE_IN_DECK) {
            options.put("duplicateScope", "deck").put(
                "duplicateScopeOptions",
                JSONObject().put("deckName", deck).put("checkChildren", true)
            )
        }
        val note = JSONObject()
            .put("deckName", deck)
            .put("modelName", model)
            .put("fields", JSONObject(fields as Map<*, *>))
            .put("tags", JSONArray(tags))
            .put("options", options)
        val result = invoke("addNote", JSONObject().put("note", note))
        return (result as? Number)?.toLong()
            ?: throw AnkiException("Couldn't add the card. Check your deck, note type, and fields in Anki setup")
    }

    override fun updateNote(noteId: Long, fields: Map<String, String>, tags: List<String>) {
        if (fields.isNotEmpty()) {
            val note = JSONObject().put("id", noteId).put("fields", JSONObject(fields as Map<*, *>))
            invoke("updateNoteFields", JSONObject().put("note", note))
        }
        if (tags.isNotEmpty()) {
            invoke("addTags", JSONObject().put("notes", JSONArray(listOf(noteId))).put("tags", tags.joinToString(" ")))
        }
    }

    override fun deleteNote(noteId: Long) {
        invoke("deleteNotes", JSONObject().put("notes", JSONArray(listOf(noteId))))
    }

    override fun findNotes(deck: String?, field: String, value: String): List<Long> =
        findNotesWhere(AnkiSearch.fieldIs(deck, field, value))

    override fun findNotesWhere(query: String): List<Long> =
        ids(invoke("findNotes", JSONObject().put("query", query)))

    /** All of [values] in one request (AnkiConnect's `multi`). */
    override fun findNotesEach(deck: String?, field: String, values: List<String>): List<List<Long>> {
        if (values.isEmpty()) return emptyList()
        val actions = JSONArray()
        for (value in values) {
            val one = JSONObject().put("action", "findNotes").put("version", 6)
                .put("params", JSONObject().put("query", AnkiSearch.fieldIs(deck, field, value)))
            // AnkiConnect checks the key of every action inside a multi as well.
            if (key.isNotEmpty()) one.put("key", key)
            actions.put(one)
        }
        val results = invoke("multi", JSONObject().put("actions", actions)) as? JSONArray
        if (results == null || results.length() != values.size) {
            throw AnkiException("Unexpected reply from AnkiConnect")
        }
        return List(results.length()) { index ->
            // An action that names its version is answered as a reply of its own, with its
            // error; an older AnkiConnect answers with the bare result.
            when (val item = results.get(index)) {
                is JSONObject -> {
                    throwIfRefused(item)
                    ids(item.opt("result"))
                }

                else -> ids(item)
            }
        }
    }

    override fun fieldOf(noteIds: List<Long>, field: String): Map<Long, String> {
        if (noteIds.isEmpty()) return emptyMap()
        val notes = invoke("notesInfo", JSONObject().put("notes", JSONArray(noteIds))) as? JSONArray
            ?: throw AnkiException("Unexpected reply from AnkiConnect")
        val out = HashMap<Long, String>()
        for (index in 0 until notes.length()) {
            // A note deleted since it was found comes back as an empty object.
            val note = notes.optJSONObject(index) ?: continue
            if (!note.has("noteId")) continue
            val value = note.optJSONObject("fields")?.optJSONObject(field) ?: continue
            out[note.getLong("noteId")] = value.optString("value")
        }
        return out
    }

    override fun fieldsOf(noteId: Long): Map<String, String>? {
        val notes = invoke("notesInfo", JSONObject().put("notes", JSONArray(listOf(noteId)))) as? JSONArray
            ?: throw AnkiException("Unexpected reply from AnkiConnect")
        // A note that is gone comes back as an empty object.
        val note = notes.optJSONObject(0)?.takeIf { it.has("noteId") } ?: return null
        val fields = note.optJSONObject("fields") ?: throw AnkiException("Unexpected reply from AnkiConnect")
        return fields.keys().asSequence().associateWith { fields.optJSONObject(it)?.optString("value").orEmpty() }
    }

    private fun ids(value: Any?): List<Long> {
        val array = value as? JSONArray ?: throw AnkiException("Unexpected reply from AnkiConnect")
        return List(array.length()) { array.optLong(it) }
    }

    override fun showNotes(noteIds: List<Long>) {
        if (noteIds.isEmpty()) return
        val params = JSONObject().put("query", AnkiSearch.notes(noteIds))
        // The browser does not open while another request to the collection runs ("A collection
        // operation is active."), and this app's own reads of the deck are such requests. They
        // end within a second, so it is asked again for a while.
        val start = System.nanoTime()
        while (true) {
            try {
                invoke("guiBrowse", params)
                return
            } catch (e: AnkiException) {
                val text = e.message.orEmpty()
                val busy = "operation is active" in text || "active collection operation" in text
                if (!busy || System.nanoTime() - start > BUSY_WAIT_MS * 1_000_000L) throw e
            }
            Thread.sleep(BUSY_RETRY_MS)
        }
    }

    /** The protocol version the server reports; a cheap way to test the connection. */
    fun version(): Int = (invoke("version") as? Number)?.toInt()
        ?: throw AnkiException("Unexpected reply from AnkiConnect")

    private fun strings(value: Any?): List<String> {
        val array = value as? JSONArray ?: throw AnkiException("Unexpected reply from AnkiConnect")
        return List(array.length()) { array.optString(it) }
    }

    private fun invoke(action: String, params: JSONObject? = null): Any? {
        val request = JSONObject().put("action", action).put("version", 6)
        if (params != null) request.put("params", params)
        if (key.isNotEmpty()) request.put("key", key)
        val body = request.toString().toByteArray(Charsets.UTF_8)

        val text = try {
            // "192.168.1.5:8765" is what people type; that is http.
            val address = url.trim()
            if (address.isEmpty()) {
                throw AnkiException("Enter the address of AnkiConnect, for example http://192.168.1.5:8765")
            }
            val target = URI(if ("://" in address) address else "http://$address")
            when (target.scheme?.lowercase()) {
                "http" -> postPlain(target, body)
                "https" -> postSecure(target, body)
                else -> throw AnkiException("The AnkiConnect address must start with http:// or https://")
            }
        } catch (e: AnkiException) {
            throw e
        } catch (e: Exception) {
            throw AnkiUnreachableException("Couldn't reach AnkiConnect at $url. Check that Anki is open with the AnkiConnect add-on", e)
        }

        val reply = try {
            JSONObject(text)
        } catch (e: Exception) {
            throw AnkiUnreachableException("Couldn't understand the answer. Check that the address is AnkiConnect's", e)
        }
        throwIfRefused(reply)
        return if (reply.isNull("result")) null else reply.get("result")
    }

    /** Throws what the "error" of a reply says went wrong, if anything did. */
    private fun throwIfRefused(reply: JSONObject) {
        if (reply.isNull("error")) return
        val said = reply.optString("error")
        // "valid api key must be provided"
        if (said.contains("api key", ignoreCase = true)) throw AnkiKeyException()
        throw AnkiException(said)
    }

    private fun postSecure(target: URI, body: ByteArray): String {
        val connection = target.toURL().openConnection() as HttpURLConnection
        try {
            connection.connectTimeout = connectTimeoutMs
            connection.readTimeout = readTimeoutMs
            connection.requestMethod = "POST"
            connection.doOutput = true
            connection.instanceFollowRedirects = false
            connection.setRequestProperty("Content-Type", "application/json")
            connection.outputStream.use { it.write(body) }
            val status = connection.responseCode
            if (status != HttpURLConnection.HTTP_OK) throw AnkiUnreachableException("AnkiConnect answered HTTP $status")
            return connection.inputStream.use { readToEnd(it) }.toString(Charsets.UTF_8)
        } finally {
            connection.disconnect()
        }
    }

    /** One HTTP/1.1 POST over a plain socket; the reply's body as text. */
    private fun postPlain(target: URI, body: ByteArray): String {
        val host = target.host ?: throw AnkiException("The AnkiConnect address has no host name")
        val port = if (target.port > 0) target.port else 80
        val path = buildString {
            append(target.rawPath?.takeIf { it.isNotEmpty() } ?: "/")
            target.rawQuery?.let { append('?').append(it) }
        }
        Socket().use { socket ->
            socket.connect(InetSocketAddress(host, port), connectTimeoutMs)
            socket.soTimeout = readTimeoutMs
            val out = socket.getOutputStream()
            val hostHeader = if (host.contains(':')) "[$host]" else host
            out.write(
                (
                    "POST $path HTTP/1.1\r\nHost: $hostHeader:$port\r\n" +
                        "Content-Type: application/json\r\nContent-Length: ${body.size}\r\n" +
                        "Connection: close\r\n\r\n"
                    ).toByteArray(Charsets.US_ASCII)
            )
            out.write(body)
            out.flush()

            val input = BufferedInputStream(socket.getInputStream())
            val statusLine = readLine(input) ?: throw AnkiUnreachableException("AnkiConnect closed the connection")
            val status = statusLine.split(' ').getOrNull(1)?.toIntOrNull()
                ?: throw AnkiUnreachableException("Couldn't understand the answer. Check that the address is AnkiConnect's")
            var length = -1L
            var chunked = false
            while (true) {
                val line = readLine(input) ?: break
                if (line.isEmpty()) break
                val colon = line.indexOf(':')
                if (colon <= 0) continue
                val name = line.substring(0, colon).trim().lowercase()
                val value = line.substring(colon + 1).trim()
                when (name) {
                    "content-length" -> length = value.toLongOrNull() ?: -1L
                    "transfer-encoding" -> chunked = value.lowercase().contains("chunked")
                }
            }
            if (status != HttpURLConnection.HTTP_OK) throw AnkiUnreachableException("AnkiConnect answered HTTP $status")
            val bytes = when {
                chunked -> readChunked(input)
                length > MAX_REPLY_BYTES -> throw AnkiReplyTooLargeException()
                length >= 0 -> readExactly(input, length.toInt())
                else -> readToEnd(input)
            }
            return bytes.toString(Charsets.UTF_8)
        }
    }

    /** A header line without its line break, or null at the end of the stream. */
    private fun readLine(input: InputStream): String? {
        val line = ByteArrayOutputStream()
        while (true) {
            val c = input.read()
            if (c < 0) return if (line.size() == 0) null else line.toString("ISO-8859-1")
            if (c == '\n'.code) return line.toString("ISO-8859-1").removeSuffix("\r")
            line.write(c)
            if (line.size() > MAX_HEADER_BYTES) throw AnkiUnreachableException("Couldn't understand the answer. Check that the address is AnkiConnect's")
        }
    }

    private fun readExactly(input: InputStream, count: Int): ByteArray {
        val bytes = ByteArray(count)
        var read = 0
        while (read < count) {
            val n = input.read(bytes, read, count - read)
            if (n < 0) break
            read += n
        }
        return if (read == count) bytes else bytes.copyOf(read)
    }

    private fun readToEnd(input: InputStream): ByteArray {
        val out = ByteArrayOutputStream()
        val buffer = ByteArray(64 * 1024)
        while (true) {
            val n = input.read(buffer)
            if (n < 0) return out.toByteArray()
            if (out.size().toLong() + n > MAX_REPLY_BYTES) throw AnkiReplyTooLargeException()
            out.write(buffer, 0, n)
        }
    }

    private fun readChunked(input: InputStream): ByteArray {
        val out = ByteArrayOutputStream()
        while (true) {
            val size = readLine(input)?.substringBefore(';')?.trim()?.toIntOrNull(16) ?: break
            if (size <= 0) break
            if (out.size().toLong() + size > MAX_REPLY_BYTES) throw AnkiReplyTooLargeException()
            out.write(readExactly(input, size))
            readLine(input) // the line break after the chunk
        }
        return out.toByteArray()
    }

    companion object {
        const val CONNECT_TIMEOUT_MS = 8_000
        const val READ_TIMEOUT_MS = 30_000
        private const val MAX_HEADER_BYTES = 16 * 1024

        /** The longest answer read, as on the desktop. A page of notesInfo is the largest. */
        const val MAX_REPLY_BYTES = 32 * 1024 * 1024
        private const val BUSY_WAIT_MS = 6_000
        private const val BUSY_RETRY_MS = 200L
    }
}
