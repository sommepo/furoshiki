// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.os.Environment
import android.os.Handler
import android.os.Looper
import java.io.File
import java.io.IOException
import kotlin.math.abs

/**
 * Copying saves from one save folder to another. Android deletes the app's own folder when the app
 * is uninstalled, so the Saves screen offers a folder on the device's storage in its place.
 */
object SaveFolders {
    /** The folder offered for every console's saves: outside the app's own, so it stays. */
    fun offered(): File = File(Environment.getExternalStorageDirectory(), "Furoshiki/Saves")

    /** What a copy did: the files made, how many could not be, and how many lost their date. */
    class Copied(val made: List<File>, val failed: Int, val redated: Int) {
        /** Takes the copied files away again. */
        fun undo() = made.forEach { it.delete() }
    }

    /** Whether a copy runs in this process. No game may start meanwhile: it would play the old saves. */
    @Volatile
    var copying = false
        private set

    /** What the copy is at, for the box over the Saves screen. */
    @Volatile
    var progress = ""

    /** Marks a copy as running, until [end]. False when one runs already. */
    @Synchronized
    fun begin(): Boolean {
        if (copying) return false
        progress = ""
        copying = true
        return true
    }

    fun end() {
        copying = false
    }

    /** Runs [act] on the main thread once no copy runs: what ends the process waits for its files. */
    fun afterCopy(act: () -> Unit) {
        if (copying) Handler(Looper.getMainLooper()).postDelayed({ afterCopy(act) }, 200) else act()
    }

    /** What the player is told of copies that were cut off ([cutOff]); null with none. */
    fun cutOffSaid(files: File): String? = cutOff(files).takeIf { it.isNotEmpty() }?.let { consoles ->
        val names = consoles.joinToString(", ") { Places.shortName(it) }
        "Copying the $names saves was interrupted. The old save folder is still used."
    }

    /**
     * The files a copy has made, written to [file] as it goes and deleted when it ends. One that is
     * still there is of a copy that was cut off (the app closed, the battery empty): the next copy
     * to the same folder may replace the files in it, which are nobody's saves yet.
     */
    class Journal(private val file: File, val console: String, val to: File) {
        /** What the copy that was cut off had made: each file's size and time. */
        val before: Map<String, Pair<Long, Long>> = HashMap<String, Pair<Long, Long>>().apply {
            runCatching { file.readLines() }.getOrDefault(emptyList()).drop(1).forEach { line ->
                val parts = line.split('\t', limit = 3)
                val size = parts[0].toLongOrNull()
                val time = parts.getOrNull(1)?.toLongOrNull()
                if (size != null && time != null && parts.size == 3) put(parts[2], size to time)
            }
        }

        fun start() {
            file.parentFile?.mkdirs()
            if (!file.isFile) file.writeText("$console\t${to.path}\n")
        }

        fun note(target: File, size: Long, time: Long) = file.appendText("$size\t$time\t${target.path}\n")

        /** Whether [target] is as the copy that was cut off left it. */
        fun left(target: File): Boolean {
            val (size, time) = before[target.path] ?: return false
            return target.length() == size && abs(target.lastModified() - time) <= 2000
        }

        fun close() {
            file.delete()
        }
    }

    private fun journals(files: File) = File(files, "save-copies")

    /** The journal of [console]'s copy to [to], in the app's [files] folder. */
    fun journal(files: File, console: String, to: File): Journal =
        Journal(File(journals(files), "$console-${Integer.toHexString(to.path.hashCode())}.txt"), console, to)

    /** The consoles whose copy was cut off, each said once: the note that it was goes with the asking. */
    fun cutOff(files: File): List<String> {
        if (copying) return emptyList()
        val told = File(journals(files), "told")
        val now = journals(files).listFiles { file -> file.name.endsWith(".txt") }.orEmpty().sortedBy { it.name }
        val stamp = now.joinToString("\n") { "${it.name} ${it.lastModified()}" }
        if (now.isEmpty() || runCatching { told.readText() }.getOrNull() == stamp) return emptyList()
        runCatching { told.writeText(stamp) }
        return now.mapNotNull { file -> runCatching { file.useLines { it.first() } }.getOrNull()?.substringBefore('\t') }.distinct()
    }

    /**
     * Copies every file under [from] to [to]. A file already in [to] is left as it is, unless
     * [journal] says that a copy which was cut off left it. [place] says where under [to] a file
     * goes, by its path under [from]; null: it is not copied.
     */
    fun copy(from: File, to: File, journal: Journal? = null, place: (String) -> String? = { it }): Copied {
        val made = ArrayList<File>()
        val cleaned = HashSet<File>()
        var failed = 0
        var redated = 0
        // Listed before the first copy: a file written by the copy is never copied again. Where the
        // new folder is inside the old one, what is under it is not taken, so that the folder is
        // not copied into itself.
        val under = to.canonicalPath.trimEnd('/') + "/"
        val inside = under.startsWith(from.canonicalPath.trimEnd('/') + "/")
        val files = from.walkTopDown().filter { it.isFile && !isPart(it) }.toList()
        for ((at, file) in files.withIndex()) {
            progress = "${at + 1} of ${files.size} files"
            if (inside && file.canonicalPath.startsWith(under)) continue
            val target = File(to, place(file.relativeTo(from).path) ?: continue)
            // Part files of a copy that was cut off.
            target.parentFile?.let { folder -> if (cleaned.add(folder)) folder.listFiles { one -> isPart(one) }?.forEach { it.delete() } }
            val replace = target.exists()
            if (replace && journal?.left(target) != true) continue
            // Written under a name made up for this copy and renamed when whole: a copy that was
            // cut off (the storage full, a card taken out) is never taken for the save, and no file
            // already in the folder is written over. The copy keeps the file's time, so that a
            // resume state made after that save still counts as the newer.
            var part: File? = null
            val whole = runCatching {
                target.parentFile?.mkdirs()
                part = File.createTempFile(PART, ".part", target.parentFile)
                file.copyTo(part!!, overwrite = true)
                val dated = part!!.setLastModified(file.lastModified())
                journal?.note(target, part!!.length(), part!!.lastModified())
                if (target.exists() != replace || !part!!.renameTo(target)) throw IOException("Could not rename ${part!!.name}")
                if (!dated || abs(target.lastModified() - file.lastModified()) > 2000) redated++
            }.isSuccess
            if (whole) {
                made += target
            } else {
                part?.delete()
                failed++
            }
        }
        return Copied(made, failed, redated)
    }

    private const val PART = ".furoshiki-copy-"

    private fun isPart(file: File) = file.name.startsWith(PART) && file.name.endsWith(".part")
}
