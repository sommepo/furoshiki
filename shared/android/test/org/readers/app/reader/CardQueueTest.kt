// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.File
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.readers.app.reader.anki.AnkiConnectClient
import org.readers.app.reader.anki.CardDelivery
import org.readers.app.reader.anki.CardJob
import org.readers.app.reader.anki.CardQueue
import org.readers.app.reader.anki.Duplicates

/** Cards that wait for Anki, against [AnkiConnectStub]. No real Anki is involved. */
class CardQueueTest {
    @get:Rule
    val folder = TemporaryFolder()

    private lateinit var stub: AnkiConnectStub
    private lateinit var queue: CardQueue
    private lateinit var picture: File
    private val arrived = ArrayList<CardDelivery.Delivered>()

    private val templates = mapOf("Expression" to "{expression}", "Sentence" to "{sentence}", "Picture" to "{screenshot}")

    private fun job(word: String = "試験", shot: String = "shot.jpg") = CardJob(
        "Mining", "Lapis", listOf("furoshiki"), Duplicates.REFUSE_IN_DECK, false, "Mining", "Expression", templates,
        mapOf("Expression" to word, "Sentence" to "<b>$word</b>だ。", "Picture" to "<img src=\"$shot\">"),
        picture = shot
    )

    private fun sender(url: String = stub.url) = CardQueue.Sender { job, picture, clip, beforeAdd ->
        CardDelivery.deliver(AnkiConnectClient(url, ""), job, picture, clip, null, { _, _ -> null }, beforeAdd)
    }

    private fun flush(url: String = stub.url) = queue.flush(sender(url)) { _, delivered -> arrived += delivered }

    @Before
    fun setUp() {
        stub = AnkiConnectStub()
        queue = CardQueue(File(folder.root, "queue"))
        picture = folder.newFile("taken.jpg").apply { writeBytes(ByteArray(100) { it.toByte() }) }
    }

    @After
    fun tearDown() = stub.close()

    @Test
    fun aCardIsKeptWithItsPictureAndSentWhenAnkiAnswers() {
        queue.keep(job(), picture, null)
        // The capture folder is emptied meanwhile; the queue has a copy of its own.
        picture.delete()
        val closed = AnkiConnectStub().also { it.close() }.url
        assertFalse(flush(closed))
        assertEquals(1, queue.count())
        assertFalse(queue.jobs().single().job.needsAnswer)

        assertTrue(flush())
        assertEquals(0, queue.count())
        assertEquals(CardDelivery.Kind.ADDED, arrived.single().kind)
        val note = stub.received("addNote").single().getJSONObject("params").getJSONObject("note")
        assertEquals("Mining", note.getString("deckName"))
        assertEquals("<img src=\"shot.jpg\">", note.getJSONObject("fields").getString("Picture"))
        assertEquals(1, stub.received("storeMediaFile").size)
        assertFalse(File(folder.root, "queue").list().orEmpty().any { it.endsWith(".jpg") })
    }

    @Test
    fun aCardReadBackFromItsFileIsTheSame() {
        val whole = job().copy(
            clip = "clip.m4a", wordAudio = "w.mp3", wordExpression = "試験", wordReading = "しけん", sent = true,
            before = listOf(1496198395707L), refused = "no", missing = listOf("clip"), withoutMissing = true, scope = null
        )
        assertEquals(whole, CardJob.fromJson(JSONObject(whole.toJson().toString())))
        assertEquals("試験", whole.title)
    }

    @Test
    fun aCardWhoseFileCannotBeKeptIsNotKept() {
        assertNull(queue.keep(job(), File(folder.root, "none.jpg"), null))
        assertEquals(0, queue.count())
    }

    @Test
    fun aRefusedCardWaitsForAnAnswerAndLetsTheOthersPass() {
        stub.requiredKey = "secret"
        val id = queue.keep(job(), picture, null)!!
        assertTrue(flush())
        assertTrue(queue.jobs().single().job.refused.contains("API key"))
        // Not tried again by itself.
        val asked = stub.requests.size
        stub.requiredKey = null
        assertTrue(flush())
        assertEquals(asked, stub.requests.size)

        queue.keep(job("面", "other.jpg"), picture, null)
        assertTrue(flush())
        assertEquals(1, queue.count())
        assertNull(queue.retry(id, false, sender()) { _, delivered -> arrived += delivered })
        assertEquals(0, queue.count())
        assertEquals(2, arrived.size)
    }

