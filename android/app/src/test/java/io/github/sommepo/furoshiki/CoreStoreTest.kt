package io.github.sommepo.furoshiki

import java.io.File
import java.nio.file.Files
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/** Settings › Cores' store (CoreStore.kt): the index, the pick, a safe unpack, the swap and roll back. */
class CoreStoreTest {
    private val sha = "a".repeat(64)

    private fun index(format: Int = 1) = """
        {"format": $format, "cores": [
          {"id": "xsystem4", "console": "system4", "kind": "pc engine", "system": "AliceSoft System 4", "releases": [
            {"revision": 3, "api_version": 2, "min_program": "0.7.0", "platforms": {"android-arm64": {"url": "https://x/3.zip", "size": 1, "sha256": "$sha"}}},
            {"revision": 5, "api_version": 1, "min_program": "0.9.0", "platforms": {"android-arm64": {"url": "https://x/5.zip", "size": 1, "sha256": "$sha"}}},
            {"revision": 4, "api_version": 1, "min_program": "0.7.0", "platforms": {"android-arm64": {"url": "https://x/4.zip", "size": 1, "sha256": "$sha"},
                                                                          "windows-x64": {"url": "https://x/4w.zip", "size": 1, "sha256": "$sha"}}}
          ]},
          {"id": "", "console": "nothing"}
        ]}
    """.trimIndent()

    @Test
    fun readsTheIndexNewestFirst() {
        val cores = CoreStore.parseIndex(index())
        assertEquals(1, cores.size)
        assertEquals(listOf(5, 4, 3), cores[0].releases.map { it.revision })
    }

    @Test
    fun refusesANewerFormat() {
        try {
            CoreStore.parseIndex(index(format = 2))
            fail()
        } catch (e: CoreStore.CoreError) {
            assertEquals("Update Furoshiki to see newer cores.", e.message)
        }
    }

    @Test
    fun picksTheNewestThisProgramRuns() {
        val core = CoreStore.parseIndex(index())[0]
        val old = CoreStore.pick(core, "android-arm64", "0.7.3")
        assertEquals(4, old.release?.revision)
        assertEquals("0.9.0", old.needsProgram)
        assertEquals(5, CoreStore.pick(core, "android-arm64", "dev").release?.revision)
        assertNull(CoreStore.pick(core, "android-x64", "dev").release)
        assertTrue(CoreStore.programAtLeast("0.10.0", "0.9.2"))
        assertFalse(CoreStore.programAtLeast("0.7.0-beta1", "0.7.1"))
        assertFalse(CoreStore.programAtLeast("0.7.0-beta1", "0.7.0"))
        assertTrue(CoreStore.programAtLeast("0.7.0", "0.7.0-beta1"))
        assertFalse(CoreStore.programAtLeast("0.7.0-rc1", "0.7.0-rc2"))
        assertTrue(CoreStore.programAtLeast("0.7.0-rc2", "0.7.0-rc1"))
        assertFalse(CoreStore.programAtLeast("0.7.0-beta2", "0.7.0-beta10"))
        assertFalse(CoreStore.programAtLeast("v0.7.0", "0.8.0"))
        assertFalse(CoreStore.programAtLeast("0.7.0", "v0.8.0"))
        assertFalse(CoreStore.programAtLeast("0.7.0", "not-a-version"))
    }

    private fun zip(entries: Map<String, String>): File {
        val file = Files.createTempFile("core", ".zip").toFile()
        ZipOutputStream(file.outputStream()).use { out ->
            for ((name, text) in entries) {
                out.putNextEntry(ZipEntry(name))
                out.write(text.toByteArray())
                out.closeEntry()
            }
        }
        return file
    }

    private val coreJson = """{"format": 1, "id": "xsystem4", "key": "system4", "app": "xsystem4", "api_version": 1, "revision": 2, "system": "AliceSoft System 4"}"""

    @Test
    fun unpacksAndSwapsKeepingTheOneBefore() {
        val cores = Files.createTempDirectory("cores").toFile()
        try {
            val first = zip(mapOf("xsystem4/core.json" to coreJson.replace("\"revision\": 2", "\"revision\": 1"), "xsystem4/libreader_core_xsystem4.so" to "one"))
            CoreStore.safeUnpack(first, File(cores, "xsystem4.new"), 1 shl 20)
            assertEquals(1, CoreStore.checkFolder(File(cores, "xsystem4.new"), "xsystem4", "dev").revision)
            assertFalse(File(cores, "xsystem4.new/libreader_core_xsystem4.so").canWrite())
            CoreStore.place(cores, "xsystem4")
            val second = zip(mapOf("core.json" to coreJson, "libreader_core_xsystem4.so" to "two", "licenses/third-party/xsystem4.txt" to "libs"))
            CoreStore.safeUnpack(second, File(cores, "xsystem4.new"), 1 shl 20)
            CoreStore.place(cores, "xsystem4")
            assertEquals(2, CoreStore.installed(cores)["xsystem4"]?.revision)
            assertEquals(1, CoreStore.previous(cores, "xsystem4"))
            assertEquals(1, CoreStore.licenceFiles(cores).size)
            CoreStore.rollBack(cores, "xsystem4")
            assertEquals(1, CoreStore.installed(cores)["xsystem4"]?.revision)
            assertNull(CoreStore.previous(cores, "xsystem4"))
            CoreStore.markLoading(cores, "xsystem4", true)
            assertTrue(CoreStore.crashed(cores, "xsystem4"))
            CoreStore.remove(cores, "xsystem4")
            assertTrue(CoreStore.installed(cores).isEmpty())
            assertFalse(CoreStore.crashed(cores, "xsystem4"))
        } finally {
            cores.walkBottomUp().forEach { it.setWritable(true); it.delete() }
        }
    }

