// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.anki

import java.io.File

/** Error communicating with Anki; the message is suitable for display in UI error dialogs. */
open class AnkiException(message: String, cause: Throwable? = null) : Exception(message, cause)

/**
 * No usable answer came: Anki is closed, the address is wrong or the reply was cut short. Any other
 * [AnkiException] of a client is Anki's own refusal.
 */
class AnkiUnreachableException(message: String, cause: Throwable? = null) : AnkiException(message, cause)

/** AnkiConnect wants an API key and was given none or another one. */
class AnkiKeyException : AnkiException("AnkiConnect refused the API key")

/** Anki's answer was longer than what is read at once: ask for less. */
class AnkiReplyTooLargeException : AnkiException("AnkiConnect's answer was too large to read")

/** What Anki itself is asked to do about a note whose first field it already has. */
enum class Duplicates { ALLOW, REFUSE_IN_DECK, REFUSE_ANYWHERE }

/** One card type of a note type: its name and its two sides' templates. */
data class CardType(val name: String, val front: String, val back: String)

/** A note type's card types, and the CSS they share. */
data class CardTypes(val types: List<CardType>, val css: String)

/**
 * The few Anki operations card creation needs, over either AnkiDroid on this device or
 * AnkiConnect (Anki on a computer, or AnkiConnect Android). All calls block and may throw
 * [AnkiException]: use a worker thread.
 */
interface AnkiClient {
    fun deckNames(): List<String>

    /** Makes the deck [name] (and those above it); one that is there already is no error. */
    fun createDeck(name: String)

    fun modelNames(): List<String>

    fun fieldNames(model: String): List<String>

    /** The note type's card types with their templates, and its CSS. Changes nothing in Anki. */
    fun cardTypes(model: String): CardTypes

    /**
     * Copies [file] into the collection's media. Returns the name it was stored under, which
     * may differ from [preferredName].
     */
    fun storeMedia(file: File, preferredName: String): String

    /**
     * Adds a note and returns its id. [fields] is keyed by field name. Not every Anki looks for
     * duplicates when asked to ([duplicates]): callers that must not add one use [findNotes].
     */
    fun addNote(
        deck: String,
        model: String,
        fields: Map<String, String>,
        tags: List<String>,
        duplicates: Duplicates
    ): Long

    /**
     * Ids of the notes whose [field] holds exactly [value]: those with a card in [deck] or one
     * of its subdecks, or in the whole collection when [deck] is null.
     */
    fun findNotes(deck: String?, field: String, value: String): List<Long>

    /** The same for several values: one list of ids per value, in the order of [values]. */
    fun findNotesEach(deck: String?, field: String, values: List<String>): List<List<Long>> =
        values.map { findNotes(deck, field, it) }

    /** Ids of the notes a search in the syntax of Anki's card browser finds. */
    fun findNotesWhere(query: String): List<Long>

    /** What [field] holds in each of [noteIds] that has such a field. */
    fun fieldOf(noteIds: List<Long>, field: String): Map<Long, String>

    /** Every field of the note [noteId] with what it holds; null when the note is gone. */
    fun fieldsOf(noteId: Long): Map<String, String>?

    /**
     * Puts [fields] into the note [noteId], leaving its other fields as they are, and adds
     * [tags] to its own.
     */
    fun updateNote(noteId: Long, fields: Map<String, String>, tags: List<String>) {
        throw AnkiException("This Anki cannot update a note")
    }

    /** Removes the note [noteId] and its cards. One that is already gone is no error. */
    fun deleteNote(noteId: Long) {
        throw AnkiException("This Anki cannot remove a card")
    }

    /** Opens Anki's card browser on [noteIds]. */
    fun showNotes(noteIds: List<Long>)
}

/** Search strings in the syntax of Anki's card browser. */
object AnkiSearch {
    /** Notes that have something in [field], within [deck] and its subdecks unless null. */
    fun hasField(deck: String?, field: String): String = buildString {
        if (deck != null) append('"').append("deck:").append(escape(deck)).append("\" ")
        // "_*": one character or more, so a note whose field is empty is not one of them.
        append('"').append(escape(field).replace(":", "\\:")).append(":_*\"")
    }

    /** Notes whose [field] is exactly [value], within [deck] and its subdecks unless null. */
    fun fieldIs(deck: String?, field: String, value: String): String = buildString {
        if (deck != null) append('"').append("deck:").append(escape(deck)).append("\" ")
        // A colon in the field's name would end the name early; one in the value is harmless.
        append('"').append(escape(field).replace(":", "\\:")).append(':').append(escape(value)).append('"')
    }

    fun notes(noteIds: List<Long>): String = "nid:" + noteIds.joinToString(",")

    /** [text] for use inside a quoted term: nothing in it acts as a wildcard or ends the quote. */
    fun escape(text: String): String = buildString(text.length + 8) {
        for (c in text) {
            if (c == '\\' || c == '"' || c == '*' || c == '_') append('\\')
            append(c)
        }
    }
}
