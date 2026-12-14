// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-FileCopyrightText: vita-vn-ocr contributors (https://github.com/bee-san/vita-vn-ocr)
// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.sommepo.furoshiki.ocr

import ai.onnxruntime.OnnxTensor
import ai.onnxruntime.OnnxJavaType
import ai.onnxruntime.OrtEnvironment
import ai.onnxruntime.OrtSession
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.max
import kotlin.math.min

/**
 * textspot8, vita-vn-ocr's line spotter (release v0.5.1-onnx.2), through ONNX Runtime: the lines
 * of a grey picture, each a box with its orientation, whether its text is darker than its ground,
 * its kind (dialogue, name, choice, interface) and its block, in reading order. A port of that
 * release's reference pipeline (vocr_onnx.py, GPL-3.0), the same as the desktop's
 * `shared/ocr/textspot.cpp`. The model is vita-vn-ocr's, for non-commercial use only: downloaded
 * from its release, never packaged.
 */
class Spotter(model: ByteArray, private val environment: OrtEnvironment, threads: Int) : AutoCloseable {
    /** A line: its box in the grey picture's pixels, and what the spotter says of it. */
    data class Box(
        val x: Int,
        val y: Int,
        val w: Int,
        val h: Int,
        val vertical: Boolean,
        val conf: Int = 0,
        val dark: Boolean = false,
        val block: Int = 0,
        val tag: Int = 0,
        val tconf: Int = 0,
    )

    private val session: OrtSession
    private val tags: Int
    private val halfAbove: Int
    private val halfAboveH: Int
    private val confMin: Int
    private val minCells: Int
    private val stride: Int

    init {
        val options = OrtSession.SessionOptions()
        options.setOptimizationLevel(OrtSession.SessionOptions.OptLevel.ALL_OPT)
        options.setIntraOpNumThreads(threads)
        options.setInterOpNumThreads(1)
        options.addConfigEntry("session.intra_op.allow_spinning", "0")
        options.addConfigEntry("session.inter_op.allow_spinning", "0")
        session = environment.createSession(model, options)
        val meta = session.metadata.customMetadata
        if (meta["vocr.kind"].orEmpty().trim('"') != "spotter") {
            session.close()
            throw IllegalArgumentException("not VOCR's spotter")
        }
        fun number(key: String, fallback: Int) = meta[key]?.trim()?.toIntOrNull() ?: fallback
        tags = number("vocr.tags", 4)
        halfAbove = number("vocr.half_above", 480)
        halfAboveH = number("vocr.half_above_h", 0)
        confMin = number("vocr.conf_min", 1)
        minCells = number("vocr.min_cells", 2)
        stride = number("vocr.map_stride", 4)
        if (tags !in 0..16 || stride <= 0) {
            session.close()
            throw IllegalArgumentException("the spotter's settings are out of range")
        }
    }

    override fun close() = session.close()

    /** 2 where a frame of this size is spotted at half size, else 1. */
    fun scaleOf(frameWidth: Int, frameHeight: Int): Int {
        val wide = halfAbove > 0 && frameWidth > halfAbove
        val tall = halfAboveH > 0 && frameHeight > halfAboveH
        return if (wide || tall) 2 else 1
    }

