// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.mining

import android.graphics.Bitmap

/** Removes the black bars the screen layout leaves around the game picture. */
object Letterbox {
    /** Left, top, right (exclusive), bottom (exclusive). */
    data class Bounds(val left: Int, val top: Int, val right: Int, val bottom: Int) {
        val width get() = right - left
        val height get() = bottom - top
    }

    /**
     * The picture without its pure-black border rows and columns. A picture that is mostly black
     * (a fade, a dark scene) is left whole rather than cropped to a sliver.
     */
    fun bounds(pixels: IntArray, width: Int, height: Int): Bounds {
        val full = Bounds(0, 0, width, height)
        if (width <= 0 || height <= 0 || pixels.size < width * height) return full

        fun rowBlack(y: Int): Boolean {
            val base = y * width
            for (x in 0 until width) if (pixels[base + x] and 0x00FFFFFF != 0) return false
            return true
        }

        fun columnBlack(x: Int, top: Int, bottom: Int): Boolean {
            for (y in top until bottom) if (pixels[y * width + x] and 0x00FFFFFF != 0) return false
            return true
        }

        var top = 0
        while (top < height && rowBlack(top)) top++
        if (top == height) return full
        var bottom = height
        while (bottom > top && rowBlack(bottom - 1)) bottom--
        var left = 0
        while (left < width && columnBlack(left, top, bottom)) left++
        var right = width
        while (right > left && columnBlack(right - 1, top, bottom)) right--

        val trimmed = Bounds(left, top, right, bottom)
        val keepsEnough =
            trimmed.width.toLong() * trimmed.height * 10 >= width.toLong() * height * 3
        return if (keepsEnough) trimmed else full
    }

    /**
     * The largest rectangle of the shape [across]:[down] in the middle of [bounds]: the sides cut
     * off a picture wider than that shape, the top and bottom off one taller. [bounds] itself when
     * the shape is not a ratio or already fits within a pixel.
     */
    fun cropTo(bounds: Bounds, across: Int, down: Int): Bounds {
        if (across <= 0 || down <= 0 || bounds.width <= 0 || bounds.height <= 0) return bounds
        val width = bounds.width.toLong()
        val height = bounds.height.toLong()
        return if (width * down > height * across) {
            val cut = (height * across / down).toInt()
            if (width - cut <= 1) bounds
            else (bounds.left + ((width - cut) / 2).toInt()).let { Bounds(it, bounds.top, it + cut, bounds.bottom) }
        } else {
            val cut = (width * down / across).toInt()
            if (height - cut <= 1) bounds
            else (bounds.top + ((height - cut) / 2).toInt()).let { Bounds(bounds.left, it, bounds.right, it + cut) }
        }
    }

    /** A ratio as the settings write it ("16:9") as its two numbers; null for anything else. */
    fun parseRatio(text: String): Pair<Int, Int>? {
        val parts = text.split(':')
        if (parts.size != 2) return null
        val across = parts[0].trim().toIntOrNull() ?: return null
        val down = parts[1].trim().toIntOrNull() ?: return null
        return if (across in 1..100 && down in 1..100) Pair(across, down) else null
    }

    /** The black bars cut off, then the middle of the ratio in [crop] kept where it is one. */
    fun forCard(pixels: IntArray, width: Int, height: Int, crop: String): Bounds {
        val trimmed = bounds(pixels, width, height)
        val ratio = parseRatio(crop) ?: return trimmed
        return cropTo(trimmed, ratio.first, ratio.second)
    }

    /** [bitmap] cropped as [forCard] says; the same object when there is nothing to remove. */
    fun trim(bitmap: Bitmap, crop: String = "bars"): Bitmap {
        val width = bitmap.width
        val height = bitmap.height
        val pixels = IntArray(width * height)
        bitmap.getPixels(pixels, 0, width, 0, 0, width, height)
        val b = forCard(pixels, width, height, crop)
        if (b.width == width && b.height == height) return bitmap
        return Bitmap.createBitmap(bitmap, b.left, b.top, b.width, b.height)
    }
}
