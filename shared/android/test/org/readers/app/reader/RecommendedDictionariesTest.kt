// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.view.View
import android.widget.TextView
import androidx.test.core.app.ApplicationProvider
import java.io.BufferedReader
import java.io.File
import java.io.InputStreamReader
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.dict.DictionaryImporter
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.dict.RecommendedDictionaries
import org.readers.app.reader.ui.DictionaryManagerActivity
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * The recommended dictionaries (a new user had no download: they were told to find a Yomitan zip
 * themselves): which count as installed, what is said of the download's size, a download that
 * follows a redirect, one that fails, and the dictionaries screen downloading and importing them
 * from a stand-in server. Nothing is fetched from the internet.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(qualifiers = "w768dp-h432dp-400dpi")
class RecommendedDictionariesTest {
    private val context: Context get() = ApplicationProvider.getApplicationContext()
    private var server: FileServer? = null

    @Before
    fun setUp() {
        TestSupport.installApplication()
        TestSupport.resetStores()
        // No test reaches the internet: only the stand-in server on this machine is asked.
        RecommendedDictionaries.downloader = { url, to, keepGoing, progress ->
            check(url.startsWith("http://127.0.0.1:")) { "a test must not download from $url" }
            RecommendedDictionaries.download(url, to, keepGoing, progress)
        }
    }

    @After
    fun tearDown() {
        RecommendedDictionaries.downloader = RecommendedDictionaries::download
        server?.close()
        TestSupport.resetStores()
    }

    private fun text(activity: Activity) = TestSupport.allText(activity.findViewById(android.R.id.content))

    private fun shown(activity: Activity, label: String): Boolean =
        TestSupport.find(activity.findViewById(android.R.id.content), TextView::class.java) { it.text.toString().startsWith(label) }
            ?.let { it.isShown || generateSequence(it as View) { view -> view.parent as? View }.all { view -> view.visibility == View.VISIBLE } } == true

    private fun zipOf(title: String): ByteArray {
        val bytes = java.io.ByteArrayOutputStream()
        ZipOutputStream(bytes).use { out ->
            out.putNextEntry(ZipEntry("index.json"))
            out.write("""{"title":"$title","revision":"test","format":3}""".toByteArray())
            out.closeEntry()
            out.putNextEntry(ZipEntry("term_bank_1.json"))
            out.write("""[["試験","しけん","n","",0,["examination"],1,""]]""".toByteArray())
            out.closeEntry()
        }
        return bytes.toByteArray()
    }

    private fun entry(name: String, url: String, file: String, titleStart: String) =
        RecommendedDictionaries.Entry(name, "words", url, file, 1024, 1024, titleStart)

    @Test
    fun theTwoAreJitendexThenKanjidicFromTheirProjectsReleases() {
        assertEquals(listOf("Jitendex", "KANJIDIC"), RecommendedDictionaries.ALL.map { it.name })
        assertEquals(
            listOf(
                "https://github.com/stephenmk/stephenmk.github.io/releases/latest/download/jitendex-yomitan.zip",
                "https://github.com/yomidevs/jmdict-yomitan/releases/latest/download/KANJIDIC_english.zip",
            ),
            RecommendedDictionaries.ALL.map { it.url }
        )
        assertEquals("said before the download starts", 40, RecommendedDictionaries.megabytes(RecommendedDictionaries.ALL))
    }

    @Test
    fun oneThatIsInstalledIsNotDownloadedAgain() {
        val (jitendex, kanjidic) = RecommendedDictionaries.ALL
        // Their titles carry the release's date: whatever it is.
        assertTrue(RecommendedDictionaries.installed(jitendex, listOf("JMdict", "Jitendex.org [2025-06-01]")))
        assertTrue(RecommendedDictionaries.installed(kanjidic, listOf("KANJIDIC [2024-328]")))
        assertFalse(RecommendedDictionaries.installed(jitendex, listOf("JMdict", "KANJIDIC [2024-328]")))
        assertFalse("another dictionary that only mentions it", RecommendedDictionaries.installed(kanjidic, listOf("Names (not KANJIDIC)")))

        assertEquals(listOf(jitendex, kanjidic), RecommendedDictionaries.missing(emptyList()))
        assertEquals(listOf(kanjidic), RecommendedDictionaries.missing(listOf("Jitendex.org [2026-11-01]")))
        assertEquals(listOf(jitendex), RecommendedDictionaries.missing(listOf("KANJIDIC [2026-300]", "明鏡国語辞典")))
        assertEquals(emptyList<RecommendedDictionaries.Entry>(), RecommendedDictionaries.missing(listOf("jitendex.org [x]", "KANJIDIC [y]")))
        assertEquals("the kanji dictionary alone is small", 1, RecommendedDictionaries.megabytes(listOf(kanjidic)))
    }