    /**
     * The folder examples both installers follow (shared/cores/tests/install_examples.json; the
     * desktop's test reads the same file): update, an update stopped at each rename, roll back,
     * removal.
     */
    @Test
    fun followsTheSharedFolderExamples() {
        val examples = JSONObject(File("../../shared/cores/tests/install_examples.json").readText()).getJSONArray("examples")
        var ran = 0
        for (i in 0 until examples.length()) {
            val example = examples.getJSONObject(i)
            if (example.optString("only", "android") != "android") continue
            val name = example.getString("name")
            val cores = Files.createTempDirectory("cores").toFile()
            try {
                val before = example.getJSONArray("before")
                for (n in 0 until before.length()) {
                    val entry = before.getString(n)
                    val at = File(cores, entry.substringBefore('='))
                    when {
                        !entry.contains('=') -> at.writeText("")
                        entry.endsWith("=?") -> { at.mkdirs(); File(at, "partial").writeText("x") }
                        else -> {
                            val id = entry.substringBefore('.').substringBefore('=')
                            at.mkdirs()
                            File(at, "core.json").writeText(
                                """{"format": 1, "id": "$id", "key": "$id", "app": "$id", "api_version": 1, "revision": ${entry.substringAfter('=')}}""",
                            )
                            File(at, CoreStore.coreFile(id)).writeText("library")
                        }
                    }
                }
                CoreStore.locked(cores) {
                    when (example.getString("act")) {
                        "start" -> CoreStore.cleanUp(cores)
                        "place" -> CoreStore.place(cores, "ps1")
                        "remove" -> CoreStore.remove(cores, "ps1")
                        "rollback" -> CoreStore.rollBack(cores, "ps1")
                        else -> throw AssertionError("$name: an action this installer does not have")
                    }
                }
                val after = cores.listFiles().orEmpty().filter { it.name != ".lock" }.map { entry ->
                    if (entry.isFile) return@map entry.name
                    val id = entry.name.substringBefore('.')
                    val revision = runCatching { CoreStore.parseInstalled(File(entry, "core.json").readText())?.revision }.getOrNull()
                    if (revision != null && CoreStore.holdsCore(entry, id)) "${entry.name}=$revision" else "${entry.name}=?"
                }.sorted()
                val wanted = example.getJSONArray("after").let { list -> List(list.length()) { list.getString(it) } }.sorted()
                assertEquals(name, wanted, after)
                assertEquals(name, example.getInt("installed"), CoreStore.installed(cores)["ps1"]?.revision ?: 0)
                ran++
            } finally {
                cores.walkBottomUp().forEach { it.setWritable(true); it.delete() }
            }
        }
        assertTrue("the examples were read", ran >= 18)
    }

    @Test
    fun refusesWhatLeavesTheFolderOrIsTooBig() {
        val cores = Files.createTempDirectory("cores").toFile()
        try {
            for (bad in listOf(mapOf("../evil.so" to "x"), mapOf("/abs.so" to "x"), mapOf("a\\b.so" to "x"), mapOf("C:x.so" to "x"))) {
                try {
                    CoreStore.safeUnpack(zip(bad), File(cores, "x.new"), 1 shl 20)
                    fail("unpacked $bad")
                } catch (e: CoreStore.CoreError) {
                    assertNotNull(e.message)
                }
                assertFalse(File(cores, "x.new").exists())
            }
            try {
                CoreStore.safeUnpack(zip(mapOf("big.so" to "x".repeat(2000))), File(cores, "x.new"), 1000)
                fail()
            } catch (e: CoreStore.CoreError) {
                assertEquals("the zip file unpacks to more than a core can be", e.message)
            }
            try {
                CoreStore.safeUnpack(zip(mapOf("core.json" to coreJson.replace("\"api_version\": 1", "\"api_version\": 9"), "libreader_core_xsystem4.so" to "x")), File(cores, "x.new"), 1 shl 20)
                CoreStore.checkFolder(File(cores, "x.new"), "xsystem4", "dev")
                fail()
            } catch (e: CoreStore.CoreError) {
                assertEquals("This core needs a newer version of Furoshiki.", e.message)
            }
        } finally {
            cores.walkBottomUp().forEach { it.setWritable(true); it.delete() }
        }
    }

    @Test
    fun rejectsUnsafeIdsFileUrlsAndOverflowingSpaceChecks() {
        val cores = Files.createTempDirectory("cores-safe").toFile()
        try {
            val badIndex = """{"format": 1, "cores": [{"id": "../escape", "console": "ps1", "releases": []}, {"id": "ok_1", "console": "ps1", "releases": []}]}"""
            assertEquals(listOf("ok_1"), CoreStore.parseIndex(badIndex).map { it.id })
            for (badId in listOf("", "../escape", "a/b", "-lead", "a.b")) {
                assertFalse(CoreStore.usableId(badId))
                assertNull(CoreStore.previous(cores, badId))
                assertFalse(CoreStore.crashed(cores, badId))
                for (op in listOf(
                    { CoreStore.place(cores, badId) },
                    { CoreStore.remove(cores, badId) },
                    { CoreStore.rollBack(cores, badId) },
                )) {
                    try {
                        op()
                        fail("accepted unsafe id: $badId")
                    } catch (_: CoreStore.CoreError) {
                    }
                }
            }
            val dest = File(cores, "out.part")
            try {
                CoreStore.download("file:///etc/hosts", dest, {}, { false })
                fail("allowed file:// download")
            } catch (_: CoreStore.CoreError) {
            }
            assertFalse(dest.exists())
            assertFalse(CoreStore.roomFor(cores, Long.MAX_VALUE, Long.MAX_VALUE))
        } finally {
            cores.walkBottomUp().forEach { it.setWritable(true); it.delete() }
        }
    }
}
