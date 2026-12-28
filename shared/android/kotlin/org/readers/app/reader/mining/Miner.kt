// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.mining

import org.readers.app.reader.Console
import android.content.Context
import android.os.Handler
import android.os.Looper
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import org.readers.app.R
import org.readers.app.reader.NativeLogic
import org.readers.app.reader.PresentedLine
import org.readers.app.reader.ReaderCatalog
import org.readers.app.reader.ReaderSession
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.anki.AnkiClient
import org.readers.app.reader.anki.AnkiConnectClient
import org.readers.app.reader.anki.AnkiDroidClient
import org.readers.app.reader.anki.AnkiException
import org.readers.app.reader.anki.AnkiIndex
import org.readers.app.reader.anki.AnkiKeyException
import org.readers.app.reader.anki.AnkiRefusal
import org.readers.app.reader.anki.AnkiUnreachableException
import org.readers.app.reader.anki.CardBuilder
import org.readers.app.reader.anki.CardContext
import org.readers.app.reader.anki.CardDelivery
import org.readers.app.reader.anki.CardJob
import org.readers.app.reader.anki.CardQueue
import org.readers.app.reader.anki.Duplicates
import org.readers.app.reader.anki.SourceAddress
import org.readers.app.reader.anki.WordMarkRule
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.dict.LookupResult
import org.readers.app.reader.model.TextLine
import org.readers.app.reader.store.LookedUpWord
import org.readers.app.reader.ReaderLog as Log

/**
 * Makes an Anki card from a line: gathers the screenshot and audio the note's fields ask for,
 * stores them in Anki, then adds the note. Reading statistics and the game are not affected.
 */
class Miner(context: Context) {
    sealed class Outcome {
        /** [deck]: where it went, when that is not Anki setup's deck. */
        data class Added(val noteId: Long, val deck: String? = null) : Outcome()

        /** Nothing was added: Anki has the word already, as [notes]. */
        data class Exists(val notes: List<Long>) : Outcome()

        /** Anki had the word: its note [noteId] was brought up to date with this line (the setup's "Update the existing card"). */
        data class Updated(val noteId: Long, val notes: List<Long>) : Outcome()
        /**
         * [setup]: Anki is not ready for cards (AnkiDroid missing or not connected, no deck, note
         * type or fields chosen), so the message is shown with a way to open Anki setup.
         */
        data class Failed(val message: String, val setup: Boolean = false) : Outcome()

        /** Anki did not answer: the card is kept on this device and sent when it does. */
        object Queued : Outcome()

        /** Nothing was added: card creation was cancelled at the audio confirmation prompt. */
        object Cancelled : Outcome()
    }

    /**
     * Puts the question of a game whose cards ask about their audio: does this card get [clip],
     * what the game played during its line? [answer] takes true to keep it, false to make the
     * card without it, null to make no card. Main thread.
     */
    fun interface AudioQuestion {
        fun ask(clip: File, answer: (keep: Boolean?) -> Unit)
    }

    private val context = context.applicationContext
    private val settings = ReaderSettings(this.context)
    private val main = Handler(Looper.getMainLooper())

    /**
     * Returns the configured client, or null with the reason it cannot be used. When [quick] is
     * true, uses shorter timeouts for background checks that do not block interaction.
     */
    fun client(quick: Boolean = false): Pair<AnkiClient?, String?> = when (settings.ankiTransport) {
        ReaderSettings.ANKI_ANKIDROID -> {
            val app = AnkiDroidClient.chosenApp(context)
            when {
                // Said in a game, which has no Connect button: each says to open Anki setup.
                !AnkiDroidClient.isInstalled(context, app) ->
                    null to context.getString(R.string.reader_card_ankidroid_missing, app.label)

                !AnkiDroidClient.hasPermission(context, app) ->
                    null to context.getString(R.string.reader_card_ankidroid_permission, app.label)

                else -> AnkiDroidClient(context, app) to null
            }
        }

        ReaderSettings.ANKI_ANKICONNECT -> if (settings.ankiConnectUrl.isBlank()) {
            null to context.getString(R.string.reader_card_ankiconnect_url_missing)
        } else if (quick) {
            AnkiConnectClient(
                settings.ankiConnectUrl.trim(),
                settings.ankiConnectKey,
                QUICK_CONNECT_MS,
                QUICK_READ_MS
            ) to null
        } else {
            AnkiConnectClient(settings.ankiConnectUrl.trim(), settings.ankiConnectKey) to null
        }

        else -> null to context.getString(R.string.reader_anki_disabled)
    }

