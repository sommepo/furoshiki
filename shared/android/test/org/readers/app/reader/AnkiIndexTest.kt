// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.File
import org.readers.app.reader.anki.AnkiConnectClient
import org.readers.app.reader.anki.AnkiIndex
import org.readers.app.reader.anki.AnkiSearch
import org.readers.app.reader.anki.WordMarkRule
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/**
 * The copy of the deck kept on the device, read through [AnkiConnectStub]: what it answers at
 * once, how it is kept up to date, its file. No real Anki is involved.
 */
class AnkiIndexTest {
    @get:Rule
    val folder = TemporaryFolder()

    private lateinit var stub: AnkiConnectStub

    /** The notes of the pretend collection: id to deck and word. */
    private val notes = LinkedHashMap<Long, Pair<String, String>>()
    private val edited = HashSet<Long>()

    private val source get() = AnkiIndex.Source("ankiconnect\u001f" + stub.url, DECK, FIELD)

    @Before
    fun setUp() {
        stub = AnkiConnectStub()
        stub.find = { query -> find(query) }
    }

    @After
    fun tearDown() = stub.close()

    private fun set(id: Long, deck: String, word: String) {
        notes[id] = deck to word
        stub.noteFields = notes.mapValues { mapOf(FIELD to it.value.second) }
    }

    /** The searches AnkiSearch makes: `"deck:D" "Word:value"`, `"deck:D" "Word:_*"` (edited:1). */
    private fun find(query: String): List<Long> {
        val deck = Regex("^\"deck:([^\"]*)\"").find(query)?.groupValues?.get(1)
        val value = Regex("\"$FIELD:((?:\\\\.|[^\"\\\\])*)\"").find(query)!!.groupValues[1]
        val any = value == "_*"
        val plain = value.replace("\\", "")
        val among = Regex("nid:([0-9,]+)").find(query)?.groupValues?.get(1)?.split(',')?.map { it.toLong() }
        return notes.filter { (id, note) ->
            (among == null || id in among) &&
            (deck == null || note.first == deck) &&
                (!query.contains("edited:1") || id in edited) &&
                (if (any) note.second.isNotEmpty() else note.second == plain)
        }.keys.toList()
    }

    @Test
    fun readsTheDeckOnceInPagesAndAnswersAtOnce() {
        for (i in 1L..450L) set(i, DECK, "word$i")
        set(1000, DECK, "<b>死ぬほど</b>&nbsp;")
        set(1001, "Other", "食べる")
        set(1002, DECK, "")
        val index = AnkiIndex()
        assertEquals(AnkiIndex.Answer.NOT_READY, index.find(source, "死ぬほど").answer)
        assertEquals(AnkiIndex.Due.FILL, index.whatIsDue(source, 1000))

        index.fill(AnkiConnectClient(stub.url, ""), source, 1000)
        assertEquals(451, index.size)
        assertEquals(1, stub.received("findNotes").size)
        assertEquals("451 notes, 200 at a time", 3, stub.received("notesInfo").size)

        assertEquals(AnkiIndex.Found(AnkiIndex.Answer.PRESENT, listOf(1000L)), index.find(source, "死ぬほど"))
        assertEquals(AnkiIndex.Answer.PRESENT, index.find(source, "WORD7").answer)
        assertEquals(AnkiIndex.Answer.ABSENT, index.find(source, "食べる").answer)
        assertEquals(AnkiIndex.Answer.NOT_READY, index.find(source.copy(scope = null), "食べる").answer)

        assertEquals(AnkiIndex.Due.NOTHING, index.whatIsDue(source, 2000))
        assertEquals(AnkiIndex.Due.REFRESH, index.whatIsDue(source, 1000 + AnkiIndex.REFRESH_AFTER_MS))
        assertEquals(AnkiIndex.Due.FILL, index.whatIsDue(source, 1000 + AnkiIndex.REFILL_AFTER_MS))
    }

    @Test
    fun asksForFewerNotesWhenAnAnswerIsTooLarge() {
        for (i in 1L..450L) set(i, DECK, "word$i")
        stub.largestPage = 60
        val index = AnkiIndex()
        index.fill(AnkiConnectClient(stub.url, ""), source, 1000)
        assertEquals(450, index.size)
        assertEquals("200 and 100 are too many, then nine of 50", 11, stub.received("notesInfo").size)
    }

