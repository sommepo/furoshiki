// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-FileCopyrightText: vita-vn-ocr contributors (https://github.com/bee-san/vita-vn-ocr)
// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.sommepo.furoshiki.ocr

import ai.onnxruntime.OnnxJavaType
import ai.onnxruntime.OnnxTensor
import ai.onnxruntime.OrtEnvironment
import ai.onnxruntime.OrtSession
import java.nio.ByteBuffer
import kotlin.math.exp
import kotlin.math.max
import kotlin.math.min
import org.json.JSONArray

/**
 * VOCR6, vita-vn-ocr's recognizer for horizontal lines of visual-novel dialogue, read through
 * ONNX Runtime from its published ONNX file (release v0.5.1-onnx.2). A port of that release's
 * reference pipeline (vocr_onnx.py, GPL-3.0), the same as the desktop's `shared/ocr/vocr_reader.cpp`:
 * the line's preparation (integer grey, the dark-text inversion, OpenCV's fixed-point
 * INTER_LINEAR resize to 32 rows), greedy CTC decoding and each character's cell along the line.
 * The model's weights are vita-vn-ocr's, for non-commercial use only; they are downloaded from
 * its release, never packaged.
 */
class VocrReader(model: ByteArray, private val environment: OrtEnvironment, threads: Int) : AutoCloseable {
    private val session: OrtSession
    private val vocab: List<String>
    private val groups: IntArray
    private val cal: LongArray
    private val height: Int
    private val stride: Int
    private val maxWidth: Int
    private val minWidth: Int
    private val sections: Boolean

    init {
        val options = OrtSession.SessionOptions()
        options.setOptimizationLevel(OrtSession.SessionOptions.OptLevel.ALL_OPT)
        options.setIntraOpNumThreads(threads)
        options.setInterOpNumThreads(1)
        options.addConfigEntry("session.intra_op.allow_spinning", "0")
        options.addConfigEntry("session.inter_op.allow_spinning", "0")
        session = environment.createSession(model, options)
        val meta = session.metadata.customMetadata
        val kind = meta["vocr.kind"].orEmpty().trim('"')
        val words = runCatching { JSONArray(meta["vocr.vocab"].orEmpty()) }.getOrNull()
        if (kind != "recognizer" || words == null || words.length() == 0) {
            session.close()
            throw IllegalArgumentException("not one of VOCR's recognizers")
        }
        vocab = List(words.length()) { words.optString(it) }
        groups = IntArray(vocab.size) { groupOf(vocab[it]) }
        fun number(key: String, fallback: Int) = meta[key]?.trim()?.toIntOrNull() ?: fallback
        height = number("vocr.height", 32)
        stride = number("vocr.stride", 8)
        maxWidth = number("vocr.max_width", 1024)
        minWidth = number("vocr.min_width", 8)
        val numbers = runCatching { JSONArray(meta["vocr.charbox_cal"].orEmpty()) }.getOrNull()
        cal = if (numbers != null && numbers.length() >= 9) LongArray(9) { numbers.optLong(it) } else LongArray(9)
        sections = session.inputNames.contains("head_sections")
    }

    override fun close() = session.close()

    /** The horizontal line in [box] ([left, top, right, bottom], pixels) of [picture], placed in the picture; null for none. */
    fun read(picture: OcrPicture, box: IntArray): MeikiOcr.Line? {
        val left = box[0].coerceIn(0, picture.width)
        val top = box[1].coerceIn(0, picture.height)
        val w = box[2].coerceIn(0, picture.width) - left
        val h = box[3].coerceIn(0, picture.height) - top
        if (w <= 0 || h <= 0) return null
        val grey = IntArray(w * h)
        for (y in 0 until h) {
            for (x in 0 until w) {
                val p = picture.pixels[(top + y) * picture.width + left + x]
                grey[y * w + x] = (77 * ((p shr 16) and 0xFF) + 150 * ((p shr 8) and 0xFF) + 29 * (p and 0xFF)) shr 8
            }
        }
        return readGrey(grey, w, h, dark(grey, w, h), left, top)
    }

