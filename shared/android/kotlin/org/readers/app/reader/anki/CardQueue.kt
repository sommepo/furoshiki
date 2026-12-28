// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.anki

import java.io.File
import java.io.RandomAccessFile
import org.json.JSONArray
import org.json.JSONObject
import org.readers.app.reader.ReaderLog as Log

/**
 * A card as it is sent: its fields as built, with the names its files are to get in Anki. The same
 * job goes to Anki at once or waits in the [CardQueue]. The desktop's is ReaderApp::CardJob
 * (shared/reader/desktop/anki.h), and both keep the same JSON.
 */
data class CardJob(
    val deck: String,
    val model: String,
    val tags: List<String>,
    val duplicates: Duplicates,
    val updateExisting: Boolean,
    /** The deck existing notes are looked for in, or null for the whole collection. */
    val scope: String?,
    /** The note type's first field, or empty when it is not known: Anki is then asked. */
    val keyField: String,
    /** Field name to template, for the rules of an update. */
    val templates: Map<String, String>,
    val fields: Map<String, String>,
    /** The names the picture and the line's clip are given in Anki, or empty for none. */
    val picture: String = "",
    val clip: String = "",
    /** The name of the word's recording, which is fetched at delivery, and the word it says. */
    val wordAudio: String = "",
    val wordExpression: String = "",
    val wordReading: String = "",
    /** The game's page and title, for a card that goes through VN Library's media add-on. */
    val gameUrl: String = "",
    val gameTitle: String = "",
    /** An add was sent and its answer never came; [before] are the notes that had the word then. */
    val sent: Boolean = false,
    val before: List<Long> = emptyList(),
    /** Anki's words when it refused the card, or empty. */
    val refused: String = "",
    /** Which of "picture" and "clip" are gone from the queue's folder. */
    val missing: List<String> = emptyList(),
    /** The user chose to send the card without its missing files. */
    val withoutMissing: Boolean = false,
    val pictureSize: Long = 0,
    val clipSize: Long = 0
) {
    /** Not sent again until the user says what to do with it. */
    val needsAnswer: Boolean get() = refused.isNotEmpty() || (missing.isNotEmpty() && !withoutMissing)

    /** The word (or line) the card is about, without markup. */
    val title: String
        get() {
            fun plain(value: String) = value.replace(MARKUP, "").replace(SPACES, " ").trim()
            val found = plain(fields[keyField].orEmpty()).ifEmpty {
                fields.values.asSequence().map(::plain).firstOrNull { it.isNotEmpty() }.orEmpty()
            }
            return if (found.length > 40) found.take(40) + "..." else found
        }

    fun toJson(): JSONObject = JSONObject()
        .put("version", 2).put("deck", deck).put("model", model).put("tags", JSONArray(tags))
        .put("duplicates", duplicates.ordinal).put("update", updateExisting).put("scope", scope.orEmpty())
        .put("key_field", keyField).put("templates", JSONObject(templates as Map<*, *>))
        .put("fields", JSONObject(fields as Map<*, *>))
        .put("picture", picture).put("picture_size", pictureSize).put("clip", clip).put("clip_size", clipSize)
        .put("word_audio", wordAudio).put("word_expression", wordExpression).put("word_reading", wordReading)
        .put("url", gameUrl).put("title", gameTitle).put("sent", sent).put("before", JSONArray(before))
        .put("refused", refused).put("missing", JSONArray(missing)).put("without_missing", withoutMissing)

    companion object {
        private val MARKUP = Regex("<[^>]*>")
        private val SPACES = Regex("\\s+")

        fun fromJson(json: JSONObject): CardJob {
            fun map(key: String): Map<String, String> {
                val from = json.optJSONObject(key) ?: return emptyMap()
                val out = LinkedHashMap<String, String>()
                for (name in from.keys()) out[name] = from.optString(name)
                return out
            }
            fun <T> list(key: String, read: (JSONArray, Int) -> T): List<T> =
                json.optJSONArray(key)?.let { array -> List(array.length()) { read(array, it) } }.orEmpty()
            return CardJob(
                deck = json.optString("deck"),
                model = json.optString("model"),
                tags = list("tags") { array, at -> array.optString(at) },
                duplicates = Duplicates.entries.getOrElse(json.optInt("duplicates", 1)) { Duplicates.REFUSE_IN_DECK },
                updateExisting = json.optBoolean("update"),
                scope = json.optString("scope").ifEmpty { null },
                keyField = json.optString("key_field"),
                templates = map("templates"),
                fields = map("fields"),
                picture = json.optString("picture"),
                clip = json.optString("clip"),
                wordAudio = json.optString("word_audio"),
                wordExpression = json.optString("word_expression"),
                wordReading = json.optString("word_reading"),
                gameUrl = json.optString("url"),
                gameTitle = json.optString("title"),
                sent = json.optBoolean("sent"),
                before = list("before") { array, at -> array.optLong(at) },
                refused = json.optString("refused"),
                missing = list("missing") { array, at -> array.optString(at) },
                withoutMissing = json.optBoolean("without_missing"),
                pictureSize = json.optLong("picture_size"),
                clipSize = json.optLong("clip_size")
            )
        }
    }
}

