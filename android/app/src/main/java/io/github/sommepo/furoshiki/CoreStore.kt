// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.os.Build
import io.github.sommepo.furoshiki.reader.Net
import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.nio.channels.FileLock
import java.security.MessageDigest
import java.util.concurrent.locks.ReentrantLock
import java.util.zip.ZipFile
import io.github.sommepo.furoshiki.reader.NativeLogic
import kotlin.concurrent.withLock

/**
 * Cores a user installs, updates, rolls back and removes. The list of cores, the choice of a
 * release and every change in the cores folder are the rules shared with the desktop program
 * (shared/cores/core_index.h, core_folder.h); here are the download, the zip and the folder's
 * lock. No screens (CoresActivity).
 *
 * The folder is internal storage, `filesDir/cores`, as external storage is mounted noexec.
 * core_folder.h says what is in it; `.lock` is held (FileLock) while anything there changes.
 * A core is never swapped while it is loaded elsewhere: on Android the game runs in its own
 * process, which keeps the old file mapped, and every start loads the newest.
 */
object CoreStore {
    const val INDEX_URL = "https://raw.githubusercontent.com/sommepo/furoshiki/cores-index/index.json"
    /** An index that lists no cores: what an address with nothing published yet stands for. */
    const val EMPTY_INDEX = """{"format":1,"cores":[]}"""

    /** A message for the user, said after "Couldn't install the X core: ". */
    class CoreError(message: String, cause: Throwable? = null) : Exception(message, cause)

    class Cancelled : Exception("Cancelled")

    data class Asset(val url: String, val size: Long, val unpackedSize: Long, val sha256: String)

    data class Release(
        val revision: Int,
        val apiVersion: Int,
        val minProgram: String,
        val upstreamVersion: String,
        val sourceCommit: String,
        val notes: String,
        val platforms: Map<String, Asset>,
    )

    data class IndexCore(
        val id: String,
        val console: String,
        val kind: String,
        val name: String,
        val system: String,
        val shortName: String,
        val licence: String,
        val sourceUrl: String,
        val runsOn: String,
        val savesNote: String,
        val releases: List<Release>,
    )

    /** What an installed core's core.json says of it. */
    data class Installed(
        val id: String,
        val key: String,
        val name: String,
        val system: String,
        val shortName: String,
        val gameId: String,
        val revision: Int,
        val apiVersion: Int,
        val upstreamVersion: String,
        val minProgram: String,
        val licence: String,
        val sourceUrl: String,
        val sourceCommit: String,
        val local: Boolean,
        /** The button bits of the 16 pad buttons, where the core says them. */
        val pad: List<Int>?,
    )

    class Pick(val release: Release?, val asset: Asset?, val needsProgram: String)

    fun folder(context: Context) = File(context.filesDir, "cores")

    /** This device's platform as the index names it. */
    fun platform(): String =
        if (Build.SUPPORTED_ABIS.firstOrNull() == "x86_64") "android-x64" else "android-arm64"

    /** Only automatic offers respect a previous removal. Explicit installs remain available. */
    fun suggest(cores: File, entry: IndexCore, wanted: Set<String>, installed: Boolean): Boolean =
        !installed && entry.console in wanted &&
            !File(cores, "${entry.id}.disabled").isFile && !File(cores, "${entry.id}.remove").isFile

    fun coreFile(id: String) = "libreader_core_$id.so"

    // ---- The index ----

    /** What a shared rule gave, or its reason as an error for the user. */
    private fun <T> orError(work: (Array<String?>) -> T?): T {
        val problem = arrayOfNulls<String>(1)
        return work(problem) ?: throw CoreError(problem[0].orEmpty())
    }

    private fun check(error: String) {
        if (error.isNotEmpty()) throw CoreError(error)
    }

    fun parseIndex(text: String): List<IndexCore> = orError { NativeLogic.coreList(text, it) }.map(::indexCore)

    /** From logic_jni.cpp's strings: the core's own, each release's, and each of its downloads'. */
    private fun indexCore(given: Array<String>): IndexCore {
        val s = given.iterator()
        val core = IndexCore(
            s.next(), s.next(), s.next(), s.next(), s.next(), s.next(), s.next(), s.next(), s.next(), s.next(), emptyList()
        )
        val releases = ArrayList<Release>()
        while (s.hasNext()) {
            releases += Release(
                s.next().toInt(), s.next().toInt(), s.next(), s.next(), s.next(), s.next(),
                List(s.next().toInt()) { s.next() to Asset(s.next(), s.next().toLong(), s.next().toLong(), s.next()) }.toMap()
            )
        }
        return core.copy(releases = releases)
    }

