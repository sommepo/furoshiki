// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import io.github.sommepo.furoshiki.reader.NativeLogic

/** What text areas look like, small, to say how much of them changed (`Ocr::Signature`, shared/ocr/ocr_watch.h). */
class OcrSignature private constructor(internal val look: ByteArray) {
    companion object {
        private val grid = NativeLogic.ocrGrid()
        val COLUMNS = grid[0]
        val ROWS = grid[1]

        /** Of the parts of [picture] in [areas] (left, top, right and bottom of each, 0 to 1 of it), as one. */
        fun of(picture: OcrPicture, areas: FloatArray) = OcrSignature(NativeLogic.ocrLook(picture.pixels, picture.width, picture.height, areas))
    }
}

/**
 * When a text area is to be read: the detector of the desktop program (`Ocr::Watch`,
 * shared/ocr/ocr_watch.h). Looked at a few times a second with [see]; never reads by itself.
 */
class OcrWatch : AutoCloseable {
    enum class Verdict {
        /** Nothing to do: the area is as it was read, or still changing. */
        WAIT,

        /** The area has begun to change from what was read: what was read there is no longer on screen. */
        CHANGED,

        /** The area changed and stands still: read it now. */
        READ,

        /**
         * The area changed and has been still for a moment, not yet for long enough to read: it
         * may be read ahead, and that read used at [READ] if the area still looks the same ([same]).
         */
        EARLY
    }

    /** 0 once closed: a look or a read that ends after that finds nothing to do. */
    private var watch = NativeLogic.ocrWatchOpen()

    /** When the current change began (same clock as `now`), or -1 while idle. */
    val changeStartedAt: Long @Synchronized get() = if (watch == 0L) -1 else NativeLogic.ocrWatchChangingSince(watch)

    /** Whether the area is changing or settling now: worth looking at more often. */
    val busy: Boolean get() = changeStartedAt >= 0

    /**
     * A look at the area at [now] (milliseconds, any clock that only goes forward). The cells
     * [hidden] says (a layer of the app's own lies over them in the picture) count as unchanged.
     */
    @Synchronized
    fun see(signature: OcrSignature, now: Long, hidden: BooleanArray? = null): Verdict =
        if (watch == 0L) Verdict.WAIT else Verdict.entries[NativeLogic.ocrWatchSee(watch, signature.look, now, hidden)]

    /** Whether [a] and [b] look alike, as two looks at an area that stands still do. */
    @Synchronized
    fun same(a: OcrSignature, b: OcrSignature): Boolean = watch != 0L && NativeLogic.ocrWatchSame(watch, a.look, b.look)

    /** The area is read at its next look, whatever it shows (the areas were changed, the engine too). */
    @Synchronized
    fun forget() {
        if (watch != 0L) NativeLogic.ocrWatchForget(watch)
    }

    @Synchronized
    override fun close() {
        if (watch != 0L) NativeLogic.ocrWatchClose(watch)
        watch = 0
    }
}

/**
 * Exponential backoff for unreachable OCR engines (such as a remote service). Delays retries
 * progressively after failures, notifying once on the first failure and once again on recovery.
 */
class OcrBackoff(private val firstMs: Long = 2000, private val longestMs: Long = 60_000) {
    private var failures = 0
    private var until = 0L
    private var told = false

    /** Returns true if the backoff window has elapsed at [now]. */
    fun mayAsk(now: Long): Boolean = now >= until

    /** Records a failure at [now]. Returns true on the first failure in a streak to trigger a notification. */
    fun failed(now: Long): Boolean {
        val wait = (firstMs shl failures.coerceAtMost(16)).coerceAtMost(longestMs)
        failures++
        until = now + wait
        if (told) return false
        told = true
        return true
    }

    /** Resets backoff on a successful read. Returns true if a failure was previously reported so recovery can be shown. */
    fun answered(): Boolean {
        failures = 0
        until = 0
        val was = told
        told = false
        return was
    }
}
