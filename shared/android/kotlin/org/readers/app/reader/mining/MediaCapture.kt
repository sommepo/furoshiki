// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.mining

import android.content.Context
import android.graphics.Bitmap
import android.media.MediaPlayer
import android.os.Handler
import android.os.Looper
import android.os.Process
import java.io.File
import java.util.concurrent.Executors
import org.readers.app.reader.ReaderNative
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.ReaderLog as Log

/**
 * Screenshots and audio clips of lines, for flashcards.
 *
 * A screenshot of each line is kept for the most recent lines so that a card made from the
 * backlog shows the scene of that line rather than the current one. Audio comes from the core's
 * history of emulated output: everything the game played, not an isolated voice track.
 *
 * Main thread unless noted; encoding and file work run on a background thread.
 */
class MediaCapture(context: Context, private val settings: ReaderSettings) : CardMedia {
    /**
     * Copies the game picture into a bitmap no wider than the given width and passes it (or null)
     * to the callback on the main thread. Provided by the emulation screen while it is visible.
     */
    var frameSource: ((maxWidth: Int, callback: (Bitmap?) -> Unit) -> Unit)? = null

    /**
     * Where a frame source captures the whole screen, the picture for a card made now: the same,
     * with the app's own windows over the game taken out of sight while it is copied. Null where
     * [frameSource] already copies the game's picture alone.
     */
    var cleanFrameSource: ((maxWidth: Int, callback: (Bitmap?) -> Unit) -> Unit)? = null

    private val main = Handler(Looper.getMainLooper())
    private val background = Executors.newSingleThreadExecutor { r -> Thread(r, "ReaderMedia") }

    /**
     * Encodes the clips kept for the backlog, one at a time and below the game's own threads, so
     * that a line's encoding never competes with the emulator on a slow phone. A card's clip does
     * not wait behind it: it is encoded on [background].
     */
    private val keeping = Executors.newSingleThreadExecutor { r ->
        Thread({
            Process.setThreadPriority(Process.THREAD_PRIORITY_BACKGROUND)
            r.run()
        }, "ReaderMediaKeep").apply { priority = Thread.MIN_PRIORITY }
    }
    private val directory = folder(context)
    private val pending = HashMap<Long, Runnable>()
    private val captured = LinkedHashSet<Long>()

    /** The audio of a line, copied out of the history before the history moved on. */
    private class Held(val backlogId: Long, val from: Long, val samples: ShortArray)

    @Volatile
    private var held: Held? = null
    private var holding = -1L

    init {
        // Screenshots of an earlier run belong to lines that can no longer be matched reliably.
        background.execute { directory.listFiles()?.forEach { it.delete() } }
    }

    /**
     * Keeps a screenshot for the backlog line [backlogId]: at once when [immediately], otherwise
     * after the line had time to appear. Does nothing when the line already has one.
     */
    fun captureForLine(backlogId: Long, immediately: Boolean) {
        if (backlogId < 0 || settings.screenshotCacheLines == 0) return
        if (backlogId in captured) return
        pending.remove(backlogId)?.let { main.removeCallbacks(it) }
        if (immediately) {
            captureInto(backlogId)
        } else {
            val task = Runnable {
                pending.remove(backlogId)
                captureInto(backlogId)
            }
            pending[backlogId] = task
            main.postDelayed(task, LINE_SETTLE_MS)
        }
    }

    /** The kept screenshot of a backlog line, or null. */
    override fun screenshotFor(backlogId: Long): File? =
        fileFor(backlogId).takeIf { backlogId in captured && it.exists() }

    /** Takes a screenshot of the current frame into a new file. */
    override fun captureNow(callback: (File?) -> Unit) {
        val source = cleanFrameSource ?: frameSource
        if (source == null) {
            callback(null)
            return
        }
        val choice = choice()
        source(settings.screenshotMaxWidth) { bitmap ->
            if (bitmap == null) {
                callback(null)
            } else {
                // The picture can come after the game ended: nobody waits for it then.
                if (background.isShutdown) return@source
                val file = File(directory, "now-${System.currentTimeMillis()}.${choice.extension}")
                background.execute {
                    val ok = writePicture(bitmap, file, choice)
                    main.post { callback(if (ok) file else null) }
                }
            }
        }
    }