    /** `base`'s cores with `extra`'s: a core both name is `extra`'s. */
    fun merge(base: List<IndexCore>, extra: List<IndexCore>): List<IndexCore> {
        val ids = extra.map { it.id }.toSet()
        return base.filter { it.id !in ids } + extra
    }

    /**
     * The release of `core` to install here: the newest with a download for `platform` that
     * `program` runs; else none, with the Furoshiki the newest one needs.
     */
    fun pick(core: IndexCore, platform: String, program: String): Pick {
        val needs = arrayOfNulls<String>(1)
        val releases = core.releases
        val at = NativeLogic.corePick(
            IntArray(releases.size) { releases[it].apiVersion }, Array(releases.size) { releases[it].minProgram },
            BooleanArray(releases.size) { platform in releases[it].platforms }, program, needs
        )
        return Pick(releases.getOrNull(at), releases.getOrNull(at)?.platforms?.get(platform), needs[0].orEmpty())
    }

    /**
     * The core to offer for `console` here. Several cores may name one console (one for the
     * desktop, one for Android): the first with a download that `platform` and `program` can use
     * is taken; where none has one, the first that names the console, with why it has none.
     */
    fun forConsole(index: List<IndexCore>, console: String, platform: String, program: String): Pair<IndexCore, Pick>? {
        val picks = index.filter { it.console == console }.map { it to pick(it, platform, program) }
        return picks.firstOrNull { it.second.release != null && it.second.asset != null } ?: picks.firstOrNull()
    }

    /** This program's version as the index's `min_program` is compared with: a build of no release is "dev". */
    fun program(): String = BuildConfig.FUROSHIKI_RELEASE.ifEmpty { "dev" }

    /** Reads up to `limit` bytes from `input`; throws CoreError if the stream exceeds `limit`. */
    private fun readBounded(input: java.io.InputStream, limit: Int): ByteArray {
        val out = java.io.ByteArrayOutputStream()
        val buf = ByteArray(8192)
        var total = 0
        while (true) {
            val got = input.read(buf)
            if (got < 0) break
            total += got
            if (total > limit) throw CoreError("the file is larger than expected")
            out.write(buf, 0, got)
        }
        return out.toByteArray()
    }

    private const val INDEX_LIMIT = 4 shl 20

    /** Fetches raw bytes from an https, http or file address; returns null on HTTP 404. */
    fun fetchBytes(address: String): ByteArray? {
        if (address.startsWith("file:", ignoreCase = true)) {
            return File(java.net.URI(address)).inputStream().use { readBounded(it, INDEX_LIMIT) }
        }
        return try {
            Net.bytes(address, limit = INDEX_LIMIT)
        } catch (e: Net.HttpException) {
            if (e.code == 404) null else throw IOException("server returned HTTP ${e.code}")
        }
    }

    /** Fetches a text (the index) from an https, http or file address. */
    fun fetchText(address: String): String =
        fetchBytes(address)?.toString(Charsets.UTF_8) ?: EMPTY_INDEX

    /** Verifies raw index bytes against a hex-encoded detached Ed25519 signature. */
    fun verifyIndex(bytes: ByteArray, signatureHex: String, publicKeyHex: String = NativeLogic.coreListKey()): Boolean =
        NativeLogic.coreListSigned(bytes, signatureHex, publicKeyHex)

    /**
     * Fetches a signed index and its detached `.sig` file, verifying Ed25519 before returning.
     * Returns null if the index itself returns HTTP 404 (no cores published yet).
     */
    fun fetchSignedIndex(address: String, publicKeyHex: String = NativeLogic.coreListKey()): Pair<ByteArray, String>? {
        val bytes = fetchBytes(address) ?: return null
        val sigBytes = fetchBytes("$address.sig")
            ?: throw CoreError("Couldn't verify the core list signature. Try again later.")
        val sig = sigBytes.toString(Charsets.UTF_8).trim()
        if (!verifyIndex(bytes, sig, publicKeyHex)) {
            throw CoreError("Couldn't verify the core list signature. Try again later.")
        }
        return bytes to sig
    }

