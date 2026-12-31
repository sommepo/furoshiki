// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the ARMSX2 Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.File
import java.nio.file.Files
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/**
 * The script store in Kotlin's types, and what it fetches. Its rules are tested in
 * shared/scripts/tests/script_store.cpp: here everything has to come through whole.
 */
@RunWith(RobolectricTestRunner::class)
class ScriptStoreTest {
    private val game = Console.Test.SCRIPT_GAME
    private val madeUp = "-- reader: title 作り話\nlocal x = 1\n".toByteArray()
    private val table = "あいうえお\n".toByteArray()
    private val names = byteArrayOf(80, 75, 0, -1)

    private fun file(name: String, bytes: ByteArray) =
        JSONObject().put("file", name).put("sha256", ScriptStore.sha256(bytes)).put("size", bytes.size)

    private fun list(vararg scripts: JSONObject) = JSONObject().put("format", 1).put("scripts", JSONArray(scripts.toList()))

    private fun folder() = ScriptStore.Folder(File(Files.createTempDirectory("scripts").toFile(), "台本"))

    @Test
    fun engineScriptsOfAListAreInstalledAsScriptsAre() {
        val source = madeUp
        val engine = { name: String, fileName: String -> file(fileName, source).put("engine", name).put("reads", "Dialogue").put("api", 1) }
        val root = list(file("$game.lua", madeUp).put("id", game))
        // One whose file is not named after it, and one whose name is not an engine's, are passed over.
        root.put("engines", JSONArray().put(engine("made-up", "engine-made-up.lua")).put(engine("made-up", "engine-other.lua"))
            .put(engine("Made_Up", "engine-Made_Up.lua")))
        val json = root.toString().toByteArray()
        assertEquals(1, ScriptStore.parseIndex(json).size)
        val engines = ScriptStore.parseEngines(json)
        assertEquals(listOf("engine-made-up"), engines.map { it.id })

        val dir = Files.createTempDirectory("engines").toFile()
        val folder = ScriptStore.Folder(dir)
        val kept = ScriptStore.fetcher
        try {
            ScriptStore.fetcher = { address -> if (address.endsWith("/engine-made-up.lua")) source else throw IllegalStateException(address) }
            // The app comes with it: nothing to fetch.
            assertEquals(emptyList<String>(), ScriptStore.installEngines(json, "https://example.invalid/x/index.json", folder) { source })
            assertFalse(File(dir, "engine-made-up.lua").exists())
            // It does not: fetched and installed, once.
            assertEquals(listOf("made-up"), ScriptStore.installEngines(json, "https://example.invalid/x/index.json", folder) { null })
            assertTrue(File(dir, "engine-made-up.lua").readBytes().contentEquals(source))
            assertEquals(emptyList<String>(), ScriptStore.installEngines(json, "https://example.invalid/x/index.json", folder) { null })
            // One the user changed is left alone.
            File(dir, "engine-made-up.lua").writeText("-- mine\n")
            assertEquals(emptyList<String>(), ScriptStore.installEngines(json, "https://example.invalid/x/index.json", folder) { null })
        } finally {
            ScriptStore.fetcher = kept
            dir.deleteRecursively()
        }
    }

