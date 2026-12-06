// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import java.io.File
import java.io.FileOutputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.R
import org.readers.app.reader.dict.DictionaryDatabase
import org.readers.app.reader.dict.DictionaryImporter
import org.readers.app.reader.dict.DictionaryInfo
import org.readers.app.reader.dict.DictionaryUpdates
import org.readers.app.reader.dict.RecommendedDictionaries
import org.robolectric.RobolectricTestRunner

/** Verifies dictionary update detection and migration of per-dictionary settings across title changes. */
@RunWith(RobolectricTestRunner::class)
class DictionaryUpdatesTest {
    private fun info(id: Long, title: String, revision: String, index: String = "", download: String = "") =
        DictionaryInfo(id, title, revision, "", "", "", 0, true, 1, 0, indexUrl = index, downloadUrl = download)

    @Test
    fun aNewerRevisionIsOneWithAnotherRevisionAndAnArchive() {
        val index = """{"title":"Jitendex.org [2026-12-01]","revision":"2026.12.01.0","downloadUrl":"https://example.org/new.zip"}"""
        val update = DictionaryUpdates.newer(3, "Jitendex.org [2026-11-01]", "2026.11.01.0", index, "https://example.org/old.zip")!!
        assertEquals("2026.12.01.0", update.newRevision)
        assertEquals("https://example.org/new.zip", update.downloadUrl)
        // Skip updates with the same revision, missing/invalid index, missing download URL, or local file:// URL.
        assertNull(DictionaryUpdates.newer(3, "J", "2026.12.01.0", index, ""))
        assertNull(DictionaryUpdates.newer(3, "J", "1", null, "https://example.org/old.zip"))
        assertNull(DictionaryUpdates.newer(3, "J", "1", "<html>", "https://example.org/old.zip"))
        assertNull(DictionaryUpdates.newer(3, "J", "1", """{"revision":"2"}""", ""))
        assertNull(DictionaryUpdates.newer(3, "J", "1", """{"revision":"2","downloadUrl":"file:///sdcard/x.zip"}""", ""))
        // Fall back to the installed dictionary's downloadUrl when the remote index omits one.
        assertEquals("https://example.org/old.zip", DictionaryUpdates.newer(3, "J", "1", """{"revision":"2"}""", "https://example.org/old.zip")!!.downloadUrl)
    }

    @Test
    fun onlyDictionariesThatSayWhereTheirUpdatesAreAreAsked() {
        val asked = ArrayList<String>()
        val before = DictionaryUpdates.fetcher
        DictionaryUpdates.fetcher = { url -> asked += url; """{"revision":"2"}""" }
        try {
            val result = DictionaryUpdates.check(
                listOf(
                    info(1, "A", "1", "https://example.org/a.json", "https://example.org/a.zip"),
                    info(2, "B", "1"),
                    info(3, "C", "2", "https://example.org/c.json", "https://example.org/c.zip"),
                    info(4, "D", "1", "file:///d.json", "https://example.org/d.zip")
                )
            )
            assertEquals(listOf("https://example.org/a.json", "https://example.org/c.json"), asked)
            assertEquals(listOf(1L), result.updates.map { it.id })
            assertEquals(2, result.checked)
            assertEquals(0, result.failed)
        } finally {
            DictionaryUpdates.fetcher = before
        }
    }

    @Test
    fun whatTheUserSetGoesToTheNewTitle() {
        val preferences = ApplicationProvider.getApplicationContext<Context>().getSharedPreferences("updates-test", Context.MODE_PRIVATE)
        preferences.edit().putString("reader_dictionary_names", """{"Old [1]":"J","Other":"O"}""")
            .putString("reader_dictionary_kinds", """{"Old [1]":"grammar"}""")
            .putString("reader_dictionary_folds", """{"Old [1]":"collapse"}""").commit()
        DictionaryUpdates.carry(preferences, "Old [1]", "New [2]")
        val names = org.json.JSONObject(preferences.getString("reader_dictionary_names", "")!!)
        assertEquals("J", names.getString("New [2]"))
        assertFalse(names.has("Old [1]"))
        assertEquals("O", names.getString("Other"))
        assertTrue(preferences.getString("reader_dictionary_kinds", "")!!.contains("New [2]"))
        val folds = org.json.JSONObject(preferences.getString("reader_dictionary_folds", "")!!)
        assertEquals("collapse", folds.getString("New [2]"))
        assertFalse(folds.has("Old [1]"))
    }