    /**
     * Adds a card for [presented], about [word] when one was looked up. Whether it gets its
     * line's audio is the game's setting; where that is to ask, [question] is asked, and a card
     * made where nobody can be asked gets the audio. [onSending] is called once the picture and
     * the audio are there and the card goes to Anki by itself; [callback] says how that ended.
     * Both run on the main thread. Call from the main thread.
     */
    fun mine(
        presented: PresentedLine,
        word: LookupResult?,
        wordRange: IntRange?,
        question: AudioQuestion? = null,
        /** With the line's audio (true) or without (false), whatever the settings say; null: as they say. */
        withLineAudio: Boolean? = null,
        onSending: (() -> Unit)? = null,
        callback: (Outcome) -> Unit
    ) {
        val (client, problem) = client()
        val templates = CardBuilder.parseMapping(settings.ankiFieldMap).filterValues { it.isNotBlank() }
        if (client == null) {
            // Disabled card creation is intentional; other connection issues can be fixed in Anki setup.
            callback(Outcome.Failed(problem ?: "", setup = settings.ankiTransport != ReaderSettings.ANKI_NONE))
            return
        }
        if (settings.ankiDeck.isBlank() || settings.ankiModel.isBlank() || templates.isEmpty()) {
            callback(Outcome.Failed(context.getString(R.string.reader_card_anki_not_configured), setup = true))
            return
        }

        val media = mediaOverride ?: ReaderSession.media
        val isCurrent = ReaderSession.current?.backlogId == presented.backlogId
        val audio = when (withLineAudio) {
            true -> ReaderSettings.CardAudio.ALWAYS
            false -> ReaderSettings.CardAudio.NEVER
            null -> presented.game.ifEmpty { ReaderSession.gameKey }.let { settings.cardAudioFor(it, ReaderCatalog.cardAudio(context, it)) }
        }
        val wantsPicture = CardBuilder.needsScreenshot(templates.values) && media != null
        val wantsAudio = audio != ReaderSettings.CardAudio.NEVER &&
            CardBuilder.needsAudio(templates.values) && media != null &&
            (presented.line.audioPosition >= 0 || (media as? MediaCapture)?.hasKeptClip(presented.backlogId) == true)

        // Gather media (each step may finish asynchronously), then hand over to the worker.
        begin()
        val order = asked()
        fun withAudio(picture: File?) {
            if (!wantsAudio) {
                send(client, templates, presented, word, wordRange, picture, null, onSending, order, callback)
                return
            }
            media!!.audioClip(
                presented.backlogId,
                presented.line.audioPosition,
                ReaderSession.audioEndFor(presented.backlogId),
                ReaderSession.audioFloorFor(presented.backlogId)
            ) { clip ->
                if (clip == null || audio != ReaderSettings.CardAudio.ASK || question == null) {
                    send(client, templates, presented, word, wordRange, picture, clip, onSending, order, callback)
                    return@audioClip
                }
                // A question left open does not hold up the end of the game.
                end()
                question.ask(clip) { keep ->
                    if (keep != null) begin()
                    when (keep) {
                        true -> send(client, templates, presented, word, wordRange, picture, clip, onSending, order, callback)

                        false -> {
                            clip.delete()
                            send(client, templates, presented, word, wordRange, picture, null, onSending, order, callback)
                        }

                        null -> {
                            discard(picture, clip)
                            callback(Outcome.Cancelled)
                        }
                    }
                }
            }
        }
        when {
            !wantsPicture -> withAudio(null)

            // The scene on screen belongs to the current line; older lines use what was kept.
            isCurrent -> media!!.captureNow { withAudio(it ?: media.screenshotFor(presented.backlogId)) }

            else -> withAudio(media!!.screenshotFor(presented.backlogId))
        }
    }