    @Test
    fun aCardWhosePictureIsGoneIsSentWithoutItWhenTheUserSaysSo() {
        val id = queue.keep(job(), picture, null)!!
        File(folder.root, "queue/shot.jpg").delete()
        assertTrue(flush())
        assertEquals(listOf("picture"), queue.jobs().single().job.missing)
        assertTrue(queue.jobs().single().job.needsAnswer)
        assertNull(queue.retry(id, true, sender()) { _, delivered -> arrived += delivered })
        val note = stub.received("addNote").single().getJSONObject("params").getJSONObject("note")
        assertEquals("", note.getJSONObject("fields").getString("Picture"))
        assertEquals(0, queue.count())
    }

    @Test
    fun aCardWhoseAnswerWasLostIsNotAddedTwice() {
        queue.keep(job(), picture, null)
        // The add went out and its answer was lost; Anki has the note by the next try.
        assertFalse(queue.flush({ job, _, _, beforeAdd ->
            beforeAdd(job.copy(before = listOf(5L), sent = true))
            throw org.readers.app.reader.anki.AnkiUnreachableException("closed")
        }) { _, _ -> })
        assertTrue(queue.jobs().single().job.sent)
        stub.find = { query -> if ("note:Lapis" in query) listOf(5L, 9L) else emptyList() }
        assertTrue(flush())
        assertEquals(9L, arrived.single().note)
        assertTrue(stub.received("addNote").isEmpty())
        // Which note it is was worked out, not told: undo leaves it.
        assertTrue(arrived.single().guessed)
        stub.noteFields = mapOf(9L to mapOf("Expression" to "試験"))
        assertEquals(CardDelivery.Taken.CHANGED, takeBack(arrived.single()))
        assertTrue(stub.received("deleteNotes").isEmpty())
    }

    private fun takeBack(added: CardDelivery.Delivered) = CardDelivery.takeBack(AnkiConnectClient(stub.url, ""), added)

    @Test
    fun onlyTheNoteThatWasAddedIsTakenBack() {
        queue.keep(job(), picture, null)
        assertTrue(flush())
        val added = arrived.single()
        // Gone already: nothing is deleted.
        assertEquals(CardDelivery.Taken.REMOVED, takeBack(added))
        assertTrue(stub.received("deleteNotes").isEmpty())

        val sent = added.fields
        assertEquals("試験", sent["Expression"])
        // Any field that is not as it was sent keeps the note: the word, the sentence, a style, a
        // field that was left empty, and one that was emptied.
        for (edit in listOf("Expression" to "受験", "Sentence" to "短い文", "Expression" to "<b>試験</b>", "Notes" to "mine", "Sentence" to "")) {
            stub.noteFields = mapOf(added.note to (sent + edit))
            assertEquals("$edit", CardDelivery.Taken.CHANGED, takeBack(added))
        }
        assertTrue(stub.received("deleteNotes").isEmpty())

        stub.noteFields = mapOf(added.note to (sent + ("Notes" to "")))
        assertEquals(CardDelivery.Taken.REMOVED, takeBack(added))
        assertEquals(added.note, stub.received("deleteNotes").single().getJSONObject("params").getJSONArray("notes").getLong(0))

        // A card without a word goes by the same rule.
        val sentence = added.copy(key = null, fields = mapOf("Expression" to "", "Sentence" to "行こう。"))
        assertEquals(CardDelivery.Taken.CHANGED, takeBack(sentence))
        stub.noteFields = mapOf(added.note to mapOf("Expression" to "", "Sentence" to "行こう。"))
        assertEquals(CardDelivery.Taken.REMOVED, takeBack(sentence))
        assertEquals(CardDelivery.Taken.CHANGED, takeBack(added.copy(kind = CardDelivery.Kind.UPDATED)))
    }

    @Test
    fun aWordAnkiHasByThenAndADiscardedCardLeaveTheQueue() {
        queue.keep(job(), picture, null)
        stub.find = { listOf(7L) }
        assertTrue(flush())
        assertEquals(CardDelivery.Kind.EXISTS, arrived.single().kind)
        assertEquals(0, queue.count())
        val id = queue.keep(job(), picture, null)!!
        assertTrue(queue.discard(id))
        assertEquals(0, queue.count())
        assertFalse(queue.discard(id))
    }
}
