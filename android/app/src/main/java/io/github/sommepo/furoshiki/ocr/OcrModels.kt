// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.util.Log
import io.github.sommepo.furoshiki.CoreStore
import java.io.File
import java.util.concurrent.CopyOnWriteArraySet
import org.json.JSONObject

/**
 * meikiocr's model files for OCR on the device ([MeikiOcr]). A build made with
 * `-PreaderOcrModels=true` carries them in its assets (`ocr/`); any other build downloads them
 * into `files/ocr/meikiocr/`. Which files, from where, how large and their SHA-256 come from
 * `shared/ocr/engines.json`, copied into the assets as `ocr/engines.json` at build time: the
 * entries without a `platform` are the models (the others are the desktop's ONNX Runtime).
 *
 * A file is written as `<name>.part`, checked against its SHA-256 and only then renamed to its
 * name, so a file under its own name is always a whole, checked one. The models count as
 * downloaded when every listed file is there at its listed size.
 */
object OcrModels {
    /** One model file as engines.json lists it. */
    data class ModelFile(val name: String, val size: Long, val url: String, val sha256: String)

    enum class State { BUILT_IN, DOWNLOADED, NOT_DOWNLOADED }

    const val ENGINE = "meikiocr"

    /** The files the engine cannot start without; read-upright.onnx is loaded on first use. */
    val NEEDED = listOf("detect.onnx", "read.onnx")

    private const val ASSET_LIST = "ocr/engines.json"

    private val NAME = Regex("^[A-Za-z0-9._-]+$")
    private val SHA = Regex("^[0-9a-f]{64}$")

    /**
     * The model files of [engine] in an engines.json text: the entries without a `platform`, each
     * with a plain file name, an https address, a size and a SHA-256. A list with any entry that
     * is not so is refused whole (empty), as a download of part of it would never be usable.
     */
    fun parse(text: String, engine: String = ENGINE, needed: List<String> = NEEDED): List<ModelFile> {
        val root = runCatching { JSONObject(text) }.getOrNull() ?: return emptyList()
        val engines = root.optJSONArray("engines") ?: return emptyList()
        for (i in 0 until engines.length()) {
            val one = engines.optJSONObject(i) ?: continue
            if (one.optString("id") != engine) continue
            val files = one.optJSONArray("files") ?: return emptyList()
            val found = ArrayList<ModelFile>()
            for (j in 0 until files.length()) {
                val file = files.optJSONObject(j) ?: return emptyList()
                if (file.has("platform")) continue
                val name = file.optString("name")
                val url = file.optString("url")
                val size = file.optLong("size", -1L)
                val sha = file.optString("sha256").lowercase()
                if (!NAME.matches(name) || name.startsWith(".") || !url.startsWith("https://") || size <= 0 || !SHA.matches(sha)) {
                    return emptyList()
                }
                found += ModelFile(name, size, url, sha)
            }
            return if (found.map { it.name }.containsAll(needed)) found else emptyList()
        }
        return emptyList()
    }

    @Volatile private var listed: List<ModelFile>? = null
    @Volatile private var inAssets: Boolean? = null

    /** This build's list of model files (from its assets); empty where the build has none. */
    fun files(context: Context): List<ModelFile> = listed ?: runCatching {
        context.assets.open(ASSET_LIST).use { parse(it.readBytes().toString(Charsets.UTF_8)) }
    }.getOrDefault(emptyList()).also { listed = it }

    /** How much the download is, all files together. */
    fun size(files: List<ModelFile>): Long = files.sumOf { it.size }

    /** A size as the screens say it, in megabytes of a million bytes ("46 MB"); "" for none. */
    fun megabytes(bytes: Long): String = if (bytes <= 0) "" else "${(bytes + 500_000) / 1_000_000} MB"

    fun folder(context: Context) = File(context.filesDir, "ocr/$ENGINE")

    /** Whether this build carries the models in its assets (an APK does not change while it runs). */
    fun bundled(context: Context): Boolean = inAssets ?: runCatching {
        context.assets.list("ocr")?.toSet()?.containsAll(NEEDED) == true
    }.getOrDefault(false).also { inAssets = it }

    /** Whether every file of [files] is in [folder] at its listed size. */
    fun downloaded(folder: File, files: List<ModelFile>): Boolean =
        files.isNotEmpty() && files.all { File(folder, it.name).let { f -> f.isFile && f.length() == it.size } }

    fun state(context: Context): State = when {
        bundled(context) -> State.BUILT_IN
        downloaded(folder(context), files(context)) -> State.DOWNLOADED
        else -> State.NOT_DOWNLOADED
    }