    /** The lines of [grey] ([width] by [height], 0 to 255), spotted at [scale] (1, or 2 for half size). */
    fun spot(grey: IntArray, width: Int, height: Int, scale: Int): List<Box> {
        require(width in 1..MAX_SIDE && height in 1..MAX_SIDE && grey.size >= width * height) { "the spotter reads 1 to $MAX_SIDE pixels a side" }
        val f = if (scale == 2) 2 else 1
        val size = IntArray(2)
        val input = if (f == 2) halve(grey, width, height, size) else grey.also { size[0] = width; size[1] = height }
        val xw = size[0]
        val xh = size[1]
        val bytes = ByteBuffer.allocateDirect(xw * xh).order(ByteOrder.nativeOrder())
        for (i in 0 until xw * xh) bytes.put(input[i].toByte())
        bytes.rewind()
        val head: ByteArray
        val hn: Int
        val wn: Int
        OnnxTensor.createTensor(environment, bytes, longArrayOf(1, 1, xh.toLong(), xw.toLong()), OnnxJavaType.UINT8).use { tensor ->
            session.run(mapOf("grey" to tensor), setOf("head")).use { result ->
                val out = result.get(0) as OnnxTensor
                val shape = out.info.shape
                require(shape.size == 4 && shape[1] == (16 + 4 * tags).toLong()) { "the spotter's answer has another shape" }
                hn = shape[2].toInt()
                wn = shape[3].toInt()
                val buffer = out.byteBuffer
                head = ByteArray(buffer.remaining()).also { buffer.get(it) }
            }
        }

        // The decode's maps at the head's stride: K (kernel), O (orientation), A1 and A2 (the line's
        // edges across), then one map per kind. The head has each for the four cells of a 2 x 2.
        val planes = 4 + tags
        val mh = min(2 * hn, (xh + 3) / 4)
        val mw = min(2 * wn, (xw + 3) / 4)
        val maps = IntArray(planes * mh * mw)
        fun mapIndex(plane: Int, y: Int, x: Int) = (plane * mh + y) * mw + x
        fun headAt(channel: Int, y: Int, x: Int) = head[(channel * hn + y) * wn + x].toInt()
        for (dy in 0 until 2) for (dx in 0 until 2) {
            var i = 0
            while (i < hn && 2 * i + dy < mh) {
                var j = 0
                while (j < wn && 2 * j + dx < mw) {
                    for (c in 0 until 4) maps[mapIndex(c, 2 * i + dy, 2 * j + dx)] = headAt(4 * (2 * dy + dx) + c, i, j)
                    for (t in 0 until tags) maps[mapIndex(4 + t, 2 * i + dy, 2 * j + dx)] = headAt(16 + tags * (2 * dy + dx) + t, i, j)
                    j++
                }
                i++
            }
        }

        // Each 4-connected part of the kernel map is a line.
        class Candidate(val key: LongArray, val box: Box)
        val found = ArrayList<Candidate>()
        val seen = BooleanArray(mh * mw)
        val cells = ArrayList<Int>()
        val stack = ArrayDeque<Int>()
        val s = stride
        for (y0 in 0 until mh) for (x0 in 0 until mw) {
            if (seen[y0 * mw + x0] || maps[mapIndex(0, y0, x0)] <= 0) continue
            cells.clear()
            stack.clear()
            stack.addLast(y0 * mw + x0)
            seen[y0 * mw + x0] = true
            while (stack.isNotEmpty()) {
                val at = stack.removeLast()
                cells += at
                val y = at / mw
                val x = at % mw
                for ((ny, nx) in arrayOf(y - 1 to x, y + 1 to x, y to x - 1, y to x + 1)) {
                    if (ny in 0 until mh && nx in 0 until mw && !seen[ny * mw + nx] && maps[mapIndex(0, ny, nx)] > 0) {
                        seen[ny * mw + nx] = true
                        stack.addLast(ny * mw + nx)
                    }
                }
            }
            val n = cells.size.toLong()
            if (n < minCells) continue
            var sumK = 0L
            var sumO = 0L
            for (c in cells) {
                sumK += maps[mapIndex(0, c / mw, c % mw)]
                sumO += maps[mapIndex(1, c / mw, c % mw)]
            }
            val conf = (sumK / n).toInt()
            if (conf < confMin) continue
            val vertical = sumO > 0
            var nearSum = 0L
            var farSum = 0L
            var alongMin = Int.MAX_VALUE
            var alongMax = -1
            for (c in cells) {
                val y = c / mw
                val x = c % mw
                val across = if (vertical) x else y
                val along = if (vertical) y else x
                val c2 = 2L * s * across + s - 1
                nearSum += c2 - maps[mapIndex(2, y, x)]
                farSum += c2 + maps[mapIndex(3, y, x)]
                alongMin = min(alongMin, along)
                alongMax = max(alongMax, along)
            }
            val nearEdge = Math.floorDiv(f * nearSum, 2 * n)
            val farEdge = -Math.floorDiv(-(f * farSum), 2 * n)
            val lo = f.toLong() * s * alongMin
            val hi = f.toLong() * s * (alongMax + 1)
            val across = farEdge - nearEdge
            if (across < MIN_ACROSS * f) continue
            val pad = max(PAD_MIN.toLong(), (across * PAD_PERCENT + 50) / 100)
            var bx0: Long
            var bx1: Long
            var by0: Long
            var by1: Long
            if (vertical) {
                bx0 = nearEdge - pad; bx1 = farEdge + pad; by0 = lo - pad; by1 = hi + pad
            } else {
                bx0 = lo - pad; bx1 = hi + pad; by0 = nearEdge - pad; by1 = farEdge + pad
            }
            bx0 = max(0L, bx0); by0 = max(0L, by0)
            bx1 = min(width.toLong(), bx1); by1 = min(height.toLong(), by1)
            if (bx1 <= bx0 || by1 <= by0) continue
            // Its kind: the one with the largest sum, none (0) where no sum is above 0.
            val scores = LongArray(tags + 1)
            for (t in 0 until tags) {
                var sum = 0L
                for (c in cells) sum += maps[mapIndex(4 + t, c / mw, c % mw)]
                scores[t + 1] = sum
            }
            var tag = 0
            for (c in 1 until scores.size) if (scores[c] > scores[tag]) tag = c
            var tconf = 0
            if (scores.size > 1) {
                var second = Long.MIN_VALUE
                for (c in scores.indices) if (c != tag) second = max(second, scores[c])
                tconf = min(TCONF_MAX.toLong(), Math.floorDiv(scores[tag] - second, n)).toInt()
            }
            val box = Box(bx0.toInt(), by0.toInt(), (bx1 - bx0).toInt(), (by1 - by0).toInt(), vertical, conf, false, 0, tag, tconf)
            val key = longArrayOf(
                -conf.toLong(), -n, if (vertical) 1 else 0, box.y.toLong(), box.x.toLong(), box.h.toLong(), box.w.toLong(), tag.toLong(),
                box.x.toLong(), box.y.toLong(), box.w.toLong(), box.h.toLong(), if (vertical) 1 else 0, conf.toLong(), tag.toLong(), tconf.toLong(),
            )
            found += Candidate(key, box)
        }
        found.sortWith { a, b -> compareKeys(a.key, b.key) }
        val out = ArrayList<Box>()
        for (c in found.take(BOX_MAX)) {
            val b = c.box
            val cut = IntArray(b.w * b.h)
            for (y in 0 until b.h) System.arraycopy(grey, (b.y + y) * width + b.x, cut, y * b.w, b.w)
            out += b.copy(dark = VocrReader.dark(cut, b.w, b.h))
        }
        return groupAndOrder(out)
    }