    @Test
    fun aDownloadFollowsARedirectAndKeepsOnlyAWholeFile() {
        val bytes = ByteArray(700_000) { (it % 251).toByte() }
        val files = FileServer(mapOf("/real/dict.zip" to bytes), redirects = mapOf("/latest/dict.zip" to "/real/dict.zip")).also { server = it }
        val to = File(context.cacheDir, "download-test/dict.zip")
        var last = 0L to 0L
        RecommendedDictionaries.download(files.url + "/latest/dict.zip", to) { got, whole -> last = got to whole }
        assertTrue(to.readBytes().contentEquals(bytes))
        assertEquals(bytes.size.toLong() to bytes.size.toLong(), last)
        assertFalse(File(to.path + ".part").exists())

        // A file the site does not have, and a site that is not there: said apart, nothing kept.
        val gone = File(context.cacheDir, "download-test/gone.zip")
        try {
            RecommendedDictionaries.download(files.url + "/nothing.zip", gone)
            fail("a 404 is no download")
        } catch (e: RecommendedDictionaries.DownloadException) {
            assertEquals(RecommendedDictionaries.Problem.REFUSED, e.problem)
        }
        files.close()
        try {
            RecommendedDictionaries.download(files.url + "/real/dict.zip", gone)
            fail("nothing listens there any more")
        } catch (e: RecommendedDictionaries.DownloadException) {
            assertEquals(RecommendedDictionaries.Problem.NO_CONNECTION, e.problem)
        }
        assertFalse(gone.exists())
        assertFalse(File(gone.path + ".part").exists())
    }

    @Test
    fun theDictionariesScreenOffersThemWhileEitherIsNotInstalled() {
        val activity = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup().get()
        TestSupport.await("empty hint") { text(activity).contains("No dictionaries yet") }
        assertTrue(text(activity), text(activity).contains("Download recommended dictionaries (about 40 MB)"))
        assertTrue(text(activity), text(activity).contains("Jitendex (words) and KANJIDIC (kanji)"))
        activity.finish()

        // One installed: the other is still offered, with its own name and size.
        val importer = DictionaryImporter(DictionaryStore.get(context).database)
        importer.import(File(context.cacheDir, "j.zip").apply { writeBytes(zipOf("Jitendex.org [2026-11-01]")) })
        val one = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup().get()
        TestSupport.await("the list") { text(one).contains("Jitendex.org") }
        assertTrue(text(one), text(one).contains("Download KANJIDIC (about 1 MB)"))
        assertTrue(text(one), text(one).contains("KANJIDIC (kanji). Free dictionary"))
        one.finish()

        // Both installed: no button.
        importer.import(File(context.cacheDir, "k.zip").apply { writeBytes(zipOf("KANJIDIC [2026-300]")) })
        val both = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup().get()
        TestSupport.await("the list") { text(both).contains("KANJIDIC [2026-300]") }
        assertFalse(shown(both, "Download recommended dictionaries"))
    }

    @Test
    fun theScreenDownloadsImportsAndDeletesTheFilesAndSkipsWhatIsInstalled() {
        val files = FileServer(
            mapOf("/words.zip" to zipOf("Test Words [2026-12]"), "/kanji.zip" to zipOf("Test Kanji [2026-12]")),
            redirects = mapOf("/latest/words.zip" to "/words.zip"),
        ).also { server = it }
        val wanted = listOf(
            entry("Test Words", files.url + "/latest/words.zip", "words.zip", "Test Words"),
            entry("Test Kanji", files.url + "/kanji.zip", "kanji.zip", "Test Kanji"),
        )
        // The kanji one is installed already: only the words one is asked of the server.
        DictionaryImporter(DictionaryStore.get(context).database)
            .import(File(context.cacheDir, "k.zip").apply { writeBytes(zipOf("Test Kanji [2026-11]")) })
        val activity = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup().get()
        TestSupport.await("the list") { text(activity).contains("Test Kanji [2026-11]") }
        activity.downloadRecommended(wanted)
        TestSupport.await("the import's end") { text(activity).contains("Import finished") }
        assertTrue(text(activity), text(activity).contains("Imported Test Words [2026-12] (1 entries)"))
        assertEquals(listOf("/latest/words.zip", "/words.zip"), files.asked)
        val titles = DictionaryStore.get(context).database.dictionaries().map { it.title }
        assertTrue(titles.toString(), "Test Words [2026-12]" in titles)
        TestSupport.await("the downloads deleted") { File(context.cacheDir, "reader/download").listFiles().isNullOrEmpty() }
    }

