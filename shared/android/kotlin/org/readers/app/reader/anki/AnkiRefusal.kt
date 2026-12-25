// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.anki

import android.content.Context
import org.readers.app.R
import org.readers.app.reader.NativeLogic

/** What to say about a card that Anki refused (shared/anki/refusals.h). */
object AnkiRefusal {
    /** [said] in words that tell what to change, or as Anki put it. [deck] and [noteType]: the card's own. */
    fun words(context: Context, said: String, deck: String = "", noteType: String = ""): String {
        val advice = NativeLogic.ankiRefusal(said, deck, noteType)
        val name = advice.drop(1)
        return when (advice.firstOrNull()) {
            '1' -> context.getString(R.string.reader_card_no_deck, name)
            '2' -> context.getString(R.string.reader_card_no_note_type, name)
            '3' -> context.getString(R.string.reader_card_first_empty)
            else -> said
        }
    }

    /** The texts that [words] knows, as AnkiConnect puts them: for a client that finds these out itself. */
    fun missingDeck(deck: String) = AnkiException("deck was not found: $deck")
    fun missingNoteType(noteType: String) = AnkiException("model was not found: $noteType")
    fun emptyFirstField() = AnkiException("cannot create note because it is empty")
}
