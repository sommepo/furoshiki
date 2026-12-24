// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.app.Activity
import android.content.Context
import androidx.appcompat.app.AlertDialog
import androidx.preference.PreferenceManager
import androidx.test.core.app.ApplicationProvider
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.anki.CardBuilder
import org.readers.app.reader.mining.Miner
import org.readers.app.reader.model.TextLine
import org.readers.app.reader.stats.LineAccounting
import org.readers.app.reader.ui.AnkiSetupActivity
import org.readers.app.reader.ui.LookupLayer
import org.readers.app.reader.ui.ReaderHost
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import org.robolectric.shadows.ShadowDialog
import org.robolectric.shadows.ShadowToast

/**
 * Verifies error messages and setup prompts when card creation fails because Anki is not
 * configured. In-game failures direct to Anki setup and offer a dialog action to open it.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(qualifiers = "w768dp-h432dp-400dpi")
class AnkiSetupOfferTest {
    private val context: Context get() = ApplicationProvider.getApplicationContext()

    private val line = TextLine(
        sequence = 1, frame = 1, audioPosition = -1, channel = "dialogue", speaker = "",
        text = "道を見張れ", ruby = emptyList(), sourceId = "a", meta = emptyMap(), timestamp = 1
    )
    private val presented = PresentedLine(line, LineAccounting(5, false, true, 1), 1)

    @Before
    fun setUp() {
        TestSupport.installApplication()
        TestSupport.resetStores()
        ShadowToast.reset()
    }

    @After
    fun tearDown() = TestSupport.resetStores()

    private fun outcomeOfACard(): Miner.Outcome {
        var said: Miner.Outcome? = null
        Miner(context).mine(presented, null, null) { said = it }
        TestSupport.await("the card's answer") { said != null }
        return said!!
    }

    @Test
    fun aNewUsersCardSaysToOpenAnkiSetup() {
        // Default transport is AnkiDroid, which is not installed in the test environment.
        val missing = outcomeOfACard() as Miner.Outcome.Failed
        assertEquals("AnkiDroid is not installed. Install it, then open Anki setup and tap Connection.", missing.message)
        assertTrue(missing.setup)

        // AnkiConnect selected with no server URL configured.
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, "").apply()
        val noUrl = outcomeOfACard() as Miner.Outcome.Failed
        assertEquals("AnkiConnect address is missing. Open Anki setup, enter the address, and tap Connection.", noUrl.message)
        assertTrue(noUrl.setup)

        // AnkiConnect configured with a URL, but no deck, note type, or field mapping set.
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, "http://127.0.0.1:9").apply()
        val unset = outcomeOfACard() as Miner.Outcome.Failed
        assertEquals("Anki is not set up yet. Open Anki setup and choose a deck, a note type and its fields.", unset.message)
        assertTrue(unset.setup)

        // Anki explicitly disabled: report status without offering the setup prompt.
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_NONE).apply()
        val off = outcomeOfACard() as Miner.Outcome.Failed
        assertEquals("Anki is off", off.message)
        assertFalse(off.setup)
    }

    @Test
    fun aCardMadeWhileAnkiIsAwayIsKeptAndCanBeTakenBack() {
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, "http://127.0.0.1:9")
            .putString(ReaderSettings.KEY_ANKI_DECK, "Mining")
            .putString(ReaderSettings.KEY_ANKI_MODEL, "Lapis")
            .putString(ReaderSettings.KEY_ANKI_FIELDS, """{"Sentence":"{sentence}"}""").commit()
        assertEquals(Miner.Outcome.Queued, outcomeOfACard())
        val queue = Miner.queue(context)
        assertEquals(1, queue.count())
        assertFalse(queue.jobs().single().job.needsAnswer)
        assertTrue(Miner.canUndo)
        var undone: Boolean? = null
        Miner(context).undo { taken, _ -> undone = taken }
        TestSupport.await("the card to be taken back") { undone != null }
        assertEquals(true, undone)
        assertEquals(0, queue.count())
    }

    private fun useAnkiConnect(url: String, key: String = "", fields: String = """{"Expression":"{expression}"}""") {
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, url)
            .putString(ReaderSettings.KEY_ANKICONNECT_KEY, key)
            .putString(ReaderSettings.KEY_ANKI_DECK, "Mining")
            .putString(ReaderSettings.KEY_ANKI_MODEL, "Lapis")
            .putString(ReaderSettings.KEY_ANKI_FIELDS, fields).commit()
        Miner.forget()
    }

    /** A key AnkiConnect refuses while a card waits: nothing is lost, and nothing ends the app. */
    @Test
    fun aRefusedKeyLeavesTheCardsWaiting() {
        useAnkiConnect("http://127.0.0.1:9", fields = """{"Expression":"{sentence}"}""")
        assertEquals(Miner.Outcome.Queued, outcomeOfACard())
        val stub = AnkiConnectStub()
        val before = Thread.getDefaultUncaughtExceptionHandler()
        var thrown: Throwable? = null
        Thread.setDefaultUncaughtExceptionHandler { _, e -> thrown = e }
        try {
            stub.requiredKey = "secret"
            useAnkiConnect(stub.url, "wrong", """{"Expression":"{sentence}"}""")
            Miner(context).sendWaiting()
            TestSupport.await("the refusal") { Miner.refusal != null || thrown != null }
            assertNull(thrown)
            assertEquals("AnkiConnect refused the API key", Miner.refusal)
            val waiting = Miner.queue(context).jobs().single()
            assertFalse(waiting.job.needsAnswer)

            // Sent again by hand, it is not marked as a card that Anki refused.
            var answer: String? = null
            Miner(context).retry(waiting.id, false) { answer = it }
            TestSupport.await("the answer") { answer != null }
            assertEquals("AnkiConnect refused the API key", answer)
            assertFalse(Miner.queue(context).jobs().single().job.needsAnswer)

            // A new card says it and is not kept.
            val failed = outcomeOfACard() as Miner.Outcome.Failed
            assertEquals("AnkiConnect refused the API key. Check it in Anki setup", failed.message)
            assertTrue(failed.setup)
            assertEquals(1, Miner.queue(context).count())

            useAnkiConnect(stub.url, "secret", """{"Expression":"{sentence}"}""")
            Miner(context).sendWaiting()
            TestSupport.await("the card to be sent") { Miner.queue(context).count() == 0 }
            assertNull(Miner.refusal)
            assertEquals(1, stub.received("addNote").count { it.optString("key") == "secret" })
        } finally {
            Thread.setDefaultUncaughtExceptionHandler(before)
            stub.close()
        }
    }

    /** The end of a game waits for a card that is on its way, and not for ever. */
    @Test
    fun theEndOfAGameWaitsForACard() {
        assertTrue(Miner.awaitCards(0))
        val stub = AnkiConnectStub()
        try {
            stub.delayMs = 150
            useAnkiConnect(stub.url, fields = """{"Expression":"{sentence}"}""")
            var said: Miner.Outcome? = null
            Miner(context).mine(presented, null, null) { said = it }
            assertTrue(Miner.isSending)
            assertFalse(Miner.awaitCards(20))
            assertTrue(Miner.awaitCards(5000))
            assertFalse(Miner.isSending)
            assertEquals(1, stub.received("addNote").size)
            TestSupport.await("the card's answer") { said != null }
            assertTrue(said is Miner.Outcome.Added)
        } finally {
            stub.close()
        }
    }

    @Test
    fun aWaitingCardThatIsGoneIsNotSaidToBeRemoved() {
        useAnkiConnect("http://127.0.0.1:9", fields = """{"Expression":"{sentence}"}""")
        assertEquals(Miner.Outcome.Queued, outcomeOfACard())
        val queue = Miner.queue(context)
        assertTrue(queue.discard(queue.jobs().single().id))
        val answers = ArrayList<Pair<Boolean, String?>>()
        Miner(context).undo { undone, failure -> answers += undone to failure }
        TestSupport.await("the answer") { answers.isNotEmpty() }
        assertEquals(false to null, answers.single())
        assertFalse(Miner.canUndo)
    }

    private fun lookedUp(vararg words: String) = words.map { org.readers.app.reader.store.LookedUpWord(it, "", 5) }

    private fun missing(vararg words: String): Pair<List<String>?, String?> {
        var answer: Pair<List<String>?, String?>? = null
        Miner(context).notInAnki(lookedUp(*words)) { absent, problem -> answer = absent?.map { it.expression } to problem }
        TestSupport.await("the words that Anki lacks") { answer != null }
        return answer!!
    }

    /** Words in the deck of a console or a game are in Anki too; those of any other deck are not asked about. */
    @Test
    fun lookupRecordsCompareWithEveryDeckCardsGoTo() {
        assertEquals(null to "Set up Anki first", missing("道"))
        val stub = AnkiConnectStub()
        try {
            stub.requiredKey = "secret"
            stub.find = { query ->
                when {
                    "deck:Mining\"" in query && "*" in query -> listOf(1L)
                    "deck:PSP\"" in query && "面" in query -> listOf(2L)
                    "deck:" !in query || "deck:Core" in query -> listOf(3L)
                    else -> emptyList()
                }
            }
            stub.noteFields = mapOf(1L to mapOf("Expression" to "道"))
            useAnkiConnect(stub.url, "secret")
            Miner.place = Miner.Companion.Place("PSP") // the game playing does not matter
            Miner.gameDecks = { listOf("PSP", "Mining::PS2") }
            assertEquals(listOf("人") to null, missing("道", "面", "人"))
            Miner.gameDecks = null
            assertEquals(listOf("面", "人") to null, missing("道", "面", "人"))

            useAnkiConnect(stub.url, "secret", """{"Expression":"{sentence}"}""")
            assertEquals(null to "Lookup records need the word in the note type's first field", missing("道"))
            useAnkiConnect("http://127.0.0.1:9", "secret")
            Miner.gameDecks = { listOf("PSP") }
            assertEquals(null to "Couldn't check Anki. Open Anki and try again", missing("人"))
        } finally {
            Miner.gameDecks = null
            Miner.place = Miner.Companion.Place()
            stub.close()
        }
    }

    /** A line of another game's backlog is compared with that game's deck. */
    @Test
    fun aBacklogLineIsComparedWithItsOwnGamesDeck() {
        val stub = AnkiConnectStub()
        try {
            useAnkiConnect(stub.url)
            Miner.placeOf = { game -> if (game == "ULJM05887") Miner.Companion.Place("PSP") else Miner.Companion.Place() }
            val word = org.readers.app.reader.dict.LookupResult("道", "みち", "道", emptyList(), emptyList(), emptyList(), emptyList())
            PreferenceManager.getDefaultSharedPreferences(context).edit()
                .putString(ReaderSettings.KEY_ANKI_KEY_FIELD, ReaderSettings.keyFieldValue("Lapis", "Expression")).commit()
            val line = presented.copy(game = "ULJM05887")
            Miner(context).knownNow(line, word, 0..0)
            TestSupport.await("the deck to be read") { stub.received("findNotes").isNotEmpty() }
            val asked = stub.received("findNotes").map { it.getJSONObject("params").getString("query") }
            assertTrue(asked.toString(), asked.all { "deck:PSP\"" in it })
        } finally {
            Miner.placeOf = null
            stub.close()
        }
    }

    @Test
    fun aGamesOwnDeckAndTagsAreTheCards() {
        val stub = AnkiConnectStub()
        try {
            PreferenceManager.getDefaultSharedPreferences(context).edit()
                .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
                .putString(ReaderSettings.KEY_ANKICONNECT_URL, stub.url)
                .putString(ReaderSettings.KEY_ANKI_DECK, "Mining")
                .putString(ReaderSettings.KEY_ANKI_TAGS, "furoshiki ps2")
                .putString(ReaderSettings.KEY_ANKI_MODEL, "Lapis")
                .putString(ReaderSettings.KEY_ANKI_FIELDS, """{"Expression":"{sentence}"}""").commit()
            Miner.place = Miner.Companion.Place("Mining::CLANNAD", "ps2 key")
            assertEquals("Mining::CLANNAD", (outcomeOfACard() as Miner.Outcome.Added).deck)
            val note = stub.received("addNote").single().getJSONObject("params").getJSONObject("note")
            assertEquals("Mining::CLANNAD", note.getString("deckName"))
            assertEquals("""["furoshiki","ps2","key"]""", note.getJSONArray("tags").toString())
            // A word mined in another game, into the deck above this one, is still found.
            val asked = stub.received("findNotes").map { it.getJSONObject("params").getString("query") }
            assertTrue(asked.toString(), asked.isNotEmpty() && asked.all { "deck:Mining\"" in it })

            Miner.place = Miner.Companion.Place()
            assertNull((outcomeOfACard() as Miner.Outcome.Added).deck)
        } finally {
            Miner.place = Miner.Companion.Place()
            stub.close()
        }
        assertEquals("Other", CardBuilder.scopeOf("Other", "Mining"))
        assertEquals("Mining::Fate:stay night", CardBuilder.gameDeck("Mining", " Fate::stay  night"))
    }

    @Test
    fun theMessageGoesToTheScreenThatCanOpenAnkiSetupElseItIsAToast() {
        val failed = Miner.Outcome.Failed("AnkiDroid is not connected yet. Open Anki setup and tap Connect.", setup = true)
        var offered: String? = null
        LookupLayer.report(context, failed) { message -> offered = message; true }
        assertEquals(failed.message, offered)
        assertNull("no toast beside the box", ShadowToast.getTextOfLatestToast())

        // When the host cannot show the setup prompt, or the error is unrelated to setup, show a toast.
        LookupLayer.report(context, failed) { false }
        assertEquals("Couldn't add card: " + failed.message, ShadowToast.getTextOfLatestToast())
        ShadowToast.reset()
        offered = null
        LookupLayer.report(context, Miner.Outcome.Failed("Anki answered HTTP 500")) { message -> offered = message; true }
        assertNull(offered)
        assertEquals("Couldn't add card: Anki answered HTTP 500", ShadowToast.getTextOfLatestToast())
    }

    @Test
    fun aGamesScreenOffersAnkiSetupAndLeavesTheGameAsForAnyOfItsScreens() {
        val game = Robolectric.buildActivity(Activity::class.java).setup().get()
        game.setTheme(android.R.style.Theme_DeviceDefault)
        var left = 0
        val host = ReaderHost(game, { false }, onLeaving = { left++ })
        assertTrue(host.offerAnkiSetup("AnkiDroid is not connected yet. Open Anki setup and tap Connect."))
        TestSupport.idle()
        val box = ShadowDialog.getLatestDialog() as AlertDialog
        assertTrue(box.isShowing)
        assertEquals("Open Anki setup", box.getButton(AlertDialog.BUTTON_POSITIVE).text.toString())
        assertEquals("Not now", box.getButton(AlertDialog.BUTTON_NEGATIVE).text.toString())
        assertEquals(0, left)
        box.getButton(AlertDialog.BUTTON_POSITIVE).performClick()
        TestSupport.idle()
        assertEquals("the game is told before the screen opens, as for Dictionaries", 1, left)
        assertEquals(AnkiSetupActivity::class.java.name, shadowOf(game).nextStartedActivity.component?.className)
    }

    @Test
    fun aMappingWithNoFieldFilledIsNoMapping() {
        // A note type whose field names say nothing to the app: every field starts empty.
        val unknown = CardBuilder.suggestMapping(listOf("Wort", "Satz", "Bild"))
        assertFalse(CardBuilder.hasFilledField(unknown))
        assertFalse(CardBuilder.hasFilledField(mapOf("Wort" to "  ", "Satz" to "")))
        assertFalse(CardBuilder.hasFilledField(emptyMap()))
        assertTrue(CardBuilder.hasFilledField(unknown + ("Wort" to "{expression}")))
        assertTrue(CardBuilder.hasFilledField(CardBuilder.suggestMapping(listOf("Expression", "Sentence"))))
    }
}
