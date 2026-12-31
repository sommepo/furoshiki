// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Typeface
import io.github.sommepo.furoshiki.reader.NativeLogic
import java.io.File
import kotlin.math.roundToInt

/**
 * Generates fallback console-styled game spines when real spine artwork is unavailable, matching
 * desktop `MadeSpine` (`home/src/shelf_page.inc`). Each spine has a top band with the console
 * name in plain type, a vertically set title (matching Japanese book spines), and the game serial
 * at the bottom. Uses only colours, bands, and plain typography without manufacturer logos,
 * wordmarks, or rating marks. Cached beside real spines as `<ID>.drawn.png`, and superseded when
 * real artwork is found.
 */
object Spines {
    private class Style(
        val shape: Float, // width to height, as the real case's spine
        val body: Int, val ink: Int,
        val band: Int, val bandInk: Int, val bandShare: Float,
        val name: String,
        val rule: Int, // a divider under the band; transparent: none
        val foot: Int, val footInk: Int,
        val serial: Boolean,
    )

    /** By the app's console key, from the table that the desktop draws from too. */
    private fun styleOf(key: String): Style? {
        val said = NativeLogic.spineStyle(key) ?: return null
        return Style(said[0] / 1000f, said[1], said[2], said[3], said[4], said[5] / 1000f, NativeLogic.spineName(key),
            said[6], said[7], said[8], said[9] == 1)
    }

    private const val HEIGHT = 1000
    private const val RULE = 8f
    /** Drawing format version; incrementing it forces existing generated spines to be redrawn. */
    private const val DRAWING = 2

    /** Path to the generated spine image for a game. */
    fun fileOf(context: Context, key: String, id: String) =
        File(Places.console(context, key, "spines"), "${Covers.safeId(id)}.drawn.png")

    /**
     * Writes a drawn spine into a game's [entry] for the page: its path, and when it was drawn, as
     * the page keeps showing its loaded copy of a file that was drawn again under the same name.
     */
    fun put(entry: org.json.JSONObject, file: File) {
        entry.put("drawn", file.path).put("drawn_at", file.lastModified())
    }

    /**
     * Returns the generated spine image for a game, creating or regenerating it when missing or
     * when [title] or [DRAWING] changed. Returns null for consoles without a spine style (a PC engine).
     */
    fun drawn(context: Context, key: String, id: String, title: String): File? {
        val style = styleOf(key) ?: return null
        val file = fileOf(context, key, id)
        val said = File(file.path + ".title")
        val name = shelfName(title)
        // Drawn again when the title or this drawing changes (DRAWING).
        val stamp = "$DRAWING|$name"
        if (file.isFile && said.isFile && runCatching { said.readText() }.getOrNull() == stamp) return file
        val serial = if (id.startsWith("LINES-")) "" else id
        val picture = draw(context, style, name, serial)
        val partial = File(file.path + ".new")
        return try {
            file.parentFile?.mkdirs()
            val ok = partial.outputStream().use { picture.compress(Bitmap.CompressFormat.PNG, 100, it) } &&
                partial.renameTo(file)
            if (ok) {
                said.writeText(stamp)
                file
            } else {
                partial.delete()
                null
            }
        } catch (_: Exception) {
            partial.delete()
            null
        } finally {
            picture.recycle()
        }
    }

    /** A title as the shelf says it: without what stands in brackets after it (the desktop's ShelfName). */
    private fun shelfName(title: String): String {
        var name = title.trim()
        val tail = Regex("\\s*(?:[（(][^（()）]*[)）]|\\[[^\\[\\]]*])\\s*$")
        repeat(6) {
            val shorter = name.replace(tail, "").trim()
            if (shorter.isEmpty() || shorter == name) return@repeat
            name = shorter
        }
        return name.replace("_ ", ": ")
    }

    /**
     * The serial as the foot prints it: at its hyphen ("SLPM" over "66302"), else a long one in two
     * (a Vita's "PCSG" over "00488", a 3DS title ID's sixteen figures eight over eight).
     */
    private fun serialLines(serial: String): List<String> {
        val id = serial.uppercase()
        val dash = id.indexOf('-')
        if (dash > 0 && dash < id.lastIndex) return listOf(id.substring(0, dash), id.substring(dash + 1))
        val letters = id.takeWhile { it.isLetter() }
        return when {
            letters.length in 2..5 && id.length > letters.length -> listOf(letters, id.substring(letters.length))
            id.length > 8 -> listOf(id.substring(0, id.length / 2), id.substring(id.length / 2))
            else -> listOf(id)
        }
    }

    private fun hasJapanese(text: String) = text.any { it.code >= 0x2E80 }
    private fun isLatin(c: Char) = c.code in 0x21 until 0x250
    private const val LIES_DOWN = "ー〜～−-—–…‥()（）「」『』【】〈〉《》[]:：;；=＝~"

    private val typefaces = java.util.concurrent.ConcurrentHashMap<String, Typeface>()

    private fun typeface(context: Context, file: String): Typeface =
        typefaces.getOrPut(file) {
            runCatching { Typeface.createFromAsset(context.assets, "front/fonts/$file") }.getOrDefault(Typeface.DEFAULT_BOLD)
        }