    companion object {
        /** The largest side the spotter reads. */
        const val MAX_SIDE = 2048

        // The decode's constants (vocr_onnx.py): at most 64 boxes, a box padded by 18% of its size
        // across (at least 2 pixels), at least 4 pixels across, a kind's confidence at most 127.
        private const val BOX_MAX = 64
        private const val PAD_PERCENT = 18
        private const val PAD_MIN = 2
        private const val MIN_ACROSS = 4
        private const val TCONF_MAX = 127

        private fun compareKeys(a: LongArray, b: LongArray): Int {
            for (i in a.indices) {
                val c = a[i].compareTo(b[i])
                if (c != 0) return c
            }
            return 0
        }

        private fun compareInts(a: IntArray, b: IntArray): Int {
            for (i in a.indices) {
                val c = a[i].compareTo(b[i])
                if (c != 0) return c
            }
            return 0
        }

        /** [grey] at half size, each pixel the rounded mean of a 2 x 2 (the last row and column repeated); its size in [size]. */
        internal fun halve(grey: IntArray, width: Int, height: Int, size: IntArray): IntArray {
            val hw = (width + 1) / 2
            val hh = (height + 1) / 2
            size[0] = hw
            size[1] = hh
            fun at(x: Int, y: Int) = grey[min(y, height - 1) * width + min(x, width - 1)]
            return IntArray(hw * hh) { i ->
                val x = i % hw
                val y = i / hw
                (at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1) + 2) shr 2
            }
        }

        /**
         * Two boxes of one line block: one kind, one orientation, overlapping along the line, a gap
         * across it at most the larger size across, sizes across within 3 : 2.
         */
        private fun joins(a: Box, b: Box): Boolean {
            if (a.tag != b.tag || a.vertical != b.vertical) return false
            val overlap: Int
            val gap: Int
            val sa: Int
            val sb: Int
            if (a.vertical) {
                overlap = min(a.y + a.h, b.y + b.h) - max(a.y, b.y)
                gap = max(a.x, b.x) - min(a.x + a.w, b.x + b.w)
                sa = a.w
                sb = b.w
            } else {
                overlap = min(a.x + a.w, b.x + b.w) - max(a.x, b.x)
                gap = max(a.y, b.y) - min(a.y + a.h, b.y + b.h)
                sa = a.h
                sb = b.h
            }
            return overlap > 0 && gap <= max(sa, sb) && 2 * max(sa, sb) <= 3 * min(sa, sb)
        }

