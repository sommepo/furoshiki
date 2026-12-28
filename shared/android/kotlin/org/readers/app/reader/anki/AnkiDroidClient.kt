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
import org.readers.app.reader.ReaderSettings
import java.io.File

/**
 * An Anki app on this device (AnkiDroid, or an app built from it such as kuma3 Anki), through its
 * content provider (matching the AddContentApi contract). Requires the app's
 * READ_WRITE_DATABASE runtime permission.
 */
class AnkiDroidClient(
    private val context: Context,
    val app: AnkiApp = chosenApp(context)
) : AnkiClient {
    private class Model(val id: Long, val name: String, val fields: List<String>)

    private val resolver get() = context.contentResolver
    private val notesUri: Uri = Uri.parse("content://${app.authority}/notes")
    private val modelsUri: Uri = Uri.parse("content://${app.authority}/models")
    private val decksUri: Uri = Uri.parse("content://${app.authority}/decks")
    private val mediaUri: Uri = Uri.parse("content://${app.authority}/media")

    override fun deckNames(): List<String> = decks().keys.toList()

    override fun createDeck(name: String) {
        if (name in decks()) return
        guard { resolver.insert(decksUri, ContentValues().apply { put("deck_name", name) }) }
            ?: throw AnkiException("${app.label} did not make the deck \"$name\"")
    }

    override fun modelNames(): List<String> = models().map { it.name }

    override fun fieldNames(model: String): List<String> =
        models().firstOrNull { it.name == model }?.fields
            ?: throw AnkiRefusal.missingNoteType(model)

    override fun cardTypes(model: String): CardTypes {
        val id = models().firstOrNull { it.name == model }?.id ?: throw AnkiRefusal.missingNoteType(model)
        val noteType = Uri.withAppendedPath(modelsUri, id.toString())
        val css = guard { resolver.query(noteType, arrayOf("css"), null, null, null) }
            ?.use { if (it.moveToFirst()) it.getString(0) else null }.orEmpty()
        val templates = Uri.withAppendedPath(noteType, "templates")
        val cursor = guard {
            resolver.query(templates, arrayOf("card_template_name", "question_format", "answer_format"), null, null, null)
        } ?: throw AnkiException("${app.label} did not give the note type's templates")
        val types = cursor.use { c ->
            buildList { while (c.moveToNext()) add(CardType(c.getString(0).orEmpty(), c.getString(1).orEmpty(), c.getString(2).orEmpty())) }
        }
        return CardTypes(types, css)
    }

    override fun storeMedia(file: File, preferredName: String): String {
        val uri = FileProvider.getUriForFile(context, fileAuthority(context), file)
        context.grantUriPermission(app.packageName, uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        try {
            val values = ContentValues().apply {
                put("file_uri", uri.toString())
                put("preferred_name", preferredName.substringBeforeLast('.').replace(' ', '_'))
            }
            val stored = guard { resolver.insert(mediaUri, values) }
                ?: throw AnkiException("${app.label} did not accept the media file")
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
            ?: throw AnkiRefusal.missingNoteType(model)
        val deckId = decks()[deck] ?: throw AnkiRefusal.missingDeck(deck)
        val ordered = noteType.fields.map { fields[it] ?: "" }
        if (ordered.firstOrNull().isNullOrBlank()) {
            throw AnkiRefusal.emptyFirstField()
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
        // AnkiDroid's single-note insert always places new cards in the note type's last-used deck
        // (deckId is only honoured by bulkInsert, which does not return a note ID). Match
        // AddContentApi by moving the newly created cards to the target deck immediately after insert.
        val created = guard { resolver.insert(notesUri, values) }
            ?: throw AnkiException("Couldn't add the card to ${app.label}. Check your deck, note type, and fields in Anki setup")
        markUnsynced(app)
        moveCards(created, deckId, deck)
        afterAdd?.invoke(context)
        return created.lastPathSegment?.toLongOrNull() ?: 0L
    }

    /** Puts every card of the note at [note] into [deckId], and checks that they are there. */
    private fun moveCards(note: Uri, deckId: Long, deck: String) {
        val cards = Uri.withAppendedPath(note, "cards")
        val placed = cardDecks(cards)
        if (placed.isEmpty()) throw AnkiException("${app.label} made no cards from this note")
        for ((ord, did) in placed) {
            if (did == deckId) continue
            val values = ContentValues().apply { put(CARD_DECK_ID, deckId) }
            guard { resolver.update(Uri.withAppendedPath(cards, ord), values, null, null) }
        }
        if (cardDecks(cards).any { it.second != deckId }) {
            throw AnkiException("${app.label} added the card to another deck and would not move it to \"$deck\"")
        }
    }

    /** Each card of a note: its ordinal and the deck it is in. */
    private fun cardDecks(cards: Uri): List<Pair<String, Long>> {
        val cursor = guard { resolver.query(cards, arrayOf(CARD_ORD, CARD_DECK_ID), null, null, null) }
            ?: throw AnkiException("${app.label} did not say where the card went")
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
        val cursor = guard { resolver.query(notesUri, arrayOf("_id"), query, null, null) }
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
            resolver.query(notesUri, arrayOf("_id", "mid", "flds"), AnkiSearch.notes(noteIds), null, null)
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

    override fun fieldsOf(noteId: Long): Map<String, String>? {
        val (typeId, held) = guard {
            resolver.query(notesUri, arrayOf("mid", "flds"), AnkiSearch.notes(listOf(noteId)), null, null)
        }?.use { c -> if (c.moveToFirst()) c.getLong(0) to c.getString(1).orEmpty() else null } ?: return null
        val names = models().firstOrNull { it.id == typeId }?.fields
            ?: throw AnkiException("${app.label} did not say what fields this note has")
        val values = held.split(FIELD_SEPARATOR)
        return names.withIndex().associate { (at, name) -> name to values.getOrNull(at).orEmpty() }
    }

    override fun updateNote(noteId: Long, fields: Map<String, String>, tags: List<String>) {
        val note = Uri.withAppendedPath(notesUri, noteId.toString())
        val (typeId, had, hadTags) = guard { resolver.query(note, arrayOf("mid", "flds", "tags"), null, null, null) }?.use { c ->
            if (c.moveToFirst()) Triple(c.getLong(0), c.getString(1).orEmpty(), c.getString(2).orEmpty()) else null
        } ?: throw AnkiException("${app.label} no longer has this note")
        val names = models().firstOrNull { it.id == typeId }?.fields
            ?: throw AnkiException("${app.label} did not say what fields this note has")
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
        if (rows <= 0) throw AnkiException("${app.label} did not update the note")
        markUnsynced(app)
        afterAdd?.invoke(context)
    }

    override fun deleteNote(noteId: Long) {
        guard { resolver.delete(Uri.withAppendedPath(notesUri, noteId.toString()), null, null) }
        markUnsynced(app)
        afterAdd?.invoke(context)
    }

    override fun showNotes(noteIds: List<Long>) {
        if (noteIds.isEmpty()) return
        // AnkiDroid opens its card browser for this address (the same one AnkiConnect Android
        // uses). The flags keep repeated calls from stacking browsers on top of each other.
        val address = Uri.parse("anki://x-callback-url/browser")
            .buildUpon().appendQueryParameter("search", AnkiSearch.notes(noteIds)).build()
        val intent = Intent(Intent.ACTION_VIEW, address)
            .setPackage(app.packageName)
            .addFlags(
                Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP or
                    Intent.FLAG_ACTIVITY_TASK_ON_HOME
            )
        try {
            context.startActivity(intent)
        } catch (e: Exception) {
            throw AnkiException("This ${app.label} cannot show a note from another app", e)
        }
    }

    private fun decks(): Map<String, Long> {
        val out = LinkedHashMap<String, Long>()
        val cursor = guard { resolver.query(decksUri, arrayOf("deck_name", "deck_id"), null, null, null) }
            ?: throw AnkiException("${app.label} did not answer. Open ${app.label} once, then try again.")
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
            resolver.query(modelsUri, arrayOf("_id", "name", "field_names"), null, null, null)
        } ?: throw AnkiException("${app.label} did not answer. Open ${app.label} once, then try again.")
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
        throw AnkiException("${app.label} has not granted access yet", e)
    } catch (e: IllegalArgumentException) {
        throw AnkiException("${app.label} is not installed or too old", e)
    } catch (e: Exception) {
        throw AnkiException("${app.label} refused the request: ${e.message}", e)
    }

    companion object {
        private const val FIELD_SEPARATOR = "\u001f"
        private const val CARD_ORD = "ord"
        private const val CARD_DECK_ID = "deck_id"

        /** AnkiDroid itself, and the default when no Anki app is installed. */
        val ANKIDROID = AnkiApp("com.ichi2.anki", "AnkiDroid")

        /** kuma3 Anki: AnkiDroid with RWKV scheduling, under its own application id. */
        val KUMA3 = AnkiApp("io.github.pedrubik2000.kuma3", "kuma3 Anki")

        /** The Anki apps cards can be added to, in the order they are offered. */
        val APPS = listOf(ANKIDROID, KUMA3)

        fun fileAuthority(context: Context) = context.packageName + ".reader.files"

        /** The known Anki apps installed on this device. */
        fun installedApps(context: Context): List<AnkiApp> = APPS.filter { isInstalled(context, it) }

        /**
         * The Anki app cards go to: the one chosen in Anki setup while it is installed, else the
         * first installed one, else the chosen one (so that messages name what to install).
         */
        fun chosenApp(context: Context): AnkiApp = pickApp(
            ReaderSettings(context).ankiApp,
            installedApps(context)
        )

        /** [chosenApp]'s rule, given the stored choice and what is installed. */
        fun pickApp(stored: String, installed: List<AnkiApp>): AnkiApp {
            val wanted = APPS.firstOrNull { it.packageName == stored }
            return wanted?.takeIf { it in installed } ?: installed.firstOrNull() ?: wanted ?: ANKIDROID
        }

        fun isInstalled(context: Context, app: AnkiApp = chosenApp(context)): Boolean =
            context.packageManager.resolveContentProvider(app.authority, 0) != null

        fun hasPermission(context: Context, app: AnkiApp = chosenApp(context)): Boolean =
            ContextCompat.checkSelfPermission(context, app.permission) == PackageManager.PERMISSION_GRANTED

        /**
         * True when cards have been added since the last requested sync. AnkiDroid normally
         * syncs only when opened or closed, so triggering a sync ensures new cards reach
         * configured sync servers without waiting for the app to be launched.
         */
        @Volatile
        var unsynced = false
            private set

        /** The app the unsynced cards went to. */
        @Volatile
        private var unsyncedApp: AnkiApp? = null

        private fun markUnsynced(app: AnkiApp) {
            unsyncedApp = app
            unsynced = true
        }

        /** What an app does after each card added: Furochibi asks for a sync a little later. */
        @Volatile
        var afterAdd: ((Context) -> Unit)? = null

        private val main by lazy { android.os.Handler(android.os.Looper.getMainLooper()) }
        private val syncNow = Runnable { pendingContext?.let { requestSync(it) } }
        @Volatile
        private var pendingContext: Context? = null

        /**
         * Asks the Anki app to sync (AnkiDroid's DO_SYNC, which it runs in the background without
         * a screen of its own, and spaces out by itself), [delayMs] from now; cards added
         * meanwhile go along.
         */
        fun syncSoon(context: Context, delayMs: Long = 20_000L) {
            pendingContext = context.applicationContext
            main.removeCallbacks(syncNow)
            main.postDelayed(syncNow, delayMs)
        }

        /** Asks the Anki app to sync now when cards were added since the last time; false if none were. */
        fun requestSyncIfUnsynced(context: Context): Boolean {
            if (!unsynced) return false
            requestSync(context)
            return true
        }

        /** The intent that asks [app] to sync. Apps built from AnkiDroid keep its action name. */
        fun syncIntent(app: AnkiApp): Intent =
            Intent("com.ichi2.anki.DO_SYNC").setPackage(app.packageName)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)

        private fun requestSync(context: Context) {
            try {
                context.startActivity(syncIntent(unsyncedApp ?: chosenApp(context)))
                unsynced = false
            } catch (_: Exception) {
                // An app without it, or an app in the background that may not start it:
                // the cards stay for the Anki app's own sync when it is opened.
            }
        }
    }
}

/**
 * An Android Anki app that has AnkiDroid's content provider: its package, and the provider and
 * permission names that AnkiDroid derives from the application id.
 */
data class AnkiApp(val packageName: String, val label: String) {
    val authority get() = "$packageName.flashcards"
    val permission get() = "$packageName.permission.READ_WRITE_DATABASE"
}
