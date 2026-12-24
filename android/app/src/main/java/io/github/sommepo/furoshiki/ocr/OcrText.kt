// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import io.github.sommepo.furoshiki.reader.NativeLogic
import org.json.JSONObject

/**
 * A line an engine read: its text, and where each of its characters is ([x, y, width, height],
 * 0 to 1 of the picture that was read), one for each code point of the text, or null where the
 * engine does not say.
 */
class OcrLine(val text: String, val boxes: List<FloatArray>?, val upright: Boolean = false)

/** What was read on one of the game's screens ([OcrArea.screen]). */
class ScreenRead(val screen: Int, val read: OcrRead)

/** What an engine read in a picture: the lines in reading order, and their texts as one. */
class OcrRead(val lines: List<OcrLine>, val engine: String = "") {
    val text: String get() = lines.joinToString("") { it.text }

    /** Each character's place, when every line says its characters'. */
    val boxes: List<FloatArray>? get() = if (lines.isNotEmpty() && lines.all { it.boxes != null }) lines.flatMap { it.boxes!! } else null

    companion object {
        /**
         * The answer of the OCR service to `POST /api/ocr/read`:
         * `{"text", "engine", "ms", "lines": [{"text", "boxes": [[x, y, w, h]...], "vertical"}]}`.
         * An `error` in it, or an answer that is not this, throws with what it says.
         */
        fun fromJson(json: String): OcrRead {
            val root = try {
                JSONObject(json)
            } catch (_: Exception) {
                throw IllegalArgumentException("the OCR service's answer is not JSON")
            }
            root.optString("error").takeIf { it.isNotEmpty() }?.let { throw IllegalStateException(it) }
            val lines = ArrayList<OcrLine>()
            val list = root.optJSONArray("lines")
            if (list != null) {
                for (i in 0 until list.length()) {
                    val item = list.optJSONObject(i) ?: continue
                    val text = item.optString("text")
                    if (text.isEmpty()) continue
                    lines.add(OcrLine(text, boxesOf(item, text), item.optBoolean("vertical")))
                }
            } else if (!root.has("text")) {
                throw IllegalArgumentException("the OCR service's answer has no text")
            }
            // A service that says only the text: one line, its characters' places unknown.
            if (lines.isEmpty() && root.optString("text").isNotEmpty()) lines.add(OcrLine(root.getString("text"), null))
            return OcrRead(lines, root.optString("engine"))
        }

        /** A line's boxes, only when there is one for each of its characters and each is a box. */
        private fun boxesOf(item: JSONObject, text: String): List<FloatArray>? {
            val list = item.optJSONArray("boxes") ?: return null
            if (list.length() != text.codePointCount(0, text.length)) return null
            val out = ArrayList<FloatArray>(list.length())
            for (i in 0 until list.length()) {
                val box = list.optJSONArray(i) ?: return null
                if (box.length() < 4) return null
                val values = FloatArray(4) { box.optDouble(it, Double.NaN).toFloat() }
                if (values.any { !it.isFinite() } || values[2] < 0f || values[3] < 0f) return null
                out.add(values)
            }
            return out
        }
    }
}

/**
 * From what an engine saw to the lines that are read: the desktop program's rules
 * (shared/ocr/ocr_text.h). The OCR service does this itself.
 */
object OcrText {
    /** [lines] as read by [engine] (pixels of a picture [width] by [height]) made the lines to read, in order. */
    fun clean(lines: List<MeikiOcr.Line>, width: Int, height: Int, engine: String = "meikiocr"): OcrRead {
        val glyphs = lines.flatMap { it.glyphs }
        val numbers = IntArray(glyphs.size * 5)
        glyphs.forEachIndexed { i, glyph ->
            intArrayOf(glyph.text.codePointAt(0), glyph.left, glyph.top, glyph.right, glyph.bottom).copyInto(numbers, i * 5)
        }
        val upright = BooleanArray(lines.size) { lines[it].upright }
        val places = arrayOfNulls<FloatArray>(1)
        val texts = NativeLogic.ocrClean(numbers, IntArray(lines.size) { lines[it].glyphs.size }, upright, width, height, places)
        val boxes = places[0]!!
        var at = 0
        return OcrRead(texts.mapIndexed { i, text ->
            OcrLine(text, List(text.codePointCount(0, text.length)) { boxes.copyOfRange(at, at + 4).also { at += 4 } }, upright[i])
        }, engine)
    }

    fun hasJapanese(text: String): Boolean = NativeLogic.ocrHasJapanese(text)

    /** Whether [a] and [b] are one text read twice: a still line is read a little differently now and then. */
    fun sameText(a: String, b: String): Boolean = NativeLogic.ocrSameText(a, b)

    /** A stable name for a text: the same text read again is the same line read again. */
    fun sourceId(text: String): String = NativeLogic.ocrSourceId(text)
}
