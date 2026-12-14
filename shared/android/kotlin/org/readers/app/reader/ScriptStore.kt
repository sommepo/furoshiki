// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the ARMSX2 Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.File
import java.net.HttpURLConnection
import java.net.URI
import java.net.URL
import java.nio.ByteBuffer
import java.nio.charset.CharacterCodingException
import java.nio.charset.CodingErrorAction
import java.security.MessageDigest
import org.json.JSONArray
import org.json.JSONObject

/**
 * Game scripts (text profiles) to install: the list this repository publishes of them
 * (`reader/profiles/index.json`, made by tools/reader/scripts-index.py), what is
 * installed and how it compares, and installing and removing one in the app's profiles folder.
 * The same rules as the desktop app's `reader/desktop/script_index.*`.
 */
object ScriptStore {
    /**
     * The version of the profile API this app has. A script asks for one with `-- reader: api N`.
     * 2 added reader.progress with mem.w8/w16/w32; 3 reader.action, mem.w64 and a layout's `screen`.
     */
    const val API = 3

    /** Where the list is fetched from. */
    val DEFAULT_INDEX_URL get() = Console.SCRIPT_INDEX_URL

    /** What fetches a file: the network on a device, something else in tests. */
    @Volatile
    var fetcher: (String) -> ByteArray = ::download

    @Volatile
    var indexUrl: String = DEFAULT_INDEX_URL

    private const val INDEX_FORMAT = 1
    private const val SCRIPT_MAX = 1L shl 20
    private const val DATA_MAX = 16L shl 20
    private const val RECORD = ".installed.json"
    /** An install's work folder inside the profiles folder ([Folder.install]). */
    private const val UPDATE = ".update"
    private const val JOURNAL = "journal.json"
    private val FILE_REST = Regex("[A-Za-z0-9_-]+(\\.[A-Za-z0-9_-]+)*")
    private val ENGINE_ID = Regex("engine-[a-z0-9][a-z0-9-]*")
    private val NAMES_FILE = Regex("names-[a-z0-9][a-z0-9-]*\\.zip")
    private val API_LINE = Regex("^--\\s*reader:\\s*api\\s+(\\d+)\\s*$")

    data class FileEntry(val file: String, val sha256: String, val size: Long)

    data class Entry(
        val id: String,
        val title: String,
        val reads: String,
        val version: String,
        val api: Int,
        val script: FileEntry,
        val data: List<FileEntry>,
        /**
         * The game's names dictionary ("names-<title>.zip", tools/titles.py: docs/titles.md),
         * installed beside the script; one zip may be several games'.
         */
        val names: FileEntry? = null,
    )

    enum class State { NOT_INSTALLED, INSTALLED, UPDATE, OWN, TOO_NEW }

    open class ScriptException(message: String) : Exception(message)

    /** A file the server does not have (HTTP 404), such as the list of a console with no scripts yet. */
    class NotThere(message: String) : ScriptException(message)

    /** Whether [name] is a names dictionary's file: "names-<title>.zip", the title in lower case. */
    fun isNamesFile(name: String): Boolean = NAMES_FILE.matches(name)

    /** Whether [id] is an engine script's: "engine-<name>", lower-case letters, digits and hyphens. */
    fun isEngineId(id: String): Boolean = ENGINE_ID.matches(id)

    /** The game a file of this name belongs to ("<ID>.lua", "<ID>.<name>"), or null. */
    fun idOfFile(name: String): String? {
        val dot = name.indexOf('.')
        if (dot <= 0 || !FILE_REST.matches(name.substring(dot + 1))) return null
        val id = name.substring(0, dot)
        return id.takeIf { isEngineId(it) || ReaderCatalog.titleIdOf("$it.lua") == it }
    }

