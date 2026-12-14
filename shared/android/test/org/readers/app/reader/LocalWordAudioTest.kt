// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.database.sqlite.SQLiteDatabase
import java.io.File
import java.nio.file.Files
import org.junit.After
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.mining.WordAudio
import org.robolectric.RobolectricTestRunner

/**
 * Offline word audio: the Local Audio Server add-on's android.db (and its entries.db with the
 * folders beside it) as a source on the device, asked before the network. The tables are the
 * add-on's own (its db_utils.py); the recordings are made-up bytes.
 */
@RunWith(RobolectricTestRunner::class)
class LocalWordAudioTest {
    private val real = WordAudio.fetcher
    private val folder: File = Files.createTempDirectory("local-audio").toFile()

    @After
    fun tearDown() {
        WordAudio.fetcher = real
        folder.deleteRecursively()
    }

    private fun sound(seed: Int) = ByteArray(2000) { ((it * seed) % 251).toByte() }

    private fun entries(db: SQLiteDatabase) {
        db.execSQL("CREATE TABLE entries (id integer PRIMARY KEY NOT NULL, expression text NOT NULL, reading text, " +
            "source text NOT NULL, speaker text, display text, file text NOT NULL)")
        val add = "INSERT INTO entries (expression, reading, source, file) VALUES (?, ?, ?, ?)"
        // 雨 in two sets: NHK's comes first whatever order the rows are in.
        db.execSQL(add, arrayOf("雨", "あめ", "jpod", "あめ - 雨.mp3"))
        db.execSQL(add, arrayOf("雨", "あめ", "nhk16", "ame.opus"))
        // 飴 has the same reading and must not answer for 雨.
        db.execSQL(add, arrayOf("飴", "あめ", "jpod", "あめ - 飴.mp3"))
        // A word in kana alone, listed with no reading.
        db.execSQL(add, arrayOf<Any?>("けが", null, "forvo", "someone/けが.mp3"))
    }

    @Test
    fun theAddOnsAndroidDbIsASourceOnTheDevice() {
        val path = File(folder, "android.db").path
        SQLiteDatabase.openOrCreateDatabase(path, null).use { db ->
            entries(db)
            db.execSQL("CREATE TABLE android (id integer PRIMARY KEY NOT NULL, file text NOT NULL, source text NOT NULL, data blob NOT NULL)")
            val add = "INSERT INTO android (file, source, data) VALUES (?, ?, ?)"
            db.execSQL(add, arrayOf("あめ - 雨.mp3", "jpod", sound(3)))
            db.execSQL(add, arrayOf("ame.opus", "nhk16", sound(5)))
            db.execSQL(add, arrayOf("あめ - 飴.mp3", "jpod", sound(7)))
            db.execSQL(add, arrayOf("someone/けが.mp3", "forvo", sound(11)))
        }
        assertEquals(4L, WordAudio.localCount(path))
        assertArrayEquals(sound(5), WordAudio.fromLocal(path, "雨", "あめ"))
        assertArrayEquals(sound(7), WordAudio.fromLocal(path, "飴", "あめ"))
        assertArrayEquals(sound(11), WordAudio.fromLocal(path, "けが", "けが"))
        assertArrayEquals(sound(11), WordAudio.fromLocal(path, "けが", ""))
        assertNull(WordAudio.fromLocal(path, "雪", "ゆき"))

        // Asked before the web, and nothing goes to the network or the cache for it.
        val sources = WordAudio.sourcesOf("", path)
        assertEquals(listOf(WordAudio.LOCAL + path, "jpod"), sources)
        val asked = ArrayList<String>()
        WordAudio.fetcher = { asked += it; null }
        val cache = File(folder, "cache")
        assertArrayEquals(sound(5), WordAudio.recording("雨", "あめ", sources, cache))
        assertTrue(asked.isEmpty())
        assertTrue(!cache.exists() || cache.listFiles().isNullOrEmpty())
        // A word the file has not goes on to the next source.
        assertNull(WordAudio.recording("雪", "ゆき", sources, cache))
        assertEquals(1, asked.size)
        assertTrue(asked[0].startsWith("https://assets.languagepod101.com/"))

        // A recording played from the network before the file was chosen is in the cache; the
        // file still answers once it is the first source.
        val online = ByteArray(4096) { 'o'.code.toByte() }
        WordAudio.fetcher = { asked += it; online }
        assertArrayEquals(online, WordAudio.recording("雨", "あめ", listOf(WordAudio.JPOD), cache))
        asked.clear()
        assertArrayEquals(sound(5), WordAudio.recording("雨", "あめ", sources, cache))
        assertTrue(asked.isEmpty())
    }

    @Test
    fun theAddOnsEntriesDbReadsTheFoldersBesideIt() {
        val path = File(folder, "entries.db").path
        SQLiteDatabase.openOrCreateDatabase(path, null).use { entries(it) }
        File(folder, "jpod_files").mkdirs()
        File(folder, "forvo_files/someone").mkdirs()
        File(folder, "jpod_files/あめ - 雨.mp3").writeBytes(sound(3))
        File(folder, "forvo_files/someone/けが.mp3").writeBytes(sound(11))
        // NHK's file is missing here: the next set in the add-on's order answers.
        assertArrayEquals(sound(3), WordAudio.fromLocal(path, "雨", "あめ"))
        assertArrayEquals(sound(11), WordAudio.fromLocal(path, "けが", "けが"))
        assertNull(WordAudio.fromLocal(path, "飴", "あめ"))
    }

    @Test
    fun aFileThatIsNoLocalAudioIsNone() {
        assertEquals(-1L, WordAudio.localCount(File(folder, "missing.db").path))
        val other = File(folder, "other.db").path
        SQLiteDatabase.openOrCreateDatabase(other, null).use { it.execSQL("CREATE TABLE notes (id integer)") }
        assertEquals(-1L, WordAudio.localCount(other))
        assertNull(WordAudio.fromLocal(other, "雨", "あめ"))
        val text = File(folder, "words.txt").apply { writeText("not a database") }
        assertEquals(-1L, WordAudio.localCount(text.path))
        assertEquals(listOf("jpod"), WordAudio.sourcesOf("jpod", "  "))
    }
}