    @Test
    fun readBoundedCapsResponseSizeWithoutApi33ReadNBytes() {
        val small = "hello".toByteArray()
        assertEquals("hello", DictionaryUpdates.readBounded(small.inputStream(), 16).decodeToString())
        val big = ByteArray(20_000) { 'a'.code.toByte() }
        assertEquals(10_000, DictionaryUpdates.readBounded(big.inputStream(), 10_000).size)
    }

    private fun zipFile(folder: File, name: String, vararg entries: Pair<String, String>): File {
        folder.mkdirs()
        val file = File(folder, name)
        ZipOutputStream(FileOutputStream(file)).use { out ->
            for ((entry, content) in entries) {
                out.putNextEntry(ZipEntry(entry))
                out.write(content.toByteArray(Charsets.UTF_8))
                out.closeEntry()
            }
        }
        return file
    }

    private fun setupThreeDictionaries(work: File): Triple<DictionaryDatabase, android.content.SharedPreferences, DictionaryInfo> {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val db = DictionaryDatabase(context, name = null, library = null)
        val importer = DictionaryImporter(db)
        importer.import(
            zipFile(
                work, "first.zip",
                "index.json" to """{"title":"First","revision":"1","format":3}""",
                "term_bank_1.json" to """[["犬","いぬ","n","",10,["dog"],1,""]]"""
            )
        )
        importer.import(
            zipFile(
                work, "target-v1.zip",
                "index.json" to """{"title":"Target","revision":"1","format":3}""",
                "term_bank_1.json" to """[["猫","ねこ","n","",10,["old cat"],1,""]]"""
            )
        )
        importer.import(
            zipFile(
                work, "last.zip",
                "index.json" to """{"title":"Last","revision":"1","format":3}""",
                "term_bank_1.json" to """[["鳥","とり","n","",10,["bird"],1,""]]"""
            )
        )
        val target = db.dictionaries().first { it.title == "Target" }
        db.setEnabled(target.id, false)
        val prefs = context.getSharedPreferences("updates-safe-${System.nanoTime()}", Context.MODE_PRIVATE)
        prefs.edit()
            .putString("reader_dictionary_names", """{"Target":"T"}""")
            .putString("reader_dictionary_css", """{"Target":"p{color:red}"}""")
            .putString("reader_dictionary_kinds", """{"Target":"word"}""")
            .putString("reader_dictionary_categories", """{"Target":"bilingual"}""")
            .putString("reader_dictionary_folds", """{"Target":"folded"}""")
            .commit()
        return Triple(db, prefs, db.dictionaries().first { it.id == target.id })
    }

    @Test
    fun failedUpdateLeavesOldDictionaryOrderSettingsAndNoCacheArchive() {
        val work = java.nio.file.Files.createTempDirectory("dict-update-fail").toFile()
        val cache = File(work, "cache")
        val (db, prefs, target) = setupThreeDictionaries(work)
        val broken = zipFile(
            work, "broken-v2.zip",
            "index.json" to """{"title":"Target","revision":"2","format":3}""",
            "term_bank_1.json" to """[["猫","ねこ""""
        )
        val prevDownloader = RecommendedDictionaries.downloader
        RecommendedDictionaries.downloader = { _, dest, _, _ ->
            broken.copyTo(dest, overwrite = true)
        }
        try {
            try {
                DictionaryUpdates.apply(
                    db, prefs,
                    DictionaryUpdates.Update(target.id, target.title, target.revision, "2", "https://example.org/t.zip"),
                    cache
                )
                fail("expected DictionaryUpdates.Failed")
            } catch (e: DictionaryUpdates.Failed) {
                assertFalse("failure must not point at inaccessible app cache", e.message.orEmpty().contains(cache.path))
            }
            val now = db.dictionaries()
            assertEquals(listOf("First", "Target", "Last"), now.map { it.title })
            val kept = now[1]
            assertEquals("1", kept.revision)
            assertFalse(kept.enabled)
            db.setEnabled(kept.id, true)
            assertTrue(db.findTerms(listOf("猫")).any { it.dictionary == "Target" && it.glossaryJson.contains("old cat") })
            assertEquals("""{"Target":"T"}""", prefs.getString("reader_dictionary_names", ""))
            assertEquals("""{"Target":"folded"}""", prefs.getString("reader_dictionary_folds", ""))
            assertTrue("temp archive must be deleted after failed import", cache.listFiles().orEmpty().isEmpty())
        } finally {
            RecommendedDictionaries.downloader = prevDownloader
            db.close()
            work.deleteRecursively()
        }
    }

