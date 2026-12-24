// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.graphics.Bitmap
import io.github.sommepo.furoshiki.ocr.OcrPicture
import io.github.sommepo.furoshiki.ocr.OcrRead
import io.github.sommepo.furoshiki.ocr.OcrSource
import io.github.sommepo.furoshiki.ocr.OcrText
import io.github.sommepo.furoshiki.reader.dict.DictionaryStore
import io.github.sommepo.furoshiki.reader.dict.LookupResult
import kotlin.math.abs

/**
 * The words in the popup editor's screenshot, so that the popup can be tried on them: read by the
 * device's OCR engine and looked up in the dictionaries. The desktop's are found the same way
 * (home/src/popup_editor.cpp, FindWords).
 */
object PopupWords {
    /** A word: its box ([left, top, width, height], 0 to 1 of the picture) and its entries, best first. */
    class Word(val box: FloatArray, val results: List<LookupResult>)

    private const val MOST_ENTRIES = 6
    private const val MOST_CHARACTERS = 20

    /** Why there are no words before a picture is read, for the page's foot; null when they can be looked for. */
    fun missing(context: Context): String? = when {
        !DictionaryStore.get(context).database.hasEnabledDictionaries() -> context.getString(R.string.popup_no_dictionary)
        !OcrSource.deviceAvailable(context) -> context.getString(R.string.popup_no_ocr)
        else -> null
    }

    /** Reads the picture and looks its words up, with [game]'s names where it has any. Takes a moment: not on the main thread. */
    fun find(context: Context, picture: Bitmap, game: String): List<Word> {
        val pixels = IntArray(picture.width * picture.height)
        picture.getPixels(pixels, 0, picture.width, 0, 0, picture.width, picture.height)
        val read = OcrSource.deviceEngineFor(context).use {
            OcrText.clean(it.read(OcrPicture(picture.width, picture.height, pixels), picture.width, picture.height), picture.width, picture.height)
        }
        val lookup = DictionaryStore.get(context).lookup
        return words(read) { lookup.lookup(it, maxResults = MOST_ENTRIES, game = game) }
    }

    /** The words of each line, one after the other, as [lookUp] finds them. */
    fun words(read: OcrRead, lookUp: (String) -> List<LookupResult>): List<Word> {
        val found = ArrayList<Word>()
        for (line in read.lines) {
            val boxes = line.boxes ?: continue
            val letters = line.text.codePoints().toArray()
            if (letters.size != boxes.size) continue
            var at = 0
            while (at < letters.size) {
                if (!isWritten(letters[at]) || boxes[at][2] <= 0f || boxes[at][3] <= 0f) {
                    at++
                    continue
                }
                // To the end of its row: a word is marked as one rectangle.
                var end = at + 1
                while (end < letters.size && end - at < MOST_CHARACTERS && sameRow(boxes[end - 1], boxes[end])) end++
                val results = lookUp(String(letters, at, end - at))
                var long = 1
                if (results.isNotEmpty()) {
                    long = results[0].matchedText.let { it.codePointCount(0, it.length) }.coerceIn(1, end - at)
                    found.add(Word(around(boxes.subList(at, at + long)), results))
                }
                at += long
            }
        }
        return found
    }

    /** The one shown at first: in the text box, where a game's lines mostly stand, a word of kanji longer than one character. */
    fun best(words: List<Word>): Int = words.indices.maxByOrNull { index ->
        val matched = words[index].results[0].matchedText
        (if (words[index].box.let { it[1] + it[3] / 2 } > 0.55f) 4 else 0) +
            (if (matched.codePoints().anyMatch { Character.isIdeographic(it) }) 2 else 0) + (if (matched.length > 1) 1 else 0)
    } ?: -1

    /** Whether a character can begin a word: kana, kanji or the marks written with them. */
    private fun isWritten(code: Int) = (code in 0x3041..0x30FF && code != 0x30FB) || Character.isIdeographic(code) || code == 0x3005

    private fun sameRow(a: FloatArray, b: FloatArray) =
        b[2] > 0f && b[3] > 0f && abs(a[1] + a[3] / 2 - b[1] - b[3] / 2) < a[3] * 0.6f && b[0] >= a[0]

    private fun around(boxes: List<FloatArray>): FloatArray {
        val left = boxes.minOf { it[0] }
        val top = boxes.minOf { it[1] }
        return floatArrayOf(left, top, boxes.maxOf { it[0] + it[2] } - left, boxes.maxOf { it[1] + it[3] } - top)
    }
}
