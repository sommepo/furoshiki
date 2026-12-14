// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.File
import java.security.MessageDigest
import org.readers.app.reader.anki.CardBuilder
import org.readers.app.reader.mining.WordAudio
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The word's own sound on a card: where it is asked for, what counts as a recording, and the
 * marker and fields it goes into. Nothing here reaches the network: the fetcher is a stand-in.
 */
class WordAudioTest {
    private val real = WordAudio.fetcher

    @After
    fun tearDown() {
        WordAudio.fetcher = real
    }

    @Test
    fun aWordIsAskedForByItsWritingAndItsReading() {
        assertEquals(
            "https://assets.languagepod101.com/dictionary/japanese/audiomp3.php" +
                "?kanji=%E4%BD%9C%E3%82%8A%E8%A9%B1&kana=%E3%81%A4%E3%81%8F%E3%82%8A%E3%81%B0%E3%81%AA%E3%81%97",
            WordAudio.address("作り話", "つくりばなし")
        )
        // A word in kana alone, and one whose reading is not known, by what there is.
        assertTrue(WordAudio.address("はなし", "はなし").endsWith("audiomp3.php?kana=%E3%81%AF%E3%81%AA%E3%81%97"))
        assertTrue(WordAudio.address("ハナシ", "").endsWith("audiomp3.php?kana=%E3%83%8F%E3%83%8A%E3%82%B7"))
    }

    @Test
    fun theRecordingThatSaysThereIsNoSuchWordIsNotARecordingOfAWord() {
        val recording = ByteArray(3000) { (it % 251).toByte() }
        assertTrue(WordAudio.isRecording(recording))
        assertFalse(WordAudio.isRecording(null))
        assertFalse("too short to be sound", WordAudio.isRecording(ByteArray(40)))
        // The fingerprint is the one the dictionary's own "no such word" recording has; what
        // has it is told here by a fetcher that answers with bytes of that fingerprint.
        assertEquals(64, WordAudio.MISSING.length)
        val target = File.createTempFile("word", ".mp3")
        try {
            var asked = ""
            WordAudio.fetcher = { address -> asked = address; recording }
            assertTrue(WordAudio.fetch("作り話", "つくりばなし", target))
            assertEquals(WordAudio.address("作り話", "つくりばなし"), asked)
            assertTrue(target.readBytes().contentEquals(recording))
            // Nothing to be had, or the server not reached: no recording, and no failure.
            WordAudio.fetcher = { null }
            assertFalse(WordAudio.fetch("作り話", "つくりばなし", target))
            WordAudio.fetcher = { throw java.io.IOException("no network") }
            assertFalse(WordAudio.fetch("作り話", "つくりばなし", target))
            assertFalse("no word, nothing asked", WordAudio.fetch("", "", target))
        } finally {
            target.delete()
        }
        val sha = MessageDigest.getInstance("SHA-256").digest(recording).joinToString("") { "%02x".format(it) }
        assertFalse(sha == WordAudio.MISSING)
    }

    @Test
    fun sourcesAreTriedInOrderAListIsFollowedAndARecordingHadIsKept() {
        assertEquals(listOf("jpod"), WordAudio.sourcesOf(""))
        assertEquals(
            listOf("http://localhost:5050/?term={term}&reading={reading}", "jpod"),
            WordAudio.sourcesOf("# mine\n http://localhost:5050/?term={term}&reading={reading} \n\njpod")
        )
        assertTrue(WordAudio.allowed("https://example.org/a.mp3"))
        assertTrue(WordAudio.allowed("http://192.168.1.20:5050/x"))
        assertTrue(WordAudio.allowed("http://172.20.0.3/x"))
        assertFalse(WordAudio.allowed("http://example.org/a.mp3"))
        assertFalse(WordAudio.allowed("file:///etc/passwd"))
        assertEquals(
            "http://localhost:5050/?term=%E8%A9%B1&reading=%E3%81%AF%E3%81%AA%E3%81%97",
            WordAudio.addressOf("http://localhost:5050/?term={term}&reading={reading}", "話", "はなし")
        )
        assertEquals(null, WordAudio.addressOf("ftp://x/{term}", "話", ""))
        assertEquals("audio/ogg", WordAudio.typeOf("OggS....".toByteArray()))
        assertEquals("audio/mpeg", WordAudio.typeOf("ID3.....".toByteArray()))

        val recording = ByteArray(4096) { 'r'.code.toByte() }
        val asked = ArrayList<String>()
        WordAudio.fetcher = { address ->
            asked += address
            when {
                address.startsWith("http://localhost:5050/?term=") ->
                    ("{\"type\":\"audioSourceList\",\"audioSources\":[{\"name\":\"a\",\"url\":\"http://evil.example/x.mp3\"}," +
                        "{\"name\":\"b\",\"url\":\"http://localhost:5050/b.mp3\"}]}").toByteArray()
                address == "http://localhost:5050/b.mp3" -> recording
                else -> null
            }
        }
        val cache = java.nio.file.Files.createTempDirectory("word-audio").toFile()
        try {
            val sources = listOf("https://nothing.example/{term}", "http://localhost:5050/?term={term}&reading={reading}", "jpod")
            assertTrue(recording.contentEquals(WordAudio.recording("話", "はなし", sources, cache)))
            // The first source had nothing, the list's first address may not be asked, the second is.
            assertEquals(3, asked.size)
            assertEquals("http://localhost:5050/b.mp3", asked.last())
            // The second time nothing is asked: the recording is in the folder.
            asked.clear()
            assertTrue(recording.contentEquals(WordAudio.recording("話", "はなし", sources, cache)))
            assertTrue(asked.isEmpty())
            assertEquals(null, WordAudio.recording("無い", "ない", listOf("https://nothing.example/{term}"), cache))
        } finally {
            cache.deleteRecursively()
        }
        // Path spaces use %20 (matching desktop), HTML error pages are rejected, and leading-whitespace JSON is parsed.
        assertEquals("http://localhost:5050/a%20b.mp3", WordAudio.addressOf("http://localhost:5050/{term}.mp3", "a b", ""))
        assertFalse(WordAudio.isRecording(("<!DOCTYPE html><html><body>" + " ".repeat(300) + "</body></html>").toByteArray()))
        val spacedJson = ("\n  {\"type\":\"audioSourceList\",\"audioSources\":[{\"url\":\"http://localhost:5050/b.mp3\"}]}" +
            " ".repeat(260)).toByteArray()
        WordAudio.fetcher = { addr -> if (addr == "http://localhost:5050/b.mp3") recording else spacedJson }
        assertTrue(recording.contentEquals(WordAudio.recording("別", "べつ", listOf("http://localhost:5050/?term={term}"), null)))
    }

