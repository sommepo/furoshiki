// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.anki

import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import androidx.core.content.ContextCompat
import androidx.core.content.FileProvider
import java.io.File

/**
 * AnkiDroid on this device, through its content provider (the same contract its "AddContentApi"
 * library uses). Needs AnkiDroid's READ_WRITE_DATABASE permission, which the user grants once.
 */
class AnkiDroidClient(private val context: Context) : AnkiClient {
    private class Model(val id: Long, val name: String, val fields: List<String>)

    private val resolver get() = context.contentResolver

    override fun deckNames(): List<String> = decks().keys.toList()

    override fun modelNames(): List<String> = models().map { it.name }

    override fun fieldNames(model: String): List<String> =
        models().firstOrNull { it.name == model }?.fields
            ?: throw AnkiException("AnkiDroid has no note type \"$model\"")

    override fun storeMedia(file: File, preferredName: String): String {
        val uri = FileProvider.getUriForFile(context, fileAuthority(context), file)
        context.grantUriPermission(ANKIDROID_PACKAGE, uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        try {
            val values = ContentValues().apply {
                put("file_uri", uri.toString())
                put("preferred_name", preferredName.substringBeforeLast('.').replace(' ', '_'))
            }
            val stored = guard { resolver.insert(MEDIA_URI, values) }
                ?: throw AnkiException("AnkiDroid did not accept the media file")
            // The provider answers with a file URI whose path is the stored name.
            return File(stored.path ?: preferredName).name
        } finally {
            context.revokeUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
    }

    override fun addNote(
        deck: String,
        model: String,
        fields: Map<String, String>,
        tags: List<String>,
        duplicates: Duplicates
    ): Long {
        val noteType = models().firstOrNull { it.name == model }
            ?: throw AnkiException("AnkiDroid has no note type \"$model\"")
        val deckId = decks()[deck] ?: throw AnkiException("AnkiDroid has no deck \"$deck\"")
        val ordered = noteType.fields.map { fields[it] ?: "" }
        if (ordered.firstOrNull().isNullOrBlank()) {
            throw AnkiException("The first field (${noteType.fields.firstOrNull()}) would be empty")
        }
        // AnkiDroid adds whatever it is given: looking for the note first is up to this side.
        if (duplicates != Duplicates.ALLOW) {
            val scope = if (duplicates == Duplicates.REFUSE_IN_DECK) deck else null
            val existing = try {
                findNotes(scope, noteType.fields[0], ordered[0])
            } catch (_: AnkiException) {
                emptyList() // a search AnkiDroid cannot run is not a reason to refuse the card
            }
            if (existing.isNotEmpty()) {
                throw AnkiException("A note with this ${noteType.fields[0]} already exists")
            }
        }
        val values = ContentValues().apply {
            put("mid", noteType.id)
            put("flds", ordered.joinToString(FIELD_SEPARATOR))
            put("tags", tags.joinToString(" ") { it.trim().replace(' ', '_') })
        }
        // AnkiDroid adds a single note to its note type's own deck (the deck that note type was
        // last used with), whatever deck is asked for: its provider reads a deckId only in a bulk
        // insert, which gives no note id back. Its own AddContentApi moves the new cards
        // afterwards, and so does this. Before 2026-11-22 the deck was sent as a deckId on the
        // address and the cards stayed in the note type's deck (a user's went to "Mining"
        // instead of "Mining deck").
        val created = guard { resolver.insert(NOTES_URI, values) }
            ?: throw AnkiException("AnkiDroid did not create the note")
        unsynced = true
        moveCards(created, deckId, deck)
        afterAdd?.invoke(context)
        return created.lastPathSegment?.toLongOrNull() ?: 0L
    }

    /** Puts every card of the note at [note] into [deckId], and checks that they are there. */
    private fun moveCards(note: Uri, deckId: Long, deck: String) {
        val cards = Uri.withAppendedPath(note, "cards")
        val placed = cardDecks(cards)
        if (placed.isEmpty()) throw AnkiException("AnkiDroid made no cards from this note")
        for ((ord, did) in placed) {
            if (did == deckId) continue
            val values = ContentValues().apply { put(CARD_DECK_ID, deckId) }
            guard { resolver.update(Uri.withAppendedPath(cards, ord), values, null, null) }
        }
        if (cardDecks(cards).any { it.second != deckId }) {
            throw AnkiException("AnkiDroid added the card to another deck and would not move it to \"$deck\"")
        }
    }

    /** Each card of a note: its ordinal and the deck it is in. */
    private fun cardDecks(cards: Uri): List<Pair<String, Long>> {
        val cursor = guard { resolver.query(cards, arrayOf(CARD_ORD, CARD_DECK_ID), null, null, null) }
            ?: throw AnkiException("AnkiDroid did not say where the card went")
        return cursor.use { c ->
            val ord = c.getColumnIndexOrThrow(CARD_ORD)
            val did = c.getColumnIndexOrThrow(CARD_DECK_ID)
            val out = ArrayList<Pair<String, Long>>(c.count)
            while (c.moveToNext()) out.add(c.getString(ord) to c.getLong(did))
            out
        }
    }

    override fun findNotes(deck: String?, field: String, value: String): List<Long> =
        findNotesWhere(AnkiSearch.fieldIs(deck, field, value))

    override fun findNotesWhere(query: String): List<Long> {
        // The provider takes a card browser search where a database would take a selection.
        val cursor = guard { resolver.query(NOTES_URI, arrayOf("_id"), query, null, null) }
            ?: return emptyList()
        return cursor.use { c ->
            val out = ArrayList<Long>(c.count)
            while (c.moveToNext()) out.add(c.getLong(0))
            out
        }
    }

    override fun fieldOf(noteIds: List<Long>, field: String): Map<Long, String> {
        if (noteIds.isEmpty()) return emptyMap()
        // Where the field stands among each note type's fields.
        val position = models().associate { it.id to it.fields.indexOf(field) }
        val cursor = guard {
            resolver.query(NOTES_URI, arrayOf("_id", "mid", "flds"), AnkiSearch.notes(noteIds), null, null)
        } ?: return emptyMap()
        return cursor.use { c ->
            val out = HashMap<Long, String>(c.count)
            while (c.moveToNext()) {
                val at = position[c.getLong(1)] ?: -1
                if (at < 0) continue
                c.getString(2).split(FIELD_SEPARATOR).getOrNull(at)?.let { out[c.getLong(0)] = it }
            }
            out
        }
    }

    override fun updateNote(noteId: Long, fields: Map<String, String>, tags: List<String>) {
        val note = Uri.withAppendedPath(NOTES_URI, noteId.toString())
        val (typeId, had, hadTags) = guard { resolver.query(note, arrayOf("mid", "flds", "tags"), null, null, null) }?.use { c ->
            if (c.moveToFirst()) Triple(c.getLong(0), c.getString(1).orEmpty(), c.getString(2).orEmpty()) else null
        } ?: throw AnkiException("AnkiDroid no longer has this note")
        val names = models().firstOrNull { it.id == typeId }?.fields
            ?: throw AnkiException("AnkiDroid did not say what fields this note has")
        val values = had.split(FIELD_SEPARATOR).toMutableList()
        while (values.size < names.size) values += ""
        for ((name, value) in fields) {
            val at = names.indexOf(name)
            if (at >= 0) values[at] = value
        }
        val allTags = (hadTags.split(' ') + tags.map { it.trim().replace(' ', '_') }).filter { it.isNotBlank() }.distinct()
        val changed = ContentValues().apply {
            put("flds", values.joinToString(FIELD_SEPARATOR))
            put("tags", allTags.joinToString(" "))
        }
        val rows = guard { resolver.update(note, changed, null, null) }
        if (rows <= 0) throw AnkiException("AnkiDroid did not update the note")
        unsynced = true
        afterAdd?.invoke(context)
    }

    override fun showNotes(noteIds: List<Long>) {
        if (noteIds.isEmpty()) return
        // AnkiDroid opens its card browser for this address (the same one AnkiConnect Android
        // uses). The flags keep repeated calls from stacking browsers on top of each other.
        val address = Uri.parse("anki://x-callback-url/browser")
            .buildUpon().appendQueryParameter("search", AnkiSearch.notes(noteIds)).build()
        val intent = Intent(Intent.ACTION_VIEW, address)
            .setPackage(ANKIDROID_PACKAGE)
            .addFlags(
                Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP or
                    Intent.FLAG_ACTIVITY_TASK_ON_HOME
            )
        try {
            context.startActivity(intent)
        } catch (e: Exception) {
            throw AnkiException("This AnkiDroid cannot show a note from another app", e)
        }
    }

    private fun decks(): Map<String, Long> {
        val out = LinkedHashMap<String, Long>()
        val cursor = guard { resolver.query(DECKS_URI, arrayOf("deck_name", "deck_id"), null, null, null) }
            ?: throw AnkiException("AnkiDroid did not answer. Open AnkiDroid once, then try again.")
        cursor.use { c ->
            val name = c.getColumnIndexOrThrow("deck_name")
            val id = c.getColumnIndexOrThrow("deck_id")
            while (c.moveToNext()) out[c.getString(name)] = c.getLong(id)
        }
        return out
    }

    private fun models(): List<Model> {
        val out = ArrayList<Model>()
        val cursor = guard {
            resolver.query(MODELS_URI, arrayOf("_id", "name", "field_names"), null, null, null)
        } ?: throw AnkiException("AnkiDroid did not answer. Open AnkiDroid once, then try again.")
        cursor.use { c ->
            val id = c.getColumnIndexOrThrow("_id")
            val name = c.getColumnIndexOrThrow("name")
            val fields = c.getColumnIndexOrThrow("field_names")
            while (c.moveToNext()) {
                out.add(Model(c.getLong(id), c.getString(name), c.getString(fields).split(FIELD_SEPARATOR)))
            }
        }
        return out
    }

    private inline fun <T> guard(block: () -> T): T = try {
        block()
    } catch (e: SecurityException) {
        throw AnkiException("AnkiDroid has not granted access yet", e)
    } catch (e: IllegalArgumentException) {
        throw AnkiException("AnkiDroid is not installed or too old", e)
    } catch (e: Exception) {
        throw AnkiException("AnkiDroid refused the request: ${e.message}", e)
    }

    companion object {
        const val ANKIDROID_PACKAGE = "com.ichi2.anki"
        const val PERMISSION = "com.ichi2.anki.permission.READ_WRITE_DATABASE"
        private const val AUTHORITY = "com.ichi2.anki.flashcards"
        private const val FIELD_SEPARATOR = "\u001f"
        private const val CARD_ORD = "ord"
        private const val CARD_DECK_ID = "deck_id"
        private val NOTES_URI: Uri = Uri.parse("content://$AUTHORITY/notes")
        private val MODELS_URI: Uri = Uri.parse("content://$AUTHORITY/models")
        private val DECKS_URI: Uri = Uri.parse("content://$AUTHORITY/decks")
        private val MEDIA_URI: Uri = Uri.parse("content://$AUTHORITY/media")

        fun fileAuthority(context: Context) = context.packageName + ".reader.files"

        fun isInstalled(context: Context): Boolean =
            context.packageManager.resolveContentProvider(AUTHORITY, 0) != null

        fun hasPermission(context: Context): Boolean =
            ContextCompat.checkSelfPermission(context, PERMISSION) == PackageManager.PERMISSION_GRANTED

        /**
         * Cards added here since AnkiDroid was last asked to sync. AnkiDroid syncs by itself only
         * when it is opened or closed, so a card made in a game would wait on the device; the
         * user's (2026-11-13) is a sync server of their own, and new cards are to reach it.
         */
        @Volatile
        var unsynced = false
            private set

        /** What an app does after each card added: Furochibi asks for a sync a little later. */
        @Volatile
        var afterAdd: ((Context) -> Unit)? = null

        private val main by lazy { android.os.Handler(android.os.Looper.getMainLooper()) }
        private val syncNow = Runnable { pendingContext?.let { requestSync(it) } }
        @Volatile
        private var pendingContext: Context? = null

        /**
         * Asks AnkiDroid to sync (its DO_SYNC, which it runs in the background without a screen of
         * its own, and spaces out by itself), [delayMs] from now; cards added meanwhile go along.
         */
        fun syncSoon(context: Context, delayMs: Long = 20_000L) {
            pendingContext = context.applicationContext
            main.removeCallbacks(syncNow)
            main.postDelayed(syncNow, delayMs)
        }

        /** Asks AnkiDroid to sync now when cards were added since the last time; false if none were. */
        fun requestSyncIfUnsynced(context: Context): Boolean {
            if (!unsynced) return false
            requestSync(context)
            return true
        }

        private fun requestSync(context: Context) {
            try {
                context.startActivity(
                    Intent("com.ichi2.anki.DO_SYNC").setPackage(ANKIDROID_PACKAGE)
                        .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                )
                unsynced = false
            } catch (_: Exception) {
                // An AnkiDroid without it, or an app in the background that may not start it:
                // the cards stay for AnkiDroid's own sync when it is opened.
            }
        }
    }
}