    @Test
    fun aDownloadThatFailsSaysWhyAndOffersToTryAgain() {
        val files = FileServer(mapOf("/words.zip" to zipOf("Test Words [2026-12]"))).also { server = it }
        val wanted = listOf(entry("Test Words", files.url + "/words.zip", "words.zip", "Test Words"))
        val activity = Robolectric.buildActivity(DictionaryManagerActivity::class.java).setup().get()
        TestSupport.await("empty hint") { text(activity).contains("No dictionaries yet") }
        files.close() // no connection
        activity.downloadRecommended(wanted)
        TestSupport.await("the failure") { text(activity).contains("Download failed") }
        assertTrue(text(activity), text(activity).contains("Couldn't download Test Words"))
        assertTrue(text(activity), text(activity).contains("No internet connection, or the download was interrupted. Check the connection and try again."))
        assertTrue(shown(activity, "Try again"))
        assertTrue(DictionaryStore.get(context).database.dictionaries().isEmpty())

        // The connection is back: Try again downloads and imports it.
        val back = FileServer(mapOf("/words.zip" to zipOf("Test Words [2026-12]")), port = files.port).also { server = it }
        TestSupport.find(activity.findViewById(android.R.id.content), TextView::class.java) { it.text.toString() == "Try again" }!!.performClick()
        TestSupport.await("the import's end") { text(activity).contains("Import finished") }
        assertEquals(listOf("Test Words [2026-12]"), DictionaryStore.get(context).database.dictionaries().map { it.title })
        back.close()
    }

    @Test
    fun theSetupsRequestStartsTheDownloadAsTheScreenOpens() {
        // The real list, with a stand-in for the network: the test never reaches the internet.
        val asked = java.util.Collections.synchronizedList(ArrayList<String>())
        RecommendedDictionaries.downloader = { url, to, _, progress ->
            asked.add(url)
            to.parentFile?.mkdirs()
            to.writeBytes(zipOf(if ("jitendex" in url) "Jitendex.org [2026-12-01]" else "KANJIDIC [2026-335]"))
            progress(to.length(), to.length())
        }
        val intent = Intent(context, DictionaryManagerActivity::class.java).putExtra(DictionaryManagerActivity.EXTRA_RECOMMENDED, true)
        val activity = Robolectric.buildActivity(DictionaryManagerActivity::class.java, intent).setup().get()
        TestSupport.await("the import's end") { text(activity).contains("Import finished") }
        assertEquals(RecommendedDictionaries.ALL.map { it.url }, asked.toList())
        assertEquals(
            listOf("Jitendex.org [2026-12-01]", "KANJIDIC [2026-335]"),
            DictionaryStore.get(context).database.dictionaries().map { it.title }
        )
        assertTrue(text(activity), text(activity).contains("Imported 2 dictionaries"))
        assertFalse("both are installed: nothing more to offer", shown(activity, "Download recommended dictionaries"))
    }

    /** A stand-in for a release's download address: files by path, redirects, 404 for the rest. */
    private class FileServer(
        private val files: Map<String, ByteArray>,
        private val redirects: Map<String, String> = emptyMap(),
        port: Int = 0,
    ) {
        private val socket = ServerSocket(port, 16, InetAddress.getLoopbackAddress())
        val port: Int get() = socket.localPort
        val url: String get() = "http://127.0.0.1:$port"
        val asked = java.util.Collections.synchronizedList(ArrayList<String>())

        init {
            Thread {
                while (!socket.isClosed) {
                    val client = try {
                        socket.accept()
                    } catch (_: Exception) {
                        break
                    }
                    client.use { runCatching { serve(it) } }
                }
            }.start()
        }

        fun close() = socket.close()

        private fun serve(client: Socket) {
            val reader = BufferedReader(InputStreamReader(client.getInputStream()))
            val path = reader.readLine()?.split(' ')?.getOrNull(1) ?: return
            while (!reader.readLine().isNullOrEmpty()) Unit
            asked.add(path)
            val out = client.getOutputStream()
            val to = redirects[path]
            val body = files[path]
            when {
                to != null -> out.write("HTTP/1.1 302 Found\r\nLocation: $to\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".toByteArray())
                body != null -> {
                    out.write("HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nContent-Length: ${body.size}\r\nConnection: close\r\n\r\n".toByteArray())
                    out.write(body)
                }
                else -> out.write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".toByteArray())
            }
            out.flush()
        }
    }
}