    /**
     * Call about once a second with the newest line, whose audio began at history position
     * [start]. The history only goes back so far, and a line that is read slowly would lose its
     * audio: once a clip's worth of it has played, it is copied out and kept until another line
     * has stayed as long.
     */
    fun keepAudioOf(backlogId: Long, start: Long) {
        if (!settings.captureAudio || start < 0 || backlogId < 0 || holding == backlogId) return
        val rate = ReaderNative.audioSampleRate()
        val from = clipStart(start, rate)
        val to = start + settings.audioClipMaxSeconds.toLong() * rate
        if (ReaderNative.audioPosition() < to) return
        holding = backlogId
        background.execute {
            try {
                val actual = LongArray(1)
                val samples = ReaderNative.readAudio(from, to, actual)
                if (samples != null && actual[0] == from) held = Held(backlogId, from, samples)
            } catch (e: Exception) {
                Log.error("[Reader] Could not keep a line's audio: ${e.message}")
            }
        }
    }

    private fun clipStart(start: Long, rate: Int, floor: Long? = null): Long = when {
        settings.audioLeadMs > 0 ->
            (start - settings.audioLeadMs.toLong() * rate / 1000).coerceAtLeast(0)
        settings.audioVoiceTrim -> {
            val earliest = floor?.coerceIn(0, start) ?: 0L
            (start - VOICE_LOOKBACK_MS * rate / 1000).coerceAtLeast(earliest)
        }
        else -> start.coerceAtLeast(0)
    }

    /**
     * Encodes the emulated audio of line [backlogId] between two history positions as an .m4a
     * clip. [end] may be null for "until now". The clip is limited to the configured maximum
     * length and trailing silence is removed. The callback receives null when there is nothing
     * audible, or when the audio is no longer there.
     */
    override fun audioClip(backlogId: Long, start: Long, end: Long?, callback: (File?) -> Unit) =
        audioClip(backlogId, start, end, null, callback)

    override fun audioClip(
        backlogId: Long,
        start: Long,
        end: Long?,
        floor: Long?,
        callback: (File?) -> Unit
    ) = clip(backlogId, start, end, floor, keptFirst = false, callback)

    /**
     * Line [backlogId]'s audio as a new .m4a file. A card ([keptFirst] false) takes it from the
     * history at a card's quality while the history still holds the line, and the kept clip
     * (one channel at [KEPT_BIT_RATE]) only after that. A replay ([keptFirst] true) takes the
     * kept clip at once, as it is ready.
     */
    private fun clip(
        backlogId: Long,
        start: Long,
        end: Long?,
        floor: Long?,
        keptFirst: Boolean,
        callback: (File?) -> Unit
    ) {
        if (!settings.captureAudio) {
            callback(null)
            return
        }
        val kept = backlogId in keptClips
        if (!kept && start < 0) {
            callback(null)
            return
        }
        val rate = ReaderNative.audioSampleRate()
        val from = clipStart(start, rate, floor)
        val anchor = (start - from).coerceAtLeast(0L).toInt()
        val limit = start + settings.audioClipMaxSeconds.toLong() * rate
        val boundedEnd = end != null
        val to = minOf(end ?: ReaderNative.audioPosition(), limit)
        val voice = settings.audioVoiceTrim
        val trimStart = settings.audioLeadMs == 0
        background.execute {
            val fresh = if (start >= 0 && !(kept && keptFirst)) {
                encodeClip(
                    backlogId, from, to, anchor, rate, voice, trimStart, boundedEnd, CHANNELS, CARD_BIT_RATE,
                    File(directory, "clip-${System.currentTimeMillis()}.m4a"),
                    keptWhole = kept
                )
            } else {
                null
            }
            // The kept clip is copied, as a card's clip is deleted once sent. A line counts as
            // kept only once its file is written.
            val file = fresh ?: if (kept) {
                try {
                    File(directory, "clip-${System.currentTimeMillis()}.m4a").also { clipFileFor(backlogId).copyTo(it, overwrite = true) }
                } catch (e: Exception) {
                    Log.error("[Reader] Could not read a kept clip: ${e.message}")
                    null
                }
            } else {
                null
            }
            main.post { callback(file) }
        }
    }

