package io.github.sommepo.furoshiki

import java.io.File
import java.net.InetAddress
import java.net.ServerSocket
import java.nio.file.Files
import java.security.KeyPairGenerator
import java.security.Signature
import java.util.concurrent.atomic.AtomicInteger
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
        for (version in listOf("0.7.0-beta1", "0.7.0-rc.2")) {
            assertEquals(4, CoreStore.pick(core, "android-arm64", version).release?.revision)
            assertFalse(CoreStore.supportsCore(version, "0.7.1"))
            assertTrue(Releases.newer("0.7.0", version))
        }
        assertFalse(CoreStore.supportsCore("0.7.0-alpha1", "0.7.0"))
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

    @Test
    fun aLockedBackupDoesNotReplaceTheActiveCoreOnRemoval() {
        val cores = Files.createTempDirectory("cores").toFile()
        try {
            val before = File(cores, "ps1.prev").apply { mkdirs() }
            File(before, "file").writeText("busy")
            val active = File(cores, "ps1").apply { mkdirs() }
            before.setWritable(false, false)
            if (!before.canWrite()) {
                try {
                    CoreStore.remove(cores, "ps1")
                    fail("removal must report an error")
                } catch (_: CoreStore.CoreError) {
                    assertTrue(active.isDirectory)
                }
            }
        } finally {
            cores.walkBottomUp().forEach { it.setWritable(true) }
            cores.deleteRecursively()
        }
    }

    @Test
    fun partialDownloadsStayOpenUntilTheFailedCoreIsRetried() {
        for (failedFirst in listOf(true, false)) {
            val batch = CoreInstallBatch()
            batch.request(listOf("station", "ppsspp"))
            for (failed in listOf(failedFirst, !failedFirst)) {
                if (failed) batch.complete("station", "Cancelled Station") else batch.complete("ppsspp", null)
            }
            assertFalse(batch.ready(setOf("ppsspp")))
            assertFalse(batch.ready(setOf("ppsspp", "station")))
            assertEquals("Cancelled Station", batch.message("Installed PSP"))
            assertEquals(setOf("station"), batch.failedIds)
            batch.request(listOf("station"))
            batch.complete("station", null)
            assertFalse(batch.ready(setOf("ppsspp")))
            assertTrue(batch.ready(setOf("ppsspp", "station")))
        }
    }

    @Test
    fun upgradeSuggestsJustMissingSystemsAndRespectsRemoval() {
        val cores = Files.createTempDirectory("migration").toFile()
        try {
            val ps1 = CoreStore.parseIndex(index()).single().copy(id = "station", console = "ps1")
            val psp = ps1.copy(id = "ppsspp", console = "psp")
            val wanted = setOf("ps1", "psp")
            assertFalse(CoreStore.suggest(cores, ps1, wanted, installed = true))
            assertTrue(CoreStore.suggest(cores, psp, wanted, installed = false))
            File(cores, "ppsspp.disabled").createNewFile()
            assertFalse(CoreStore.suggest(cores, psp, wanted, installed = false))
        } finally {
            cores.deleteRecursively()
        }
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

    @Test
    fun fileOnlyConsoleAndItsControlsFollowTheInstalledManifest() {
        val cores = Files.createTempDirectory("cores").toFile()
        try {
            val dir = File(cores, "example.new").apply { mkdirs() }
            val json = JSONObject(coreJson).put("key", "handheld").put("id", "example")
                .put("game_id", "[0-9A-F]{16}").put("android_pad", org.json.JSONArray((0..15).reversed().toList()))
            val manifest = File(dir, "core.json")
            File(dir, CoreStore.coreFile("example")).writeText("library")
            manifest.writeText(json.toString())
            CoreStore.checkFolder(dir, "example", "0.7.0")
            CoreStore.markLocal(dir)
            CoreStore.place(cores, "example")
            fun registry() = Places.Registry(CoreStore.installed(cores).values, "0.7.0")
            val about = registry().extra.getValue("handheld")
            assertTrue(about.local)
            assertEquals("libreader_core_example.so", registry().files["handheld"])
            val reader = io.github.sommepo.furoshiki.reader.Console.fromManifest(about)
            assertEquals("handheld", reader.key)
            assertEquals(7, reader.yes)
            assertEquals(7, reader.touchButtons.getValue("a").code)
            assertTrue(reader.gameId.matches("0123456789ABCDEF"))
            assertFalse(Places.Registry(listOf(about.copy(apiVersion = 999)), "dev").files.containsKey("handheld"))
            assertFalse(Places.Registry(listOf(about.copy(minProgram = "1.0")), "0.7.0").files.containsKey("handheld"))
            assertEquals("libreader_core_station.so", Places.Registry(listOf(about.copy(key = "ps1")), "dev").files["ps1"])
            CoreStore.remove(cores, "example")
            assertFalse(registry().files.containsKey("handheld"))
            dir.mkdirs()
            File(dir, CoreStore.coreFile("example")).writeText("library")
            manifest.writeText(json.put("key", "../escape").toString())
            assertTrue(runCatching { CoreStore.checkFolder(dir, "example", "dev") }.exceptionOrNull() is CoreStore.CoreError)
        } finally {
            cores.deleteRecursively()
        }
    }

    @Test
    fun removingAnOverrideDoesNotReactivateTheApkCopy() {
        val root = Files.createTempDirectory("cores").toFile()
        try {
            val cores = File(root, "cores").apply { mkdirs() }
            val built = File(root, "lib").apply { mkdirs() }
            val bundled = File(built, CoreStore.coreFile("station")).apply { writeText("built") }
            fun resolved() = Places.resolveCore(cores, built, "station")
            assertEquals(bundled, resolved())
            CoreStore.remove(cores, "station")
            assertFalse(resolved().isFile)
            val installed = File(cores, "station/" + bundled.name)
            installed.parentFile!!.mkdirs()
            installed.writeText("file")
            assertEquals(installed, resolved())
            CoreStore.remove(cores, "station")
            CoreStore.cleanUp(cores)
            assertFalse(resolved().isFile)
            assertTrue(bundled.isFile)
        } finally {
            root.deleteRecursively()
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

    @Test
    fun verifiesEd25519CatalogueSignatures() {
        // RFC 8032 Section 7.1 test vectors 1, 2, and 3.
        val pk1 = "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"
        val sig1 = "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155" +
            "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"
        assertTrue(CoreStore.verifyIndex(ByteArray(0), sig1, pk1))
        assertFalse(CoreStore.verifyIndex(byteArrayOf(0), sig1, pk1))

        val pk2 = "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c"
        val sig2 = "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da" +
            "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"
        assertTrue(CoreStore.verifyIndex(byteArrayOf(0x72), sig2, pk2))
        assertFalse(CoreStore.verifyIndex(byteArrayOf(0x73), sig2, pk2))
        assertFalse(CoreStore.verifyIndex(byteArrayOf(0x72), sig2, pk1))

        val pk3 = "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025"
        val sig3 = "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac" +
            "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"
        assertTrue(CoreStore.verifyIndex(byteArrayOf(0xaf.toByte(), 0x82.toByte()), sig3, pk3))
        // Tampered signature byte must fail.
        val badSig3 = "63" + sig3.substring(2)
        assertFalse(CoreStore.verifyIndex(byteArrayOf(0xaf.toByte(), 0x82.toByte()), badSig3, pk3))
        assertFalse(CoreStore.verifyIndex(byteArrayOf(0xaf.toByte(), 0x82.toByte()), "not-hex", pk3))
    }

    private val rfcKey1 = "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"
    private val rfcR1 = "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
    private val rfcS1 = "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"

    @Test
    fun refusesASignatureWhoseScalarIsNotReduced() {
        assertTrue(CoreStore.verifyIndex(ByteArray(0), rfcR1 + rfcS1, rfcKey1))
        // S + L names the same point as S, so a check that only multiplies would take it: a
        // second signature for the same list. RFC 8032 has S below L.
        val sPlusL = "4c8c7872aa064e049dbb3013fbf29380d25bf5f0595bbe24655141438e7a101b"
        assertFalse(CoreStore.verifyIndex(ByteArray(0), rfcR1 + sPlusL, rfcKey1))
    }

    @Test
    fun refusesPointsWrittenAnotherWayOrNotOnTheCurve() {
        val message = "any list".toByteArray()
        val zero = "00".repeat(32)
        // The neutral point (0, 1) as a key and as R, with S = 0, passes the equation for any
        // message. It is here only to have the same point written in ways that must be refused.
        val neutral = "01" + "00".repeat(31)
        assertTrue(CoreStore.verifyIndex(message, neutral + zero, neutral))
        // y = p + 1: the same point with y not reduced below p.
        val notReduced = "ee" + "ff".repeat(30) + "7f"
        assertFalse(CoreStore.verifyIndex(message, neutral + zero, notReduced))
        assertFalse(CoreStore.verifyIndex(message, notReduced + zero, neutral))
        // x = 0 with the sign of x set.
        val signedZero = "01" + "00".repeat(30) + "80"
        assertFalse(CoreStore.verifyIndex(message, neutral + zero, signedZero))
        assertFalse(CoreStore.verifyIndex(message, signedZero + zero, neutral))
        // y = 2 has no x on the curve.
        val offCurve = "02" + "00".repeat(31)
        assertFalse(CoreStore.verifyIndex(message, neutral + zero, offCurve))
        assertFalse(CoreStore.verifyIndex(message, offCurve + zero, neutral))
        assertFalse(CoreStore.verifyIndex(ByteArray(0), offCurve + rfcS1, rfcKey1))
    }

    @Test
    fun aSignatureIsReadAsAsciiHexOnly() {
        val signature = rfcR1 + rfcS1
        assertTrue(CoreStore.verifyIndex(ByteArray(0), signature.uppercase(), rfcKey1.uppercase()))
        assertTrue(CoreStore.verifyIndex(ByteArray(0), " $signature\n", rfcKey1))
        // Digits of other scripts stand for the same numbers to Character.digit: full-width 5,
        // Arabic-Indic 5. Neither is hex.
        for (five in listOf('５', '٥')) {
            assertEquals('5', signature[1])
            val other = signature.substring(0, 1) + five + signature.substring(2)
            assertFalse(CoreStore.verifyIndex(ByteArray(0), other, rfcKey1))
            assertEquals('5', rfcKey1[2])
            assertFalse(CoreStore.verifyIndex(ByteArray(0), signature, rfcKey1.substring(0, 2) + five + rfcKey1.substring(3)))
        }
    }

    /** A key made for one test, and signatures with it (the JDK's Ed25519, not the app's). */
    private class Signer {
        private val pair = KeyPairGenerator.getInstance("Ed25519").generateKeyPair()
        // The key's X.509 form ends with its 32 bytes.
        val publicHex = hex(pair.public.encoded.takeLast(32).toByteArray())
        fun sign(bytes: ByteArray): String = hex(Signature.getInstance("Ed25519").run { initSign(pair.private); update(bytes); sign() })
        private fun hex(bytes: ByteArray) = bytes.joinToString("") { "%02x".format(it) }
    }

    /**
     * Serves `files()` (path to bytes, asked at each request) over HTTP on the loopback while
     * `work` runs with the server's address; a path not among them is answered 404.
     */
    private fun <T> served(files: () -> Map<String, ByteArray>, work: (String) -> T): T {
        val socket = ServerSocket(0, 16, InetAddress.getLoopbackAddress())
        val thread = Thread {
            while (true) {
                val client = runCatching { socket.accept() }.getOrNull() ?: break
                runCatching {
                    client.use {
                        val reader = it.getInputStream().bufferedReader()
                        val path = reader.readLine().orEmpty().split(' ').getOrElse(1) { "" }
                        while (!reader.readLine().isNullOrEmpty()) { /* the headers */ }
                        val body = files()[path]
                        val head = if (body == null) "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
                        else "HTTP/1.1 200 OK\r\nContent-Length: ${body.size}\r\nConnection: close\r\n\r\n"
                        it.getOutputStream().apply { write(head.toByteArray()); body?.let(::write); flush() }
                    }
                }
            }
        }.apply { isDaemon = true; start() }
        try {
            return work("http://127.0.0.1:${socket.localPort}")
        } finally {
            socket.close()
            thread.join(2000)
        }
    }

    private fun indexBytes(vararg cores: String) = """{"format": 1, "cores": [${cores.joinToString(", ")}]}""".toByteArray()

    private fun core(id: String, console: String, vararg platforms: String, minProgram: String = "0.7.0") =
        """{"id": "$id", "console": "$console", "system": "$id system", "releases": [{"revision": 1, "api_version": 1, "min_program": "$minProgram", "platforms": {""" +
            platforms.joinToString(", ") { """"$it": {"url": "https://x/$id-$it.zip", "size": 1048576, "sha256": "$sha"}""" } + "}}]}"

    private fun coreError(work: () -> Unit): String {
        try {
            work()
        } catch (e: CoreStore.CoreError) {
            return e.message.orEmpty()
        }
        fail("no CoreError")
        return ""
    }

    @Test
    fun aFetchedIndexIsTakenOnlyWithItsOwnSignature() {
        val signer = Signer()
        val other = Signer()
        val list = indexBytes(core("ppsspp", "psp", "android-arm64"))
        val unverified = "Couldn't verify the core list signature. Try again later."
        var files = mapOf("/index.json" to list, "/index.json.sig" to (signer.sign(list) + "\n").toByteArray())
        served({ files }) { base ->
            val address = "$base/index.json"
            val fetched = CoreStore.fetchSignedIndex(address, signer.publicHex)
            assertNotNull(fetched)
            assertTrue(list.contentEquals(fetched!!.first))
            assertEquals(signer.sign(list), fetched.second)
            // The same files against another key (the app's own): refused.
            assertEquals(unverified, coreError { CoreStore.fetchSignedIndex(address, other.publicHex) })
            assertEquals(unverified, coreError { CoreStore.fetchSignedIndex(address) })

            // No signature beside the list.
            files = mapOf("/index.json" to list)
            assertEquals(unverified, coreError { CoreStore.fetchSignedIndex(address, signer.publicHex) })

            // A signature that is another list's, another key's, cut short, or not one at all.
            val changed = indexBytes(core("ppsspp", "psp", "android-arm64"), core("extra", "psp", "android-arm64"))
            for (bad in listOf(signer.sign(changed), other.sign(list), signer.sign(list).dropLast(2), "", "not a signature")) {
                files = mapOf("/index.json" to list, "/index.json.sig" to bad.toByteArray())
                assertEquals(unverified, coreError { CoreStore.fetchSignedIndex(address, signer.publicHex) })
            }
            // The list changed after it was signed.
            files = mapOf("/index.json" to changed, "/index.json.sig" to signer.sign(list).toByteArray())
            assertEquals(unverified, coreError { CoreStore.fetchSignedIndex(address, signer.publicHex) })

            // No list at the address at all: nothing published, not an error.
            files = emptyMap()
            assertNull(CoreStore.fetchSignedIndex(address, signer.publicHex))
        }
    }

    @Test
    fun theHomePageFetchesTheIndexAgainAfterAStartWithoutANetwork() {
        val dir = Files.createTempDirectory("core-index").toFile()
        try {
            val signer = Signer()
            val list = indexBytes(core("ppsspp", "psp", "android-arm64"))
            val cache = CoreIndexCache(dir, signer.publicHex)
            val fetch = CoreIndexFetch(retryAfterMs = 1000)
            var files = mapOf("/index.json" to list, "/index.json.sig" to signer.sign(list).toByteArray())
            // A port nothing listens on: as a device without a network, the connection fails.
            val nothing = ServerSocket(0, 1, InetAddress.getLoopbackAddress()).use { "http://127.0.0.1:${it.localPort}/index.json" }

            assertFalse(fetch.finished)
            assertTrue(fetch.begin(0))
            assertFalse("one fetch at a time", fetch.begin(0))
            assertTrue(runCatching { cache.fetchPublic(nothing) }.isFailure)
            fetch.end(now = 10, failed = true)
            assertTrue(fetch.finished)
            assertTrue(fetch.failed)
            assertNull(cache.keptPublic())
            // The page asks at every draw: not fetched again at once, but fetched again.
            assertFalse(fetch.begin(500))
            assertTrue(fetch.begin(1010))

            served({ files }) { base ->
                assertEquals(listOf("ppsspp"), cache.fetchPublic("$base/index.json").map { it.id })
                fetch.end(now = 1020, failed = false)
                assertFalse(fetch.failed)
                assertEquals(listOf("ppsspp"), cache.keptPublic()?.map { it.id })
                assertFalse("fetched once it has come", fetch.begin(1_000_000))

                // Later fetches that fail leave the kept list as it was: a list with a wrong
                // signature, and an address that answers 404 for a while.
                files = mapOf("/index.json" to indexBytes(), "/index.json.sig" to signer.sign(list).toByteArray())
                coreError { cache.fetchPublic("$base/index.json") }
                assertEquals(listOf("ppsspp"), cache.keptPublic()?.map { it.id })
                files = emptyMap()
                assertEquals(listOf("ppsspp"), cache.fetchPublic("$base/index.json").map { it.id })
                assertEquals(listOf("ppsspp"), cache.keptPublic()?.map { it.id })
            }
            assertTrue(runCatching { cache.fetchPublic(nothing) }.isFailure)
            assertEquals(listOf("ppsspp"), cache.keptPublic()?.map { it.id })
            assertEquals(emptyList<String>(), dir.list().orEmpty().filter { it.endsWith(".part") })

            // The kept list is trusted by its signature too: changed on the disk, it is not read.
            File(dir, "public.json").appendText(" ")
            assertNull(cache.keptPublic())
            assertNull(CoreIndexCache(dir).keptPublic())
        } finally {
            dir.deleteRecursively()
        }
    }

    @Test
    fun nothingPublishedIsKeptOnlyWhereNoListWasKept() {
        val dir = Files.createTempDirectory("core-index").toFile()
        try {
            val cache = CoreIndexCache(dir, Signer().publicHex)
            served({ emptyMap() }) { base ->
                assertEquals(emptyList<CoreStore.IndexCore>(), cache.fetchPublic("$base/index.json"))
            }
            assertEquals(emptyList<CoreStore.IndexCore>(), cache.keptPublic())
            assertNull(cache.keptExtra())
        } finally {
            dir.deleteRecursively()
        }
    }

    @Test
    fun aListAndItsSignatureAreNeverReadApart() {
        val dir = Files.createTempDirectory("core-index").toFile()
        try {
            val signer = Signer()
            val lists = listOf(indexBytes(core("ppsspp", "psp", "android-arm64")), indexBytes(core("station", "ps1", "android-arm64")))
            val asked = AtomicInteger()
            // A fetch asks twice, for the list and then for its signature: both get the same one
            // of the two lists, and the next fetch gets the other.
            val files = {
                val now = lists[(asked.getAndIncrement() / 2) % 2]
                mapOf("/index.json" to now, "/index.json.sig" to signer.sign(now).toByteArray())
            }
            served(files) { base ->
                val writer = CoreIndexCache(dir, signer.publicHex)
                writer.fetchPublic("$base/index.json")
                val broken = AtomicInteger()
                val readers = List(3) {
                    Thread {
                        val reader = CoreIndexCache(dir, signer.publicHex)
                        repeat(60) { if (reader.keptPublic()?.size != 1) broken.incrementAndGet() }
                    }.apply { start() }
                }
                repeat(30) { writer.fetchPublic("$base/index.json") }
                readers.forEach { it.join() }
                assertEquals(0, broken.get())
            }
        } finally {
            dir.deleteRecursively()
        }
    }

    @Test
    fun aConsolesCoreIsTheOneThisDeviceCanDownload() {
        val index = CoreStore.parseIndex(
            String(
                indexBytes(
                    core("pcsx2", "ps2", "windows-x64", "linux-x64"),
                    core("armsx2", "ps2", "android-arm64"),
                    core("newer", "psp", "android-arm64", minProgram = "9.0.0"),
                    core("ppsspp", "psp", "android-arm64"),
                    core("flycast", "dc", "windows-x64"),
                )
            )
        )
        // The first core that names the console has nothing for Android: the second is taken.
        val ps2 = CoreStore.forConsole(index, "ps2", "android-arm64", "0.7.0")
        assertEquals("armsx2", ps2?.first?.id)
        assertEquals("https://x/armsx2-android-arm64.zip", ps2?.second?.asset?.url)
        assertEquals("pcsx2", CoreStore.forConsole(index, "ps2", "windows-x64", "0.7.0")?.first?.id)
        // One that needs a newer program is passed over for one that this program runs.
        assertEquals("ppsspp", CoreStore.forConsole(index, "psp", "android-arm64", "0.7.0")?.first?.id)
        assertEquals("newer", CoreStore.forConsole(index, "psp", "android-arm64", "dev")?.first?.id)
        // Nothing for this device: the core is still named, without a download.
        val dc = CoreStore.forConsole(index, "dc", "android-arm64", "0.7.0")
        assertEquals("flycast", dc?.first?.id)
        assertNull(dc?.second?.asset)
        // Only newer programs run it: named, with the version it needs.
        val old = CoreStore.forConsole(index.filter { it.id == "newer" }, "psp", "android-arm64", "0.7.0")
        assertNull(old?.second?.release)
        assertEquals("9.0.0", old?.second?.needsProgram)
        assertNull(CoreStore.forConsole(index, "nds", "android-arm64", "0.7.0"))
    }

    @Test
    fun savesAreFilesNotTheFoldersACoreMakes() {
        val root = Files.createTempDirectory("files").toFile()
        try {
            // Looking makes nothing.
            for (key in listOf("psp", "3ds", "psvita")) assertFalse(Places.holdsFiles(Places.savesPlace(root, key, null)))
            assertEquals(emptyList<String>(), root.list().orEmpty().toList())
            // The folders a core makes at its start are not saves.
            File(root, "consoles/psp/saves/PSP/SAVEDATA").mkdirs()
            File(root, "consoles/3ds/saves/Azahar/sdmc/Nintendo 3DS").mkdirs()
            assertFalse(Places.holdsFiles(Places.savesPlace(root, "psp", null)))
            assertFalse(Places.holdsFiles(Places.savesPlace(root, "3ds", null)))
            File(root, "consoles/psp/saves/PSP/SAVEDATA/ULJM00001/DATA.BIN").apply { parentFile!!.mkdirs(); writeText("save") }
            assertTrue(Places.holdsFiles(Places.savesPlace(root, "psp", null)))
            // The Vita's saves are on Vita3K's memory card, not in its (empty) saves folder.
            File(root, "consoles/psvita/saves").mkdirs()
            assertFalse(Places.holdsFiles(Places.savesPlace(root, "psvita", null)))
            File(root, "consoles/psvita/data/fs/ux0/user/00/savedata/PCSG00001/sce_sys/sdslot.dat").apply { parentFile!!.mkdirs(); writeText("save") }
            assertTrue(Places.holdsFiles(Places.savesPlace(root, "psvita", null)))
            // A folder chosen for a console's saves is where its saves are.
            val chosen = File(root, "chosen").apply { mkdirs() }
            assertFalse(Places.holdsFiles(Places.savesPlace(root, "psp", chosen.path)))
            File(chosen, "save.bin").writeText("save")
            assertTrue(Places.holdsFiles(Places.savesPlace(root, "psp", chosen.path)))
            assertFalse(Places.holdsFiles(Places.savesPlace(root, "ps1", File(root, "absent").path)))
        } finally {
            root.deleteRecursively()
        }
    }
}