    // ---- Installed cores ----

    /** From logic_jni.cpp's strings. */
    private fun installedCore(s: Array<String>) = Installed(
        s[0], s[1], s[2], s[3], s[4], s[5], s[6].toInt(), s[7].toInt(), s[8], s[9], s[10], s[11], s[12], s[13].isNotEmpty(),
        s[14].takeIf { it.isNotEmpty() }?.split(' ')?.map { it.toInt() }
    )

    /** Every core installed in `cores`, by id. */
    fun installed(cores: File): Map<String, Installed> =
        NativeLogic.coresInstalled(cores.path).map(::installedCore).associateBy { it.id }

    /** The revision before, for Roll back: its revision (0 when unknown), or null when none. */
    fun previous(cores: File, id: String): Int? = NativeLogic.coresPrevious(cores.path, id).takeIf { it >= 0 }

    /** The crash mark around a core's start; `GameActivity` writes it. */
    fun markLoading(cores: File, id: String, on: Boolean) = NativeLogic.coresMarkLoading(cores.path, id, on)

    fun crashed(cores: File, id: String) = NativeLogic.coresCrashedLoading(cores.path, id)

    // ---- The lock ----

    private val inProcess = ReentrantLock()

    /** Runs `work` holding the cores folder's lock, against this process and the app's others. */
    fun <T> locked(cores: File, work: () -> T): T = inProcess.withLock {
        cores.mkdirs()
        RandomAccessFile(File(cores, ".lock"), "rw").use { file ->
            val lock: FileLock = file.channel.lock()
            try {
                work()
            } finally {
                runCatching { lock.release() }
            }
        }
    }

    /**
     * Finishes a change of the cores folder that stopped half way, and clears what an install
     * left. Under the lock, before any core is looked for. Returns a line a change, for the log.
     */
    fun cleanUp(cores: File): List<String> = NativeLogic.coresApplyPending(cores.path).asList()

    // ---- An install ----

    fun sha256(file: File): String {
        val digest = MessageDigest.getInstance("SHA-256")
        file.inputStream().use { input ->
            val buffer = ByteArray(1 shl 16)
            while (true) {
                val got = input.read(buffer)
                if (got < 0) break
                digest.update(buffer, 0, got)
            }
        }
        return digest.digest().joinToString("") { "%02x".format(it) }
    }

    /**
     * Downloads `address` into `to` (a `.part` file in `.tmp`), saying how many bytes came;
     * `cancelled` is asked between blocks. The file is removed on a cancel or an error.
     */
    fun download(address: String, to: File, progress: (Long) -> Unit, cancelled: () -> Boolean) {
        try {
            Net.download(address, to, { !cancelled() }) { got, _ -> progress(got) }
        } catch (e: Net.Cancelled) {
            throw Cancelled()
        } catch (e: Exception) {
            val refused = (e as? Net.DownloadException)?.problem == Net.Problem.REFUSED
            throw CoreError(
                if (refused) "the server returned ${e.message}. Try again later"
                else "the download failed. Check your connection and try again",
                e,
            )
        }
    }

    /** Whether `cores` has room for a download of `size` that unpacks to `unpacked` (0: not known). */
    fun roomFor(cores: File, size: Long, unpacked: Long): Boolean {
        cores.mkdirs()
        return cores.usableSpace >= NativeLogic.coreSpaceNeeded(size, unpacked)
    }