    @Test
    fun aRecordingKeptFromOneSourceIsNotTakenForAnother() {
        val online = ByteArray(4096) { 'o'.code.toByte() }
        val other = ByteArray(4096) { 'p'.code.toByte() }
        val asked = ArrayList<String>()
        WordAudio.fetcher = { address ->
            asked += address
            if (address.startsWith("https://other.example/")) other else online
        }
        val cache = java.nio.file.Files.createTempDirectory("word-audio").toFile()
        try {
            assertTrue(online.contentEquals(WordAudio.recording("雨", "あめ", listOf(WordAudio.JPOD), cache)))
            assertEquals(1, asked.size)
            // Another source is asked itself: what was kept from the first is not its answer.
            assertTrue(other.contentEquals(WordAudio.recording("雨", "あめ", listOf("https://other.example/{term}"), cache)))
            assertEquals(2, asked.size)
            // Each source's own recording comes from the cache the second time.
            asked.clear()
            assertTrue(online.contentEquals(WordAudio.recording("雨", "あめ", listOf(WordAudio.JPOD), cache)))
            assertTrue(other.contentEquals(WordAudio.recording("雨", "あめ", listOf("https://other.example/{term}"), cache)))
            assertTrue(asked.isEmpty())
        } finally {
            cache.deleteRecursively()
        }
    }

    @Test
    fun theSameWordIsKeptUnderTheSameName() {
        val name = WordAudio.fileName("作り話", "つくりばなし")
        assertTrue(name.matches(Regex("reader_word_[0-9a-f]{16}\\.mp3")))
        assertEquals(name, WordAudio.fileName("作り話", "つくりばなし"))
        assertFalse(name == WordAudio.fileName("作り話", "つくりはなし"))
    }

    @Test
    fun aFieldForTheWordsSoundGetsTheMarker() {
        val guessed = CardBuilder.suggestMapping(listOf("Word", "WordAudio", "SentenceAudio", "Audio", "Notes"))
        assertEquals("{word-audio}", guessed["WordAudio"])
        assertEquals("{word-audio}", guessed["Audio"])
        assertEquals("{audio}", guessed["SentenceAudio"])
        assertEquals("", guessed["Notes"])
        assertTrue(CardBuilder.needsWordAudio(guessed.values))
        assertFalse(CardBuilder.needsWordAudio(listOf("{audio}", "{expression}")))
        assertTrue(CardBuilder.MARKERS.any { it.first == "word-audio" })
    }

    @Test
    fun anOlderMappingGetsTheMarkerWhereItLeftTheWordsSoundEmpty() {
        val older = mapOf("Word" to "{expression}", "WordAudio" to "", "SentenceAudio" to "{audio}", "Hint" to "")
        val offered = CardBuilder.offerWordAudio(older)
        assertEquals("{word-audio}", offered["WordAudio"])
        assertEquals("", offered["Hint"])
        assertEquals("{audio}", offered["SentenceAudio"])
        // What somebody put there stays.
        assertEquals("mine", CardBuilder.offerWordAudio(mapOf("WordAudio" to "mine"))["WordAudio"])
    }
}