    @Test
    fun cancelledUpdateLeavesOldDictionaryOrderSettingsAndNoCacheArchive() {
        val work = java.nio.file.Files.createTempDirectory("dict-update-cancel").toFile()
        val cache = File(work, "cache")
        val (db, prefs, target) = setupThreeDictionaries(work)
        val validV2 = zipFile(
            work, "valid-v2.zip",
            "index.json" to """{"title":"Target","revision":"2","format":3}""",
            "term_bank_1.json" to """[["猫","ねこ","n","",10,["new cat"],1,""]]"""
        )
        val prevDownloader = RecommendedDictionaries.downloader
        var importStarted = false
        RecommendedDictionaries.downloader = { _, dest, _, _ ->
            validV2.copyTo(dest, overwrite = true)
            importStarted = true
        }
        try {
            try {
                DictionaryUpdates.apply(
                    db, prefs,
                    DictionaryUpdates.Update(target.id, target.title, target.revision, "2", "https://example.org/t.zip"),
                    cache,
                    keepGoing = { !importStarted }
                )
                fail("expected RecommendedDictionaries.Cancelled")
            } catch (_: RecommendedDictionaries.Cancelled) {
                // expected
            }
            val now = db.dictionaries()
            assertEquals(listOf("First", "Target", "Last"), now.map { it.title })
            assertEquals("1", now[1].revision)
            assertFalse(now[1].enabled)
            assertEquals("""{"Target":"T"}""", prefs.getString("reader_dictionary_names", ""))
            assertEquals("""{"Target":"folded"}""", prefs.getString("reader_dictionary_folds", ""))
            assertTrue("temp archive must be deleted after cancelled import", cache.listFiles().orEmpty().isEmpty())
        } finally {
            RecommendedDictionaries.downloader = prevDownloader
            db.close()
            work.deleteRecursively()
        }
    }

    @Test
    fun successfulUpdateReplacesSameTitleAndRenamedTitlePreservingOrderEnabledAndSettings() {
        val work = java.nio.file.Files.createTempDirectory("dict-update-ok").toFile()
        val cache = File(work, "cache")
        val (db, prefs, target) = setupThreeDictionaries(work)
        val sameTitleV2 = zipFile(
            work, "same-v2.zip",
            "index.json" to """{"title":"Target","revision":"2","format":3}""",
            "term_bank_1.json" to """[["猫","ねこ","n","",10,["cat v2"],1,""]]"""
        )
        val renamedV3 = zipFile(
            work, "renamed-v3.zip",
            "index.json" to """{"title":"Target [2026-12-01]","revision":"3","format":3}""",
            "term_bank_1.json" to """[["猫","ねこ","n","",10,["cat v3"],1,""]]"""
        )
        val prevDownloader = RecommendedDictionaries.downloader
        try {
            RecommendedDictionaries.downloader = { _, dest, _, _ -> sameTitleV2.copyTo(dest, overwrite = true) }
            val titleV2 = DictionaryUpdates.apply(
                db, prefs,
                DictionaryUpdates.Update(target.id, target.title, target.revision, "2", "https://example.org/v2.zip"),
                cache
            )
            assertEquals("Target", titleV2)
            val afterV2 = db.dictionaries()
            assertEquals(listOf("First", "Target", "Last"), afterV2.map { it.title })
            assertEquals("2", afterV2[1].revision)
            assertFalse(afterV2[1].enabled)
            assertTrue(cache.listFiles().orEmpty().isEmpty())

            RecommendedDictionaries.downloader = { _, dest, _, _ -> renamedV3.copyTo(dest, overwrite = true) }
            val titleV3 = DictionaryUpdates.apply(
                db, prefs,
                DictionaryUpdates.Update(afterV2[1].id, afterV2[1].title, afterV2[1].revision, "3", "https://example.org/v3.zip"),
                cache
            )
            assertEquals("Target [2026-12-01]", titleV3)
            val afterV3 = db.dictionaries()
            assertEquals(listOf("First", "Target [2026-12-01]", "Last"), afterV3.map { it.title })
            assertEquals("3", afterV3[1].revision)
            assertFalse(afterV3[1].enabled)
            db.setEnabled(afterV3[1].id, true)
            assertTrue(db.findTerms(listOf("猫")).any { it.dictionary == "Target [2026-12-01]" && it.glossaryJson.contains("cat v3") })
            assertEquals("T", org.json.JSONObject(prefs.getString("reader_dictionary_names", "{}")!!).getString("Target [2026-12-01]"))
            assertEquals("folded", org.json.JSONObject(prefs.getString("reader_dictionary_folds", "{}")!!).getString("Target [2026-12-01]"))
            assertTrue(cache.listFiles().orEmpty().isEmpty())
        } finally {
            RecommendedDictionaries.downloader = prevDownloader
            db.close()
            work.deleteRecursively()
        }
    }

