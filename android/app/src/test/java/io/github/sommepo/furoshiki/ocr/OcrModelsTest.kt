// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import io.github.sommepo.furoshiki.CoreStore
import java.io.File
import java.nio.file.Files
import java.security.MessageDigest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/** meikiocr's downloadable models (OcrModels) and the OCR screen's games list (OcrActivity), without a device. */
class OcrModelsTest {
    private fun sha(bytes: ByteArray) = MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }

    private fun list(vararg files: String) = """{"format":1,"engines":[{"id":"meikiocr","files":[${files.joinToString(",")}]}]}"""

    private fun entry(name: String, bytes: ByteArray, extra: String = "") =
        """{"name":"$name","size":${bytes.size},"url":"https://example.org/$name","sha256":"${sha(bytes)}"$extra}"""

    private val detect = ByteArray(3000) { (it * 7).toByte() }
    private val read = ByteArray(5000) { (it * 13).toByte() }
    private val upright = ByteArray(2000) { (it * 3).toByte() }

    private fun three() = OcrModels.parse(list(entry("detect.onnx", detect), entry("read.onnx", read), entry("read-upright.onnx", upright)))

    private fun folder(): File = Files.createTempDirectory("ocr-models").toFile()

    /** A fetch that serves [served] by name, telling its progress, stopping where [stopAt] says. */
    private fun fetch(served: Map<String, ByteArray>, stopAt: (String) -> Boolean = { false }) =
        OcrModels.Fetch { address, to, progress, cancelled ->
            val name = address.substringAfterLast('/')
            val bytes = served.getValue(name)
            to.parentFile?.mkdirs()
            to.outputStream().use { out ->
                var at = 0
                while (at < bytes.size) {
                    if (stopAt(name) || cancelled()) {
                        to.delete()
                        throw CoreStore.Cancelled()
                    }
                    val n = minOf(1024, bytes.size - at)
                    out.write(bytes, at, n)
                    at += n
                    progress(at.toLong())
                }
            }
        }

    // ---- The list ----

    @Test
    fun theSharedListGivesTheThreeModelsAndLeavesTheDesktopsRuntimeOut() {
        val shared = listOf("../../shared/ocr/engines.json", "../shared/ocr/engines.json", "shared/ocr/engines.json")
            .map { File(it) }.firstOrNull { it.isFile } ?: return
        val files = OcrModels.parse(shared.readText())
        assertEquals(listOf("detect.onnx", "read.onnx", "read-upright.onnx"), files.map { it.name })
        assertTrue(files.all { it.url.startsWith("https://huggingface.co/") && it.sha256.length == 64 && it.size > 1_000_000 })
        // About 46 MB, the figure the screens give.
        assertEquals("46 MB", OcrModels.megabytes(OcrModels.size(files)))
    }

    @Test
    fun aListWithABadEntryIsRefusedWhole() {
        val good = entry("detect.onnx", detect)
        assertEquals(2, OcrModels.parse(list(good, entry("read.onnx", read))).size)
        // A file entry with a platform is the desktop's and is passed over.
        assertEquals(2, OcrModels.parse(list(good, entry("read.onnx", read), entry("onnxruntime.dll", read, ""","platform":"windows""""))).size)
        // A path in a name, a plain http address, a wrong checksum, no size: nothing is offered.
        assertTrue(OcrModels.parse(list(good, entry("../read.onnx", read))).isEmpty())
        assertTrue(OcrModels.parse(list(good, entry("read.onnx", read).replace("https://", "http://"))).isEmpty())
        assertTrue(OcrModels.parse(list(good, entry("read.onnx", read).replace(sha(read), "abc"))).isEmpty())
        assertTrue(OcrModels.parse(list(good, entry("read.onnx", read).replace("\"size\":5000", "\"size\":0"))).isEmpty())
        // Without read.onnx the engine could not start.
        assertTrue(OcrModels.parse(list(good)).isEmpty())
        assertTrue(OcrModels.parse("not json").isEmpty())
        assertTrue(OcrModels.parse(list(good, entry("read.onnx", read)), engine = "other").isEmpty())
    }

    // ---- The download ----

    @Test
    fun aDownloadPutsEveryFileInPlaceCheckedAndCountsAsDownloaded() {
        val files = three()
        val folder = folder()
        assertFalse(OcrModels.downloaded(folder, files))
        val said = ArrayList<Long>()
        OcrModels.install(files, folder, { done, total -> said += done; assertEquals(10000L, total) }, { false },
            fetch(mapOf("detect.onnx" to detect, "read.onnx" to read, "read-upright.onnx" to upright)))
        assertTrue(OcrModels.downloaded(folder, files))
        assertTrue(File(folder, "read.onnx").readBytes().contentEquals(read))
        assertEquals(10000L, said.last())
        assertEquals(said, said.sorted())
        assertTrue(folder.listFiles()!!.none { it.name.endsWith(".part") })
    }

    @Test
    fun aDamagedFileIsNeverKeptUnderItsName() {
        val files = three()
        val folder = folder()
        val wrong = read.copyOf().also { it[10] = (it[10] + 1).toByte() }
        try {
            OcrModels.install(files, folder, { _, _ -> }, { false },
                fetch(mapOf("detect.onnx" to detect, "read.onnx" to wrong, "read-upright.onnx" to upright)))
            fail("a damaged file was taken")
        } catch (e: CoreStore.CoreError) {
            assertTrue(e.message!!, e.message!!.contains("checksum"))
        }
        assertFalse(File(folder, "read.onnx").exists())
        assertFalse(OcrModels.downloaded(folder, files))
        assertTrue(folder.listFiles()!!.none { it.name.endsWith(".part") })
        // The whole file that came before it stays, and is not fetched again.
        assertTrue(File(folder, "detect.onnx").isFile)
        val fetched = ArrayList<String>()
        val served = mapOf("detect.onnx" to detect, "read.onnx" to read, "read-upright.onnx" to upright)
        OcrModels.install(files, folder, { _, _ -> }, { false }, OcrModels.Fetch { address, to, progress, cancelled ->
            fetched += address.substringAfterLast('/')
            fetch(served).fetch(address, to, progress, cancelled)
        })
        assertEquals(listOf("read.onnx", "read-upright.onnx"), fetched)
        assertTrue(OcrModels.downloaded(folder, files))
    }

    @Test
    fun aCancelLeavesNoHalfFile() {
        val files = three()
        val folder = folder()
        // A .part left by a process that was ended is cleared too.
        File(folder.also { it.mkdirs() }, "read.onnx.part").writeBytes(ByteArray(10))
        try {
            OcrModels.install(files, folder, { _, _ -> }, { false },
                fetch(mapOf("detect.onnx" to detect, "read.onnx" to read, "read-upright.onnx" to upright)) { it == "read.onnx" })
            fail("the cancel was not said")
        } catch (e: CoreStore.Cancelled) {
            // expected
        }
        assertFalse(File(folder, "read.onnx").exists())
        assertFalse(OcrModels.downloaded(folder, files))
        assertTrue(folder.listFiles()!!.none { it.name.endsWith(".part") })
    }

    @Test
    fun aFileOfTheWrongSizeDoesNotCountAsDownloaded() {
        val files = three()
        val folder = folder()
        OcrModels.install(files, folder, { _, _ -> }, { false },
            fetch(mapOf("detect.onnx" to detect, "read.onnx" to read, "read-upright.onnx" to upright)))
        File(folder, "read-upright.onnx").writeBytes(ByteArray(10))
        assertFalse(OcrModels.downloaded(folder, files))
        assertFalse(OcrModels.downloaded(folder, emptyList()))
    }

    // ---- The choice of engine ----

    @Test
    fun theEngineAskedForIsTheChoiceElseTheBuildsDefault() {
        assertEquals(OcrEngine.LENS, OcrSettings.wanted("lens", dev = true, serviceKnown = true))
        assertEquals(OcrEngine.SERVICE, OcrSettings.wanted("", dev = true, serviceKnown = true))
        assertEquals(OcrEngine.DEVICE, OcrSettings.wanted("", dev = true, serviceKnown = false))
        assertEquals(OcrEngine.DEVICE, OcrSettings.wanted("", dev = false, serviceKnown = true))
        // meikiocr chosen and not downloaded, nothing else: no engine, and the game says so.
        assertEquals(null, OcrSettings.choose("device", dev = false, serviceKnown = false, deviceAvailable = false))
        assertEquals(OcrEngine.DEVICE, OcrSettings.choose("device", dev = false, serviceKnown = false, deviceAvailable = true))
    }

    // ---- The OCR screen's games ----

    @Test
    fun theGamesAreJoinedWithTheLibrarysTitlesAndConsoles() {
        val records = mapOf(
            "SLPS-25088" to OcrGame(on = true),
            "ulus10001" to OcrGame(on = false, areas = listOf(OcrArea(0f, 0f, .5f, .2f))),
            "APP-1" to OcrGame(on = true),
        )
        val library = mapOf("SLPS-25088" to ("ファイナルファンタジーX" to "ps2"), "APP-1" to ("洞窟物語" to "app"))
        val joined = OcrActivity.join(records, library) { if (it.startsWith("UL")) "psp" else "" }
        assertEquals(listOf("ULUS10001", "ファイナルファンタジーX", "洞窟物語"), joined.map { it.title })
        assertEquals("psp", joined[0].console)
        assertEquals("ULUS10001", joined[0].id)
        assertEquals("ps2", joined[1].console)
        assertEquals("app", joined[2].console)
        assertFalse(joined[0].game.on)
    }

    @Test
    fun aGamesAreasAreSaidInWords() {
        fun said(game: OcrGame) = OcrActivity.describeAreas(game, "Lower third",
            { n -> if (n == 1) "1 text area" else "$n text areas" }, { s, n -> "$s, $n read on request" }, { s -> "$s, read on request" })
        val box = OcrArea(0f, 0f, .5f, .2f)
        assertEquals("Lower third", said(OcrGame(on = true)))
        assertEquals("1 text area", said(OcrGame(on = true, areas = listOf(box))))
        assertEquals("3 text areas, 1 read on request", said(OcrGame(areas = listOf(box, box, box.copy(ask = true)))))
        assertEquals("2 text areas, read on request", said(OcrGame(areas = listOf(box.copy(ask = true), box.copy(ask = true)))))
    }

    @Test
    fun aRecordRemovedIsGoneAndTheOthersStay() {
        val file = File(folder(), "ocr-areas.json")
        val areas = OcrAreas(file)
        areas.set("slps-25088", OcrGame(on = true, areas = listOf(OcrArea(.1f, .6f, .8f, .3f))))
        areas.set("ULJM05887", OcrGame(on = false))
        areas.remove("SLPS-25088")
        assertEquals(setOf("ULJM05887"), areas.games())
        // Cleared: back to the lower third, still on.
        areas.set("ULJM05887", OcrGame(on = true, areas = listOf(OcrArea(.1f, .6f, .8f, .3f))))
        areas.set("ULJM05887", areas.of("ULJM05887").copy(areas = emptyList()))
        assertEquals(listOf(OcrArea.LOWER_THIRD), areas.of("ULJM05887").always)
        assertTrue(areas.of("ULJM05887").on)
    }
}