    @Test
    fun aListIsReadAndItsScriptInstalledAndRemoved() {
        val problem = assertThrows(ScriptStore.ScriptException::class.java) { ScriptStore.parseIndex("not json".toByteArray()) }
        assertTrue(problem.message!!.isNotEmpty())
        val json = list(file("$game.lua", madeUp).put("id", game).put("title", "作り話").put("reads", "The message window")
            .put("version", "1.00").put("api", 2).put("data", JSONArray().put(file("$game.charset", table)))
            .put("names", file("names-made-up.zip", names))).toString().toByteArray()
        fun entry(name: String, bytes: ByteArray) = ScriptStore.FileEntry(name, ScriptStore.sha256(bytes), bytes.size.toLong())
        val entry = ScriptStore.parseIndex(json).single()
        assertEquals(ScriptStore.Entry(game, "作り話", "The message window", "1.00", 2, entry("$game.lua", madeUp),
            listOf(entry("$game.charset", table)), entry("names-made-up.zip", names)), entry)

        val folder = folder()
        fun state() = ScriptStore.stateOf(entry, folder.script(game), null, folder.recorded(game))
        assertEquals(ScriptStore.State.NOT_INSTALLED, state())
        assertEquals(ScriptStore.State.UPDATE, ScriptStore.stateOf(entry, null, table, ""))
        assertEquals(ScriptStore.State.OWN, ScriptStore.stateOf(entry, table, null, ""))
        assertEquals(ScriptStore.State.UPDATE, ScriptStore.stateOf(entry, table, null, ScriptStore.sha256(table)))
        assertEquals(ScriptStore.State.TOO_NEW, ScriptStore.stateOf(entry.copy(api = ScriptStore.API + 1), null, null, ""))
        // The app's own script counts only with its data file beside it.
        val app = mapOf("$game.lua" to madeUp, "$game.charset" to table)
        assertTrue(ScriptStore.bundled(entry, app::get).contentEquals(madeUp))
        assertNull(ScriptStore.bundled(entry, (app - "$game.charset")::get))
        assertNull(ScriptStore.bundled(entry, (app - "$game.lua")::get))
        // Without its data file nothing is installed.
        assertThrows(ScriptStore.ScriptException::class.java) { folder.install(entry, mapOf("$game.lua" to madeUp)) }
        assertNull(folder.script(game))
        folder.install(entry, mapOf("$game.lua" to madeUp, "$game.charset" to table))
        assertEquals(ScriptStore.State.INSTALLED, state())
        assertEquals(ScriptStore.sha256(madeUp), folder.recorded(game))
        assertTrue(File(folder.dir, "$game.charset").readBytes().contentEquals(table))
        assertTrue(folder.needsNames(entry))
        assertThrows(ScriptStore.ScriptException::class.java) { folder.installNames(entry, table) }
        folder.installNames(entry, names)
        assertFalse(folder.needsNames(entry))
        assertTrue(File(folder.dir, "names-made-up.zip").readBytes().contentEquals(names))
        // An older file is fetched again with the list, once for all the games that share it.
        val kept = ScriptStore.fetcher
        try {
            val asked = ArrayList<String>()
            ScriptStore.fetcher = { asked.add(it); names }
            val index = "https://example.invalid/x/index.json"
            assertEquals(emptyList<String>(), ScriptStore.refreshNames(listOf(entry), folder, index))
            File(folder.dir, "names-made-up.zip").writeText("older")
            assertEquals(listOf("names-made-up.zip"), ScriptStore.refreshNames(listOf(entry, entry), folder, index))
            assertEquals(listOf("https://example.invalid/x/names-made-up.zip"), asked)
            assertTrue(File(folder.dir, "names-made-up.zip").readBytes().contentEquals(names))
            // Nothing for a game whose script is not installed from the list.
            File(folder.dir, "names-made-up.zip").delete()
            assertEquals(emptyList<String>(), ScriptStore.refreshNames(listOf(entry.copy(id = "ULJM00001")), folder, index))
        } finally {
            ScriptStore.fetcher = kept
        }
        assertTrue(folder.remove(game))
        assertFalse(File(folder.dir, "$game.charset").exists())
        assertFalse(folder.remove(game))
    }

    @Test
    fun aRemovedScriptIsRememberedUntilItIsInstalledAgain() {
        val folder = folder()
        val entry = ScriptStore.parseIndex(list(file("$game.lua", madeUp).put("id", game)).toString().toByteArray()).single()
        val files = mapOf("$game.lua" to madeUp)
        assertFalse(folder.remove(game))
        assertEquals(emptySet<String>(), folder.removed())
        folder.install(entry, files)
        assertEquals(emptySet<String>(), folder.removed())
        assertTrue(folder.remove(game))
        assertEquals(setOf(game), ScriptStore.Folder(folder.dir).removed())
        folder.install(entry, files)
        assertEquals(emptySet<String>(), folder.removed())
        // The user's own file counts as installing it again too.
        assertTrue(folder.remove(game))
        assertEquals(listOf(game), folder.installFiles(listOf("$game.lua" to madeUp)).first)
        assertEquals(emptySet<String>(), folder.removed())
    }

    @Test
    fun anInstallThatDidNotFinishIsUndoneWhenTheFolderIsOpened() {
        val dir = Files.createTempDirectory("scripts").toFile()
        File(dir, ".update/old").mkdirs()
        File(dir, ".update/old/$game.lua").writeBytes(madeUp)
        File(dir, ".update/journal.json").writeText("""{"files": ["$game.lua"], "done": false}""")
        assertTrue(ScriptStore.Folder(dir).script(game)!!.contentEquals(madeUp))
        assertFalse(File(dir, ".update").exists())
    }

    @Test
    fun installingFilesTheUserChose() {
        val folder = folder()
        val (ids, problems) = folder.installFiles(listOf("$game.lua" to madeUp, "my script.lua" to madeUp, "$game.charset" to table))
        assertEquals(listOf(game), ids)
        assertTrue(problems.single().startsWith("my script.lua"))
        assertTrue(folder.script(game)!!.contentEquals(madeUp))
        assertTrue(File(folder.dir, "$game.charset").isFile)
    }

    @Test
    fun aFileOfTheListIsFetchedFromBesideIt() {
        assertEquals(
            "https://example.invalid/repo/reader/profiles/${Console.Test.SCRIPT_GAME}.lua",
            ScriptStore.urlOf("${Console.Test.SCRIPT_GAME}.lua", "https://example.invalid/repo/reader/profiles/index.json")
        )
    }
}