/** Sends one card, by the rules of the desktop's ReaderApp::CardDelivery. */
object CardDelivery {
    enum class Kind { ADDED, EXISTS, UPDATED }

    data class Delivered(
        val kind: Kind,
        /** Added: the new note. Updated: the one brought up to date. */
        val note: Long = 0,
        /** The notes Anki has for the word already, of any note type. */
        val existing: List<Long> = emptyList(),
        /** The field VN Library's media add-on wanted an address in, when one was given. */
        val addressField: String? = null,
        /** The note type's first field and what the card holds in it, when known. */
        val key: Pair<String, String>? = null,
        /**
         * Added: Anki never answered the add, and [note] is a note for the word that appeared
         * since. It is nearly certainly this card, but it is not taken out of Anki on that ground.
         */
        val guessed: Boolean = false,
        /** Added: the fields as they were sent. */
        val fields: Map<String, String> = emptyMap()
    )

    enum class Taken { REMOVED, CHANGED }

    /**
     * Takes the note [delivered] says was added out of Anki. It is looked at first: one with any
     * field that is not as it was sent, or that was left empty and holds something by now, stays
     * ([Taken.CHANGED]). One that is gone already counts as removed. Throws [AnkiException].
     */
    fun takeBack(client: AnkiClient, delivered: Delivered): Taken {
        if (delivered.kind != Kind.ADDED || delivered.guessed || delivered.note == 0L) return Taken.CHANGED
        val held = client.fieldsOf(delivered.note) ?: return Taken.REMOVED
        // A field the note type does not have was left out by Anki.
        val asSent = held.all { (field, value) -> same(value) == same(delivered.fields[field].orEmpty()) }
        if (!asSent || held.values.all { it.isBlank() }) return Taken.CHANGED
        client.deleteNote(delivered.note)
        return Taken.REMOVED
    }

    /**
     * A field's value as two are compared here: markup counts, since a picture or a style put in
     * by hand is a change too. Anki stores text in its composed form.
     */
    private fun same(value: String) =
        java.text.Normalizer.normalize(value, java.text.Normalizer.Form.NFC).trim()