    /** Each reading breaks off after a page. The deck is read all the same, each note once. */
    @Test
    fun goesOnWithAReadingThatBrokeOff() {
        for (i in 1L..450L) set(i, DECK, "word$i")
        val index = AnkiIndex()
        val client = AnkiConnectClient(stub.url, "")
        stub.pagesLeft = 1
        assertTrue(runCatching { index.fill(client, source, 1000) }.isFailure)
        assertEquals("the newest are read first", AnkiIndex.Found(AnkiIndex.Answer.PRESENT, listOf(450L)), index.find(source, "word450"))
        assertEquals("not read yet", AnkiIndex.Answer.NOT_READY, index.find(source, "word1").answer)
        assertEquals(AnkiIndex.Answer.NOT_READY, index.find(source.copy(scope = null), "word450").answer)
        assertEquals(AnkiIndex.Due.FILL, index.whatIsDue(source, 1000))

        notes.remove(450)
        index.add(source, "鳥", 451)
        assertEquals(listOf(451L), index.find(source, "鳥").notes)
        set(451, DECK, "鳥")
        stub.pagesLeft = Int.MAX_VALUE
        val before = stub.received("notesInfo").size
        index.fill(client, source, 5000)
        assertEquals("250 left, 100 at a time after the failure", before + 3, stub.received("notesInfo").size)
        assertEquals(450, index.size)
        assertEquals("deleted meanwhile", AnkiIndex.Answer.ABSENT, index.find(source, "word450").answer)
        assertEquals(AnkiIndex.Answer.PRESENT, index.find(source, "word1").answer)
        // What changed since the reading began is still to be read.
        assertEquals(AnkiIndex.Due.REFRESH, index.whatIsDue(source, 1000 + AnkiIndex.REFRESH_AFTER_MS))
    }

    /** Anki's search does not find a word written with markup; the note is there all the same. */
    @Test
    fun aWordWithMarkupIsNotForgottenWhenAnkiIsAsked() {
        set(1, DECK, "<b>猫</b>")
        set(2, DECK, "犬")
        val index = AnkiIndex()
        val client = AnkiConnectClient(stub.url, "")
        index.fill(client, source, 0)
        assertEquals(emptyList<Long>(), client.findNotes(DECK, FIELD, "猫"))
        assertEquals(listOf(listOf(1L), listOf(2L), emptyList()), index.ask(client, source, listOf("猫", "犬", "鳥")))
        assertEquals(AnkiIndex.Answer.PRESENT, index.find(source, "猫").answer)

        // One that was deleted, moved to another deck or given another word is gone.
        set(1, "Other", "<b>猫</b>")
        assertEquals(listOf(emptyList<Long>()), index.ask(client, source, listOf("猫")))
        assertEquals(AnkiIndex.Answer.ABSENT, index.find(source, "猫").answer)
        index.add(source, "犬", 2)
        set(2, DECK, "<b>狼</b>")
        assertEquals(listOf(emptyList<Long>()), index.ask(client, source, listOf("犬")))
        assertEquals(AnkiIndex.Answer.ABSENT, index.find(source, "犬").answer)
    }

    @Test
    fun readsWhatChangedAndKeepsWhatAnkiSays() {
        set(1, DECK, "猫")
        set(2, DECK, "犬")
        val index = AnkiIndex()
        val client = AnkiConnectClient(stub.url, "")
        index.fill(client, source, 0)

        set(3, DECK, "鳥")
        edited += 3
        set(2, DECK, "狼")
        edited += 2
        val before = stub.received("notesInfo").size
        index.refresh(client, source, AnkiIndex.REFRESH_AFTER_MS)
        assertEquals(AnkiIndex.Answer.PRESENT, index.find(source, "鳥").answer)
        assertEquals(listOf(2L), index.find(source, "狼").notes)
        assertEquals(AnkiIndex.Answer.ABSENT, index.find(source, "犬").answer)
        assertEquals(before + 1, stub.received("notesInfo").size)

        // A deleted note is not seen by a refresh; Anki's answer about the word takes it out.
        notes.remove(1)
        assertEquals(AnkiIndex.Answer.PRESENT, index.find(source, "猫").answer)
        index.learn(source, "猫", emptyList())
        assertEquals(AnkiIndex.Answer.ABSENT, index.find(source, "猫").answer)

        index.add(source, "魚", 77)
        index.add(source, "魚", 78)
        index.remove(78)
        assertEquals("the older note of the word stays", listOf(77L), index.find(source, "魚").notes)
        index.learn(source, "虫", listOf(88L, 89L))
        assertEquals(listOf(88L, 89L), index.find(source, "虫").notes)
    }

