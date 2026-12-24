// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.view.View
import android.view.ViewGroup

/**
 * Keys side by side, as wide together as the view, in as many rows as their words need: one row on
 * a wide screen, two or three on an upright phone, so that no word is cut. The rows are filled
 * evenly, and what is left of a row is shared by its keys.
 */
class KeyRows(context: Context, keyHeight: Int, private val gap: Int) : ViewGroup(context) {
    var keyHeight = keyHeight
        set(value) {
            field = value
            requestLayout()
        }
    private var rows: List<List<View>> = emptyList()

    override fun onMeasure(widthSpec: Int, heightSpec: Int) {
        val width = MeasureSpec.getSize(widthSpec)
        val inside = (width - paddingLeft - paddingRight).coerceAtLeast(1)
        val shown = (0 until childCount).map { getChildAt(it) }.filter { it.visibility != GONE }
        val free = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED)
        val tall = MeasureSpec.makeMeasureSpec(keyHeight, MeasureSpec.EXACTLY)
        val wants = shown.map { it.measure(free, tall); it.measuredWidth.coerceAtMost(inside) }
        rows = rowsOf(wants, inside, gap).map { row -> row.map { shown[it] } }
        var at = 0
        for (row in rows) {
            val spare = inside - gap * (row.size - 1) - row.indices.sumOf { wants[at + it] }
            row.forEachIndexed { index, view ->
                val share = spare / row.size + if (index < spare % row.size) 1 else 0
                view.measure(MeasureSpec.makeMeasureSpec(wants[at + index] + share, MeasureSpec.EXACTLY), tall)
            }
            at += row.size
        }
        val height = rows.size * keyHeight + (rows.size - 1).coerceAtLeast(0) * gap
        setMeasuredDimension(width, height + paddingTop + paddingBottom)
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        var y = paddingTop
        for (row in rows) {
            var x = paddingLeft
            for (view in row) {
                view.layout(x, y, x + view.measuredWidth, y + keyHeight)
                x += view.measuredWidth + gap
            }
            y += keyHeight + gap
        }
    }

    companion object {
        /** Which of the keys [wants] wide go in which row of [width]: the fewest rows, then the most even ones. */
        fun rowsOf(wants: List<Int>, width: Int, gap: Int): List<List<Int>> {
            fun fill(limit: Int): List<List<Int>> {
                val rows = ArrayList<ArrayList<Int>>()
                var used = 0
                wants.forEachIndexed { index, want ->
                    if (rows.isEmpty() || used + gap + want > limit) {
                        rows += arrayListOf(index)
                        used = want
                    } else {
                        rows.last() += index
                        used += gap + want
                    }
                }
                return rows
            }
            val fewest = fill(width)
            if (fewest.size < 2) return fewest
            var low = wants.max()
            var high = width
            while (low < high) {
                val middle = (low + high) / 2
                if (fill(middle).size <= fewest.size) high = middle else low = middle + 1
            }
            return fill(high)
        }
    }
}
