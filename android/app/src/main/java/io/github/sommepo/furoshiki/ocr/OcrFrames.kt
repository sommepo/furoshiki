// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.graphics.Bitmap
import android.graphics.Rect
import android.view.SurfaceView
import io.github.sommepo.furoshiki.GameNative
import io.github.sommepo.furoshiki.reader.Console
import io.github.sommepo.furoshiki.reader.ReaderNative
import io.github.sommepo.furoshiki.reader.ui.ReaderHost

/**
 * What a copy of the picture holds, in the whole copy's own pixels: its size, and where the game's
 * screens are in it, the upper one (or the only one) and the lower one of a console with two; null
 * for one that is not shown.
 */
class OcrLayout(
    val width: Int, val height: Int, private val upper: Rect?, private val lower: Rect? = null,
    /** Where the lower screen's own surface goes in the copy, when it is on a display of its own. */
    val second: Rect? = null,
) {
    fun picture(screen: Int): Rect? = if (screen == 1) lower else upper

    /** The screens that are shown. */
    val screens: List<Int> get() = listOf(0, 1).filter { picture(it) != null }
}

/**
 * Where OCR takes its pictures from ([OcrSource]): the game's own surface when Furoshiki plays it,
 * or a capture of the screen when another app does (companion/ScreenCapture).
 */
interface OcrFrames {
    /** The whole picture's size, in its own pixels; 0 while there is none. */
    val width: Int
    val height: Int

    /** A copy of the whole picture at most [maxWidth] wide, or null; [done] on the main thread. */
    fun copy(maxWidth: Int, done: (Bitmap?) -> Unit)

    /** Where the game's picture is in the whole, in its pixels; null while there is none. */
    fun picture(): Rect?

    /**
     * What a copy is to hold now, with the lower screen of a console with two when [lower]; null
     * while there is no picture. [across]: two surfaces side by side, to be looked at on a wide
     * screen, not one over the other, where OCR has the most of each.
     */
    fun layout(lower: Boolean, across: Boolean = false): OcrLayout? = picture()?.let { OcrLayout(width, height, it) }

    /** A copy of what [layout] says. */
    fun copy(maxWidth: Int, layout: OcrLayout, done: (Bitmap?) -> Unit) = copy(maxWidth, done)

    /** Where the game's sound is now, for a card's audio; -1 where nothing records it. */
    fun audioPosition(): Long = -1L

    /** Sample rate of [audioPosition], in frames per second. */
    fun audioSampleRate(): Int = 48_000
}

/** The game's surface in Furoshiki's own game screen, with the lower screen's where a second display has it ([second]). */
class SurfaceFrames(private val surface: SurfaceView, private val second: () -> SurfaceView? = { null }) : OcrFrames {
    override val width: Int get() = surface.width
    override val height: Int get() = surface.height

    override fun copy(maxWidth: Int, done: (Bitmap?) -> Unit) = ReaderHost.copyFrame(surface, maxWidth, done)

    /** The game's picture on the surface: the upper screen of a console with two. */
    override fun picture(): Rect? {
        val width = surface.width
        val height = surface.height
        if (width <= 0 || height <= 0) return null
        if (Console.TWO_SCREENS) return screenRect(0)
        val values = runCatching { ReaderNative.pictureRect(width, height) }.getOrNull()
        if (values == null || values.size < 6 || values[4] <= values[2] || values[5] <= values[3]) return Rect(0, 0, width, height)
        return Rect(values[2], values[3], values[4], values[5])
    }

    private fun screenRect(screen: Int): Rect? {
        val rects = runCatching { GameNative.screenRects() }.getOrNull() ?: return null
        val at = screen * 4
        if (rects[at + 2] <= 0 || rects[at + 3] <= 0) return null
        return Rect(rects[at], rects[at + 1], rects[at] + rects[at + 2], rects[at + 1] + rects[at + 3])
    }

    override fun layout(lower: Boolean, across: Boolean): OcrLayout? {
        val upper = picture()
        if (!lower || !Console.TWO_SCREENS) return upper?.let { OcrLayout(width, height, it) }
        val under = screenRect(1)
        if (upper == null && under == null) return null
        // One surface has both, unless the lower screen is on a display of its own.
        val own = second()?.takeIf { it.width > 0 && it.height > 0 } ?: return OcrLayout(width, height, upper, under)
        val at = if (across) Rect(width, 0, width + own.width, own.height) else Rect(0, height, own.width, height + own.height)
        return OcrLayout(
            maxOf(width, at.right), maxOf(height, at.bottom), upper,
            under?.let { Rect(it).apply { offset(at.left, at.top) } }, at
        )
    }

    override fun copy(maxWidth: Int, layout: OcrLayout, done: (Bitmap?) -> Unit) {
        val at = layout.second ?: return copy(maxWidth, done)
        val under = second() ?: return done(null)
        val scale = minOf(1f, maxWidth.toFloat() / layout.width)
        fun sized(value: Int) = (value * scale).toInt().coerceAtLeast(1)
        ReaderHost.copyFrame(surface, sized(surface.width)) { first ->
            if (first == null) return@copyFrame done(null)
            ReaderHost.copyFrame(under, sized(under.width)) { other ->
                if (other == null) {
                    first.recycle()
                    return@copyFrame done(null)
                }
                val both = Bitmap.createBitmap(sized(layout.width), sized(layout.height), Bitmap.Config.ARGB_8888)
                val canvas = android.graphics.Canvas(both)
                canvas.drawBitmap(first, 0f, 0f, null)
                canvas.drawBitmap(other, at.left * scale, at.top * scale, null)
                first.recycle()
                other.recycle()
                done(both)
            }
        }
    }

    override fun audioPosition(): Long = runCatching { ReaderNative.audioPosition() }.getOrDefault(-1L)

    override fun audioSampleRate(): Int = runCatching { ReaderNative.audioSampleRate() }.getOrDefault(48_000)
}
