// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.mining

import android.content.Context
import org.readers.app.reader.model.TextLine
import org.readers.app.reader.anki.CardContext
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.dict.JapaneseText
import org.readers.app.reader.dict.LookupResult
import org.readers.app.reader.dict.TermEntry
import org.readers.app.reader.ReaderSession

/** A line with a word, to show what a card of it looks like. [line] is its number in the backlog, or -1. */
data class CardSample(val card: CardContext, val line: Long) {
    companion object {
        /** Of the backlog at a time, and of those how many are divided into words. */
        private const val LINES_READ = 60
        private const val LINES_TRIED = 25

        /**
         * The newest line of the backlog, of those before the line [before] (-1: any), with a word in it
         * that was looked up; else with any word of the dictionaries. Where there is none, a line of this
         * app's own. Off the main thread. ReaderUi::FindCardSample on the desktop.
         */
        fun find(context: Context, before: Long = -1): CardSample {
            val found = runCatching { ofBacklog(context, before) }.getOrNull() ?: ownLine(context)
            // The names that the card's files would have. They are only shown, never sent.
            return found.copy(card = found.card.copy(screenshotName = "picture.webp", audioName = "line.m4a", wordAudioName = "word.mp3"))
        }

        private fun ofBacklog(context: Context, before: Long): CardSample? {
            val database = ReaderSession.database(context)
            val lookup = DictionaryStore.get(context).lookup
            var any: CardSample? = null
            val lines = database.latestLines(LINES_READ, before)
                .filter { !it.line.isChoice && !it.line.isMenu && it.line.text.length >= 4 }.take(LINES_TRIED)
            for (entry in lines) {
                for (word in lookup.lineWords(entry.line, game = entry.game)) {
                    val head = word.head ?: continue
                    val lookedUp = database.lookups(head.expression, head.reading).count > 0
                    if (!lookedUp && (any != null || word.last == word.first || head.expression.none { JapaneseText.isKanji(it.code) })) continue
                    val sample = CardSample(
                        CardContext(
                            entry.line, database.gameTitle(entry.game), head, word.first..word.last,
                            before = database.recentLines(entry.game, 2, entry.id).map { it.line.text }.reversed()
                        ),
                        entry.id
                    )
                    if (lookedUp) return sample
                    any = sample
                }
            }
            return any
        }

        private fun ownLine(context: Context): CardSample {
            val expression = "降る"
            val word = runCatching { DictionaryStore.get(context).lookup.lookup(expression).firstOrNull { it.expression == expression } }.getOrNull()
                ?: LookupResult(
                    expression, "ふる", expression, emptyList(),
                    listOf(TermEntry(0, "Dictionary", 0, expression, "ふる", "", "", 0, "[\"to fall (of rain or snow)\"]", 0, "")),
                    emptyList(), emptyList()
                )
            return CardSample(CardContext(TextLine(0, 0, 0, "", "", "明日は雨が降るらしい。", emptyList(), "", emptyMap(), 0), "", word, 5..6), -1)
        }
    }
}