    private fun draw(context: Context, style: Style, title: String, serial: String): Bitmap {
        val width = maxOf(40, (HEIGHT * style.shape).roundToInt())
        val picture = Bitmap.createBitmap(width, HEIGHT, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(picture)
        canvas.drawColor(style.body)
        val bold = typeface(context, "ZenKakuGothicNew-Bold.ttf")
        val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = bold }
        var top: Float
        // The console's name, lying down along the band, in plain type, as large as fits.
        val band = HEIGHT * style.bandShare
        if (band > 0) {
            paint.color = style.band
            canvas.drawRect(0f, 0f, width.toFloat(), band, paint)
            var size = width * 0.42f
            paint.textSize = size
            while (size > width * 0.18f && paint.measureText(style.name) > band - 16) {
                size *= 0.93f
                paint.textSize = size
            }
            paint.color = style.bandInk
            canvas.save()
            canvas.translate(width / 2f, band / 2f)
            canvas.rotate(90f)
            val wide = paint.measureText(style.name)
            canvas.drawText(style.name, -wide / 2, -(paint.ascent() + paint.descent()) / 2, paint)
            canvas.restore()
            top = band
            if (Color.alpha(style.rule) > 0) {
                paint.color = style.rule
                canvas.drawRect(0f, band, width.toFloat(), band + RULE, paint)
                top += RULE
            }
        } else {
            // No band: the console's name small at the head, in the title's colour.
            paint.textSize = width * 0.3f
            paint.color = style.ink
            canvas.save()
            canvas.translate(width / 2f, 22f)
            canvas.rotate(90f)
            canvas.drawText(style.name, 0f, width * 0.11f, paint)
            canvas.restore()
            top = 22 + paint.measureText(style.name)
        }
        // The foot: the serial, as on the real ones.
        val foot = if (style.serial) HEIGHT * 0.12f else HEIGHT * 0.05f
        if (Color.alpha(style.foot) > 0) {
            paint.color = style.foot
            canvas.drawRect(0f, HEIGHT - foot, width.toFloat(), HEIGHT.toFloat(), paint)
        }
        if (style.serial && serial.isNotEmpty()) {
            val mono = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                typeface = typeface(context, "IBMPlexMono-Medium.ttf")
                textSize = width * 0.2f
                color = style.footInk
                textAlign = Paint.Align.CENTER
            }
            val lines = serialLines(serial)
            // As large as the widest line lets it be across the spine.
            val widest = lines.maxOf { mono.measureText(it) }
            if (widest > width * 0.9f) mono.textSize *= width * 0.9f / widest
            val step = mono.fontSpacing
            var y = HEIGHT - foot / 2 - step * (lines.size - 1) / 2 - (mono.ascent() + mono.descent()) / 2
            for (line in lines) {
                canvas.drawText(line, width / 2f, y, mono)
                y += step
            }
        }
        // The title, from just under the head to just over the foot, as large as it will fit: each
        // character a cell going down, a run of Latin letters lying on its side.
        val from = top + width * 0.5f
        val until = HEIGHT - foot - width * 0.4f
        val japanese = hasJapanese(title)
        var size = width * (if (japanese) 0.62f else 0.5f)
        paint.textSize = size
        fun cell() = (paint.fontMetrics.descent - paint.fontMetrics.ascent) * 0.92f
        fun runAt(c: Int): Int {
            var run = 0
            while (c + run < title.length && isLatin(title[c + run])) run++
            return run
        }
        fun measure(): Float {
            var length = 0f
            var c = 0
            while (c < title.length) {
                if (title[c].isWhitespace()) { length += cell() * 0.4f; c++; continue }
                val run = runAt(c)
                if (run > 2 || (!japanese && run > 0)) {
                    length += paint.measureText(title, c, c + run) + cell() * 0.15f
                    c += run
                } else {
                    length += cell()
                    c++
                }
            }
            return length
        }
        while (size > width * 0.24f && measure() > until - from) {
            size *= 0.94f
            paint.textSize = size
        }
        paint.color = style.ink
        val cell = cell()
        var y = from
        var c = 0
        canvas.save()
        canvas.clipRect(0f, from, width.toFloat(), until)
        while (c < title.length && y < until) {
            val ch = title[c]
            if (ch.isWhitespace()) { y += cell * 0.4f; c++; continue }
            val run = runAt(c)
            if (run > 2 || (!japanese && run > 0)) {
                val word = title.substring(c, c + run)
                canvas.save()
                canvas.translate(width / 2f, y)
                canvas.rotate(90f)
                canvas.drawText(word, 0f, -(paint.ascent() + paint.descent()) / 2, paint)
                canvas.restore()
                y += paint.measureText(word) + cell * 0.15f
                c += run
                continue
            }
            val text = ch.toString()
            val wide = paint.measureText(text)
            if (ch in LIES_DOWN) {
                canvas.save()
                canvas.translate(width / 2f, y + cell / 2)
                canvas.rotate(90f)
                canvas.drawText(text, -wide / 2, -(paint.ascent() + paint.descent()) / 2, paint)
                canvas.restore()
            } else {
                canvas.drawText(text, width / 2f - wide / 2, y + cell / 2 - (paint.ascent() + paint.descent()) / 2, paint)
            }
            y += cell
            c++
        }
        canvas.restore()
        return picture
    }
}