    @Test
    fun checkCountsOfflinePortalAndUnreadableAnswersAndFollowsHttpToHttpsRedirects() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val work = java.nio.file.Files.createTempDirectory("dict-check-fail").toFile()
        val prevFetcher = DictionaryUpdates.fetcher
        val prevOpener = RecommendedDictionaries.connectionOpener
        try {
            val responses = mapOf(
                "https://example.org/offline.json" to null,
                "https://example.org/portal.json" to "<html><body>Captive portal</body></html>",
                "https://example.org/broken.json" to "{not json",
                "https://example.org/empty.json" to """{"error":"rate limited"}""",
                "https://example.org/ok.json" to """{"revision":"1"}"""
            )
            DictionaryUpdates.fetcher = { url -> responses[url] }
            val dicts = listOf(
                info(1, "Offline", "1", "https://example.org/offline.json", "https://example.org/1.zip"),
                info(2, "Portal", "1", "https://example.org/portal.json", "https://example.org/2.zip"),
                info(3, "Broken", "1", "https://example.org/broken.json", "https://example.org/3.zip"),
                info(4, "Empty", "1", "https://example.org/empty.json", "https://example.org/4.zip"),
                info(5, "UpToDate", "1", "https://example.org/ok.json", "https://example.org/5.zip")
            )
            val checked = DictionaryUpdates.check(dicts)
            assertEquals(emptyList<DictionaryUpdates.Update>(), checked.updates)
            assertEquals(1, checked.checked)
            assertEquals(4, checked.failed)
            // Verify Android plurals match desktop wording word-for-word.
            assertEquals(
                "Couldn't check 1 dictionary for updates",
                context.resources.getQuantityString(R.plurals.reader_dict_updates_failed, 1, 1)
            )
            assertEquals(
                "Couldn't check 4 dictionaries for updates",
                context.resources.getQuantityString(R.plurals.reader_dict_updates_failed, 4, 4)
            )

            // Real loopback HTTP -> HTTPS redirect test against RecommendedDictionaries.download:
            val server = java.net.ServerSocket(0, 4, java.net.InetAddress.getLoopbackAddress())
            val port = server.localPort
            val thread = Thread {
                runCatching {
                    server.accept().use { sock ->
                        val reader = java.io.BufferedReader(java.io.InputStreamReader(sock.getInputStream()))
                        while (!reader.readLine().isNullOrEmpty()) Unit
                        sock.getOutputStream().write(
                            "HTTP/1.1 301 Moved Permanently\r\nLocation: https://127.0.0.1:1/index.json\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".toByteArray()
                        )
                        sock.getOutputStream().flush()
                    }
                }
            }.apply { start() }
            try {
                val out = File(work, "redir.zip")
                try {
                    RecommendedDictionaries.download("http://127.0.0.1:$port/index.zip", out)
                    fail("expected connection failure after following redirect to port 1")
                } catch (e: RecommendedDictionaries.DownloadException) {
                    assertEquals(
                        "must follow http->https redirect instead of stopping at HTTP 301",
                        RecommendedDictionaries.Problem.NO_CONNECTION,
                        e.problem
                    )
                }
            } finally {
                server.close()
                thread.join(2000)
            }

            // Stubbed HttpURLConnection tests for complete http->https success in both fetch and download,
            // plus refusal of https->http downgrades and file:// redirects.
            fun fakeConn(url: java.net.URL, code: Int, body: ByteArray = ByteArray(0), location: String? = null) =
                object : java.net.HttpURLConnection(url) {
                    override fun connect() {}
                    override fun disconnect() {}
                    override fun usingProxy() = false
                    override fun getResponseCode() = code
                    override fun getHeaderField(name: String?): String? =
                        if (name.equals("Location", ignoreCase = true)) location else null
                    override fun getContentLengthLong() = body.size.toLong()
                    override fun getInputStream() = body.inputStream()
                }

            val seen = ArrayList<String>()
            RecommendedDictionaries.connectionOpener = { url ->
                seen += url.toString()
                when (url.toString()) {
                    "http://example.org/index.json" -> fakeConn(url, 301, location = "https://example.org/index.json")
                    "https://example.org/index.json" -> fakeConn(url, 200, """{"revision":"2026-12-05"}""".toByteArray())
                    "http://example.org/dict.zip" -> fakeConn(url, 302, location = "https://example.org/dict.zip")
                    "https://example.org/dict.zip" -> fakeConn(url, 200, "ZIPBYTES".toByteArray())
                    "https://example.org/downgrade" -> fakeConn(url, 302, location = "http://example.org/plain")
                    "http://example.org/file-redir" -> fakeConn(url, 302, location = "file:///etc/passwd")
                    "https://example.org/error" -> fakeConn(url, 503)
                    else -> fakeConn(url, 404)
                }
            }
            assertEquals("""{"revision":"2026-12-05"}""", DictionaryUpdates.fetch("http://example.org/index.json"))
            assertEquals(listOf("http://example.org/index.json", "https://example.org/index.json"), seen)

            val downloaded = File(work, "followed.zip")
            RecommendedDictionaries.download("http://example.org/dict.zip", downloaded)
            assertEquals("ZIPBYTES", downloaded.readText())

            // HTTP 503, https->http downgrade and file:// redirects all return null (counted as failed).
            assertNull(DictionaryUpdates.fetch("https://example.org/error"))
            assertNull(DictionaryUpdates.fetch("https://example.org/downgrade"))
            assertNull(DictionaryUpdates.fetch("http://example.org/file-redir"))
        } finally {
            RecommendedDictionaries.connectionOpener = prevOpener
            DictionaryUpdates.fetcher = prevFetcher
            work.deleteRecursively()
        }
    }

    @Test
    fun engineImportErrorPropagatesUpdateAddressAddedAndPluralWordingMatchesDesktop() {
        val added = DictionaryImporter.engineImportError(
            listOf("0", "1", "0", "Already installed", "Upd", "0", "0", "0", "0", "0", "1")
        )
        assertTrue(added.alreadyThere)
        assertTrue(added.updateAddressAdded)

        val notAdded = DictionaryImporter.engineImportError(
            listOf("0", "1", "0", "Already installed", "Upd", "0", "0", "0", "0", "0", "0")
        )
        assertTrue(notAdded.alreadyThere)
        assertFalse(notAdded.updateAddressAdded)

        val shortRecord = DictionaryImporter.engineImportError(
            listOf("0", "1", "0", "Already installed", "Upd", "0", "0", "0", "0", "0")
        )
        assertTrue(shortRecord.alreadyThere)
        assertFalse(shortRecord.updateAddressAdded)

        val res = ApplicationProvider.getApplicationContext<Context>().resources
        assertEquals("1 can now be checked for updates", res.getQuantityString(R.plurals.reader_dict_import_update_links, 1, 1))
        assertEquals("3 can now be checked for updates", res.getQuantityString(R.plurals.reader_dict_import_update_links, 3, 3))
    }

    @Test
    fun olderRevisionsAreNotOfferedAndNewerOrOpaqueRevisionsAre() {
        fun offered(current: String, candidate: String): Boolean =
            DictionaryUpdates.parseIndex(
                1L, "Dict", current,
                """{"title":"Dict","revision":"$candidate","downloadUrl":"https://example.org/d.zip"}""",
                "https://example.org/d.zip"
            ).update != null

        assertTrue(offered("2026-11-05", "2026-12-05"))
        assertFalse("older date must not offer downgrade", offered("2026-12-05", "2026-11-05"))
        assertTrue(offered("2026.11.01.0", "2026.12.01.0"))
        assertFalse("older dotted date must not offer downgrade", offered("2026.12.01.0", "2026.11.01.0"))
        assertTrue(offered("1.2", "1.10"))
        assertFalse("older numeric version must not offer downgrade", offered("1.10", "1.2"))
        assertTrue(offered("2", "10"))
        assertFalse(offered("10", "2"))
        assertTrue(offered("v1.2", "v1.10"))
        assertFalse(offered("v1.10", "v1.2"))
        assertTrue(offered("2026-12-05", "20261206"))
        assertFalse(offered("2026-12-05", "20250101"))
        assertFalse(offered("2026-12-05", "2026-12-05.0"))
        assertTrue(offered("2026-12-05", "2026-12-05.1"))
        // Opaque revisions (e.g. git hashes) fall back to inequality.
        assertTrue(offered("abc1234", "def5678"))
        assertTrue(offered("abc1234", "abc0123"))
        assertFalse(offered("abc1234", "abc1234"))
    }
}