    fun available(context: Context): Boolean = state(context) != State.NOT_DOWNLOADED

    /** A model file's bytes: from the assets in a build that has them, else from the download; null if absent. */
    fun read(context: Context, name: String): ByteArray? =
        if (bundled(context)) runCatching { context.assets.open("ocr/$name").use { it.readBytes() } }.getOrNull()
        else File(folder(context), name).takeIf { it.isFile }?.let { runCatching { it.readBytes() }.getOrNull() }

    /** Fetches one address into a file, saying how many bytes came; [CoreStore.download]'s shape. */
    fun interface Fetch {
        fun fetch(address: String, to: File, progress: (Long) -> Unit, cancelled: () -> Boolean)
    }

    /**
     * Puts every file of [files] into [folder]: a file already there whole (its size and SHA-256
     * right) is kept, any other is fetched as `.part`, checked and renamed. [progress] is told the
     * bytes done of all files together. Throws [CoreStore.Cancelled] on a cancel and
     * [CoreStore.CoreError] with words for the user on any other failure; no `.part` file is left.
     */
    fun install(
        files: List<ModelFile>,
        folder: File,
        progress: (done: Long, total: Long) -> Unit,
        cancelled: () -> Boolean,
        fetch: Fetch = Fetch { address, to, said, stop -> CoreStore.download(address, to, said, stop) },
    ) {
        if (files.isEmpty()) throw CoreStore.CoreError("this copy of Furoshiki has no list of the files to download")
        folder.mkdirs()
        folder.listFiles()?.filter { it.name.endsWith(".part") }?.forEach { it.delete() }
        val total = size(files)
        val missing = files.filter { one ->
            val file = File(folder, one.name)
            !(file.isFile && file.length() == one.size && CoreStore.sha256(file) == one.sha256)
        }
        val need = size(missing) + (16L shl 20)
        if (missing.isNotEmpty() && folder.usableSpace < need) throw CoreStore.CoreError("there isn't enough free space")
        var before = total - size(missing)
        progress(before, total)
        for (one in missing) {
            val part = File(folder, one.name + ".part")
            try {
                fetch.fetch(one.url, part, { done -> progress(before + done.coerceAtMost(one.size), total) }, cancelled)
                if (cancelled()) throw CoreStore.Cancelled()
                if (part.length() != one.size || CoreStore.sha256(part) != one.sha256) {
                    throw CoreStore.CoreError("the download was damaged (its checksum didn't match)")
                }
                val file = File(folder, one.name)
                file.delete()
                if (!part.renameTo(file)) throw CoreStore.CoreError("the file couldn't be saved")
            } finally {
                part.delete()
            }
            before += one.size
            progress(before, total)
        }
    }

    /** Takes the downloaded models away (a build that carries them keeps its own). */
    fun remove(context: Context) {
        folder(context).deleteRecursively()
    }

    // ---- VOCR6 (vita-vn-ocr) with its line spotter, textspot8: always downloaded ----

    const val VOCR = "vocr"
    const val VOCR_MODEL = "VOCR6.2_L_fast.onnx"
    const val VOCR_SPOTTER = "textspot8_exact.onnx"

    @Volatile private var vocrListed: List<ModelFile>? = null

    /** VOCR6's files in this build's list; empty where the list has none. */
    fun vocrFiles(context: Context): List<ModelFile> = vocrListed ?: runCatching {
        context.assets.open(ASSET_LIST).use { parse(it.readBytes().toString(Charsets.UTF_8), VOCR, listOf(VOCR_SPOTTER, VOCR_MODEL)) }
    }.getOrDefault(emptyList()).also { vocrListed = it }

    fun vocrFolder(context: Context) = File(context.filesDir, "ocr/$VOCR")

    fun vocrDownloaded(context: Context): Boolean = downloaded(vocrFolder(context), vocrFiles(context))

    /** VOCR6's spotter and reader, where they are downloaded; null else. */
    fun readVocr(context: Context): Pair<ByteArray, ByteArray>? {
        if (!vocrDownloaded(context)) return null
        fun bytes(name: String) = runCatching { File(vocrFolder(context), name).readBytes() }.getOrNull()
        return Pair(bytes(VOCR_SPOTTER) ?: return null, bytes(VOCR_MODEL) ?: return null)
    }

    /**
     * The engine [reader] ([OcrSettings.reader]) stands for: itself where chosen, else meikiocr,
     * or VOCR6 where only VOCR6 is here (a device that read with it while it was the default).
     */
    fun chosenReader(meikiHere: Boolean, vocrHere: Boolean, reader: String): String = when {
        reader.isNotEmpty() -> reader
        vocrHere && !meikiHere -> OcrSettings.VOCR
        else -> OcrSettings.MEIKIOCR
    }

