// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** The deck and tags of a game that is not playing, known by the ID its backlog has. */
@RunWith(RobolectricTestRunner::class)
class AnkiPlaceTest {
    private val context: Context get() = ApplicationProvider.getApplicationContext()

    @Test
    fun aPcGamesOwnDeckIsFound() {
        val play = Places.playSettings(context)
        play.set(PlaySetting.ANKI_DECK, "PSP", "psp")
        play.set(PlaySetting.ANKI_DECK, "Engine", "system4")
        assertEquals("PSP", Places.ankiPlaceOf(context, "ULJM05887").deck)
        assertEquals("", Places.ankiPlaceOf(context, "RANCE6").deck)

        // Listed for its engine, whose cards have a deck.
        Places.gamesFile(context, "system4").writeText("""[{"id":"Rance6","title":"Rance VI"}]""")
        assertEquals("Engine", Places.ankiPlaceOf(context, "RANCE6").deck)
        assertEquals("system4", Places.ankiPlaceOf(context, "RANCE6").console)

        // Settings of its own, in a library that no longer lists it.
        play.set(PlaySetting.ANKI_DECK, "Tsubasa", "lucifen", "ore_tuba")
        play.set(PlaySetting.ANKI_TAGS, "vn", "lucifen", "ore_tuba")
        val place = Places.ankiPlaceOf(context, "ORE_TUBA")
        assertEquals("Tsubasa" to "vn", place.deck to place.tags)
    }
}
