// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.ContentProvider
import android.content.ContentValues
import android.content.Context
import android.content.pm.ProviderInfo
import android.database.Cursor
import android.net.Uri
import androidx.core.content.FileProvider
import androidx.test.core.app.ApplicationProvider
import java.io.File
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.anki.AnkiDroidClient
import org.readers.app.reader.mining.MediaCapture
import org.readers.app.reader.mining.WordAudio
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner

/**
 * Verifies that word audio files are written into the shared card media directory exposed by
 * [FileProvider] so AnkiDroid can import them. Files written directly to the app cache directory
 * are rejected by [FileProvider] and never reach AnkiDroid.
 */
@RunWith(RobolectricTestRunner::class)
class WordAudioAnkiDroidTest {
    private val context: Context = ApplicationProvider.getApplicationContext()
    private val real = WordAudio.fetcher
    private val recording = ByteArray(600) { (it % 7).toByte() }

    @Before
    fun setUp() {
        TakesMedia.taken.clear()
        // Clear FileProvider's static path cache so each test resolves its own isolated data directory.
        FileProvider::class.java.getDeclaredField("sCache").apply { isAccessible = true }
            .let { (it.get(null) as MutableMap<*, *>).clear() }
        Robolectric.buildContentProvider(TakesMedia::class.java)
            .create(ProviderInfo().apply { authority = "com.ichi2.anki.flashcards" })
        WordAudio.fetcher = { recording }
    }

    @After
    fun tearDown() {
        WordAudio.fetcher = real
    }

    @Test
    fun aFileInTheTemporaryFolderIsRefusedBeforeAnkiDroidSeesIt() {
        // Regression check: files directly in cacheDir are outside the FileProvider media path.
        val file = File.createTempFile("word", ".mp3", context.cacheDir).apply { writeBytes(recording) }
        try {
            AnkiDroidClient(context).storeMedia(file, "reader_word_0123456789abcdef.mp3")
            fail("a file outside the card media folder was handed to AnkiDroid")
        } catch (e: IllegalArgumentException) {
            assertTrue(TakesMedia.taken.isEmpty())
        } finally {
            file.delete()
        }
    }

    @Test
    fun theRecordingReachesAnkiDroidAndItsNameComesBack() {
        val folder = MediaCapture.folder(context)
        val name = WordAudio.store(AnkiDroidClient(context), "警部", "けいぶ", folder)
        assertEquals(1, TakesMedia.taken.size)
        val (uri, preferred) = TakesMedia.taken[0]
        assertTrue(uri, uri.startsWith("content://" + AnkiDroidClient.fileAuthority(context) + "/reader_media/word"))
        assertEquals(WordAudio.fileName("警部", "けいぶ").removeSuffix(".mp3"), preferred)
        assertEquals(preferred + "_1.mp3", name)
        // Temporary audio file is cleaned up after AnkiDroid imports it.
        assertTrue(folder.listFiles().orEmpty().none { it.name.startsWith("word") })
    }

    @Test
    fun aWordTheDictionaryHasNotGoesWithoutAndNothingIsSent() {
        WordAudio.fetcher = { null }
        assertNull(WordAudio.store(AnkiDroidClient(context), "警部", "けいぶ", MediaCapture.folder(context)))
        assertTrue(TakesMedia.taken.isEmpty())
    }

    /** Minimal stub of AnkiDroid's media ContentProvider that records incoming file URIs and preferred names. */
    class TakesMedia : ContentProvider() {
        companion object {
            val taken = ArrayList<Pair<String, String>>()
        }

        override fun onCreate() = true
        override fun getType(uri: Uri): String? = null
        override fun delete(uri: Uri, selection: String?, args: Array<out String>?) = 0
        override fun update(uri: Uri, values: ContentValues?, selection: String?, args: Array<out String>?) = 0
        override fun query(uri: Uri, projection: Array<out String>?, selection: String?, args: Array<out String>?, order: String?): Cursor? = null

        override fun insert(uri: Uri, values: ContentValues?): Uri {
            require(uri.pathSegments == listOf("media")) { "not in the stand-in: $uri" }
            val preferred = values!!.getAsString("preferred_name")
            taken += values.getAsString("file_uri") to preferred
            return Uri.fromFile(File("/collection.media/${preferred}_1.mp3"))
        }
    }
}
