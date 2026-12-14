// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-FileCopyrightText: vita-vn-ocr contributors (https://github.com/bee-san/vita-vn-ocr)
// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.sommepo.furoshiki.ocr

import ai.onnxruntime.OrtEnvironment
import kotlin.math.ceil
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

/** An OCR engine that reads on the device: [MeikiOcr] or [Vocr]. One call at a time. */
interface DeviceOcr : AutoCloseable {
    /**
     * The lines of text in [picture], in reading order. [frameWidth] and [frameHeight] are the
     * size of the whole frame [picture] was cut from, for an engine that reads a frame at a size
     * of its own.
     */
    fun read(picture: OcrPicture, frameWidth: Int = picture.width, frameHeight: Int = picture.height): List<MeikiOcr.Line>
}

/**
 * VOCR6 on its own, as vita-vn-ocr's release reads a region: textspot8 ([Spotter]) finds the lines
 * and VOCR6 ([VocrReader]) reads the horizontal ones. A frame larger than 1280 by 720 is read
 * scaled down to fit, never up. Vertical lines are passed by: meikiocr reads those. The same as the
 * desktop's `shared/ocr/vocr_ocr.cpp`.
 */
class Vocr(spotter: ByteArray, reader: ByteArray, threads: Int = 2) : DeviceOcr {
    private val environment = OrtEnvironment.getEnvironment()
    private val spotter = Spotter(spotter, environment, threads)
    private val reader = try {
        VocrReader(reader, environment, threads)
    } catch (e: Exception) {
        this.spotter.close()
        throw e
    }

    override fun close() {
        spotter.close()
        reader.close()
    }

    @Synchronized
    override fun read(picture: OcrPicture, frameWidth: Int, frameHeight: Int): List<MeikiOcr.Line> {
        val fw = if (frameWidth > 0) frameWidth else picture.width
        val fh = if (frameHeight > 0) frameHeight else picture.height
        val fit = minOf(1.0, FIT_WIDTH.toDouble() / fw, FIT_HEIGHT.toDouble() / fh)
        val width = (picture.width * fit).roundToInt().coerceIn(1, Spotter.MAX_SIDE)
        val height = (picture.height * fit).roundToInt().coerceIn(1, Spotter.MAX_SIDE)
        val grey = greyAt(picture, width, height)
        val scale = spotter.scaleOf((fw * fit).roundToInt(), (fh * fit).roundToInt())
        val boxes = spotter.spot(grey, width, height, scale)
        // Back to the picture's pixels.
        val kx = picture.width.toDouble() / width
        val ky = picture.height.toDouble() / height
        val out = ArrayList<MeikiOcr.Line>()
        for (box in boxes) {
            if (box.vertical) continue
            val cut = IntArray(box.w * box.h)
            for (y in 0 until box.h) System.arraycopy(grey, (box.y + y) * width + box.x, cut, y * box.w, box.w)
            val line = reader.readGrey(cut, box.w, box.h, box.dark) ?: continue
            if (line.glyphs.isEmpty()) continue
            val glyphs = line.glyphs.map { g ->
                val left = floor((box.x + g.left) * kx).toInt()
                val top = floor((box.y + g.top) * ky).toInt()
                MeikiOcr.Glyph(
                    g.text, left, top,
                    max(left + 1, ceil((box.x + g.right) * kx).toInt()),
                    max(top + 1, ceil((box.y + g.bottom) * ky).toInt()),
                    g.confidence,
                )
            }
            out += MeikiOcr.Line(line.text, glyphs, upright = false)
        }
        return out
    }

    companion object {
        /** The size a frame is read at, at most (vita-vn-ocr's own). */
        const val FIT_WIDTH = 1280
        const val FIT_HEIGHT = 720

        /**
         * The grey of [picture] ((77 R + 150 G + 29 B) >> 8, as VOCR's own), made [width] by
         * [height] by the mean of the pixels each new one covers.
         */
        internal fun greyAt(picture: OcrPicture, width: Int, height: Int): IntArray {
            val pw = picture.width
            val ph = picture.height
            val grey = IntArray(pw * ph) { i ->
                val p = picture.pixels[i]
                (77 * ((p shr 16) and 0xFF) + 150 * ((p shr 8) and 0xFF) + 29 * (p and 0xFF)) shr 8
            }
            if (width == pw && height == ph) return grey
            val sx = pw.toDouble() / width
            val sy = ph.toDouble() / height
            val out = IntArray(width * height)
            for (y in 0 until height) {
                val y0 = floor(y * sy).toInt()
                val y1 = max(y0 + 1, min(ph, ceil((y + 1) * sy).toInt()))
                for (x in 0 until width) {
                    val x0 = floor(x * sx).toInt()
                    val x1 = max(x0 + 1, min(pw, ceil((x + 1) * sx).toInt()))
                    var sum = 0
                    for (v in y0 until y1) for (u in x0 until x1) sum += grey[v * pw + u]
                    val count = (y1 - y0) * (x1 - x0)
                    out[y * width + x] = (sum + count / 2) / count
                }
            }
            return out
        }
    }
}