    /**
     * The horizontal line that is the whole of [grey] ([w] by [h], 0 to 255), its text darker than
     * its ground where [dark]; its characters placed at ([left], [top]) and on. Null for none.
     */
    fun readGrey(grey: IntArray, w: Int, h: Int, dark: Boolean, left: Int = 0, top: Int = 0): MeikiOcr.Line? {
        if (w <= 0 || h <= 0 || grey.size < w * h) return null
        val resized = IntArray(1)
        val input = prepare(grey, w, h, dark, resized)
        val nw = resized[0]
        val padded = input.size / height
        val (best, top8, k) = run(input, padded)
        // Greedy CTC: a frame's class, where it is not the blank and not the frame before's.
        val classes = ArrayList<Long>()
        val firsts = ArrayList<Int>()
        var last = 0L
        for (t in best.indices) {
            val c = best[t]
            if (c > 0 && c != last) {
                classes += c
                firsts += t
            }
            last = c
        }
        if (classes.isEmpty()) return null
        // Each character's cell: its first frame's calibrated centre, cut halfway to its neighbours.
        val wq = w.toLong() * CELL
        val centre = LongArray(classes.size) { i ->
            val group = groups.getOrElse(classes[i].toInt()) { 0 }
            val r = CELL * (stride * firsts[i] + stride / 2) + cal[0] + cal[1 + group]
            divRound(r * w, nw.toLong()).coerceIn(0, wq)
        }
        val n = centre.size
        val gaps = LongArray(max(0, n - 1)) { centre[it + 1] - centre[it] }.sorted()
        var pitch = if (gaps.isEmpty()) h.toLong() * CELL else gaps[(gaps.size - 1) / 2]
        if (pitch <= 0) pitch = h.toLong() * CELL
        val glyphs = ArrayList<MeikiOcr.Glyph>()
        for (i in 0 until n) {
            val lo = if (i == 0) max(0, centre[0] - pitch / 2) else divRound(centre[i - 1] + centre[i], 2)
            val hi = if (i + 1 == n) min(wq, centre[n - 1] + pitch / 2) else divRound(centre[i] + centre[i + 1], 2)
            var confidence = 1f
            val at = firsts[i] * k
            if (k > 0 && at + k <= top8.size) {
                var sum = 1f
                for (j in 1 until k) sum += exp((top8[at + j] - top8[at]).coerceIn(-30f, 0f))
                confidence = 1f / sum
            }
            val text = vocab.getOrElse(classes[i].toInt()) { "" }
            val x0 = left + (lo / CELL).toInt()
            val x1 = max(left + (max(lo, hi) / CELL).toInt(), x0 + 1)
            var offset = 0
            while (offset < text.length) {
                val code = text.codePointAt(offset)
                glyphs += MeikiOcr.Glyph(String(Character.toChars(code)), x0, top, x1, top + h, confidence)
                offset += Character.charCount(code)
            }
        }
        if (glyphs.isEmpty()) return null
        return MeikiOcr.Line(glyphs.joinToString("") { it.text }, glyphs, upright = false)
    }

    /** The model's input for a grey line: [height] rows, the width a multiple of the stride; its resized width in [resized]. */
    internal fun prepare(grey: IntArray, w: Int, h: Int, invert: Boolean, resized: IntArray): ByteArray {
        val nw = resizedWidth(w, h)
        resized[0] = nw
        val padded = (nw + stride - 1) / stride * stride
        val (sy, fy) = coefficients(height, h)
        val (sx, fx) = coefficients(nw, w)
        val r0 = IntArray(height) { sy[it].coerceIn(0, h - 1) }
        val r1 = IntArray(height) { (sy[it] + 1).coerceIn(0, h - 1) }
        val b0 = LongArray(height) { roundEven((1f - fy[it]) * 2048f) }
        val b1 = LongArray(height) { roundEven(fy[it] * 2048f) }
        val c0 = IntArray(nw)
        val c1 = IntArray(nw)
        val a0 = LongArray(nw)
        val a1 = LongArray(nw)
        for (x in 0 until nw) {
            var s = sx[x]
            var f = fx[x]
            if (s < 0) {
                f = 0f
                s = 0
            }
            if (s >= w - 1) {
                f = 0f
                s = w - 1
            }
            c0[x] = s
            c1[x] = if (s + 1 < w) s + 1 else s
            a0[x] = roundEven((1f - f) * 2048f)
            a1[x] = roundEven(f * 2048f)
        }
        fun at(row: Int, col: Int): Long {
            val v = grey[row * w + col]
            return (if (invert) 255 - v else v).toLong()
        }
        val out = ByteArray(height * padded)
        for (y in 0 until height) {
            for (x in 0 until padded) {
                val xi = min(x, nw - 1) // the pad repeats the last column
                val h0 = at(r0[y], c0[xi]) * a0[xi] + at(r0[y], c1[xi]) * a1[xi]
                val h1 = at(r1[y], c0[xi]) * a0[xi] + at(r1[y], c1[xi]) * a1[xi]
                val v = (((b0[y] * (h0 shr 4)) shr 16) + ((b1[y] * (h1 shr 4)) shr 16) + 2) shr 2
                out[y * padded + x] = v.coerceIn(0, 255).toInt().toByte()
            }
        }
        return out
    }

