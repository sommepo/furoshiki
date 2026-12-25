// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.anki.AnkiRefusal
import org.robolectric.RobolectricTestRunner

/** What is said about a card that Anki refused. */
@RunWith(RobolectricTestRunner::class)
class AnkiRefusalTest {
    private val context = ApplicationProvider.getApplicationContext<Context>()

    @Test
    fun aRefusalSaysWhatToChange() {
        assertEquals("The deck 日本語 isn't in Anki. Choose another in Anki setup.", AnkiRefusal.words(context, "deck was not found: 日本語"))
        assertEquals("The note type Lapis isn't in Anki. Choose another in Anki setup.", AnkiRefusal.words(context, "model was not found: Lapis"))
        assertEquals(
            "Anki needs text in the note type's first field. Set it in Anki setup.",
            AnkiRefusal.words(context, "cannot create note because it is empty"),
        )
    }

    @Test
    fun theSameIsSaidOfAnAppOnTheDevice() {
        assertEquals("The deck Mining isn't in Anki. Choose another in Anki setup.", AnkiRefusal.words(context, AnkiRefusal.missingDeck("Mining").message!!))
        assertEquals("The note type Basic isn't in Anki. Choose another in Anki setup.", AnkiRefusal.words(context, AnkiRefusal.missingNoteType("Basic").message!!))
        assertEquals("Anki needs text in the note type's first field. Set it in Anki setup.", AnkiRefusal.words(context, AnkiRefusal.emptyFirstField().message!!))
    }

    @Test
    fun anythingElseIsSaidAsItCame() {
        assertEquals("collection is not available", AnkiRefusal.words(context, "collection is not available", "Mining", "Basic"))
    }
}