    /**
     * Sends [job] with its files (null for one the card goes without: its place in the fields is
     * taken out). [storeWord] puts the word's recording in Anki and returns its name, or null.
     * [beforeAdd] is called with the job right before the note is added, so that a queue can keep
     * that an add went out; a job whose earlier add got no answer is first looked for in Anki.
     */
    fun deliver(
        client: AnkiClient,
        job: CardJob,
        picture: File?,
        clip: File?,
        addressField: String?,
        storeWord: (expression: String, reading: String) -> String?,
        beforeAdd: ((CardJob) -> Unit)? = null
    ): Delivered {
        val look = CardBuilder.shouldFindExisting(job.duplicates, job.updateExisting)
        val field = job.keyField.ifEmpty {
            if (look || beforeAdd != null) client.fieldNames(job.model).firstOrNull().orEmpty() else ""
        }
        val value = job.fields[field].orEmpty()
        val key = if (field.isEmpty() || value.isBlank()) null else field to value
        val ofModel = " \"note:" + AnkiSearch.escape(job.model) + "\""

        // Not every Anki refuses a duplicate when asked to (AnkiConnect Android and AnkiDroid add
        // whatever they are given), so look before sending anything, and always look when Update
        // existing card is on, even with duplicates allowed.
        val existing = if (look && key != null) client.findNotes(job.scope, field, value) else emptyList()
        // Only a note of the chosen note type is written to: another type's fields of the same
        // names hold something else. Without one, the word counts as there when duplicates are
        // refused, and gets a note of its own when they are allowed.
        val target = if (existing.isNotEmpty() && job.updateExisting) {
            client.findNotesWhere(AnkiSearch.fieldIs(job.scope, field, value) + ofModel).maxOrNull()
        } else null
        if (target == null && existing.isNotEmpty() && job.duplicates != Duplicates.ALLOW) {
            return Delivered(Kind.EXISTS, existing = existing, key = key)
        }

        var fields = job.fields
        fun rename(from: String, to: String) {
            if (from != to) fields = fields.mapValues { it.value.replace(from, to) }
        }
        if (job.picture.isNotEmpty()) {
            rename(CardBuilder.pictureTag(job.picture), picture?.let { CardBuilder.pictureTag(client.storeMedia(it, job.picture)) }.orEmpty())
        }
        if (job.clip.isNotEmpty()) {
            rename(CardBuilder.soundTag(job.clip), clip?.let { CardBuilder.soundTag(client.storeMedia(it, job.clip)) }.orEmpty())
        }
        // The pronunciation, where a field asks for it: fetched now. A note that is updated keeps
        // the one it has when none can be had; a new one goes without.
        val held = HashMap<String, String>()
        var hasWordAudio = false
        if (job.wordAudio.isNotEmpty()) {
            var name = storeWord(job.wordExpression, job.wordReading)
            if (name == null && target != null) {
                for (one in job.templates.keys.filter { "word-audio" in CardBuilder.markersIn(listOf(job.templates.getValue(it))) }) {
                    client.fieldOf(listOf(target), one)[target]?.let { held[one] = it }
                }
                name = CardBuilder.keptWordAudio(job.templates, held)
            }
            hasWordAudio = !name.isNullOrEmpty()
            rename(CardBuilder.soundTag(job.wordAudio), if (hasWordAudio) CardBuilder.soundTag(name!!) else "")
        }

        if (target != null) {
            // The newest note is brought up to date: what this lookup has something for, and never
            // the field Anki tells notes apart by.
            client.updateNote(target, CardBuilder.updatable(job.templates, fields, field, hasWordAudio, held), job.tags)
            return Delivered(Kind.UPDATED, target, existing, key = key)
        }

        if (beforeAdd != null) {
            // A card whose add got no answer may be in Anki all the same: a note of its type with
            // its word that was not there before the add went out is taken to be it.
            val now = if (key != null) client.findNotesWhere(AnkiSearch.fieldIs(null, field, value) + ofModel) else emptyList()
            if (job.sent) {
                now.filter { it !in job.before }.maxOrNull()?.let { return Delivered(Kind.ADDED, it, key = key, guessed = true) }
            }
            beforeAdd(job.copy(before = now, sent = true, keyField = field))
        }
        val added = SourceAddress.addNote(
            client, job.deck, job.model, fields, job.tags, job.duplicates, job.gameUrl, job.gameTitle, addressField
        )
        return Delivered(Kind.ADDED, added.id, addressField = added.field?.takeIf { it != addressField }, key = key,
            fields = added.fields)
    }
}

/**
 * Cards that wait on this device for an Anki that answers: a folder with one JSON file a card and
 * its picture and clip beside it. A card stays until Anki confirms it or the user discards it. One
 * that Anki refused, or whose files are gone, waits for the user's answer and does not hold up the
 * others. Safe to use from several threads.
 */
class CardQueue(private val folder: File) {
    class Entry(val id: String, val job: CardJob)

    enum class Sent { GONE, KEPT, UNREACHABLE }

    /** How one card is sent: [CardDelivery.deliver] with the caller's client. */
    fun interface Sender {
        fun send(job: CardJob, picture: File?, clip: File?, beforeAdd: (CardJob) -> Unit): CardDelivery.Delivered
    }

    private fun fileOf(id: String) = File(folder, "$id.json")

    private fun read(id: String): CardJob? = try {
        CardJob.fromJson(JSONObject(fileOf(id).readText()))
    } catch (_: Exception) {
        null
    }

    private fun write(id: String, job: CardJob) {
        val whole = File(folder, "$id.part")
        whole.writeText(job.toJson().toString())
        if (!whole.renameTo(fileOf(id))) throw java.io.IOException("the card could not be kept")
    }

    private fun remove(id: String, job: CardJob) {
        fileOf(id).delete()
        for (name in listOf(job.picture, job.clip)) if (name.isNotEmpty()) File(folder, name).delete()
    }

    /**
     * Keeps [job] with copies of its files and returns its id; null when any of it could not be
     * written, and then nothing is kept.
     */
    fun keep(job: CardJob, picture: File?, clip: File?): String? = synchronized(FILES) {
        folder.mkdirs()
        var stamp = System.currentTimeMillis()
        while (fileOf(stamp.toString()).exists()) ++stamp
        val id = stamp.toString()
        // Files another waiting card already has under that name are not ours to remove.
        val written = ArrayList<File>()
        fun store(name: String, from: File?): Boolean {
            if (name.isEmpty()) return true
            if (from == null || !from.isFile) return false
            val to = File(folder, name)
            if (to.exists()) return to.length() == from.length()
            written += to
            from.copyTo(to)
            return to.length() == from.length()
        }
        try {
            // The files first: the card is only kept once everything it refers to is on the disk.
            if (store(job.picture, picture) && store(job.clip, clip)) {
                write(id, job.copy(pictureSize = picture?.length() ?: 0, clipSize = clip?.length() ?: 0))
                return id
            }
        } catch (e: Exception) {
            Log.warning("[Reader] A card could not be kept for later: ${e.message}")
        }
        written.forEach { it.delete() }
        fileOf(id).delete()
        null
    }