    @Test
    fun keptInAFileAndStoppedPartWay() {
        set(1, DECK, "猫")
        val file = File(folder.root, "reader/anki_index.json")
        val first = AnkiIndex()
        assertFalse("nothing read yet: nothing to keep", first.save(file))
        first.fill(AnkiConnectClient(stub.url, ""), source, 5000)
        assertTrue(first.save(file))

        val again = AnkiIndex()
        assertTrue(again.load(file))
        assertEquals(listOf(1L), again.find(source, "猫").notes)
        assertEquals(AnkiIndex.Due.NOTHING, again.whatIsDue(source, 5001))
        assertFalse(again.load(File(folder.root, "missing.json")))

        set(2, DECK, "犬")
        again.fill(AnkiConnectClient(stub.url, ""), source, 9000) { true }
        assertEquals(AnkiIndex.Answer.ABSENT, again.find(source, "犬").answer)
        assertEquals(AnkiIndex.Answer.PRESENT, again.find(source, "猫").answer)
    }

    @Test
    fun asksForSeveralWordsInOneRequest() {
        set(1, DECK, "死ぬほど")
        set(2, DECK, "死ぬ")
        set(3, "Other", "死")
        val client = AnkiConnectClient(stub.url, "")
        assertEquals(
            listOf(listOf(1L), emptyList(), listOf(2L)),
            client.findNotesEach(DECK, FIELD, listOf("死ぬほど", "死", "死ぬ"))
        )
        assertEquals(1, stub.received("multi").size)
        assertEquals(emptyList<List<Long>>(), client.findNotesEach(DECK, FIELD, emptyList()))
        assertEquals("\"deck:Mining\" \"My\\:Word:_*\"", AnkiSearch.hasField(DECK, "My:Word"))
    }

    /**
     * The word marks: how well each note is known, asked of Anki with its own search syntax (two
     * searches, ids only), the best note of a word counting, kept in the file, asked again when due.
     */
    @Test
    fun asksWhichNotesHaveEnoughReviewsForLookupMode() {
        set(1, DECK, "住宅")
        set(2, DECK, "行く")
        set(3, DECK, "行く")
        val asked = ArrayList<String>()
        stub.find = { query ->
            if (query.contains("prop:reps>=")) {
                asked.add(query)
                if (query.endsWith("prop:reps>=5")) listOf(3L) else listOf(2L, 3L)
            } else find(query)
        }
        val client = AnkiConnectClient(stub.url, "")
        val index = AnkiIndex()
        index.fill(client, source, 1000)
        // Nothing is said before Anki is asked, or with the threshold off.
        assertEquals(null, index.reviewed(source, 5, listOf(1L)))
        assertTrue(index.reviewIsDue(source, 5, 1000))
        assertFalse(index.reviewIsDue(source, 0, 1000))

        index.review(client, source, 5, 1000)
        assertEquals(listOf("\"deck:Mining\" \"Word:_*\" prop:reps>=5"), asked)
        assertEquals(false, index.reviewed(source, 5, listOf(1L)))
        // A word is as reviewed as its best note.
        assertEquals(true, index.reviewed(source, 5, listOf(2L, 3L)))
        assertEquals(false, index.reviewed(source, 5, listOf(2L)))
        // Another threshold is asked again; the same one only after a while.
        assertEquals(null, index.reviewed(source, 1, listOf(2L)))
        assertTrue(index.reviewIsDue(source, 1, 1000))
        assertFalse(index.reviewIsDue(source, 5, 2000))
        assertTrue(index.reviewIsDue(source, 5, 1000 + AnkiIndex.REFRESH_AFTER_MS))
        index.review(client, source, 1, 2000)
        assertEquals(true, index.reviewed(source, 1, listOf(2L)))
    }