        /** The boxes of a block in reading order: rows (columns for vertical text) that overlap by half, each read along. */
        private fun orderBlock(members: List<Box>): List<Box> {
            val vertical = members.first().vertical
            val sorted = if (vertical) {
                members.sortedWith { a, b -> compareInts(intArrayOf(-(a.x + a.w), a.y, a.x, a.w, a.h), intArrayOf(-(b.x + b.w), b.y, b.x, b.w, b.h)) }
            } else {
                members.sortedWith { a, b -> compareInts(intArrayOf(a.y, a.x, a.h, a.w), intArrayOf(b.y, b.x, b.h, b.w)) }
            }
            fun lo(b: Box) = if (vertical) b.x else b.y
            fun size(b: Box) = if (vertical) b.w else b.h
            val byRow = Comparator<Box> { a, b ->
                if (vertical) compareInts(intArrayOf(a.y, -(a.x + a.w), a.h, a.w), intArrayOf(b.y, -(b.x + b.w), b.h, b.w))
                else compareInts(intArrayOf(a.x, a.y, a.h, a.w), intArrayOf(b.x, b.y, b.h, b.w))
            }
            val out = ArrayList<Box>()
            val run = ArrayList<Box>()
            fun flush() {
                out += run.sortedWith(byRow)
                run.clear()
            }
            for (it in sorted) {
                if (run.isNotEmpty()) {
                    val f = run.first()
                    val overlap = min(lo(it) + size(it), lo(f) + size(f)) - max(lo(it), lo(f))
                    if (2 * overlap >= min(size(it), size(f))) {
                        run += it
                        continue
                    }
                    flush()
                }
                run += it
            }
            flush()
            return out
        }

        /** The boxes joined into blocks, the blocks in reading order, each box with its block's number. */
        internal fun groupAndOrder(input: List<Box>): List<Box> {
            fun whole(b: Box) = intArrayOf(b.x, b.y, b.w, b.h, if (b.vertical) 1 else 0, b.conf, if (b.dark) 1 else 0, b.tag, b.tconf)
            val boxes = input.sortedWith { a, b -> compareInts(whole(a), whole(b)) }
            val n = boxes.size
            val parent = IntArray(n) { it }
            fun find(start: Int): Int {
                var a = start
                while (parent[a] != a) {
                    parent[a] = parent[parent[a]]
                    a = parent[a]
                }
                return a
            }
            for (i in 0 until n) for (j in i + 1 until n) {
                if (joins(boxes[i], boxes[j])) {
                    val ri = find(i)
                    val rj = find(j)
                    if (ri != rj) parent[max(ri, rj)] = min(ri, rj)
                }
            }
            class Group(val members: ArrayList<Box> = ArrayList()) {
                lateinit var bound: Box
                var ordered: List<Box> = emptyList()
            }
            val groups = ArrayList<Group>()
            val groupOf = IntArray(n) { -1 }
            for (i in 0 until n) {
                val root = find(i)
                if (groupOf[root] < 0) {
                    groupOf[root] = groups.size
                    groups += Group()
                }
                groups[groupOf[root]].members += boxes[i]
            }
            for (g in groups) {
                val x0 = g.members.minOf { it.x }
                val y0 = g.members.minOf { it.y }
                val x1 = g.members.maxOf { it.x + it.w }
                val y1 = g.members.maxOf { it.y + it.h }
                g.bound = Box(x0, y0, x1 - x0, y1 - y0, g.members.first().vertical, tag = g.members.first().tag)
                g.ordered = orderBlock(g.members)
            }
            val byTop = groups.sortedWith { a, b ->
                compareInts(intArrayOf(a.bound.y, a.bound.x, a.bound.h, a.bound.w, a.bound.tag), intArrayOf(b.bound.y, b.bound.x, b.bound.h, b.bound.w, b.bound.tag))
            }
            // Blocks in rows that overlap by half, each row read from the left (from the right where
            // all of it is vertical).
            val ordered = ArrayList<Group>()
            val run = ArrayList<Group>()
            fun flush() {
                val allVertical = run.all { it.bound.vertical }
                ordered += run.sortedWith { a, b ->
                    val p = a.bound
                    val q = b.bound
                    if (allVertical) compareInts(intArrayOf(-(p.x + p.w), p.y, p.h, p.w, p.tag), intArrayOf(-(q.x + q.w), q.y, q.h, q.w, q.tag))
                    else compareInts(intArrayOf(p.x, p.y, p.h, p.w, p.tag), intArrayOf(q.x, q.y, q.h, q.w, q.tag))
                }
                run.clear()
            }
            for (g in byTop) {
                if (run.isNotEmpty()) {
                    val f = run.first().bound
                    val b = g.bound
                    val overlap = min(b.y + b.h, f.y + f.h) - max(b.y, f.y)
                    if (2 * overlap >= min(b.h, f.h)) {
                        run += g
                        continue
                    }
                    flush()
                }
                run += g
            }
            if (run.isNotEmpty()) flush()
            val out = ArrayList<Box>()
            for ((k, g) in ordered.withIndex()) for (b in g.ordered) out += b.copy(block = k)
            return out
        }
    }
}