    private fun resizedWidth(w: Int, h: Int): Int {
        val num = w.toLong() * height
        var q = (2 * num + h) / (2L * h)
        if ((2 * num + h) % (2L * h) == 0L && q % 2 == 1L) q -= 1
        return q.coerceIn(minWidth.toLong(), maxWidth.toLong()).toInt()
    }

    private data class Answer(val best: LongArray, val top: FloatArray, val k: Int)

    private fun run(input: ByteArray, width: Int): Answer {
        val buffer = ByteBuffer.allocateDirect(input.size).put(input).also { it.rewind() }
        val inputs = HashMap<String, OnnxTensor>()
        try {
            inputs["grey"] = OnnxTensor.createTensor(environment, buffer, longArrayOf(1, 1, height.toLong(), width.toLong()), OnnxJavaType.UINT8)
            if (sections) inputs["head_sections"] = OnnxTensor.createTensor(environment, true)
            session.run(inputs, setOf("best", "topk_logits")).use { result ->
                val best = (result.get("best").get() as OnnxTensor).longBuffer.let { b -> LongArray(b.remaining()).also { b.get(it) } }
                val tensor = result.get("topk_logits").get() as OnnxTensor
                val shape = tensor.info.shape
                val top = tensor.floatBuffer.let { b -> FloatArray(b.remaining()).also { b.get(it) } }
                return Answer(best, top, if (shape.isNotEmpty()) shape.last().toInt() else 0)
            }
        } finally {
            inputs.values.forEach { it.close() }
        }
    }

    companion object {
        private const val CELL = 16L ///< Character cells are kept in 1/16 pixel

        private const val CLOSE = "、。，．」』）】〉》〕｝］〙〗”’"
        private const val OPEN = "「『（【〈《〔｛［〘〖“‘"
        private const val DOTS = "…‥・"
        private const val SMALL = "ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶㇰㇱㇲㇳㇴㇵㇶㇷㇸㇹㇺㇻㇼㇽㇾㇿ"
        private const val LONG = "ー―─～〜－"
        private const val MARK = "！？♪☆★♥♡※"

        /** The calibration group of a class's text. */
        internal fun groupOf(text: String): Int {
            if (text.codePointCount(0, text.length) != 1) return 0
            val c = text.codePointAt(0)
            listOf(CLOSE, OPEN, DOTS, SMALL, LONG, MARK).forEachIndexed { i, set -> if (set.indexOf(text) >= 0) return i + 1 }
            return if (c < 0x80 || c in 0xFF61..0xFF9F) 7 else 0
        }

        /** Whether the text in the grey picture is darker than its ground (the release's line_dark rule). */
        internal fun dark(grey: IntArray, width: Int, height: Int): Boolean {
            if (width <= 0 || height <= 0) return false
            val border = ArrayList<Int>(2 * width + 2 * height)
            for (x in 0 until width) border += grey[x]
            for (x in 0 until width) border += grey[(height - 1) * width + x]
            for (y in 0 until height) border += grey[y * width]
            for (y in 0 until height) border += grey[y * width + width - 1]
            border.sort()
            val ground = border[border.size / 2]
            val counts = LongArray(256)
            for (v in grey) counts[v]++
            val n = width.toLong() * height
            fun first(k: Long): Int {
                var sum = 0L
                for (v in 0 until 256) {
                    sum += counts[v]
                    if (sum >= k) return v
                }
                return 255
            }
            val lo = first(n * 2 / 100)
            val hi = first(n * 98 / 100)
            val d = max(16, (hi - lo) / 4)
            var darker = 0L
            var lighter = 0L
            for (v in grey) {
                if (v < ground - d) darker++
                if (v > ground + d) lighter++
            }
            return darker > 8 * lighter
        }

        /** Python's rounded integer division, to the nearest with halves away from zero. */
        private fun divRound(a: Long, b: Long): Long = if (a >= 0) (a + b / 2) / b else -((-a + b / 2) / b)

        /** Rounded half to even. */
        private fun roundEven(v: Float): Long = Math.rint(v.toDouble()).toLong()

        /** The source places and the weights of the second for each of [nOut] places resized from [nIn], as OpenCV's INTER_LINEAR works them out. */
        private fun coefficients(nOut: Int, nIn: Int): Pair<IntArray, FloatArray> {
            val scale = 1.0 / (nOut.toDouble() / nIn.toDouble())
            val source = IntArray(nOut)
            val weight = FloatArray(nOut)
            for (i in 0 until nOut) {
                var f = ((i + 0.5) * scale - 0.5).toFloat()
                var s = f.toInt()
                if (s.toFloat() > f) s--
                f -= s.toFloat()
                source[i] = s
                weight[i] = f
            }
            return source to weight
        }
    }
}
