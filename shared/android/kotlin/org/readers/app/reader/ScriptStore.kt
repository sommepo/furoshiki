// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the ARMSX2 Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.File
import java.net.URI
import java.security.MessageDigest

/**
 * Game scripts to install: fetching the published list and its files, and
 * shared/scripts/script_store.h, which has the rules and describes them, in Kotlin's types.
 */
object ScriptStore {
    /** The version of what `reader.*` offers a script. */
    val API = NativeLogic.scriptApi()

    /** Where the list is fetched from. */
    val DEFAULT_INDEX_URL get() = Console.SCRIPT_INDEX_URL

    /** What fetches a file: the network on a device, something else in tests. */
    @Volatile
    var fetcher: (String) -> ByteArray = ::download

    @Volatile
    var indexUrl: String = DEFAULT_INDEX_URL

    data class FileEntry(val file: String, val sha256: String, val size: Long)

    data class Entry(
        val id: String,
        val title: String,
        val reads: String,
        val version: String,
        val api: Int,
        val script: FileEntry,
        val data: List<FileEntry>,
        val names: FileEntry? = null,
    )

    /** In the order of the C++ enum. */
    enum class State { NOT_INSTALLED, INSTALLED, UPDATE, OWN, TOO_NEW }

    open class ScriptException(message: String) : Exception(message)

    /** A file the server does not have (HTTP 404), such as the list of a console with no scripts yet. */
    class NotThere(message: String) : ScriptException(message)