    @Test
    fun gradesTheNotesWithAnkisOwnSearches() {
        set(1, DECK, "猫")
        set(2, DECK, "犬")
        set(3, DECK, "鳥")
        set(4, DECK, "犬")
        val grading = WordMarkRule.gradingOf(WordMarkRule())
        val asked = ArrayList<String>()
        stub.find = { query ->
            when {
                query.endsWith("(${grading.known})") -> { asked.add(query); listOf(1L) }
                query.endsWith("(${grading.learnt})") -> { asked.add(query); listOf(1L, 2L) }
                else -> find(query)
            }
        }
        val client = AnkiConnectClient(stub.url, "")
        val index = AnkiIndex()
        index.fill(client, source, 1000)
        // Before Anki was asked how well they are known, a word it has is not told; one it has not is.
        assertEquals(AnkiIndex.Level.NOT_READY, index.levelOf(source, grading, "猫"))
        assertEquals(AnkiIndex.Level.ABSENT, index.levelOf(source, grading, "馬"))
        assertTrue(index.gradingIsDue(source, grading, 1000))
        assertEquals(null, index.counts())

        index.grade(client, source, grading, 1000)
        assertEquals(listOf(
            "\"deck:Mining\" \"Word:_*\" (-is:new prop:r>=0.75 prop:ivl>=21)",
            "\"deck:Mining\" \"Word:_*\" (-is:new)"), asked)
        assertEquals(AnkiIndex.Level.KNOWN, index.levelOf(source, grading, "猫"))
        // 犬 has a weak note (2) and a new one (4): the better counts.
        assertEquals(AnkiIndex.Level.WEAK, index.levelOf(source, grading, "犬"))
        assertEquals(AnkiIndex.Level.NEW, index.levelOf(source, grading, "鳥"))
        assertEquals(AnkiIndex.Level.ABSENT, index.levelOf(source, grading, "馬"))
        assertEquals(listOf(1, 1, 2), index.counts()!!.toList())
        // Another rule is not answered from this one's searches.
        val other = WordMarkRule.gradingOf(WordMarkRule(minRetrievability = 90))
        assertEquals(AnkiIndex.Level.NOT_READY, index.levelOf(source, other, "猫"))
        assertTrue(index.gradingIsDue(source, other, 1000))
        // R falls day by day: asked again after a while, or at once when told.
        assertFalse(index.gradingIsDue(source, grading, 1000 + AnkiIndex.REFRESH_AFTER_MS - 1))
        assertTrue(index.gradingIsDue(source, grading, 1000 + AnkiIndex.REFRESH_AFTER_MS))
        index.regradeSoon()
        assertTrue(index.gradingIsDue(source, grading, 1001))
        // A card just made is a new word.
        index.add(source, "馬", 5)
        assertEquals(AnkiIndex.Level.NEW, index.levelOf(source, grading, "馬"))

        val file = File(folder.root, "index.json")
        assertTrue(index.save(file))
        val again = AnkiIndex()
        assertTrue(again.load(file))
        assertEquals(AnkiIndex.Level.KNOWN, again.levelOf(source, grading, "猫"))
        assertEquals(AnkiIndex.Level.WEAK, again.levelOf(source, grading, "犬"))
        assertEquals(AnkiIndex.Level.NEW, again.levelOf(source, grading, "鳥"))
    }

    @Test
    fun theRuleAsAnkiSearches() {
        assertEquals(AnkiIndex.Grading("-is:new prop:r>=0.75 prop:ivl>=21", "-is:new"), WordMarkRule.gradingOf(WordMarkRule()))
        assertEquals(AnkiIndex.Grading("-is:new prop:r>=0.90 prop:reps>=5 prop:lapses<=2", "-is:new"),
            WordMarkRule.gradingOf(WordMarkRule(minRetrievability = 90, minInterval = 0, minReviews = 5, maxLapses = 2)))
        // Nothing asked: every card reviewed is known.
        assertEquals(AnkiIndex.Grading("-is:new", "-is:new"), WordMarkRule.gradingOf(WordMarkRule(0, 0, 0, -1)))
        // A search of one's own takes the limits' place.
        assertEquals(AnkiIndex.Grading("-is:new (prop:s>=30 OR tag:known)", "-is:new"),
            WordMarkRule.gradingOf(WordMarkRule(search = " prop:s>=30 OR tag:known ")))
        // Never reviewed counts as weak: every note is learnt at least.
        assertEquals(null, WordMarkRule.gradingOf(WordMarkRule(unreviewed = WordMarkRule.UNREVIEWED_WEAK)).learnt)
        assertEquals("(-is:new prop:r>=0.75 prop:ivl>=21) OR is:suspended",
            WordMarkRule.gradingOf(WordMarkRule(suspended = WordMarkRule.SUSPENDED_KNOWN)).known)
        assertEquals(AnkiIndex.Grading("-is:new -is:suspended prop:r>=0.75 prop:ivl>=21", "-is:new -is:suspended"),
            WordMarkRule.gradingOf(WordMarkRule(suspended = WordMarkRule.SUSPENDED_NEW)))
        assertEquals("-is:suspended",
            WordMarkRule.gradingOf(WordMarkRule(unreviewed = WordMarkRule.UNREVIEWED_WEAK, suspended = WordMarkRule.SUSPENDED_NEW)).learnt)
    }

    private companion object {
        const val DECK = "Mining"
        const val FIELD = "Word"
    }
}