    private fun send(
        client: AnkiClient,
        templates: Map<String, String>,
        presented: PresentedLine,
        word: LookupResult?,
        wordRange: IntRange?,
        picture: File?,
        clip: File?,
        onSending: (() -> Unit)?,
        order: Long,
        callback: (Outcome) -> Unit
    ) {
        onSending?.invoke()
        val of = gameOf(presented)
        val deck = deck(of.place)
        val usualDeck = settings.ankiDeck
        val model = settings.ankiModel
        val tags = (settings.ankiTags + " " + of.place.tags).split(' ').filter { it.isNotBlank() }.distinct()
        val duplicates = when {
            settings.ankiAllowDuplicates -> Duplicates.ALLOW
            settings.ankiDuplicatesAnywhere -> Duplicates.REFUSE_ANYWHERE
            else -> Duplicates.REFUSE_IN_DECK
        }
        val scope = scopeDeck(of.place)
        val gameTitle = of.title
        val gameUrl = SourceAddress.of(of.key)
        val console = of.console
        val dictionaryKinds = settings.dictionaryKinds
        val dictionaryCategories = settings.dictionaryCategories
        val dictionaryTitles = dictionaryTitles(templates.values)
        val styles = CardBuilder.parseMapping(settings.ankiFieldStyles)
        worker.execute {
            val outcome = try {
                val reached = answers(client)
                val stamp = System.currentTimeMillis()
                val card = CardContext(
                    presented.line, gameTitle, word, wordRange, gameUrl = gameUrl, console = console,
                    before = linesBefore(templates.values, presented),
                    dictionaryKinds = dictionaryKinds,
                    dictionaryCategories = dictionaryCategories,
                    dictionaryTitles = dictionaryTitles,
                    screenshotName = picture?.let { "${Console.MEDIA_PREFIX}$stamp.${it.extension.ifEmpty { "jpg" }}" },
                    audioName = clip?.let { "${Console.MEDIA_PREFIX}$stamp.m4a" },
                    wordAudioName = word?.takeIf { CardBuilder.needsWordAudio(templates.values) }
                        ?.let { WordAudio.fileName(it.expression, it.reading) }
                )
                val keyField = (if (reached) fieldOf(client, model) else fieldOf(model)).orEmpty()
                val job = CardJob(
                    deck, model, CardBuilder.tags(tags, card), duplicates, settings.ankiUpdateExisting, scope,
                    // Anki tells notes apart by the key field: it is written without a style.
                    keyField, templates, CardBuilder.build(templates, card, styles - keyField),
                    picture = card.screenshotName.orEmpty(), clip = card.audioName.orEmpty(),
                    wordAudio = card.wordAudioName.orEmpty(),
                    wordExpression = word?.expression.orEmpty(), wordReading = word?.reading.orEmpty(),
                    gameUrl = gameUrl, gameTitle = gameTitle
                )
                if (!reached) {
                    val id = queue(context).keep(job, picture, clip)
                        ?: throw AnkiException(context.getString(R.string.reader_card_not_kept))
                    last = LastCard(client, order, null, id)
                    keepTrying(context)
                    Outcome.Queued
                } else {
                    flush(client)
                    val delivered = deliver(client, job, picture, clip)
                    learn(job, delivered)
                    when (delivered.kind) {
                        CardDelivery.Kind.EXISTS -> Outcome.Exists(delivered.existing)
                        CardDelivery.Kind.UPDATED -> {
                            // What the note held before is not kept, so there is nothing to take
                            // back: an older card must not be removed in its place.
                            last = null
                            Outcome.Updated(delivered.note, delivered.existing)
                        }
                        CardDelivery.Kind.ADDED -> {
                            last = LastCard(client, order, delivered)
                            Outcome.Added(delivered.note, deck.takeIf { it != usualDeck })
                        }
                    }
                }
            } catch (_: AnkiKeyException) {
                Outcome.Failed(context.getString(R.string.reader_card_key_refused), setup = true)
            } catch (e: AnkiException) {
                Outcome.Failed(AnkiRefusal.words(context, e.message ?: "Anki error"))
            } catch (e: Exception) {
                Log.error("[Reader] Card failed: $e")
                Outcome.Failed(e.message ?: e.javaClass.simpleName)
            } finally {
                discard(picture, clip)
                end()
            }
            main.post {
                if (outcome is Outcome.Added) onAdded?.invoke(presented, word, outcome.noteId)
                callback(outcome)
            }
        }
    }

    /** Whether Anki answers now. AnkiDroid is on this device and always does. */
    private fun answers(client: AnkiClient): Boolean {
        if (client !is AnkiConnectClient) return true
        return try {
            AnkiConnectClient(settings.ankiConnectUrl.trim(), settings.ankiConnectKey, QUICK_CONNECT_MS, QUICK_READ_MS).version()
            true
        } catch (_: AnkiUnreachableException) {
            false
        }
    }

    private fun deliver(
        client: AnkiClient, job: CardJob, picture: File?, clip: File?, beforeAdd: ((CardJob) -> Unit)? = null
    ): CardDelivery.Delivered {
        // The field VN Library's media add-on asked an address for, if cards go through it.
        val addressField = if (client is AnkiConnectClient) settings.ankiAddressField(settings.ankiConnectUrl) else null
        val delivered = CardDelivery.deliver(
            client, job, picture, clip, addressField,
            { expression, reading ->
                WordAudio.store(
                    client, expression, reading, MediaCapture.folder(context),
                    WordAudio.sourcesOf(settings.wordAudioSources, settings.wordAudioLocal), File(context.cacheDir, "word-audio")
                )
            },
            beforeAdd
        )
        delivered.addressField?.let { settings.rememberAnkiAddressField(settings.ankiConnectUrl, it) }
        return delivered
    }

    /** What this device's copy of the deck learns from a card that Anki took. */
    private fun learn(job: CardJob, delivered: CardDelivery.Delivered) {
        val (field, value) = delivered.key ?: return
        if (delivered.kind == CardDelivery.Kind.ADDED) index.add(sourceOf(field, job.scope), value, delivered.note)
        else index.learn(sourceOf(field, job.scope), value, delivered.existing)
    }

    private fun sender(client: AnkiClient) = CardQueue.Sender { job, picture, clip, beforeAdd ->
        deliver(client, job, picture, clip, beforeAdd)
    }

    /** A card that waited reached Anki: what is taken back from now on is its note. */
    private fun arrived(client: AnkiClient) = { entry: CardQueue.Entry, delivered: CardDelivery.Delivered ->
        Log.info("[Reader] A card that waited reached Anki (${delivered.kind})")
        learn(entry.job, delivered)
        if (last?.waiting == entry.id) {
            last = if (delivered.kind == CardDelivery.Kind.ADDED && !delivered.guessed) LastCard(client, last?.order ?: 0, delivered) else null
        }
    }

    private fun flush(client: AnkiClient) {
        try {
            if (queue(context).count() > 0) queue(context).flush(sender(client), arrived(client))
        } catch (e: Exception) {
            Log.warning("[Reader] The cards that waited were not sent: ${e.message}")
        }
    }

