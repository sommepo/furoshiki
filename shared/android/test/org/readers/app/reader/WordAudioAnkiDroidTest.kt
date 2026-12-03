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
 * The word's recording reaches AnkiDroid (the maintainer, 2026-12-03: "i believe we don't send
 * anything right now"). AnkiDroid is handed the file itself, through the app's file provider,
 * which hands out only what is in the card media folder. The recording used to be written to
 * the app's temporary folder, the provider refused it, the refusal was caught without a word,
 * and every card made through AnkiDroid went without it; cards made through AnkiConnect got it.
 */
@RunWith(RobolectricTestRunner::class)
class WordAudioAnkiDroidTest {
    private val context: Context = ApplicationProvider.getApplicationContext()
    private val real = WordAudio.fetcher
    private val recording = ByteArray(600) { (it % 7).toByte() }

    @Before
    fun setUp() {
        TakesMedia.taken.clear()
        // The file provider remembers its folders by the first app it saw, and each test here is
        // given a data folder of its own: forgotten, so that it reads them again.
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
        // The fault as it was: File.createTempFile("word", ".mp3") is in the cache folder itself.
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
        // Nothing of it is left behind.
        assertTrue(folder.listFiles().orEmpty().none { it.name.startsWith("word") })
    }

    @Test
    fun aWordTheDictionaryHasNotGoesWithoutAndNothingIsSent() {
        WordAudio.fetcher = { null }
        assertNull(WordAudio.store(AnkiDroidClient(context), "警部", "けいぶ", MediaCapture.folder(context)))
        assertTrue(TakesMedia.taken.isEmpty())
    }

    /** AnkiDroid's provider as far as media goes: it is given a file's address and a name, and answers with the stored file. */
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
