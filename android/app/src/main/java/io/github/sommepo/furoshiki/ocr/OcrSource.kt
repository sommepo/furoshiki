// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.app.Activity
import android.graphics.Bitmap
import android.graphics.Rect
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.Log
import android.widget.Toast
import io.github.sommepo.furoshiki.R
import io.github.sommepo.furoshiki.Services
import io.github.sommepo.furoshiki.reader.ReaderSession
import io.github.sommepo.furoshiki.reader.model.TextLine
import java.io.ByteArrayOutputStream
import java.io.File
import java.util.concurrent.Executors
import org.json.JSONArray
import org.json.JSONObject

/**
 * A game read by OCR: its text areas ([OcrAreas]) looked at a few times a second in a small copy
 * of the game's picture; once one has changed and settled ([OcrWatch]) the picture is copied whole,
 * the areas cut out and read by the engine chosen ([OcrSettings.choose]), and what was read becomes
 * a line of the reading session as a script's line would (statistics, backlog, cards, the text
 * server), with its characters' places in the picture where the engine gives them, so a tap on the
 * game's text looks a word up. On a second display the line is shown large and looked up there
 * (ReaderOverlay, a line [TextLine.isFromPicture]).
 *
 * Never on the emulator's thread: the copies are the display's (PixelCopy, as a card's picture is
 * taken, or the screen's capture for a game another app plays), the rest on a thread of its own,
 * one read at a time.
 */
