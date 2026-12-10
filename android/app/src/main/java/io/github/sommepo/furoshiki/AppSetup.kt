// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.IBinder
import android.util.Log
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.anki.AnkiDroidClient
import io.github.sommepo.furoshiki.reader.anki.AnkiSearch
import io.github.sommepo.furoshiki.reader.anki.CardBuilder
import io.github.sommepo.furoshiki.reader.dict.DictionaryImporter
import io.github.sommepo.furoshiki.reader.dict.DictionaryStore
import io.github.sommepo.furoshiki.reader.dict.SharedDictionaries
import java.io.File
import org.json.JSONObject

/**
 * Automatic first-run setup executed in the process that owns reader preferences. Private dev
 * builds may bundle `android/private/setup.json` (excluded from Git and public builds) to seed
 * initial settings once (such as save-sync endpoints). When AnkiDroid permission is granted,
 * also auto-detects a mining deck and note type if unambiguous.
 */
object AppSetup {
    private const val KEY_SEEDED = "furoshiki_setup_seeded"

    /** Field names of note types in use that the reader's first guess does not know. */
    private val MORE_FIELDS = mapOf("worddictionaryform" to "{expression}", "pitchaccent" to "{pitch-positions}")

    /** The private settings, before anything of the reader reads them. */
    fun seed(context: Context) {
        val settings = ReaderSettings(context)
        if (settings.preferences.getBoolean(KEY_SEEDED, false)) return
        val edit = settings.preferences.edit().putBoolean(KEY_SEEDED, true)
        try {
            val json = context.assets.open("setup.json").bufferedReader().use { it.readText() }
            val values = JSONObject(json)
            for (key in values.keys()) {
                when (val value = values.get(key)) {
                    is Boolean -> edit.putBoolean(key, value)
                    is Int -> edit.putInt(key, value)
                    else -> edit.putString(key, value.toString())
                }
            }
        } catch (_: java.io.IOException) {
            // A build without it: a device is set up by hand.
        }
        edit.apply()
    }

    /** Off the main thread: what is new in the dictionaries folder (Games/Dictionaries) is imported. */
    fun dictionaries(context: Context) {
        val database = DictionaryStore.get(context).database
        // Leave the SQLite file untouched while the main process still needs to convert it.
        if (database.conversionNeeded) return
        val fresh = SharedDictionaries.newFiles(context)
        if (fresh.isEmpty()) return
        val importer = DictionaryImporter(database)
        val folder = File(context.cacheDir, "reader/import").apply { mkdirs() }
        for (file in fresh) {
            val copy = File.createTempFile("dict-", ".zip", folder)
            try {
                (context.contentResolver.openInputStream(file.uri) ?: throw java.io.IOException("Couldn't open file")).use { input ->
                    copy.outputStream().use { input.copyTo(it) }
                }
                val result = importer.import(copy, progress = { _, _, _ -> }, keepGoing = { true })
                Log.i("Furoshiki", "Dictionary imported: ${result.title}")
                SharedDictionaries.markSeen(context, file)
            } catch (e: DictionaryImporter.ImportException) {
                // One that is there already, from another file of it, counts as done.
                if (e.alreadyThere) SharedDictionaries.markSeen(context, file)
                Log.w("Furoshiki", "${file.name}: ${e.message}")
            } catch (e: Exception) {
                Log.w("Furoshiki", "${file.name}: ${e.message}")
            } finally {
                copy.delete()
            }
        }
        // The library's index of every dictionary, once the batch is over (the engine's).
        runCatching { database.compact() }
    }

    /** Off the main thread: AnkiDroid is asked. The deck and note type it finds, when none is chosen. */
    fun anki(context: Context) {
        val settings = ReaderSettings(context)
        if (settings.ankiModel.isNotEmpty() || settings.ankiTransport != ReaderSettings.ANKI_ANKIDROID) return
        val app = AnkiDroidClient.chosenApp(context)
        if (context.checkSelfPermission(app.permission) != PackageManager.PERMISSION_GRANTED) return
        try {
            val client = AnkiDroidClient(context, app)
            val decks = client.deckNames()
            val models = client.modelNames()
            Log.i("Furoshiki", "${app.label} has decks $decks and note types $models")
            // Auto-select the mining deck and its most-used note type only when unambiguous:
            // if multiple decks match "mining" or multiple non-default decks exist without one,
            // leave it unset so Anki setup prompts instead of silently sending cards to the wrong deck.
            val own = decks.filter { it != "Default" && it != "デフォルト" }
            val deck = decks.filter { "mining" in it.lowercase() }.singleOrNull()
                ?: own.singleOrNull()?.takeIf { decks.none { d -> "mining" in d.lowercase() } } ?: return
            val quoted = AnkiSearch.escape(deck)
            val counts = models.associateWith { model ->
                client.findNotesWhere("\"deck:$quoted\" \"note:${AnkiSearch.escape(model)}\"").size
            }
            Log.i("Furoshiki", "In $deck: $counts")
            val model = counts.filterValues { it > 0 }.maxByOrNull { it.value }?.key ?: return
            val fields = client.fieldNames(model)
            val mapping = CardBuilder.suggestMapping(fields).mapValues { (field, guess) ->
                guess.ifEmpty { MORE_FIELDS[field.lowercase()].orEmpty() }
            }
            if (mapping.values.none { "{expression}" in it }) return
            val first = fields.firstOrNull() ?: return
            settings.preferences.edit()
                .putString(ReaderSettings.KEY_ANKI_DECK, deck)
                .putString(ReaderSettings.KEY_ANKI_MODEL, model)
                .putString(ReaderSettings.KEY_ANKI_FIELDS, CardBuilder.mappingToJson(mapping))
                .putString(ReaderSettings.KEY_ANKI_KEY_FIELD, ReaderSettings.keyFieldValue(model, first))
                .apply()
            Log.i("Furoshiki", "Cards go to deck $deck as $model: $mapping")
        } catch (e: Exception) {
            Log.w("Furoshiki", "${app.label} could not be asked: ${e.message}")
        }
    }
}

/** [AppSetup]'s slow part from the page, in the process that keeps the reader's data. */
class AppSetupService : Service() {
    private val worker = java.util.concurrent.Executors.newSingleThreadExecutor { r -> Thread(r, "AppSetup") }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        worker.execute {
            try {
                AppSetup.anki(this)
                AppSetup.dictionaries(this)
            } finally {
                stopSelf(startId)
            }
        }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        worker.shutdown()
        super.onDestroy()
    }
}