    /** Sends the cards that wait, when Anki answers. */
    fun sendWaiting() {
        val client = client().first ?: return
        worker.execute {
            try {
                if (queue(context).jobs().none { it.job.refused.isEmpty() }) return@execute
                val reached = answers(client)
                refusal = null
                if (!reached) return@execute
                flush(client)
                main.post { onIndexChanged?.invoke() }
            } catch (e: Exception) {
                // An Anki that refuses the key, or an address that is none: the cards wait on.
                refusal = e.message ?: e.javaClass.simpleName
                Log.warning("[Reader] The cards that waited were not sent: $refusal")
            }
        }
    }

    /**
     * The user's answer for the waiting card [id]: sent again, [withoutMissing] files where those
     * are gone. [callback] gets null, or what went wrong. Main thread.
     */
    fun retry(id: String, withoutMissing: Boolean, callback: (String?) -> Unit) {
        val (client, problem) = client()
        if (client == null) {
            callback(problem.orEmpty())
            return
        }
        worker.execute {
            val failure = try {
                // A key Anki refuses is said here: it is not the card that was refused.
                answers(client)
                queue(context).retry(id, withoutMissing, sender(client), arrived(client))
            } catch (e: Exception) {
                e.message ?: e.javaClass.simpleName
            }
            main.post { callback(failure) }
        }
    }

    /**
     * Takes the last card asked for back out of Anki, once it was sent. A note that is not as it
     * was added any more stays. [callback] runs on the main thread: whether a card was removed,
     * and the reason when it was not. Main thread.
     */
    fun undo(callback: (undone: Boolean, failure: String?) -> Unit) {
        val press = asked()
        // Not on the worker: the card waited for is sent there.
        Thread({
            if (awaitCards(UNDO_WAITS_MS)) {
                undo(press, callback)
            } else {
                main.post { callback(false, context.getString(R.string.reader_undo_still_sending)) }
            }
        }, "ReaderAnkiUndo").start()
    }

    private fun undo(press: Long, callback: (undone: Boolean, failure: String?) -> Unit) {
        worker.execute {
            // A card asked for after the undo is not the one that was meant.
            val card = last?.takeIf { it.order < press }
            var failure: String? = null
            var undone = false
            if (card != null) {
                try {
                    if (card.waiting != null) {
                        // False when it left the queue some other way.
                        undone = queue(context).discard(card.waiting)
                    } else if (card.added != null) {
                        undone = CardDelivery.takeBack(card.client, card.added) == CardDelivery.Taken.REMOVED
                        if (undone) index.remove(card.added.note)
                        else failure = context.getString(R.string.reader_undo_changed)
                    }
                    last = null
                } catch (e: Exception) {
                    // Still the last card: it can be tried again.
                    failure = e.message ?: e.javaClass.simpleName
                }
            }
            main.post {
                if (undone && failure == null) onIndexChanged?.invoke()
                callback(undone && failure == null, failure)
            }
        }
    }

    /** Removes what was gathered for one card. */
    private fun discard(picture: File?, clip: File?) {
        clip?.delete()
        // Kept line screenshots stay for other cards; one-off captures are removed.
        if (picture != null && picture.name.startsWith("now-")) picture.delete()
    }

    // ---- What Anki already has ----

    /**
     * Checks the local deck index ([AnkiIndex]) synchronously for [word] without querying Anki.
     * Matches against the note type's first field in the target deck (or across all decks when
     * configured). Sets [Known.setUp] to false when Anki mining is disabled or unconfigured.
     * Triggers a background index refresh when stale. Must be called on the main thread.
     */
    data class Known(
        val setUp: Boolean,
        val answer: AnkiIndex.Answer = AnkiIndex.Answer.NOT_READY,
        val notes: List<Long> = emptyList(),
        /** With a word in Anki and Lookup mode's reviews threshold on: whether one of its notes
         * has a card reviewed that often; null until Anki was asked. */
        val reviewed: Boolean? = null,
    )

    fun knownNow(presented: PresentedLine, word: LookupResult, wordRange: IntRange?): Known = knownNow()(presented, word, wordRange)

    /** The same for several words, one after another: the settings are read once for all of them. */
    fun knownNow(): (PresentedLine, LookupResult, IntRange?) -> Known {
        val (client, _) = client(quick = true)
        val model = settings.ankiModel
        val templates = CardBuilder.parseMapping(settings.ankiFieldMap).filterValues { it.isNotBlank() }
        if (client == null || settings.ankiDeck.isBlank() || model.isBlank() || templates.isEmpty()) {
            return { _, _, _ -> Known(setUp = false) }
        }
        // Anki is asked for the field first (confirm); the copy is made after that.
        val field = fieldOf(model) ?: return { _, _, _ -> Known(setUp = true) }
        val minReviews = settings.readMinReviews
        reviewMin = minReviews
        val sources = HashMap<String, AnkiIndex.Source>()
        return { presented, word, wordRange ->
            // The deck of the line's own game, which a backlog may show while another one plays.
            val source = sources.getOrPut(presented.game) {
                sourceOf(field, scopeDeck(placeFor(presented))).also { keepIndex(client, it) }
            }
            val value = keyIn(field, templates, cardOf(presented, word, wordRange))?.second
            if (value == null) Known(setUp = true) else {
                val found = index.find(source, value)
                val reviewed = if (found.answer == AnkiIndex.Answer.PRESENT) index.reviewed(source, minReviews, found.notes) else null
                Known(setUp = true, answer = found.answer, notes = found.notes, reviewed = reviewed)
            }
        }
    }