    /**
     * Unpacks `zip` into the new folder `into`, refusing an entry whose path is absolute, has a
     * backslash, a drive letter or "..", or lands outside `into`, and stopping past `cap` bytes
     * unpacked. Entries are always written as regular files, never symlinks. A zip whose files are
     * all in one folder is unpacked without it. The core's libraries are made read-only, as
     * Android loads no code the app can still write.
     */
    fun safeUnpack(zip: File, into: File, cap: Long) {
        into.deleteRecursively()
        try {
            ZipFile(zip).use { archive ->
                val entries = archive.entries().toList()
                val paths = orError { problem ->
                    NativeLogic.coreZipPaths(Array(entries.size) { entries[it].name }, LongArray(entries.size) { entries[it].size }, cap, problem)
                }
                if (!into.mkdirs() && !into.isDirectory) throw CoreError("couldn't make the folder ${into.path}")
                val root = into.canonicalPath + File.separator
                var written = 0L
                val buffer = ByteArray(1 shl 16)
                for ((entry, name) in entries.zip(paths)) {
                    if (name.isEmpty()) continue
                    val target = File(into, name)
                    if (!(target.canonicalPath + File.separator).startsWith(root)) {
                        throw CoreError("the zip file has a path outside its folder ($name)")
                    }
                    if (entry.isDirectory) {
                        target.mkdirs()
                        continue
                    }
                    // ZipFile does not read an entry's Unix mode, so an entry that is a link is
                    // written as a plain file holding its target: no link is ever made.
                    target.parentFile?.mkdirs()
                    if (!target.parentFile!!.canonicalPath.plus(File.separator).startsWith(root)) {
                        throw CoreError("the zip file has a path outside its folder ($name)")
                    }
                    archive.getInputStream(entry).use { input ->
                        target.outputStream().use { output ->
                            while (true) {
                                val got = input.read(buffer)
                                if (got < 0) break
                                if (got.toLong() > cap - written) throw CoreError("the zip file unpacks to more than it should")
                                written += got
                                output.write(buffer, 0, got)
                            }
                        }
                    }
                }
            }
            into.walkTopDown().filter { it.isFile && it.name.endsWith(".so") }.forEach { it.setWritable(false, false) }
        } catch (e: Exception) {
            into.deleteRecursively()
            throw when (e) {
                is CoreError -> e
                is java.util.zip.ZipException -> CoreError("the file isn't a zip file, or it is damaged")
                else -> CoreError("couldn't unpack it (${e.message ?: e.javaClass.simpleName}). Check that there is free space")
            }
        }
    }

    /** Reads the core.json in a core's zip without unpacking it. */
    fun peek(zip: File): Installed {
        try {
            ZipFile(zip).use { archive ->
                val entries = archive.entries().toList()
                val entry = entries.getOrNull(NativeLogic.coreJsonEntry(Array(entries.size) { entries[it].name }))
                    ?: throw CoreError(NativeLogic.coreNoJson())
                val text = archive.getInputStream(entry).use { readBounded(it, 1 shl 20).toString(Charsets.UTF_8) }
                return installedCore(orError { NativeLogic.coreCheckJson(text, it) })
            }
        } catch (e: java.util.zip.ZipException) {
            throw CoreError("the file isn't a zip file")
        }
    }

    fun usableId(id: String): Boolean = NativeLogic.coreUsableId(id)

    /** Checks that `folder` holds a core this program can load, and the core `wantId` where given. */
    fun checkFolder(folder: File, wantId: String?, program: String): Installed =
        installedCore(orError { NativeLogic.coreCheck(folder.path, wantId.orEmpty(), program, it) })

    /** Marks the core in `folder` as installed from a file. */
    fun markLocal(folder: File) = NativeLogic.coreMarkLocal(folder.path)

    /** Puts `<id>.new` in place as `<id>`, the one before kept as `<id>.prev`. Under the lock. */
    fun place(cores: File, id: String) = check(NativeLogic.coresPlace(cores.path, id))

    /** Removes the installed copy of a core and its revision before. Under the lock. */
    fun remove(cores: File, id: String) = check(NativeLogic.coresRemove(cores.path, id))

    /** Puts the revision before back, the current one dropped. Under the lock. */
    fun rollBack(cores: File, id: String) = check(NativeLogic.coresRollBack(cores.path, id))

    /**
     * An installed core's licence files, for Settings › About › Open-source licences: its
     * COPYING.txt, SOURCE.txt and everything under licenses/.
     */
    fun licenceFiles(cores: File): List<Pair<String, File>> {
        val out = ArrayList<Pair<String, File>>()
        for ((id, about) in installed(cores)) {
            val dir = File(cores, id)
            val name = about.system.ifEmpty { about.name.ifEmpty { id } }
            File(dir, "COPYING.txt").takeIf { it.isFile }?.let { out += "$name core: licence" to it }
            File(dir, "SOURCE.txt").takeIf { it.isFile }?.let { out += "$name core: source code" to it }
            File(dir, "licenses").walkTopDown().filter { it.isFile }.sortedBy { it.path }.forEach { file ->
                val title = if (file.parentFile?.name == "third-party") "libraries" else file.nameWithoutExtension.replace('-', ' ')
                out += "$name core: $title" to file
            }
        }
        return out
    }
}