    fun sha256(bytes: ByteArray): String =
        MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }

    // An entry crosses to C++ as strings: its own, its script's three, its names dictionary's
    // three (empty for none), then three for each data file (logic_jni.cpp).

    private fun strings(entry: Entry): Array<String> {
        val files = listOf(entry.script, entry.names ?: FileEntry("", "", 0)) + entry.data
        return (listOf(entry.id, entry.title, entry.reads, entry.version, entry.api.toString()) +
            files.flatMap { listOf(it.file, it.sha256, it.size.toString()) }).toTypedArray()
    }

    private fun entry(of: Array<String>): Entry {
        val files = (5 until of.size step 3).map { FileEntry(of[it], of[it + 1], of[it + 2].toLong()) }
        return Entry(of[0], of[1], of[2], of[3], of[4].toInt(), files[0], files.drop(2), files[1].takeIf { it.file.isNotEmpty() })
    }

    private fun entries(json: ByteArray, engines: Boolean): List<Entry> {
        val problem = arrayOfNulls<String>(1)
        return NativeLogic.scriptList(json, Console.GAME_ID.pattern, engines, problem)?.map(::entry)
            ?: throw ScriptException(problem[0].orEmpty())
    }

    /** The games' scripts of a list; throws [ScriptException] when it is not one this app understands. */
    fun parseIndex(json: ByteArray): List<Entry> = entries(json, engines = false)

    /** The engine scripts of a list, which are not games. */
    fun parseEngines(json: ByteArray): List<Entry> = entries(json, engines = true)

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

    /**
     * Fetches and installs a game's script with its data files, from the list at [index]. Its names
     * dictionary goes in too when it can be had; the script is installed without it.
     */
    fun install(entry: Entry, folder: Folder, index: String = indexUrl) {
        val files = (listOf(entry.script) + entry.data).associate { it.file to fetcher(urlOf(it.file, index)) }.toMutableMap()
        entry.names?.let { names ->
            runCatching { fetcher(urlOf(names.file, index)) }.getOrNull()?.let { files[names.file] = it }
        }
        folder.install(entry, files)
    }

    /**
     * Fetches the names dictionaries of the scripts installed from the list at [index] that are
     * missing or not as the list has them now (a script installed before its game's names were
     * listed has none). Returns the files taken. One that cannot be had is left for the next time.
     */
    fun refreshNames(entries: List<Entry>, folder: Folder, index: String = indexUrl): List<String> =
        entries.filter { it.names != null && folder.recorded(it.id).isNotEmpty() && folder.needsNames(it) }
            .distinctBy { it.names!!.file }
            .filter { entry -> runCatching { folder.installNames(entry, fetcher(urlOf(entry.names!!.file, index))) }.isSuccess }
            .map { it.names!!.file }

    /** [user] is the script in the user's folder, [bundled] the app's own, [recorded] [Folder.recorded]. */
    fun stateOf(entry: Entry, user: ByteArray?, bundled: ByteArray?, recorded: String): State =
        State.entries[NativeLogic.scriptState(entry.api, entry.script.sha256, user, bundled, recorded)]

    /**
     * The app's own script for [entry], [read] by file name: null when one of the data files that
     * the list names for it is not in the app, as the script cannot run without it and has to be
     * installed from the list.
     */
    fun bundled(entry: Entry, read: (String) -> ByteArray?): ByteArray? =
        if (entry.data.all { read(it.file) != null }) read(entry.script.file) else null

    /** The address of a file the list names: beside the list. */
    fun urlOf(file: String, index: String = indexUrl): String = URI(index).resolve(file).toString()

    private fun download(address: String): ByteArray = try {
        Net.bytes(address)
    } catch (e: Net.HttpException) {
        if (e.code == 404) throw NotThere("Could not fetch $address (404)")
        throw ScriptException("Could not fetch $address (${e.code})")
    }

    /** The user's scripts folder. An install that an earlier run left unfinished is undone when it is made. */
    class Folder(val dir: File) {
        private val pattern get() = Console.GAME_ID.pattern

        init {
            NativeLogic.scriptsRecover(dir.path, pattern)
        }

        private fun done(problem: String) {
            if (problem.isNotEmpty()) throw ScriptException(problem)
        }

        fun script(id: String): ByteArray? = File(dir, "$id.lua").takeIf { it.isFile }?.readBytes()

        fun recorded(id: String): String = NativeLogic.scriptsRecorded(dir.path, id)

        private val removedList get() = File(dir, REMOVED)

        /** The IDs whose script the user removed and has not installed again: none of these is installed unasked. */
        fun removed(): Set<String> =
            removedList.takeIf { it.isFile }?.readLines()?.filter { it.isNotBlank() }?.toSet().orEmpty()

        private fun setRemoved(ids: Set<String>) {
            if (ids != removed()) removedList.replaceText(ids.sorted().joinToString("\n"))
        }

        /** Installs the list's script with its files, [files] by name; throws [ScriptException] when nothing was. */
        fun install(entry: Entry, files: Map<String, ByteArray>) {
            done(NativeLogic.scriptsInstall(dir.path, pattern, strings(entry), files.keys.toTypedArray(), files.values.toTypedArray()))
            setRemoved(removed() - entry.id)
        }

        fun needsNames(entry: Entry): Boolean = NativeLogic.scriptsNeedNames(dir.path, strings(entry))

        fun installNames(entry: Entry, bytes: ByteArray) =
            done(NativeLogic.scriptsInstallNames(dir.path, strings(entry), bytes))

        /** Installs files the user chose: the IDs of the scripts installed, and what was not taken and why. */
        fun installFiles(files: List<Pair<String, ByteArray>>): Pair<List<String>, List<String>> {
            val problems = arrayOfNulls<String>(files.size)
            val ids = NativeLogic.scriptsInstallFiles(dir.path, pattern, files.map { it.first }.toTypedArray(),
                files.map { it.second }.toTypedArray(), problems)
            setRemoved(removed() - ids.toSet())
            return ids.toList() to problems.filterNotNull()
        }

        /** Removes the user's script of [id], which then stays away until it is installed again ([removed]). */
        fun remove(id: String): Boolean =
            NativeLogic.scriptsRemove(dir.path, pattern, id).also { if (it) setRemoved(removed() + id) }

        private companion object {
            const val REMOVED = ".removed"
        }
    }
}