    /**
     * How well Anki has [word] at once, from this device's copy of the deck and of how well its
     * notes are known (the word marks: [AnkiIndex.Level], by [ReaderSettings.wordMarkRule]).
     * NOT_READY when that cannot be told yet, or no card can be made. Brings both up to date in
     * the background when due; [onIndexChanged] says when they were. Main thread.
     */
    fun levelNow(presented: PresentedLine, word: LookupResult, wordRange: IntRange?): AnkiIndex.Level {
        val (client, _) = client(quick = true)
        val model = settings.ankiModel
        val templates = CardBuilder.parseMapping(settings.ankiFieldMap).filterValues { it.isNotBlank() }
        if (client == null || settings.ankiDeck.isBlank() || model.isBlank() || templates.isEmpty()) return AnkiIndex.Level.NOT_READY
        val field = fieldOf(model) ?: return AnkiIndex.Level.NOT_READY
        val source = sourceOf(field, scopeDeck(placeFor(presented)))
        val grading = WordMarkRule.gradingOf(settings.wordMarkRule)
        keepIndex(client, source, grading)
        val value = keyIn(field, templates, cardOf(presented, word, wordRange))?.second ?: return AnkiIndex.Level.NOT_READY
        return index.levelOf(source, grading, value)
    }

    /**
     * What Anki says about each of [words] (all found at [offset] in the line), asked in one
     * request: [notes] has one entry per word, its notes (empty when there are none) or null
     * when that cannot be told for it; [reached] is false when Anki did not answer.
     */
    data class Confirmed(val reached: Boolean, val notes: List<List<Long>?>)

    fun confirm(presented: PresentedLine, words: List<LookupResult>, offset: Int,
                rootLength: Int = -1, callback: (Confirmed) -> Unit) {
        val (client, _) = client(quick = true)
        val model = settings.ankiModel
        val templates = CardBuilder.parseMapping(settings.ankiFieldMap).filterValues { it.isNotBlank() }
        if (client == null || settings.ankiDeck.isBlank() || model.isBlank() || templates.isEmpty() || words.isEmpty()) {
            callback(Confirmed(true, List(words.size) { null }))
            return
        }
        val scope = scopeDeck(gameOf(presented).place)
        val cards = words.map {
            val length = if (rootLength >= 0) rootLength else it.matchedText.length
            cardOf(presented, it, offset until offset + length)
        }
        checker.execute {
            val confirmed = try {
                if (System.currentTimeMillis() < quietUntil) {
                    Confirmed(false, List(cards.size) { null })
                } else {
                    val field = fieldOf(client, model)
                    val keys = cards.map { card -> field?.let { keyIn(it, templates, card)?.second } }
                    val asked = keys.filterNotNull()
                    val source = field?.let { sourceOf(it, scope) }
                    val found = if (source == null) emptyList() else index.ask(client, source, asked)
                    // The field may have been learnt just now: the copy of the deck can be made.
                    source?.let { keepIndex(client, it) }
                    var next = 0
                    Confirmed(true, keys.map { key ->
                        if (key == null || source == null) null else found[next++]
                    })
                }
            } catch (e: Exception) {
                // An Anki that is not there is asked again later, not for every word tapped.
                quietUntil = System.currentTimeMillis() + QUIET_AFTER_FAILURE_MS
                Log.warning("[Reader] Could not ask Anki about a word: ${e.message}")
                Confirmed(false, List(cards.size) { null })
            }
            main.post { callback(confirmed) }
        }
    }

    /** Reads the deck into this device's copy when that is due, without holding anything up. */
    private fun keepIndex(client: AnkiClient, source: AnkiIndex.Source, grading: AnkiIndex.Grading? = null) {
        val load = !indexLoaded
        indexLoaded = true
        val now = System.currentTimeMillis()
        if (!load && (now < quietUntil ||
                index.whatIsDue(source, now) == AnkiIndex.Due.NOTHING && (grading == null || !index.gradingIsDue(source, grading, now)) &&
                !index.reviewIsDue(source, reviewMin, now))
        ) {
            return
        }
        if (indexBusy.getAndSet(true)) return
        val file = File(context.filesDir, INDEX_FILE)
        indexer.execute {
            try {
                // What was read before the app was closed answers until Anki is asked.
                if (load) index.load(file)
                val now = System.currentTimeMillis()
                val due = index.whatIsDue(source, now)
                if (due != AnkiIndex.Due.NOTHING && now >= quietUntil) {
                    // Not the quick client: a large deck takes a while to read.
                    val reader = client(quick = false).first ?: client
                    if (due == AnkiIndex.Due.FILL) index.fill(reader, source, now) else index.refresh(reader, source, now)
                    index.save(file)
                }
                // Which notes have enough reviews, for Lookup mode (readMinReviews).
                val min = reviewMin
                if (index.reviewIsDue(source, min, System.currentTimeMillis()) && System.currentTimeMillis() >= quietUntil) {
                    index.review(client(quick = false).first ?: client, source, min, System.currentTimeMillis())
                }
                if (grading != null && index.gradingIsDue(source, grading, now) && System.currentTimeMillis() >= quietUntil) {
                    try {
                        index.grade(client(quick = false).first ?: client, source, grading, System.currentTimeMillis())
                        gradingProblem = null
                    } catch (e: Exception) {
                        // A search Anki does not take (prop:r without FSRS) is said in the settings.
                        gradingProblem = e.message ?: e.javaClass.simpleName
                        throw e
                    }
                    index.save(file)
                }
                onIndexChanged?.let { told -> main.post { told() } }
            } catch (e: Exception) {
                quietUntil = System.currentTimeMillis() + QUIET_AFTER_FAILURE_MS
                Log.warning("[Reader] Could not read the deck from Anki: ${e.message}")
            } finally {
                indexBusy.set(false)
            }
        }
    }

