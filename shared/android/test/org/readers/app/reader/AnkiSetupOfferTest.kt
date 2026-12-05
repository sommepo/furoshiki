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
 * A card that cannot be made because Anki is not set up (a new user who skipped the step): the
 * game said "tap Connect" where there is no such button. Now the message says where to go, and
 * a game's screen shows it with a button that opens Anki setup.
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
        // Nothing set: cards go to AnkiDroid, which this device does not have.
        val missing = outcomeOfACard() as Miner.Outcome.Failed
        assertEquals("AnkiDroid is not installed. Install it, then open Anki setup and tap Connection.", missing.message)
        assertTrue(missing.setup)

        // Anki on a computer with no address yet.
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, "").apply()
        val noUrl = outcomeOfACard() as Miner.Outcome.Failed
        assertEquals("AnkiConnect address is missing. Open Anki setup, enter the address, and tap Connection.", noUrl.message)
        assertTrue(noUrl.setup)

        // Anki on a computer with an address and nothing chosen yet.
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, "http://127.0.0.1:9").apply()
        val unset = outcomeOfACard() as Miner.Outcome.Failed
        assertEquals("Anki is not set up yet. Open Anki setup and choose a deck, a note type and its fields.", unset.message)
        assertTrue(unset.setup)

        // Cards switched off is the user's own choice: said, with nothing to set up.
        PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_NONE).apply()
        val off = outcomeOfACard() as Miner.Outcome.Failed
        assertEquals("Anki is off", off.message)
        assertFalse(off.setup)
    }

    @Test
    fun theMessageGoesToTheScreenThatCanOpenAnkiSetupElseItIsAToast() {
        val failed = Miner.Outcome.Failed("AnkiDroid is not connected yet. Open Anki setup and tap Connect.", setup = true)
        var offered: String? = null
        LookupLayer.report(context, failed) { message -> offered = message; true }
        assertEquals(failed.message, offered)
        assertNull("no toast beside the box", ShadowToast.getTextOfLatestToast())

        // A screen that cannot show it, and a failure that is not about the setup: a toast as before.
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