    private fun ids(): List<String> =
        folder.list().orEmpty().filter { it.endsWith(".json") }.map { it.removeSuffix(".json") }.sorted()

    /** The cards that wait, oldest first. */
    fun jobs(): List<Entry> = synchronized(FILES) { ids().mapNotNull { id -> read(id)?.let { Entry(id, it) } } }

    fun count(): Int = synchronized(FILES) { ids().size }

    /**
     * Sends the cards that do not wait for an answer, oldest first. False when Anki stopped
     * answering before the end: the rest wait on.
     */
    fun flush(sender: Sender, delivered: (Entry, CardDelivery.Delivered) -> Unit): Boolean = sending {
        for (entry in jobs()) {
            if (entry.job.refused.isNotEmpty()) continue
            if (send(entry.id, sender, delivered) == Sent.UNREACHABLE) return@sending false
        }
        true
    }

    /**
     * The user's answer for one card: it is sent again, without the files that are gone when
     * [withoutMissing]. Null when it left the queue, else what went wrong.
     */
    fun retry(
        id: String, withoutMissing: Boolean, sender: Sender, delivered: (Entry, CardDelivery.Delivered) -> Unit
    ): String? = sending {
        synchronized(FILES) {
            read(id)?.let { write(id, it.copy(refused = "", withoutMissing = it.withoutMissing || withoutMissing)) }
        }
        failure = null
        send(id, sender, delivered)
        failure
    }

    /** False when no such card waits any more. */
    fun discard(id: String): Boolean = synchronized(FILES) {
        val job = read(id) ?: return fileOf(id).delete()
        remove(id, job)
        true
    }

    /**
     * One sender at a time, so that a card is never sent twice: within this process, and between
     * the app's processes (the home screen's and the game's), which share the folder.
     */
    private fun <T> sending(work: () -> T): T = synchronized(SENDING) {
        folder.mkdirs()
        RandomAccessFile(File(folder, ".lock"), "rw").use { file -> file.channel.lock().use { work() } }
    }

    /** What [send] said last; guarded by [SENDING]. */
    private var failure: String? = null

    private fun send(id: String, sender: Sender, delivered: (Entry, CardDelivery.Delivered) -> Unit): Sent {
        val missing = ArrayList<String>()
        var picture: File? = null
        var clip: File? = null
        val job = synchronized(FILES) {
            val read = read(id) ?: return Sent.GONE
            fun file(name: String, size: Long, what: String): File? {
                if (name.isEmpty()) return null
                val file = File(folder, name)
                if (file.length() > 0 && (size <= 0 || file.length() == size)) return file
                missing += what
                return null
            }
            picture = file(read.picture, read.pictureSize, "picture")
            clip = file(read.clip, read.clipSize, "clip")
            if (read.missing != missing) read.copy(missing = missing).also { write(id, it) } else read
        }
        if (job.needsAnswer) {
            failure = "The card's screenshot or audio is no longer on this device"
            return Sent.KEPT
        }
        // Saved only while the card is still in the queue: one discarded meanwhile stays discarded.
        fun save(changed: CardJob) = synchronized(FILES) { if (fileOf(id).exists()) write(id, changed) }
        return try {
            val result = sender.send(job, picture, clip, ::save)
            synchronized(FILES) { remove(id, job) }
            delivered(Entry(id, job), result)
            Sent.GONE
        } catch (e: AnkiUnreachableException) {
            failure = e.message
            Sent.UNREACHABLE
        } catch (e: AnkiException) {
            val said = e.message ?: "Anki error"
            if (said.contains("duplicate", ignoreCase = true)) {
                // Anki has the word by now: the card is let go, as one made while Anki answered is.
                synchronized(FILES) { remove(id, job) }
                Sent.GONE
            } else {
                save(job.copy(refused = said, sent = false))
                failure = said
                Sent.KEPT
            }
        }
    }

    private companion object {
        /** Guards the queue's files; held for file work only, never while Anki is asked. */
        val FILES = Any()

        val SENDING = Any()
    }
}
