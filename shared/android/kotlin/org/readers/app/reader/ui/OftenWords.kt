// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.widget.Toast
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.readers.app.R
import org.readers.app.reader.NativeLogic
import org.readers.app.reader.ReaderLog
import org.readers.app.reader.ReaderSession
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.dict.DictionaryLookup
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.dict.NamesDictionaries
import org.readers.app.reader.mining.Miner
import org.readers.app.reader.store.LookedUpWord
import kotlin.concurrent.thread

/**
 * The words looked up several times that have no card yet, but for names, particles and the most
 * common words (NativeLogic.isWorthListing), as the desktop's OftenWords lists them.
 * One of them opens the lines it was read in, where a card is made as in a game. Main thread.
 */
class OftenWords(private val activity: Activity) {
    private val settings = ReaderSettings(activity)
    private var asking = false

    fun open() {
        if (asking) return
        val ignored = settings.ignoredWords
        val words = ReaderSession.database(activity).oftenLookedUp(TIMES, ASKED)
            .filter { it.key !in ignored && !NativeLogic.isFunctionWord(it.expression, it.reading) }
        if (words.isEmpty()) {
            say(activity.getString(R.string.reader_often_none, TIMES))
            if (ignored.isNotEmpty()) show(emptyList())
            return
        }
        asking = true
        say(activity.getString(R.string.reader_often_checking))
        Miner(activity).notInAnki(words) { absent, problem ->
            if (absent == null) {
                asking = false
                if (!gone()) say(problem.orEmpty())
                return@notInAnki
            }
            thread(name = "often-words") {
                val kept = try {
                    sift(activity, absent) { gone() }
                } catch (e: Exception) {
                    ReaderLog.warning("[Reader] Could not sift the words looked up often: ${e.message}")
                    emptyList()
                }
                activity.runOnUiThread {
                    asking = false
                    if (gone()) return@runOnUiThread
                    if (kept.isEmpty()) {
                        say(activity.getString(if (absent.isEmpty()) R.string.reader_often_all_there else R.string.reader_often_left_out))
                    }
                    if (kept.isNotEmpty() || settings.ignoredWords.isNotEmpty()) show(kept)
                }
            }
        }
    }

    private fun gone() = activity.isFinishing || activity.isDestroyed

    /** The list, with the ignored words as its last row. */
    private fun show(words: List<LookedUpWord>) {
        val rows = words.map { activity.getString(R.string.reader_often_row, named(it), it.count) }.toMutableList()
        val ignored = settings.ignoredWords.size
        if (ignored > 0) rows += activity.getString(R.string.reader_often_ignored_row, ignored)
        MaterialAlertDialogBuilder(activity)
            .setTitle(R.string.reader_often_title)
            .setItems(rows.toTypedArray()) { _, at -> if (at < words.size) chosen(words[at]) else showIgnored() }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun chosen(word: LookedUpWord) {
        MaterialAlertDialogBuilder(activity)
            .setTitle(named(word))
            .setItems(arrayOf(activity.getString(R.string.reader_often_backlog), activity.getString(R.string.reader_often_ignore))) { _, at ->
                if (at == 0) showLines(word) else askIgnore(word)
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun askIgnore(word: LookedUpWord) {
        MaterialAlertDialogBuilder(activity)
            .setTitle(activity.getString(R.string.reader_often_ignore_title, word.expression))
            .setMessage(R.string.reader_often_ignore_note)
            .setPositiveButton(R.string.reader_often_ignore) { _, _ ->
                settings.setIgnored(word, true)
                open()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun showIgnored() {
        val words = settings.ignoredWords.map(LookedUpWord::of).sortedBy { it.reading.ifEmpty { it.expression } }
        MaterialAlertDialogBuilder(activity)
            .setTitle(R.string.reader_often_ignored_title)
            .setItems(words.map(::named).toTypedArray()) { _, at ->
                MaterialAlertDialogBuilder(activity)
                    .setTitle(named(words[at]))
                    .setItems(arrayOf(activity.getString(R.string.reader_often_stop_ignoring))) { _, _ ->
                        settings.setIgnored(words[at], false)
                        open()
                    }
                    .setNegativeButton(android.R.string.cancel, null)
                    .show()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun showLines(word: LookedUpWord) {
        val place = ReaderSession.database(activity).placeOfWord(word.expression, word.reading)
        if (place == null) {
            say(activity.getString(R.string.reader_often_nowhere, word.expression))
            return
        }
        activity.startActivity(
            Intent(activity, ReaderBacklogActivity::class.java)
                .putExtra(ReaderBacklogActivity.EXTRA_GAME, place.game)
                .putExtra(ReaderBacklogActivity.EXTRA_SEARCH, place.query)
        )
    }

    private fun named(word: LookedUpWord) =
        if (word.reading.isEmpty() || word.reading == word.expression) word.expression else word.expression + "  " + word.reading

    private fun say(text: String) = Toast.makeText(activity, text, Toast.LENGTH_SHORT).show()

    companion object {
        /** How often a word was looked up to be listed. */
        const val TIMES = 3

        /** Words compared with the deck, the most looked up first. */
        private const val ASKED = 2000
        private const val SHOWN = 100

        /** [words] without what is not vocabulary, at most [SHOWN]. Not on the main thread. */
        internal fun sift(context: Context, words: List<LookedUpWord>, stopped: () -> Boolean = { false }): List<LookedUpWord> {
            val settings = ReaderSettings(context)
            val kinds = settings.dictionaryKinds
            val common = settings.readStepSkipRank.toLong()
            val database = ReaderSession.database(context)
            val lookup = DictionaryStore.get(context).lookup
            val kept = ArrayList<LookedUpWord>()
            for (word in words) {
                if (kept.size >= SHOWN || stopped()) break
                // A word that is a name in one game counts by its lookups in the others.
                var count = 0
                var rank = 0L
                for ((game, times) in database.lookupsByGame(word.expression, word.reading)) {
                    val found = lookup.lookup(word.expression, game = game, readFirst = 0)
                    if (NamesDictionaries.isName(found, word.expression, word.reading, kinds)) continue
                    count += times
                    found.firstOrNull { it.expression == word.expression && it.reading == word.reading }
                        ?.let { DictionaryLookup.shownRank(it.frequencies) }?.let { rank = it.toLong() }
                }
                if (count >= TIMES && NativeLogic.isWorthListing(word.expression, word.reading, false, rank, common)) {
                    kept += word.copy(count = count)
                }
            }
            return kept.sortedByDescending { it.count }
        }
    }
}