    /**
     * Reads line [backlogId]'s audio from history position [from] to [to] (or what was kept of it),
     * cuts it and encodes it into [output] with [channels] channels (1 or the history's 2) at
     * [bitRate]. Null when there is nothing audible or the audio is gone, and with [keptWhole]
     * (the line's whole clip is kept as a file) also when the history begins after the line's
     * start: the caller then takes the kept clip. Runs on a worker thread.
     */
    private fun encodeClip(
        backlogId: Long,
        from: Long,
        to: Long,
        anchor: Int,
        rate: Int,
        voice: Boolean,
        trimStart: Boolean,
        boundedEnd: Boolean,
        channels: Int,
        bitRate: Int,
        output: File,
        keptWhole: Boolean = false
    ): File? = try {
        val actual = LongArray(1)
        var samples = ReaderNative.readAudio(from, to, actual)
        if (samples == null || actual[0] > from) {
            // The history has moved past the start of the line: use what was kept.
            val kept = held?.takeIf { it.backlogId == backlogId && from >= it.from }
            if (kept != null) {
                val skip = ((from - kept.from) * CHANNELS).toInt()
                val avail = (kept.samples.size - skip).coerceAtLeast(0)
                val wanted = ((to - from) * CHANNELS).coerceIn(0L, avail.toLong()).toInt()
                samples = if (wanted > 0) kept.samples.copyOfRange(skip, skip + wanted) else null
            } else if (keptWhole && actual[0] > from + anchor) {
                // What the history still has would be a clip with its start cut off.
                samples = null
            }
        }
        if (samples == null || samples.size < rate / 5 * CHANNELS) {
            null
        } else {
            // Trim to the detected voice (preserving any configured lead padding while still
            // trimming the tail), or trim trailing silence when voice trimming is off.
            val trimmed = if (voice) {
                PcmTools.trimToVoice(
                    samples,
                    CHANNELS,
                    rate,
                    PcmTools.VoiceTrimOptions(
                        threshold = SILENCE_THRESHOLD,
                        leadPaddingMs = VOICE_LEAD_PADDING_MS,
                        tailPaddingMs = VOICE_TAIL_PADDING_MS,
                        anchorFrame = anchor,
                        trimStart = trimStart,
                        trimEnd = true,
                        boundedEnd = boundedEnd,
                        singleUtterance = true,
                    )
                )
            } else {
                PcmTools.trimTrailingSilence(
                    samples,
                    CHANNELS,
                    SILENCE_THRESHOLD,
                    (rate.toLong() * VOICE_TAIL_PADDING_MS / 1000).toInt()
                )
            }
            if (trimmed.size < rate / 5 * CHANNELS) {
                null
            } else {
                val mixed = if (channels == 1) toMono(trimmed) else trimmed
                val resampled = PcmTools.resample(mixed, channels, rate, OUTPUT_RATE)
                PcmTools.fadeEdges(resampled, channels, OUTPUT_RATE / 100)
                val began = System.currentTimeMillis()
                AacEncoder.encode(resampled, OUTPUT_RATE, channels, output, bitRate)
                Log.info(
                    "[Reader] Audio clip: %.1f s, loudest sample %d of 32767, encoded in %d ms".format(
                        trimmed.size / CHANNELS / rate.toDouble(),
                        trimmed.maxOf { s -> if (s < 0) -s.toInt() else s.toInt() },
                        System.currentTimeMillis() - began
                    )
                )
                output
            }
        }
    } catch (e: Exception) {
        Log.error("[Reader] Audio clip failed: ${e.message}")
        output.delete()
        null
    }

    /** The history's two channels mixed into one. */
    private fun toMono(stereo: ShortArray): ShortArray {
        val mono = ShortArray(stereo.size / 2)
        for (i in mono.indices) mono[i] = ((stereo[2 * i] + stereo[2 * i + 1]) / 2).toShort()
        return mono
    }

    /** Lines whose clip is kept, oldest first. Main thread. */
    private val keptClips = LinkedHashSet<Long>()