    fun sha256(bytes: ByteArray): String =
        MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }

    /** The API a script's source says it needs; 1 when it says nothing. */
    fun apiOf(source: String): Int {
        for (raw in source.lineSequence()) {
            val line = raw.trim()
            if (line.isEmpty()) continue
            if (!line.startsWith("--")) break
            API_LINE.matchEntire(line)?.let { return it.groupValues[1].toInt() }
        }
        return 1
    }

    /** Reads a list; throws [ScriptException] when it is not one this app understands. */
    fun parseIndex(json: ByteArray): List<Entry> {
        val root = try {
            JSONObject(String(json, Charsets.UTF_8))
        } catch (e: Exception) {
            throw ScriptException("The list of scripts is not JSON")
        }
        val format = root.optInt("format", 0)
        if (format < 1 || format > INDEX_FORMAT) {
            throw ScriptException("The list of scripts is in a format this app does not know ($format): a newer app may read it")
        }
        val scripts = root.optJSONArray("scripts") ?: JSONArray()
        val out = ArrayList<Entry>()
        for (i in 0 until scripts.length()) {
            val o = scripts.optJSONObject(i) ?: continue
            val id = o.optString("id").trim()
            val script = fileOf(o) ?: continue
            // An entry whose file is not its game's script is passed over.
            if (ReaderCatalog.titleIdOf(script.file) != id) continue
            val data = ArrayList<FileEntry>()
            var whole = true
            val list = o.optJSONArray("data") ?: JSONArray()
            for (j in 0 until list.length()) {
                val file = list.optJSONObject(j)?.let(::fileOf)
                if (file == null || idOfFile(file.file) != id || file.file == script.file) {
                    whole = false
                    break
                }
                data.add(file)
            }
            if (!whole) continue
            out.add(Entry(
                id,
                o.optString("title").trim().ifEmpty { id },
                o.optString("reads").trim(),
                o.optString("version").trim(),
                o.optInt("api", 1),
                script,
                data,
                // Names that are not as they should be are passed over; the script is still listed.
                o.optJSONObject("names")?.let(::namesOf),
            ))
        }
        return out
    }

    /**
     * A list's engine scripts (its "engines"), each as an [Entry] whose id is its file's name
     * without ".lua" ("engine-<name>"): compared, installed and recorded as a game's script is.
     * They are not games. Empty for a list that has none or cannot be read.
     */
    fun parseEngines(json: ByteArray): List<Entry> {
        val engines = runCatching { JSONObject(String(json, Charsets.UTF_8)) }.getOrNull()
            ?.takeIf { it.optInt("format", 0) in 1..INDEX_FORMAT }?.optJSONArray("engines") ?: return emptyList()
        val out = ArrayList<Entry>()
        for (i in 0 until engines.length()) {
            val o = engines.optJSONObject(i) ?: continue
            val name = o.optString("engine").trim()
            val id = "engine-$name"
            val script = fileOf(o) ?: continue
            if (!isEngineId(id) || script.file != "$id.lua") continue
            out.add(Entry(id, name, o.optString("reads").trim(), "", o.optInt("api", 1), script, emptyList()))
        }
        return out
    }

    /**
     * Fetches and installs the engine scripts of the list [json] (read from [index]) that the
     * app has not got as the list has them. One the user wrote or changed is left alone, as is
     * one that needs a newer app. [bundled] reads a script the app comes with, by file name.
     * The names of the ones installed; a script that cannot be fetched is passed over.
     */
    fun installEngines(json: ByteArray, index: String, folder: Folder, bundled: (String) -> ByteArray?): List<String> {
        val installed = ArrayList<String>()
        for (entry in parseEngines(json)) {
            val state = stateOf(entry, folder.script(entry.id), bundled(entry.script.file), folder.recorded(entry.id))
            if (state != State.NOT_INSTALLED && state != State.UPDATE) continue
            runCatching {
                folder.install(entry, mapOf(entry.script.file to fetcher(urlOf(entry.script.file, index))))
                installed.add(entry.title)
            }
        }
        return installed
    }

    private fun namesOf(o: JSONObject): FileEntry? {
        val file = FileEntry(o.optString("file").trim(), o.optString("sha256").trim().lowercase(), o.optLong("size", -1))
        return file.takeIf { isNamesFile(it.file) && it.sha256.length == 64 && it.size in 0..DATA_MAX }
    }

    private fun fileOf(o: JSONObject): FileEntry? {
        val file = FileEntry(o.optString("file").trim(), o.optString("sha256").trim().lowercase(), o.optLong("size", -1))
        return file.takeIf { idOfFile(it.file) != null && it.sha256.length == 64 && it.size >= 0 }
    }

    /** Compares remote [entry] against any local override, bundled script, and recorded install hash. */
    fun stateOf(entry: Entry, user: ByteArray?, bundled: ByteArray?, recorded: String): State {
        if (entry.api > API) return State.TOO_NEW
        if (user != null) {
            val sha = sha256(user)
            if (sha == entry.script.sha256) return State.INSTALLED
            return if (recorded.isNotEmpty() && sha == recorded) State.UPDATE else State.OWN
        }
        if (bundled != null) return if (sha256(bundled) == entry.script.sha256) State.INSTALLED else State.UPDATE
        return State.NOT_INSTALLED
    }

    /** The address of a file the list names: beside the list. */
    fun urlOf(file: String, index: String = indexUrl): String = URI(index).resolve(file).toString()

    private fun download(address: String): ByteArray {
        val connection = URL(address).openConnection() as HttpURLConnection
        connection.connectTimeout = 15_000
        connection.readTimeout = 30_000
        try {
            val code = connection.responseCode
            if (code == HttpURLConnection.HTTP_NOT_FOUND) throw NotThere("Could not fetch $address ($code)")
            if (code != HttpURLConnection.HTTP_OK) throw ScriptException("Could not fetch $address ($code)")
            return connection.inputStream.use { it.readBytes() }
        } finally {
            connection.disconnect()
        }
    }

    private fun isUtf8(bytes: ByteArray): Boolean = try {
        Charsets.UTF_8.newDecoder()
            .onMalformedInput(CodingErrorAction.REPORT)
            .onUnmappableCharacter(CodingErrorAction.REPORT)
            .decode(ByteBuffer.wrap(bytes))
        true
    } catch (_: CharacterCodingException) {
        false
    }

    /** One install or recovery at a time in this process, whichever [Folder] object asks. */
    private val installLock = Any()

    /**
     * For tests: asked before each step of an install's switch ("switch:<file>", "record"); true
     * makes that step fail as a file that cannot be written would.
     */
    @Volatile
    var testFault: ((String) -> Boolean)? = null

    /**
     * Local profiles directory and its installation manifest (`.installed.json`). An install that
     * an earlier run left unfinished is undone when the object is made.
     */
    class Folder(val dir: File) {
        private val work = File(dir, UPDATE)

        init {
            if (work.exists()) synchronized(installLock) { recover() }
        }

        /**
         * Undoes an install that did not finish (in this run or an earlier one) and removes its
         * work folder. With [installLock] held.
         */
        private fun recover() {
            val journal = runCatching { JSONObject(File(work, JOURNAL).readText()) }.getOrNull()
            if (journal != null && !journal.optBoolean("done")) {
                // The switch began and did not finish: every file goes back to what it was.
                val added = journal.optJSONArray("added") ?: JSONArray()
                val wasAdded = { name: String -> (0 until added.length()).any { added.optString(it) == name } }
                val names = journal.optJSONArray("files") ?: JSONArray()
                for (i in 0 until names.length()) {
                    val name = names.optString(i)
                    if (idOfFile(name) == null) continue
                    val kept = File(work, "old/$name")
                    if (kept.exists()) {
                        File(dir, name).delete()
                        kept.renameTo(File(dir, name))
                    } else if (!File(work, "new/$name").exists() && wasAdded(name)) {
                        File(dir, name).delete() // the new file, where there was none before
                    }
                }
                // The record says what it said before, whether or not the new entry was written.
                val id = journal.optString("id")
                val root = runCatching { JSONObject(File(dir, RECORD).readText()) }.getOrNull()
                if (id.isNotEmpty() && root != null) {
                    val before = journal.optJSONObject("record_before")
                    val now = root.optJSONObject(id)
                    if (before?.toString() != now?.toString()) {
                        if (before != null) root.put(id, before) else root.remove(id)
                        runCatching { write(RECORD, root.toString(2).toByteArray()) }
                    }
                }
            }
            // Without a journal nothing was switched; with a finished one everything was.
            work.deleteRecursively()
        }

        fun script(id: String): ByteArray? = File(dir, "$id.lua").takeIf { it.isFile }?.readBytes()

        fun recorded(id: String): String = record().optJSONObject(id)?.optString("sha256").orEmpty()

        private fun record(): JSONObject = try {
            JSONObject(File(dir, RECORD).readText())
        } catch (_: Exception) {
            JSONObject()
        }

        private fun write(name: String, bytes: ByteArray) {
            if (!dir.isDirectory && !dir.mkdirs()) throw ScriptException("Cannot make the folder $dir")
            val tmp = File(dir, "$name.part")
            tmp.writeBytes(bytes)
            if (!tmp.renameTo(File(dir, name))) {
                tmp.delete()
                throw ScriptException("Cannot write $name")
            }
        }

        /**
         * Installs the list's script of [entry] and its data files, [files] holding the bytes of
         * each by name, after checking every one against the list and the script against this
         * app's API. Throws [ScriptException] when a check fails or a file cannot be written. The
         * script, its data files and the record change together or not at all: after a failure
         * the folder is as it was.
         */
        fun install(entry: Entry, files: Map<String, ByteArray>) {
            fun check(wanted: FileEntry): ByteArray {
                val bytes = files[wanted.file] ?: throw ScriptException("${wanted.file} was not fetched")
                if (idOfFile(wanted.file) != entry.id) throw ScriptException("${wanted.file} is not a file of ${entry.id}")
                if (bytes.size.toLong() != wanted.size || sha256(bytes) != wanted.sha256) {
                    throw ScriptException("${wanted.file} is not the file the list names (it may have changed since the list was read: try again)")
                }
                return bytes
            }
            if (entry.api > API) throw ScriptException("This script needs a newer app")
            val source = check(entry.script)
            if (!isUtf8(source) || apiOf(String(source, Charsets.UTF_8)) > API) {
                throw ScriptException("${entry.script.file} is not a script this app can run")
            }
            val data = entry.data.map { it.file to check(it) }
            // A whole revision is staged first, then switched in, so that the folder never holds a
            // new data file beside the old script (or a record that names another revision than
            // the files):
            //   .update/new/<file>   every file of the new revision
            //   .update/journal.json which files, which of them are new, the record's entry before
            //   .update/old/<file>   each file as it was, moved there as its new one takes its place
            // A failure at any step, or a start that finds an unfinished journal (recover), puts
            // the files and the record back as they were, the user's own changes included.
            synchronized(installLock) {
                recover()
                try {
                    // The data first, the script last, as they were always written.
                    val all = data + (entry.script.file to source)
                    val fresh = File(work, "new")
                    val old = File(work, "old")
                    if ((!fresh.isDirectory && !fresh.mkdirs()) || (!old.isDirectory && !old.mkdirs())) {
                        throw ScriptException("Cannot make the folder $work")
                    }
                    for ((name, bytes) in all) File(fresh, name).writeBytes(bytes)
                    val root = record()
                    val journal = JSONObject()
                        .put("id", entry.id)
                        .put("files", JSONArray(all.map { it.first }))
                        .put("added", JSONArray(all.map { it.first }.filter { !File(dir, it).exists() }))
                        .put("done", false)
                    root.optJSONObject(entry.id)?.let { journal.put("record_before", JSONObject(it.toString())) }
                    write("$UPDATE/$JOURNAL", journal.toString().toByteArray())
                    for ((name, _) in all) {
                        val target = File(dir, name)
                        if (target.exists() && !target.renameTo(File(old, name))) throw ScriptException("Cannot replace $name")
                        if (testFault?.invoke("switch:$name") == true || !File(fresh, name).renameTo(target)) {
                            throw ScriptException("Cannot write $name")
                        }
                    }
                    root.put(entry.id, JSONObject().put("sha256", entry.script.sha256).put("data", JSONArray(data.map { it.first })))
                    if (testFault?.invoke("record") == true) throw ScriptException("Cannot write $RECORD")
                    write(RECORD, root.toString(2).toByteArray())
                    // Everything is in place: the journal says so before the work folder goes, and
                    // if that cannot be written the journal itself goes first.
                    if (runCatching { write("$UPDATE/$JOURNAL", journal.put("done", true).toString().toByteArray()) }.isFailure) {
                        File(work, JOURNAL).delete()
                    }
                    work.deleteRecursively()
                } catch (e: Exception) {
                    recover()
                    throw if (e is ScriptException) e else ScriptException("Cannot write the script's files (${e.message ?: e.javaClass.simpleName})")
                }
            }
            // The names come along where they were fetched as the list has them; without them the
            // script is installed all the same (they are fetched again with the list).
            files[entry.names?.file]?.let { runCatching { installNames(entry, it) } }
        }

        /** Whether the folder lacks [entry]'s names dictionary as the list has it (none, or another). */
        fun needsNames(entry: Entry): Boolean {
            val names = entry.names ?: return false
            val file = File(dir, names.file)
            return !file.isFile || file.length() != names.size || sha256(file.readBytes()) != names.sha256
        }

        /** Writes [entry]'s names dictionary, [bytes] checked against the list. */
        fun installNames(entry: Entry, bytes: ByteArray) {
            val names = entry.names ?: throw ScriptException("${entry.id} has no names dictionary")
            if (bytes.size.toLong() != names.size || sha256(bytes) != names.sha256) {
                throw ScriptException("${names.file} is not the file the list names")
            }
            write(names.file, bytes)
        }

        /**
         * Installs locally selected files by filename: `<ID>.lua` for a script, `<ID>.<name>` for
         * a data file. Returns the installed game IDs and any rejected file error messages.
         */
        fun installFiles(files: List<Pair<String, ByteArray>>): Pair<List<String>, List<String>> {
            val installed = ArrayList<String>()
            val problems = ArrayList<String>()
            val root = record()
            for ((name, bytes) in files) {
                val id = idOfFile(name)
                if (id == null) {
                    problems.add("$name: not a game's script or data file (a script is named after its game, as ${Console.SCRIPT_EXAMPLE})")
                    continue
                }
                val script = name.endsWith(".lua")
                if (bytes.size > (if (script) SCRIPT_MAX else DATA_MAX)) {
                    problems.add("$name: too large")
                    continue
                }
                if (script && (ReaderCatalog.titleIdOf(name) == null || !isUtf8(bytes))) {
                    problems.add("$name: not a script (a script is UTF-8 text)")
                    continue
                }
                if (script && apiOf(String(bytes, Charsets.UTF_8)) > API) {
                    problems.add("$name: needs a newer app")
                    continue
                }
                try {
                    write(name, bytes)
                } catch (e: ScriptException) {
                    problems.add(e.message.orEmpty())
                    continue
                }
                if (script) {
                    installed.add(id)
                    root.remove(id) // mark as a custom local override
                }
            }
            runCatching { write(RECORD, root.toString(2).toByteArray()) }
            return installed to problems
        }

        /** Removes the game's script and the data files that came with it from the list. */
        fun remove(id: String): Boolean {
            val root = record()
            val data = root.optJSONObject(id)?.optJSONArray("data") ?: JSONArray()
            for (i in 0 until data.length()) {
                val name = data.optString(i)
                if (idOfFile(name) == id) File(dir, name).delete()
            }
            val had = File(dir, "$id.lua").delete()
            if (root.has(id)) {
                root.remove(id)
                runCatching { write(RECORD, root.toString(2).toByteArray()) }
            }
            return had
        }
    }
}