    /** The lines read before [presented], oldest first, where a field asks for them. */
    private fun linesBefore(templates: Collection<String>, presented: PresentedLine): List<String> {
        val markers = CardBuilder.markersIn(templates)
        val wanted = when {
            "context" in markers -> settings.cardContextLines
            "previous-sentence" in markers -> 1
            else -> 0
        }
        val game = presented.game.ifEmpty { ReaderSession.gameKey }
        if (wanted == 0 || presented.backlogId < 0 || game.isNullOrEmpty()) return emptyList()
        return try {
            // A few more than wanted: choices and menus are passed over.
            ReaderSession.database(context).recentLines(game, wanted + 4, presented.backlogId)
                .filter { !it.line.isChoice && !it.line.isMenu }
                .take(wanted).map { it.line.text }.reversed()
        } catch (e: Exception) {
            emptyList()
        }
    }

    private fun cardOf(presented: PresentedLine, word: LookupResult, wordRange: IntRange?): CardContext {
        val of = gameOf(presented)
        return CardContext(
            presented.line, of.title, word, wordRange,
            gameUrl = SourceAddress.of(of.key),
            console = of.console,
            dictionaryKinds = settings.dictionaryKinds,
            dictionaryCategories = settings.dictionaryCategories
        )
    }

    /** The titles of the dictionaries in use, where a field names one of them. */
    private fun dictionaryTitles(templates: Collection<String>): List<String> =
        if (CardBuilder.markersIn(templates).none { it.startsWith("single-") }) emptyList()
        else runCatching { DictionaryStore.get(context).database.dictionaries().filter { it.enabled }.map { it.title } }.getOrDefault(emptyList())

    private class OfGame(val key: String, val title: String, val console: String, val place: Place)

    /** What a card says of its game: the one playing, or the line's own where that is another. */
    private fun gameOf(presented: PresentedLine): OfGame {
        val of = placeFor(presented)
        if (isPlaying(presented)) {
            return OfGame(ReaderSession.gameKey, ReaderSession.gameTitle, NativeLogic.consoleName(ReaderSettings.console.orEmpty()), of)
        }
        val other = presented.game
        return OfGame(
            other, ReaderSession.database(context).gameTitle(other),
            NativeLogic.consoleName(of.console.ifEmpty { NativeLogic.consoleOfId(other) }), of
        )
    }

    /** Whether the line is of the game playing. */
    private fun isPlaying(presented: PresentedLine) = presented.game.isEmpty() || presented.game == ReaderSession.gameKey

    /** Where the cards of the line's game go. */
    private fun placeFor(presented: PresentedLine): Place =
        if (isPlaying(presented)) place else placeOf?.invoke(presented.game) ?: Place()

    /**
     * Which of [words] no card is made of yet: by the copy of the usual deck, which is brought up
     * to date first where Anki answers, then by asking Anki about the rest in the other decks set
     * for consoles and games. The callback gets the words, or null and why that cannot be told.
     * Main thread.
     */
    fun notInAnki(words: List<LookedUpWord>, callback: (absent: List<LookedUpWord>?, problem: String?) -> Unit) {
        val (client, _) = client()
        val model = settings.ankiModel
        val templates = CardBuilder.parseMapping(settings.ankiFieldMap).filterValues { it.isNotBlank() }
        if (client == null || settings.ankiDeck.isBlank() || model.isBlank() || templates.isEmpty()) {
            callback(null, context.getString(R.string.reader_often_no_setup))
            return
        }
        val scope = scopeDeck(Place())
        val others = if (scope == null) emptyArray() else
            NativeLogic.otherDecks(settings.ankiDeck, gameDecks?.invoke().orEmpty().toTypedArray())
        val unreached = context.getString(R.string.reader_often_no_anki)
        val empty = CardContext(
            TextLine(0, 0, -1, "", "", "", emptyList(), "", emptyMap(), 0), "", null, null,
            dictionaryKinds = settings.dictionaryKinds, dictionaryCategories = settings.dictionaryCategories
        )
        checker.execute {
            val field = try {
                fieldOf(client, model)
            } catch (_: Exception) {
                fieldOf(model)
            }
            main.post {
                if (field.isNullOrEmpty()) {
                    callback(null, unreached)
                    return@post
                }
                val source = sourceOf(field, scope)
                quietUntil = 0L
                keepIndex(client, source)
                // On the thread that reads the deck, and so after it.
                indexer.execute {
                    // Each word with what a card of it would have in the first field.
                    var absent: List<Pair<LookedUpWord, String>> = emptyList()
                    var problem: String? = null
                    for (word in words) {
                        val value = keyIn(field, templates, empty.copy(word = LookupResult(word.expression, word.reading, word.expression, emptyList(), emptyList(), emptyList(), emptyList())))?.second
                        if (value == null) {
                            problem = context.getString(R.string.reader_often_no_word_field)
                            break
                        }
                        val answer = index.find(source, value).answer
                        if (answer == AnkiIndex.Answer.NOT_READY) {
                            problem = unreached
                            break
                        }
                        if (answer == AnkiIndex.Answer.ABSENT) absent += word to value
                    }
                    if (problem == null) {
                        try {
                            for (deck in others) {
                                absent = absent.chunked(WORDS_AT_ONCE).flatMap { part ->
                                    val found = client.findNotesEach(deck, field, part.map { it.second })
                                    part.filterIndexed { at, _ -> found[at].isEmpty() }
                                }
                            }
                        } catch (e: Exception) {
                            Log.warning("[Reader] Could not ask Anki about the words looked up often: ${e.message}")
                            problem = unreached
                        }
                    }
                    main.post { if (problem == null) callback(absent.map { it.first }, null) else callback(null, problem) }
                }
            }
        }
    }