    /** Lines whose clip is being encoded for keeping. Main thread. */
    private val beingKept = HashSet<Long>()
    private var player: MediaPlayer? = null
    private var playerClip: File? = null

    /** Counts plays and stops, so that a clip that comes after another play or a stop is not played. */
    private var playGeneration = 0

    private fun clipFileFor(backlogId: Long) = File(directory, "kept-$backlogId.m4a")

    /** Whether the clip of line [backlogId] is kept. */
    fun hasKeptClip(backlogId: Long): Boolean = backlogId in keptClips

    /**
     * Keeps the clip of a line that has just given way to the next one: its audio from [start] to
     * [end] (where the next line began), cut and encoded at [KEPT_BIT_RATE] in one channel. The
     * backlog plays it again, and a card made from that line later gets it after the history has
     * moved past it. The most recent [KEPT_CLIP_LINES] lines keep theirs.
     *
     * The history holds only [ReaderSettings.audioHistorySeconds] seconds, less than many lines
     * take to read, so the clip cannot wait for a replay to be encoded: it is encoded now, on the
     * low-priority [keeping] thread.
     */
    fun keepClip(backlogId: Long, start: Long, end: Long, floor: Long? = null) {
        if (!settings.captureAudio || backlogId < 0 || start < 0 || end <= start) return
        if (backlogId in keptClips || backlogId in beingKept) return
        val rate = ReaderNative.audioSampleRate()
        val from = clipStart(start, rate, floor)
        val anchor = (start - from).coerceAtLeast(0L).toInt()
        val to = minOf(end, start + settings.audioClipMaxSeconds.toLong() * rate)
        val voice = settings.audioVoiceTrim
        val trimStart = settings.audioLeadMs == 0
        beingKept.add(backlogId)
        keeping.execute {
            // Written in place: the line counts as kept only once its file is whole.
            val clip = encodeClip(
                backlogId, from, to, anchor, rate, voice, trimStart, boundedEnd = true,
                1, KEPT_BIT_RATE, clipFileFor(backlogId)
            )
            main.post {
                beingKept.remove(backlogId)
                if (clip == null) return@post
                keptClips.add(backlogId)
                val evicted = ArrayList<Long>()
                while (keptClips.size > KEPT_CLIP_LINES) {
                    val oldest = keptClips.first()
                    keptClips.remove(oldest)
                    evicted.add(oldest)
                }
                // Not after release(): a clip that was still being encoded as the game ended comes here late,
                // and a shut-down executor throws on the main thread. The cache is emptied at the next start.
                if (evicted.isNotEmpty() && !keeping.isShutdown) keeping.execute { for (id in evicted) clipFileFor(id).delete() }
            }
        }
    }

    /**
     * Plays line [backlogId]'s audio again: its kept clip, else what the history still has of it
     * from [start] (negative: none) to [end] (null: until now). [callback] says whether anything
     * played; it is not called when another play or a stop came first. Whatever was playing is
     * stopped first.
     */
    fun playLine(backlogId: Long, start: Long, end: Long?, floor: Long? = null, callback: (Boolean) -> Unit) {
        stopPlaying()
        val generation = playGeneration
        if (backlogId !in keptClips && start < 0) {
            callback(false)
            return
        }
        clip(backlogId, start, end, floor, keptFirst = true) { clip ->
            if (generation != playGeneration) {
                // Another play or a stop came while this clip was made.
                clip?.delete()
                return@clip
            }
            if (clip == null) {
                callback(false)
                return@clip
            }
            val played = try {
                MediaPlayer().apply {
                    setDataSource(clip.path)
                    setOnCompletionListener { done ->
                        done.release()
                        if (player === done) {
                            player = null
                            playerClip = null
                        }
                        clip.delete()
                    }
                    prepare()
                    start()
                }.also {
                    player = it
                    playerClip = clip
                }
                true
            } catch (e: Exception) {
                Log.error("[Reader] Could not play a line: ${e.message}")
                clip.delete()
                false
            }
            callback(played)
        }
    }

    fun stopPlaying() {
        playGeneration++
        player?.let {
            runCatching { it.stop() }
            it.release()
        }
        player = null
        playerClip?.delete()
        playerClip = null
    }