class OcrSource(
    private val activity: Activity,
    /** Where the pictures come from: the game's surface, or the screen's capture ([OcrFrames]). */
    val frames: OcrFrames,
    private val gameId: String,
    /** What is said when a read is asked for with OCR off: where this screen turns it on. */
    private val offHint: Int = R.string.ocr_off_here,
    /** Whether the game is in front and playing now: nothing is looked at otherwise. */
    private val running: () -> Boolean,
) {
    private val main = Handler(Looper.getMainLooper())
    private val worker = Executors.newSingleThreadExecutor { Thread(it, "Ocr").apply { priority = Thread.MIN_PRIORITY + 1 } }
    private val areas = OcrAreas(File(activity.filesDir, "ocr-areas.json"))
    private val watch = OcrWatch()
    private val backoff = OcrBackoff()

    /**
     * Where a layer of the app's own lies over the picture now, as parts (0 to 1) of [frames]: a
     * capture of the screen holds it (an app's companion). Those parts are left out of the look
     * for a change, and the text is not read while one of them lies over it.
     */
    var drawn: () -> List<android.graphics.RectF> = { emptyList() }

    /**
     * Where the app's own layers keep text over the picture while they are shown (the text panel
     * over another app's game), as fractions of the frame: blanked in every copy before it is
     * looked at or read, as the game's own text cannot be seen there anyway.
     */
    var kept: () -> List<android.graphics.RectF> = { emptyList() }

    /** [bitmap] with the [kept] areas painted black: the same bitmap where there are none. */
    private fun withoutKept(bitmap: Bitmap): Bitmap {
        val areas = kept()
        if (areas.isEmpty()) return bitmap
        val out = if (bitmap.isMutable) bitmap else bitmap.copy(Bitmap.Config.ARGB_8888, true).also { bitmap.recycle() }
        val canvas = android.graphics.Canvas(out)
        val paint = android.graphics.Paint().apply { color = android.graphics.Color.BLACK }
        for (area in areas) {
            canvas.drawRect(area.left * out.width, area.top * out.height, area.right * out.width, area.bottom * out.height, paint)
        }
        return out
    }

    /**
     * The game is to be read by OCR and no engine can read it (meikiocr not downloaded, no service,
     * Google Lens not chosen). Returns whether the player was told; asked again until they were.
     */
    var onNoEngine: () -> Boolean = { false }
    private var toldNoEngine = false

    /**
     * Text was read by itself in a game with no script and no text area of its own yet (from the
     * lower third): it stands on the screen now, so its area can be asked for.
     */
    var onTextWithoutArea: () -> Unit = {}

    /** An engine was found ready since the settings were last read: not looked for again until they change. */
    private var engineReady = false

    /** The text has begun to change: the game moved on (an app's companion closes its popup). */
    var onChanged: () -> Unit = {}

    /** This game's record; read again when it is changed. */
    var game: OcrGame = areas.of(gameId)
        private set

    /** Whether this game has a saved OCR configuration; otherwise OCR runs automatically when no script is loaded. */
    private var recorded = gameId.isNotEmpty() && gameId.trim().uppercase() in areas.games()

    /** Whether custom text areas have been configured for this game (false means the default lower-third area is used). */
    val areaSet: Boolean get() = recorded

    /** Whether a script was found for the game, once the session has said. */
    private var scripted: Boolean? = null

    private var started = false
    private var stopped = false

    @Volatile
    private var reading = false // a read in flight (main thread sets, worker clears)
    @Volatile
    private var movingSeen = -1L
    @Volatile
    private var audioBegan = -1L
    private var sequence = 0L

    /**
     * What one of the game's screens has as its newest line: a console with two has a line for
     * each, in a window of its own, as a line's characters are all on one screen.
     */
    private class Shown(val screen: Int, val window: String) {
        var text = ""

        /** What was read as the line, its places among it. */
        var read: OcrRead? = null
        var sequence = 0L
        var placed = false
    }

    private val shown = listOf(Shown(0, WINDOW), Shown(1, WINDOW_LOWER))

    /** A read made ahead ([OcrWatch.Verdict.EARLY]) of what the areas looked like then. */
    private class Ahead(val seen: OcrSignature, val read: List<ScreenRead>)

    @Volatile
    private var ahead: Ahead? = null

    /** Whether the device's engine was loaded and given a first read before the game's text came. */
    private var warmed = false

    private var settings = OcrSettings.read(activity)
    private var device: DeviceOcr? = null
    private var deviceKind: String? = null

    /** Whether the game is being read by OCR now. */
    val active: Boolean get() = started && !stopped && wanted()

    private fun wanted(): Boolean = if (recorded) game.on else scripted == false

    // ---- From GameActivity ----

    /** The game is running: looking begins once the session says whether a script reads it. */
    fun start() {
        if (started) return
        started = true
        val status = ReaderSession.profileStatus
        if (status.loaded) scripted = true
        // A game whose script never says it loaded has none.
        main.postDelayed({ if (scripted == null) scripted = ReaderSession.profileStatus.loaded }, NO_SCRIPT_AFTER_MS)
        main.post(tick)
    }

    fun stop() {
        if (stopped) return
        stopped = true
        main.removeCallbacksAndMessages(null)
        worker.execute { synchronized(this) { device?.close(); device = null }; watch.close() }
        worker.shutdown()
    }

    /** Back in front: the settings may have been changed on the page meanwhile. */
    fun reload() {
        val now = OcrSettings.read(activity)
        engineReady = false
        if (now != settings) {
            settings = now
            backoff.answered()
            watch.forget()
            ahead = null
            warmed = false
            movingSeen = -1L
            audioBegan = -1L
        }
    }

    /** This game's areas and whether it is read so, as the setup kept them. */
    fun setGame(next: OcrGame) {
        areas.set(gameId, next)
        game = areas.of(gameId)
        recorded = true
        watch.forget()
        ahead = null
        movingSeen = -1L
        audioBegan = -1L
        for (one in shown) {
            one.text = ""
            if (!game.on || (game.always + game.asked).none { it.screen == one.screen }) clearPlacement(one)
        }
    }

    /** No record for this game any more: read by OCR again only if it has no script. */
    fun forget() {
        areas.remove(gameId)
        game = OcrGame()
        recorded = false
        watch.forget()
        ahead = null
        for (one in shown) {
            one.text = ""
            clearPlacement(one)
        }
    }

    /** Reads the areas read on request (a menu); where there are none, the others, even if unchanged. */
    fun readNow() {
        if (!active) {
            say(activity.getString(offHint))
            return
        }
        if (!hasEngine()) {
            if (!onNoEngine()) say(activity.getString(R.string.ocr_failed, activity.getString(R.string.ocr_no_engine)))
            return
        }
        copyAndRead(game.asked.ifEmpty { game.always }, asked = true)
    }

    // ---- Looking at the picture ----

    private val tick = object : Runnable {
        override fun run() {
            if (stopped) return
            // Looked at more often while the text changes, so that it is read soon after it stops.
            main.postDelayed(this, if (watch.busy) LOOK_BUSY_MS else LOOK_MS)
            // A script found late (a PS2 game boots for longer than the wait) takes over from OCR.
            if (scripted != true && ReaderSession.profileStatus.loaded) scripted = true
            if (!wanted() || !running() || !ReaderSession.isActive || reading) return
            // Every area read on request (beside a game script): nothing to look at by itself.
            if (game.always.isEmpty()) return
            if (!hasEngine()) {
                if (!toldNoEngine) toldNoEngine = onNoEngine()
                return
            }
            if (!warmed) {
                warmed = true
                if (engine() == OcrEngine.DEVICE) worker.execute { warm() }
            }
            val layout = layoutOf(game.always) ?: return
            val look = game.always.filter { layout.picture(it.screen) != null }
            if (look.isEmpty()) return
            frames.copy(LOOK_WIDTH, layout) { copied ->
                if (copied == null || worker.isShutdown) return@copy // the game ended meanwhile
                val bitmap = withoutKept(copied)
                val now = SystemClock.uptimeMillis()
                val audioAtLook = frames.audioPosition()
                val rate = frames.audioSampleRate()
                val over = drawn()
                val hidden = if (over.isEmpty()) null else hiddenCells(layout, look, over)
                worker.execute {
                    val seen = try {
                        signature(bitmap, layout, look)
                    } finally {
                        bitmap.recycle()
                    }
                    val verdict = watch.see(seen, now, hidden)
                    val startedAt = watch.changeStartedAt
                    if (startedAt >= 0L && startedAt != movingSeen) {
                        // Record where the game's sound was when the text box first began changing
                        // (minus half the polling interval), rather than after settle + OCR delay.
                        movingSeen = startedAt
                        audioBegan = if (audioAtLook >= 0L) {
                            (audioAtLook - rate.toLong() * LOOK_MS / 2000L).coerceAtLeast(0L)
                        } else {
                            -1L
                        }
                    } else if (verdict == OcrWatch.Verdict.WAIT && startedAt < 0L) {
                        movingSeen = -1L
                        audioBegan = -1L
                    }
                    when (verdict) {
                        // Ignore transient motion (e.g. a bobbing indicator or animated background);
                        // keep existing glyph placements and popups until an OCR read confirms the text changed.
                        OcrWatch.Verdict.CHANGED -> Unit
                        OcrWatch.Verdict.READ -> {
                            val startAudio = if (audioBegan >= 0L) audioBegan else audioAtLook
                            movingSeen = -1L
                            audioBegan = -1L
                            // A read made ahead of a look like this one is what would be read now.
                            val done = ahead?.takeIf { watch.same(it.seen, seen) }
                            ahead = null
                            main.post {
                                when {
                                    // The app's own marks lie over the text: read once they are gone.
                                    hidden?.any { it } == true && overText(layout, look) -> watch.forget()
                                    done != null -> present(done.read, startAudio, asked = false)
                                    backoff.mayAsk(SystemClock.uptimeMillis()) -> copyAndRead(look, asked = false, startAudio = startAudio)
                                    else -> watch.forget()
                                }
                            }
                        }
                        // Read on the device while the area settles: the engine is not asked
                        // twice for a service or Google Lens.
                        OcrWatch.Verdict.EARLY -> if (hidden?.any { it } != true) main.post {
                            if (!reading && engine() == OcrEngine.DEVICE) copyAndRead(look, asked = false, readAhead = seen)
                        }
                        OcrWatch.Verdict.WAIT -> Unit
                    }
                }
            }
        }
    }

    /** The cells of the areas' look (as [signature] lays them) that one of [over] lies on. */
    private fun hiddenCells(layout: OcrLayout, look: List<OcrArea>, over: List<android.graphics.RectF>): BooleanArray {
        val columns = OcrSignature.COLUMNS
        val rows = OcrSignature.ROWS
        val hidden = BooleanArray(columns * rows * look.size)
        val width = layout.width.coerceAtLeast(1).toFloat()
        val height = layout.height.coerceAtLeast(1).toFloat()
        look.forEachIndexed { index, area ->
            val picture = layout.picture(area.screen) ?: return@forEachIndexed
            val left = (picture.left + area.x * picture.width()) / width
            val top = (picture.top + area.y * picture.height()) / height
            val right = (picture.left + area.right * picture.width()) / width
            val bottom = (picture.top + area.bottom * picture.height()) / height
            for (row in 0 until rows) {
                val y0 = top + (bottom - top) * row / rows
                val y1 = top + (bottom - top) * (row + 1) / rows
                for (column in 0 until columns) {
                    val x0 = left + (right - left) * column / columns
                    val x1 = left + (right - left) * (column + 1) / columns
                    if (over.any { it.left < x1 && it.right > x0 && it.top < y1 && it.bottom > y0 }) {
                        hidden[index * columns * rows + row * columns + column] = true
                    }
                }
            }
        }
        return hidden
    }

    /** Whether one of the app's own layers lies over the text areas now. */
    private fun overText(layout: OcrLayout, look: List<OcrArea>): Boolean {
        val over = drawn()
        return over.isNotEmpty() && hiddenCells(layout, look, over).any { it }
    }

    /** What a copy has to hold for [look]: the lower screen too, where an area is on it. */
    private fun layoutOf(look: List<OcrArea>): OcrLayout? = frames.layout(lower = look.any { it.screen == 1 })

    /** The areas' look in [bitmap], a copy of what [layout] says. */
    private fun signature(bitmap: Bitmap, layout: OcrLayout, look: List<OcrArea>): OcrSignature {
        val whole = pixels(bitmap)
        val scaleX = bitmap.width.toFloat() / layout.width.coerceAtLeast(1)
        val scaleY = bitmap.height.toFloat() / layout.height.coerceAtLeast(1)
        return OcrSignature.of(whole, look.flatMap { area ->
            val picture = layout.picture(area.screen) ?: Rect()
            listOf(
                (picture.left + area.x * picture.width()) * scaleX / bitmap.width,
                (picture.top + area.y * picture.height()) * scaleY / bitmap.height,
                (picture.left + area.right * picture.width()) * scaleX / bitmap.width,
                (picture.top + area.bottom * picture.height()) * scaleY / bitmap.height
            )
        }.toFloatArray())
    }

    private fun pixels(bitmap: Bitmap): OcrPicture {
        val out = IntArray(bitmap.width * bitmap.height)
        bitmap.getPixels(out, 0, bitmap.width, 0, 0, bitmap.width, bitmap.height)
        return OcrPicture(bitmap.width, bitmap.height, out)
    }

    // ---- Reading ----

    /**
     * A copy of the whole picture, then [look] read in it. Main thread. With [readAhead], the look
     * of the areas the read is made for, the read is kept for the look that settles ([ahead]) and
     * not presented.
     */
    private fun copyAndRead(look: List<OcrArea>, asked: Boolean, startAudio: Long = -1L, readAhead: OcrSignature? = null) {
        if (reading || stopped || look.isEmpty()) return
        val layout = layoutOf(look) ?: return
        reading = true
        // Where the game's sound was when the line began changing (or now for a manual read).
        val audio = if (!asked && startAudio >= 0L) startAudio else frames.audioPosition()
        frames.copy(FULL_WIDTH, layout) { copied ->
            if (copied == null || worker.isShutdown) {
                reading = false
                return@copy
            }
            val bitmap = withoutKept(copied)
            worker.execute {
                try {
                    val read = read(bitmap, layout, look)
                    if (readAhead != null) {
                        ahead = Ahead(readAhead, read)
                        return@execute
                    }
                    main.post {
                        if (backoff.answered()) say(activity.getString(R.string.ocr_back))
                        present(read, audio, asked)
                    }
                } catch (e: Exception) {
                    Log.w("Furoshiki", "OCR: ${e.message}")
                    // A read ahead that failed is made again when the area settles.
                    if (readAhead != null) return@execute
                    main.post {
                        if (backoff.failed(SystemClock.uptimeMillis())) say(activity.getString(R.string.ocr_failed, e.message ?: e.javaClass.simpleName))
                        // What was not read is read once the engine answers again.
                        watch.forget()
                    }
                } finally {
                    bitmap.recycle()
                    reading = false
                }
            }
        }
    }

    /**
     * [look] read in [bitmap], a copy of what [layout] says: each screen's areas one after the other,
     * from the top, as one line, each character's place made a place in that screen's picture.
     */
    fun read(bitmap: Bitmap, layout: OcrLayout, look: List<OcrArea>): List<ScreenRead> =
        look.groupBy { it.screen }.toSortedMap().mapNotNull { (screen, areas) ->
            layout.picture(screen)?.let { ScreenRead(screen, readScreen(bitmap, layout, it, areas)) }
        }

    private fun readScreen(bitmap: Bitmap, layout: OcrLayout, picture: Rect, look: List<OcrArea>): OcrRead {
        val scaleX = bitmap.width.toFloat() / layout.width.coerceAtLeast(1)
        val scaleY = bitmap.height.toFloat() / layout.height.coerceAtLeast(1)
        val left = picture.left * scaleX
        val top = picture.top * scaleY
        val width = picture.width() * scaleX
        val height = picture.height() * scaleY
        val engine = engine() ?: throw IllegalStateException(activity.getString(R.string.ocr_no_engine))
        val lines = ArrayList<OcrLine>()
        var name = ""
        for (area in look.sortedWith(compareBy({ it.y }, { it.x }))) {
            val x0 = (left + area.x * width).toInt().coerceIn(0, bitmap.width - 1)
            val y0 = (top + area.y * height).toInt().coerceIn(0, bitmap.height - 1)
            val x1 = (left + area.right * width).toInt().coerceIn(x0 + 1, bitmap.width)
            val y1 = (top + area.bottom * height).toInt().coerceIn(y0 + 1, bitmap.height)
            val part = Bitmap.createBitmap(bitmap, x0, y0, x1 - x0, y1 - y0)
            val read = try {
                when (engine) {
                    OcrEngine.DEVICE -> {
                        val pixels = pixels(part)
                        OcrText.clean(deviceEngine().read(pixels, bitmap.width, bitmap.height), pixels.width, pixels.height)
                    }
                    OcrEngine.SERVICE -> if (serviceLacksReading) onDevice(part, bitmap) else try {
                        service().read(jpeg(part))
                    } catch (e: java.io.IOException) {
                        // An older OCR service without POST /api/ocr/read answers 404: fall back
                        // to reading on the device for the rest of this game.
                        if (e.message?.startsWith("HTTP 404") != true) throw e
                        serviceLacksReading = true
                        android.util.Log.w("Furoshiki", "OCR: the service has no /api/ocr/read (404); read on the device")
                        onDevice(part, bitmap)
                    }
                    OcrEngine.LENS -> OcrText.clean(GoogleLens.read(png(part), part.width, part.height), part.width, part.height, "glens")
                }
            } finally {
                if (part !== bitmap) part.recycle()
            }
            name = read.engine
            // From the part's fractions to the picture's.
            val fx = (x0 - left) / width
            val fy = (y0 - top) / height
            val fw = (x1 - x0) / width
            val fh = (y1 - y0) / height
            for (line in read.lines) {
                lines.add(OcrLine(line.text, line.boxes?.map { floatArrayOf(fx + it[0] * fw, fy + it[1] * fh, it[2] * fw, it[3] * fh) }, line.upright))
            }
        }
        return OcrRead(lines, name)
    }

    /** The service answered 404 to a reading: this game is read on the device instead. */
    @Volatile
    private var serviceLacksReading = false

    /** [part] read here: the device's own engine where it has one, else Google Lens. */
    private fun onDevice(part: Bitmap, frame: Bitmap): OcrRead = if (deviceAvailable(activity)) {
        val pixels = pixels(part)
        OcrText.clean(deviceEngine().read(pixels, frame.width, frame.height), pixels.width, pixels.height)
    } else {
        OcrText.clean(GoogleLens.read(png(part), part.width, part.height), part.width, part.height, "glens")
    }

    /** Whether an engine can read now; once one could, not asked again until [reload]. */
    private fun hasEngine(): Boolean {
        if (!engineReady) engineReady = engine() != null
        return engineReady
    }

    /** The engine to read with now, or null when there is none. */
    fun engine(): OcrEngine? =
        OcrSettings.choose(settings.engine, OcrSettings.dev, serviceAddress().isNotEmpty(), deviceAvailable(activity))

    private fun serviceAddress(): String = settings.address.ifEmpty { Services.of(activity, "furochibi") }

    private fun service() = OcrService(serviceAddress(), settings.token)

    @Synchronized
    /** The device's engine, made again when another one is to read (one chosen, downloaded or removed). */
    private fun deviceEngine(): DeviceOcr {
        val kind = OcrModels.deviceReader(activity, settings.reader)
        device?.let { if (kind == deviceKind) return it }
        device?.close()
        device = null
        return deviceEngineFor(activity).also { device = it; deviceKind = kind }
    }

    /**
     * The device's engine loaded and given one read of a made-up picture: its first read is the
     * slowest (ONNX Runtime prepares its buffers), and is better spent before the game's first line.
     */
    private fun warm() {
        if (stopped) return
        try {
            val width = 960
            val height = 96
            val stripes = IntArray(width * height) { i ->
                val x = i % width
                val y = i / width
                if (x in 100..400 && y in 30..60 && x % 7 < 3) 0xFF000000.toInt() else -1
            }
            val started = SystemClock.uptimeMillis()
            deviceEngine().read(OcrPicture(width, height, stripes), width, height)
            Log.i("Furoshiki", "OCR: the device's engine is ready (${SystemClock.uptimeMillis() - started} ms)")
        } catch (e: Exception) {
            Log.w("Furoshiki", "OCR: the device's engine did not load ahead: ${e.message}")
        }
    }

    private fun png(bitmap: Bitmap): ByteArray = ByteArrayOutputStream().also { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }.toByteArray()

    private fun jpeg(bitmap: Bitmap): ByteArray = ByteArrayOutputStream().also { bitmap.compress(Bitmap.CompressFormat.JPEG, 92, it) }.toByteArray()

    // ---- To the reading session ----

    /** [reads] as the session's newest lines, one for each screen read, and their places. Main thread. */
    private fun present(reads: List<ScreenRead>, audio: Long, asked: Boolean) {
        var found = false
        for (one in reads) if (present(shown[one.screen], one.read, audio, asked)) found = true
        if (asked && !found) say(activity.getString(R.string.ocr_nothing))
    }

    /** What was read on one screen; false when it was no text. */
    private fun present(on: Shown, read: OcrRead, audio: Long, asked: Boolean): Boolean {
        val text = read.text.trim()
        if (text.isEmpty() || !OcrText.hasJapanese(text)) {
            if (!asked && on.placed) {
                // The text is gone from the area: nothing of it is pointed at any more.
                clearPlacement(on)
                on.text = ""
                onChanged()
            }
            return false
        }
        // The same text again (a window shut and opened on it, a cursor that blinked, a character
        // read a little otherwise): not a new line. Its places are those of the line as it was
        // read, where the reading differs, so that each still lies on its own character.
        if (!asked && OcrText.sameText(text, on.text)) {
            place(on, if (text == on.text) read else on.read ?: read)
            return true
        }
        // Another text: the popup over the one before closes.
        if (on.text.isNotEmpty()) onChanged()
        on.text = text
        on.read = read
        on.sequence = ++sequence
        val meta = JSONObject().put(TextLine.META_SOURCE, TextLine.SOURCE_OCR).put("engine", read.engine)
        if (on.screen == 1) meta.put(TextLine.META_SCREEN, TextLine.SCREEN_LOWER)
        val line = JSONObject()
            .put("seq", on.sequence).put("frame", 0).put("audio", audio).put("channel", TextLine.CHANNEL_DIALOGUE)
            .put("speaker", "").put("text", text).put("ruby", JSONArray()).put("id", OcrText.sourceId(text))
            .put("meta", meta)
        val places = placesOf(read)
        if (places != null) line.put("window", on.window)
        Log.i("Furoshiki", "OCR: a line of ${text.codePointCount(0, text.length)} characters, ${read.boxes?.size ?: 0} places" +
            (if (places == null) " (not placed)" else "") + if (on.screen == 1) ", lower screen" else "")
        ReaderSession.onNativeEvent(line.toString())
        if (!asked && !recorded && scripted == false && text.length >= 4) onTextWithoutArea()
        place(on, read)
        return true
    }

    /** Where the newest line's characters are, for a tap on the game's own text. */
    private fun place(on: Shown, read: OcrRead) {
        val boxes = placesOf(read) ?: return
        val glyphs = JSONArray()
        var left = Float.MAX_VALUE
        var top = Float.MAX_VALUE
        var right = 0f
        var bottom = 0f
        for (box in boxes) {
            glyphs.put(JSONArray(listOf(box[0] * SPACE, box[1] * SPACE, box[2] * SPACE, box[3] * SPACE).map { it.toDouble() }))
            left = minOf(left, box[0])
            top = minOf(top, box[1])
            right = maxOf(right, box[0] + box[2])
            bottom = maxOf(bottom, box[1] + box[3])
        }
        val layout = JSONObject().put("window", on.window).put("seq", on.sequence).put("screen", on.screen)
            .put("space", JSONArray(listOf(SPACE.toDouble(), SPACE.toDouble())))
            .put("box", JSONArray(listOf(left * SPACE, top * SPACE, (right - left) * SPACE, (bottom - top) * SPACE).map { it.toDouble() }))
            .put("glyphs", glyphs)
        ReaderSession.onNativeLayout(layout.toString())
        on.placed = true
    }

    /** Each character's place, when there is one for every character of the line as it is sent. */
    private fun placesOf(read: OcrRead): List<FloatArray>? {
        val text = read.text
        val boxes = read.boxes ?: return null
        return boxes.takeIf { text == text.trim() && it.size == text.codePointCount(0, text.length) }
    }

    /** The text read is no longer on the screen: nothing of it is tapped. */
    private fun clearPlacement(on: Shown) {
        if (!on.placed) return
        on.placed = false
        ReaderSession.onNativeLayout(JSONObject().put("window", on.window).put("seq", on.sequence).put("closed", true).toString())
    }

    private fun say(text: String) {
        if (!stopped) Toast.makeText(activity, text, Toast.LENGTH_LONG).show()
    }

    companion object {
        private const val LOOK_MS = 250L
        private const val LOOK_BUSY_MS = 100L

        private const val LOOK_WIDTH = 480
        private const val FULL_WIDTH = 1920
        private const val NO_SCRIPT_AFTER_MS = 4000L
        private const val WINDOW = "ocr"
        private const val WINDOW_LOWER = "ocr-lower"

        /** The units the places are given in (ScreenLayout's space): fractions of the picture, finer. */
        private const val SPACE = 10000f

        /** Whether an engine can read on this device: VOCR6 or meikiocr downloaded, or meikiocr in the build's assets ([OcrModels]). */
        fun deviceAvailable(context: android.content.Context): Boolean = OcrModels.deviceReader(context, OcrSettings.read(context).reader) != null

        /**
         * The engine of the device: the one chosen where it is here, else the other one here
         * ([OcrModels.deviceReader]). A VOCR6 that does not load leaves meikiocr where that is
         * here. Not on the main thread: it takes a moment.
         */
        fun deviceEngineFor(context: android.content.Context): DeviceOcr {
            fun model(name: String) = OcrModels.read(context, name) ?: throw IllegalStateException(context.getString(R.string.ocr_no_models))
            fun meiki() = MeikiOcr(model("detect.onnx"), model("read.onnx"), readUpright = { OcrModels.read(context, "read-upright.onnx") })
            val kind = OcrModels.deviceReader(context, OcrSettings.read(context).reader)
                ?: throw IllegalStateException(context.getString(R.string.ocr_no_models))
            if (kind == OcrSettings.MEIKIOCR) return meiki()
            return try {
                val (spotter, reader) = OcrModels.readVocr(context) ?: throw IllegalStateException(context.getString(R.string.ocr_no_models))
                // One thread: VOCR6's models are small, and a read on one thread is the fastest
                // (18 ms against 29 ms on two, the lower third of a 1920 by 1080 frame on a
                // Snapdragon 8 Gen 2), and leaves the other processors to the game.
                Vocr(spotter, reader, threads = 1)
            } catch (e: Exception) {
                if (!OcrModels.available(context)) throw e
                android.util.Log.w("Furoshiki", "OCR: VOCR6 did not load (${e.message}); meikiocr reads")
                meiki()
            }
        }
    }
}