    private fun sourceOf(field: String, scope: String?) = AnkiIndex.Source(
        settings.ankiTransport + "\u001f" + settings.ankiConnectUrl.trim(), scope, field
    )

    /** Opens Anki's browser on [notes]; [callback] gets null, or what went wrong. Main thread. */
    fun showNotes(notes: List<Long>, callback: (String?) -> Unit) {
        val (client, problem) = client()
        if (client == null) {
            callback(problem ?: "")
            return
        }
        worker.execute {
            val failure = try {
                client.showNotes(notes)
                null
            } catch (e: Exception) {
                e.message ?: e.javaClass.simpleName
            }
            main.post { callback(failure) }
        }
    }

    /** The deck existing notes are looked for in, or null for the whole collection. */
    private fun scopeDeck(of: Place = place): String? =
        if (settings.ankiDuplicatesAnywhere) null else CardBuilder.scopeOf(deck(of), settings.ankiDeck)

    private fun deck(of: Place): String = of.deck.ifEmpty { settings.ankiDeck }

    /**
     * Anki's decks for a screen that lets one be chosen, with [make] made there first when it is
     * given. [callback] runs on the main thread with the names, or with what went wrong.
     */
    fun decks(make: String?, callback: (decks: List<String>, problem: String?) -> Unit) {
        val (client, problem) = client()
        if (client == null) {
            callback(emptyList(), problem.orEmpty())
            return
        }
        worker.execute {
            val result = runCatching {
                if (make != null) client.createDeck(make)
                client.deckNames()
            }
            main.post { callback(result.getOrDefault(emptyList()), result.exceptionOrNull()?.let { it.message ?: it.javaClass.simpleName }) }
        }
    }

    /**
     * The field Anki tells notes apart by (the note type's first), when it is known without
     * asking Anki: recorded when the setup was saved, or asked of Anki once since the app runs.
     */
    private fun fieldOf(model: String): String? =
        settings.ankiKeyField(model) ?: synchronized(keyFields) { keyFields[model] }

    /** The same, asked of Anki once for a setup saved before the field was recorded. */
    private fun fieldOf(client: AnkiClient, model: String): String? = fieldOf(model)
        ?: client.fieldNames(model).firstOrNull()?.also { synchronized(keyFields) { keyFields[model] = it } }

    /** The field and what a card made from [card] would put in it, or null when nothing. */
    private fun keyIn(field: String, templates: Map<String, String>, card: CardContext): Pair<String, String>? {
        val template = templates[field] ?: return null
        val value = CardBuilder.build(mapOf(field to template), card)[field].orEmpty()
        return if (value.isBlank()) null else field to value
    }