    val isPlaying: Boolean get() = player != null

    fun release() {
        stopPlaying()
        for (task in pending.values) main.removeCallbacks(task)
        pending.clear()
        frameSource = null
        cleanFrameSource = null
        background.shutdown()
        keeping.shutdown()
    }

    private fun captureInto(backlogId: Long) {
        val source = frameSource ?: return
        val choice = choice()
        source(settings.screenshotMaxWidth) { bitmap ->
            if (bitmap != null && backlogId !in captured && !background.isShutdown) {
                captured.add(backlogId)
                val evicted = ArrayList<Long>()
                while (captured.size > settings.screenshotCacheLines) {
                    val oldest = captured.first()
                    captured.remove(oldest)
                    evicted.add(oldest)
                }
                background.execute {
                    // A line has one picture: one of the other type, from before the setting
                    // changed, would be found first.
                    for (type in PICTURE_EXTENSIONS) if (type != choice.extension) fileFor(backlogId, type).delete()
                    writePicture(bitmap, fileFor(backlogId, choice.extension), choice)
                    for (id in evicted) for (type in PICTURE_EXTENSIONS) fileFor(id, type).delete()
                }
            }
        }
    }

    private fun fileFor(backlogId: Long, extension: String) = File(directory, "line-$backlogId.$extension")

    /** The kept picture of a line, of whichever type it was written as. */
    private fun fileFor(backlogId: Long): File =
        PICTURE_EXTENSIONS.map { fileFor(backlogId, it) }.firstOrNull { it.exists() } ?: fileFor(backlogId, "jpg")

    /** What a card picture is cut to and written as, read when it is asked for. */
    private class PictureChoice(val webp: Boolean, val crop: String) {
        val extension get() = if (webp) "webp" else "jpg"
    }

    private fun choice() = PictureChoice(settings.pictureFormat == "webp", settings.pictureCrop)

    private fun writePicture(bitmap: Bitmap, file: File, choice: PictureChoice): Boolean = try {
        val cropped = Letterbox.trim(bitmap, choice.crop)
        file.outputStream().use {
            if (choice.webp) cropped.compress(webpFormat(), WEBP_QUALITY, it)
            else cropped.compress(Bitmap.CompressFormat.JPEG, JPEG_QUALITY, it)
        }
        if (cropped !== bitmap) cropped.recycle()
        bitmap.recycle()
        true
    } catch (e: Exception) {
        Log.error("[Reader] Screenshot failed: ${e.message}")
        false
    }

    companion object {
        /**
         * The card media folder: where a file for a card is made before Anki takes it. One of the
         * two folders the app may hand other apps files from (res/xml/reader_file_paths.xml), so
         * a file AnkiDroid is to read must be made here.
         */
        fun folder(context: Context) = File(context.cacheDir, "reader/media").apply { mkdirs() }

        private const val LINE_SETTLE_MS = 1500L
        private const val JPEG_QUALITY = 88
        /** About the size of a JPEG at 60 for the look of one at 88. */
        private const val WEBP_QUALITY = 80
        private val PICTURE_EXTENSIONS = listOf("jpg", "webp")

        @Suppress("DEPRECATION")
        private fun webpFormat(): Bitmap.CompressFormat =
            if (android.os.Build.VERSION.SDK_INT >= 30) Bitmap.CompressFormat.WEBP_LOSSY else Bitmap.CompressFormat.WEBP
        private const val CHANNELS = 2
        private const val OUTPUT_RATE = 48_000
        private const val SILENCE_THRESHOLD = 180
        private const val VOICE_LOOKBACK_MS = 600L
        private const val VOICE_LEAD_PADDING_MS = 200
        private const val VOICE_TAIL_PADDING_MS = 280
        private const val CARD_BIT_RATE = 96_000

        /** A kept clip is for hearing a line again: one channel at half a card's rate is enough. */
        private const val KEPT_BIT_RATE = 48_000

        /** At most about 20 s each at 48 kbps: some 24 MB of cache at the most. */
        const val KEPT_CLIP_LINES = 200
    }
}