    fun chosenReader(context: Context, reader: String): String = chosenReader(available(context), vocrDownloaded(context), reader)

    /** The engine that reads on the device: the one chosen where it is here, else the other one here; null for none. */
    fun deviceReader(meikiHere: Boolean, vocrHere: Boolean, reader: String): String? {
        val chosen = chosenReader(meikiHere, vocrHere, reader)
        return when {
            chosen == OcrSettings.VOCR && vocrHere -> OcrSettings.VOCR
            chosen == OcrSettings.MEIKIOCR && meikiHere -> OcrSettings.MEIKIOCR
            vocrHere -> OcrSettings.VOCR
            meikiHere -> OcrSettings.MEIKIOCR
            else -> null
        }
    }

    fun deviceReader(context: Context, reader: String): String? = deviceReader(available(context), vocrDownloaded(context), reader)

    /** An engine's name as the screens say it. */
    fun nameOf(vocr: Boolean): String = if (vocr) "VOCR6" else "meikiocr"

    fun removeVocr(context: Context) {
        vocrFolder(context).deleteRecursively()
    }
}

/**
 * The download of meikiocr's models, one at a time for the whole process: started from the OCR
 * screen or from a game that has no engine, it goes on when the screen that started it is left.
 * Listeners are told on the main thread.
 */
object OcrDownload {
    /** Where the download stands: [running], bytes [done] of [total], and what the last one came to. */
    data class Status(
        val running: Boolean = false,
        val done: Long = 0,
        val total: Long = 0,
        /** "" while running or before any; else "done", "cancelled" or the reason it failed. */
        val result: String = "",
        /** Whether it is VOCR6's (else meikiocr's). */
        val vocr: Boolean = false,
    )

    const val DONE = "done"
    const val CANCELLED = "cancelled"

    @Volatile
    var status = Status()
        private set

    @Volatile private var cancel = false
    private val main = Handler(Looper.getMainLooper())
    private val listeners = CopyOnWriteArraySet<(Status) -> Unit>()

    fun listen(listener: (Status) -> Unit) { listeners += listener }
    fun unlisten(listener: (Status) -> Unit) { listeners -= listener }

    /** Sets where the download stands and tells the listeners; the screen tests use it to show a download. */
    @androidx.annotation.VisibleForTesting
    internal fun publish(next: Status) {
        status = next
        main.post { for (listener in listeners) listener(next) }
    }

    /**
     * Starts the download of meikiocr's models, or with [vocr] of VOCR6's, unless one runs or
     * they are here already; false when it did not start.
     */
    @Synchronized
    fun start(context: Context, vocr: Boolean = false): Boolean {
        if (status.running) return false
        val app = context.applicationContext
        val files = if (vocr) OcrModels.vocrFiles(app) else OcrModels.files(app)
        if (files.isEmpty() || (if (vocr) OcrModels.vocrDownloaded(app) else OcrModels.available(app))) return false
        val parts = listOf(files to if (vocr) OcrModels.vocrFolder(app) else OcrModels.folder(app))
        val whole = parts.sumOf { OcrModels.size(it.first) }
        cancel = false
        publish(Status(running = true, done = 0, total = whole, vocr = vocr))
        Thread({
            var shownAt = 0L
            val result = try {
                var before = 0L
                for ((files, folder) in parts) {
                    OcrModels.install(files, folder, { done, _ ->
                        // A few updates a second are enough for the bar.
                        val now = android.os.SystemClock.uptimeMillis()
                        if (now - shownAt >= 150 || before + done == whole) {
                            shownAt = now
                            publish(Status(running = true, done = before + done, total = whole, vocr = vocr))
                        }
                    }, { cancel })
                    before += OcrModels.size(files)
                }
                DONE
            } catch (e: CoreStore.Cancelled) {
                CANCELLED
            } catch (e: CoreStore.CoreError) {
                Log.w("Furoshiki", "OCR models: ${e.message}")
                e.message.orEmpty()
            } catch (e: Exception) {
                Log.w("Furoshiki", "OCR models: ${e.message}")
                e.message ?: e.javaClass.simpleName
            }
            publish(Status(running = false, done = status.done, total = status.total, result = result, vocr = vocr))
        }, "OcrModels").apply { priority = Thread.MIN_PRIORITY + 1 }.start()
        return true
    }

    fun cancel() {
        cancel = true
    }

    /** Forgets what the last download came to, once it has been said. */
    fun seen() {
        if (!status.running && status.result.isNotEmpty()) status = Status()
    }
}