    companion object {
        private val worker = Executors.newSingleThreadExecutor { r -> Thread(r, "ReaderAnki") }

        // Questions about what Anki has do not wait behind a card that is being sent.
        private val checker = Executors.newSingleThreadExecutor { r -> Thread(r, "ReaderAnkiCheck") }

        /** Reads the deck into [index], without holding up cards or questions. */
        private val indexer = Executors.newSingleThreadExecutor { r -> Thread(r, "ReaderAnkiIndex") }

        /** [order]: when it was asked for ([asked]). [waiting]: its id in the queue, while it has not reached Anki. */
        private class LastCard(val client: AnkiClient, val order: Long, val added: CardDelivery.Delivered?, val waiting: String? = null)

        @Volatile
        private var cards: CardQueue? = null

        /** The cards that wait for an Anki that answers. */
        fun queue(context: Context): CardQueue =
            cards ?: CardQueue(File(context.applicationContext.filesDir, "reader/card-queue")).also { cards = it }

        /**
         * Where the cards of the game playing go, where that is not as Anki setup has it: its own
         * (or its console's) deck, and tags beside the setup's. [console]: the key of the console
         * of a game that is not playing, where it is known.
         */
        data class Place(val deck: String = "", val tags: String = "", val console: String = "")

        @Volatile
        var place = Place()

        /** The same for a game that is not playing, by its ID: a line of its backlog. */
        var placeOf: ((game: String) -> Place)? = null

        /** Every deck set for a console or a game. */
        var gameDecks: (() -> List<String>)? = null

        /** How many words Anki is asked about at once in [notInAnki]. */
        private const val WORDS_AT_ONCE = 100

        private val clock = Handler(Looper.getMainLooper())

        /**
         * Tries the waiting cards now and every [RETRY_MS] while there are any. Called when the app
         * starts and when a card is kept; a second call replaces the first.
         */
        fun keepTrying(context: Context) {
            val app = context.applicationContext
            clock.removeCallbacksAndMessages(null)
            clock.postDelayed(object : Runnable {
                override fun run() {
                    val again = this
                    worker.execute {
                        if (queue(app).jobs().any { it.job.refused.isEmpty() }) {
                            clock.post { Miner(app).sendWaiting() }
                            clock.postDelayed(again, RETRY_MS)
                        }
                    }
                }
            }, FIRST_TRY_MS)
        }

        /** What Anki said when it refused the cards that wait, or null when it did not. */
        @Volatile
        var refusal: String? = null
            private set

        // Cards between the press and Anki's answer (or the queue), but for those whose question
        // about the audio is open.
        private val underWay = Object()
        private var sending = 0
        private var presses = 0L

        /** The place of a card, or of an undo, in the order they were asked for. */
        private fun asked(): Long = synchronized(underWay) { ++presses }

        private fun begin() = synchronized(underWay) { ++sending }

        private fun end() = synchronized(underWay) {
            --sending
            underWay.notifyAll()
        }

        /** Whether a card is still being made or sent. */
        val isSending: Boolean get() = synchronized(underWay) { sending > 0 }

        /**
         * Waits until no card is being made or sent, [atMostMs] at the longest: a process that ends
         * before that loses the card. False when one still is. The making of a card needs the main
         * thread: a wait there ends in time only for a card that is already being sent.
         */
        fun awaitCards(atMostMs: Long): Boolean = synchronized(underWay) {
            val until = System.nanoTime() + atMostMs * 1_000_000
            while (sending > 0) {
                val left = (until - System.nanoTime()) / 1_000_000
                if (left <= 0) return false
                underWay.wait(left)
            }
            true
        }

        /** The last card added, whichever screen made it, until it is undone. */
        @Volatile
        private var last: LastCard? = null

        /** Whether there is a card [undo] would remove. */
        val canUndo: Boolean get() = last != null

        /** What the deck holds, on this device, and whether its file was read yet. */
        private val index = AnkiIndex()
        private val indexBusy = AtomicBoolean(false)

        @Volatile
        private var indexLoaded = false

        /** Lookup mode's reviews threshold as last read in [knownNow], for the indexer. */
        @Volatile
        private var reviewMin = 0

        /** First fields of note types, as Anki named them. */
        private val keyFields = HashMap<String, String>()

        @Volatile
        private var quietUntil = 0L

        /**
         * Told of every card added, wherever it was made (the popup, an app's own screen), on the
         * main thread: an app that keeps a list of the day's cards (Furochibi's 今日) hears of
         * them here.
         */
        @Volatile
        var onAdded: ((presented: PresentedLine, word: LookupResult?, noteId: Long) -> Unit)? = null

        /**
         * Told on the main thread when the copy of the deck, or how well its notes are known, was
         * read again from Anki or its file: an app that marks words redraws them.
         */
        @Volatile
        var onIndexChanged: (() -> Unit)? = null

        /** What Anki said of the word marks' searches the last time, or null when it took them. */
        @Volatile
        var gradingProblem: String? = null
            private set

        /** How many notes are well known, weak and new by the word marks' rule (null before it was asked). */
        fun indexCounts(): IntArray? = index.counts()

        /** Reads the deck and how well its notes are known again at the next word asked about. */
        fun refreshSoon() {
            quietUntil = 0L
            index.regradeSoon()
        }

        /** Stands in for the running game's pictures and audio, where there is no emulator. */
        @Volatile
        internal var mediaOverride: CardMedia? = null

        private const val INDEX_FILE = "reader/anki_index.json"
        private const val QUIET_AFTER_FAILURE_MS = 20_000L
        private const val QUICK_CONNECT_MS = 1_500
        private const val UNDO_WAITS_MS = 20_000L
        private const val RETRY_MS = 90_000L
        private const val FIRST_TRY_MS = 5_000L
        private const val QUICK_READ_MS = 5_000

        /** Forgets what was learned from Anki, for tests and after the setup changed. */
        fun forget() {
            synchronized(keyFields) { keyFields.clear() }
            quietUntil = 0L
            // The copy of the deck is read again, from its file and then from Anki.
            indexLoaded = false
            clock.removeCallbacksAndMessages(null)
            refusal = null
            cards = null
            place = Place()
        }
    }
}
