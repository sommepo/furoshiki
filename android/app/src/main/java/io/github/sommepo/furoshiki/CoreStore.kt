// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.os.Build
import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL
import java.nio.channels.FileLock
import java.security.MessageDigest
import java.util.concurrent.locks.ReentrantLock
import java.util.zip.ZipFile
import kotlin.concurrent.withLock
import org.json.JSONObject

/**
 * Cores a user installs, updates, rolls back and removes (home/docs/cores.md, "Safe installs,
 * updates, rollback, locking, and crash recovery"), as the desktop's `home/src/core_store.*`:
 * the index of cores published for download, the download, its checksum, a safe unpack into
 * `<id>.new`, and the swap that keeps `<id>.prev`. No screens here (CoresActivity).
 *
 * The folder is internal storage, `filesDir/cores`, as external storage is mounted noexec:
 *   <id>/        an installed core (core.json, libreader_core_<id>.so, COPYING.txt, SOURCE.txt, licenses/)
 *   <id>.disabled ignore any copy packaged in the APK
 *   <id>.prev/   the revision before, for Roll back
 *   <id>.new/    an unpack not finished (cleared under the lock)
 *   <id>.loading the core was being started; still there later, it crashed doing so
 *   .tmp/        downloads not finished
 *   .lock        held (FileLock) while anything here changes
 * A core is never swapped while it is loaded elsewhere: on Android the game runs in its own
 * process, which keeps the old file mapped, and every start loads the newest.
 */
object CoreStore {
    /** READER_CORE_API_VERSION of cores/reader_core.h: a core of another interface is refused. */
    const val API_VERSION = 1
    const val INDEX_FORMAT = 1
    const val INDEX_URL = "https://raw.githubusercontent.com/sommepo/furoshiki/cores-index/index.json"
    /** An index that lists no cores: what an address with nothing published yet stands for. */
    const val EMPTY_INDEX = """{"format":1,"cores":[]}"""

    /** A message for the user, said after "Couldn't install the X core: ". */
    class CoreError(message: String) : Exception(message)

    class Cancelled : Exception("Cancelled")

    data class Asset(val url: String, val size: Long, val unpackedSize: Long, val sha256: String)

    data class Release(
        val revision: Int,
        val upstreamVersion: String,
        val apiVersion: Int,
        val minProgram: String,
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
        val revision: Int,
        val upstreamVersion: String,
        val apiVersion: Int,
        val minProgram: String,
        val licence: String,
        val sourceUrl: String,
        val sourceCommit: String,
        val local: Boolean,
        val gameId: String,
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

    fun parseIndex(text: String): List<IndexCore> {
        val root = runCatching { JSONObject(text) }.getOrNull()
            ?: throw CoreError("Couldn't read the list of cores. Try again later.")
        val format = root.optInt("format", 0)
        if (format > INDEX_FORMAT) throw CoreError("Update Furoshiki to see newer cores.")
        if (format < 1) throw CoreError("Couldn't read the list of cores. Try again later.")
        val out = ArrayList<IndexCore>()
        val cores = root.optJSONArray("cores") ?: return out
        for (i in 0 until cores.length()) {
            val given = cores.optJSONObject(i) ?: continue
            val id = given.optString("id")
            val console = given.optString("console")
            if (!usableId(id) || console.isEmpty()) continue
            val releases = ArrayList<Release>()
            val list = given.optJSONArray("releases")
            for (j in 0 until (list?.length() ?: 0)) {
                val r = list!!.optJSONObject(j) ?: continue
                val platforms = HashMap<String, Asset>()
                r.optJSONObject("platforms")?.let { all ->
                    for (name in all.keys()) {
                        val a = all.optJSONObject(name) ?: continue
                        val asset = Asset(a.optString("url"), a.optLong("size"), a.optLong("unpacked_size"), a.optString("sha256").lowercase())
                        if (asset.url.isNotEmpty() && asset.sha256.length == 64) platforms[name] = asset
                    }
                }
                val revision = r.optInt("revision")
                if (revision <= 0) continue
                releases += Release(
                    revision, r.optString("upstream_version"), r.optInt("api_version"), r.optString("min_program"),
                    r.optString("source_commit"), r.optString("notes"), platforms
                )
            }
            releases.sortByDescending { it.revision }
            out += IndexCore(
                id, console, given.optString("kind"), given.optString("name"), given.optString("system"),
                given.optString("short_name"), given.optString("licence"), given.optString("source_url"),
                given.optString("runs_on"), given.optString("saves_note"), releases
            )
        }
        return out
    }

    /** `base`'s cores with `extra`'s: a core both name is `extra`'s. */
    fun merge(base: List<IndexCore>, extra: List<IndexCore>): List<IndexCore> {
        val ids = extra.map { it.id }.toSet()
        return base.filter { it.id !in ids } + extra
    }

    private data class ParsedVersion(val numbers: List<Int>, val pre: List<String>)

    private fun parseVersion(raw: String): ParsedVersion? {
        var s = raw.trim()
        if (s.startsWith("v") || s.startsWith("V")) s = s.substring(1)
        val plus = s.indexOf('+')
        if (plus >= 0) s = s.substring(0, plus)
        if (s.isEmpty()) return null
        val dash = s.indexOf('-')
        val main = if (dash >= 0) s.substring(0, dash) else s
        val suffix = if (dash >= 0) s.substring(dash + 1) else ""
        if (dash >= 0 && suffix.isEmpty()) return null
        val nums = main.split('.').map {
            val n = it.toIntOrNull()
            if (it.isEmpty() || n == null || n < 0) return null
            n
        }
        val pre = if (suffix.isEmpty()) emptyList() else suffix.split('.').also { list ->
            if (list.any { it.isEmpty() }) return null
        }
        return ParsedVersion(nums, pre)
    }

    private fun comparePreIdentifier(a: String, b: String): Int {
        val ai = a.toIntOrNull()
        val bi = b.toIntOrNull()
        if (ai != null && bi != null) return ai.compareTo(bi)
        if ((ai != null) != (bi != null)) return if (ai != null) -1 else 1
        fun splitTail(s: String): Pair<String, Int>? {
            var cut = s.length
            while (cut > 0 && s[cut - 1].isDigit()) cut--
            if (cut == s.length) return null
            val num = s.substring(cut).toIntOrNull() ?: return null
            return s.substring(0, cut) to num
        }
        val at = splitTail(a)
        val bt = splitTail(b)
        if (at != null && bt != null && at.first == bt.first) return at.second.compareTo(bt.second)
        return a.compareTo(b)
    }

    /** Whether program version `have` is `need` or newer; a non-release build ("dev") is newest. */
    fun programAtLeast(have: String, need: String): Boolean {
        if (need.isBlank()) return true
        val b = parseVersion(need) ?: return false
        val a = parseVersion(have) ?: return true
        for (i in 0 until maxOf(a.numbers.size, b.numbers.size)) {
            val x = a.numbers.getOrElse(i) { 0 }
            val y = b.numbers.getOrElse(i) { 0 }
            if (x != y) return x > y
        }
        if (a.pre.isEmpty() && b.pre.isEmpty()) return true
        if (a.pre.isEmpty() != b.pre.isEmpty()) return a.pre.isEmpty()
        for (i in 0 until minOf(a.pre.size, b.pre.size)) {
            val cmp = comparePreIdentifier(a.pre[i], b.pre[i])
            if (cmp != 0) return cmp > 0
        }
        return a.pre.size >= b.pre.size
    }

    // The first downloadable cores also run on the 0.7.0 betas and release candidates.
    private val preview = Regex("""[vV]?0\.7\.0-(?:beta|rc)(?:\.?[0-9]+)?(?:\+[^ ]+)?""")

    fun supportsCore(program: String, minimum: String): Boolean =
        programAtLeast(program, minimum) || (minimum == "0.7.0" && preview.matches(program))

    /**
     * The release of `core` to install here: the newest of this interface with a download for
     * `platform` that `program` runs; else none, with the Furoshiki the newest one needs.
     */
    fun pick(core: IndexCore, platform: String, program: String): Pick {
        var needs = ""
        for (release in core.releases) {
            if (release.apiVersion != API_VERSION) continue
            val asset = release.platforms[platform] ?: continue
            if (!supportsCore(program, release.minProgram)) {
                if (needs.isEmpty()) needs = release.minProgram
                continue
            }
            return Pick(release, asset, needs)
        }
        return Pick(null, null, needs)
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

    /** Fetches raw bytes from an https, http or file address; returns null on HTTP 404. */
    fun fetchBytes(address: String): ByteArray? {
        val url = URL(address)
        val scheme = url.protocol.lowercase()
        if (scheme != "https" && scheme != "http" && scheme != "file") {
            throw CoreError("unsupported index address")
        }
        val connection = url.openConnection()
        val http = connection as? HttpURLConnection
        try {
            connection.connectTimeout = 15_000
            connection.readTimeout = 30_000
            http?.let {
                if (it.responseCode == HttpURLConnection.HTTP_NOT_FOUND) return null
                if (it.responseCode !in 200..299) throw IOException("server returned HTTP ${it.responseCode}")
            }
            return connection.getInputStream().use { readBounded(it, 4 shl 20) }
        } finally {
            http?.disconnect()
        }
    }

    /** Fetches a text (the index) from an https, http or file address. */
    fun fetchText(address: String): String =
        fetchBytes(address)?.toString(Charsets.UTF_8) ?: EMPTY_INDEX

    /** Verifies raw index bytes against a hex-encoded detached Ed25519 signature. */
    fun verifyIndex(bytes: ByteArray, signatureHex: String, publicKeyHex: String = Ed25519.PUBLIC_KEY_HEX): Boolean =
        Ed25519.verifyHex(bytes, signatureHex, publicKeyHex)

    /**
     * Fetches a signed index and its detached `.sig` file, verifying Ed25519 before returning.
     * Returns null if the index itself returns HTTP 404 (no cores published yet).
     */
    fun fetchSignedIndex(address: String, publicKeyHex: String = Ed25519.PUBLIC_KEY_HEX): Pair<ByteArray, String>? {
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

    fun parseInstalled(text: String): Installed? {
        val root = runCatching { JSONObject(text) }.getOrNull() ?: return null
        if (root.optInt("format") != 1 || root.optString("key").isEmpty()) return null
        return Installed(
            root.optString("id"), root.optString("key"), root.optString("name"), root.optString("system"),
            root.optString("short"), root.optInt("revision"), root.optString("upstream_version"),
            root.optInt("api_version"), root.optString("min_program"), root.optString("licence"),
            root.optString("source_url"), root.optString("source_commit"), root.optString("source") == "local",
            root.optString("game_id"), root.optJSONArray("android_pad")?.let { bits ->
                if (bits.length() != 16) return null
                List(16) { bits.optInt(it, -1) }.also { if (it.any { bit -> bit !in 0..63 }) return null }
            }
        )
    }

    /** Every core installed in `cores`, by id. */
    fun installed(cores: File): Map<String, Installed> {
        val out = LinkedHashMap<String, Installed>()
        for (dir in cores.listFiles().orEmpty().sortedBy { it.name }) {
            if (!dir.isDirectory || dir.name.contains('.')) continue
            val about = runCatching { parseInstalled(File(dir, "core.json").readText()) }.getOrNull() ?: continue
            if (about.id == dir.name && usableId(about.id) && usableId(about.key) &&
                File(dir, coreFile(about.id)).isFile) out[about.id] = about
        }
        return out
    }

    /** The revision before, for Roll back: its revision (0 when unknown), or null when none. */
    fun previous(cores: File, id: String): Int? {
        if (!usableId(id)) return null
        val dir = File(cores, "$id.prev")
        if (!dir.isDirectory) return null
        return runCatching { parseInstalled(File(dir, "core.json").readText())?.revision }.getOrNull() ?: 0
    }

    /** The crash mark around a core's start; `GameActivity` writes it. */
    fun markLoading(cores: File, id: String, on: Boolean) {
        if (!usableId(id)) return
        val mark = File(cores, "$id.loading")
        if (on) runCatching { cores.mkdirs(); mark.writeText("") } else mark.delete()
    }

    fun crashed(cores: File, id: String) = usableId(id) && File(cores, "$id.loading").isFile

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

    /** Whether [folder] holds the core [id] whole: a core.json that names it, and its library. */
    fun holdsCore(folder: File, id: String): Boolean {
        val about = runCatching { parseInstalled(File(folder, "core.json").readText()) }.getOrNull() ?: return false
        return about.id == id && File(folder, coreFile(id)).isFile
    }

    /**
     * Puts the cores folder right after a change that did not finish, and clears what an install
     * left. Under the lock, before any core is looked for. In this order:
     * - a removal that was marked (`<id>.remove`) is finished;
     * - where an update or a roll back stopped between its two renames (no `<id>`, the revision
     *   before whole in `<id>.prev`), that revision goes back in place;
     * - `<id>.new`, `<id>.drop` (and `<id>.dropped` of older versions) and downloads are deleted.
     * The rules are the folder examples in shared/cores/tests/install_examples.json, which the
     * desktop's installer follows too. Returns a line a change, for the log.
     */
    fun cleanUp(cores: File): List<String> {
        val done = ArrayList<String>()
        val entries = { cores.listFiles().orEmpty().sortedBy { it.name } }
        for (mark in entries()) {
            if (!mark.isFile || !mark.name.endsWith(".remove")) continue
            val id = mark.name.removeSuffix(".remove")
            if (!usableId(id)) continue
            done += runCatching { remove(cores, id); "removed the $id core" }
                .getOrElse { "couldn't remove the $id core: ${it.message}" }
        }
        for (before in entries()) {
            if (!before.isDirectory || !before.name.endsWith(".prev")) continue
            val id = before.name.removeSuffix(".prev")
            if (!usableId(id) || File(cores, id).exists() || !holdsCore(before, id)) continue
            if (File(cores, "$id.remove").exists()) continue
            // A stale backup from a removal is not an interrupted update or rollback.
            if (File(cores, "$id.disabled").exists() && listOf("new", "drop", "dropped").none {
                    File(cores, "$id.$it").exists()
                }) continue
            done += if (before.renameTo(File(cores, id))) {
                "restored previous $id core after an incomplete update"
            } else {
                "couldn't restore previous $id core"
            }
        }
        for (entry in entries()) {
            if (entry.isDirectory && (entry.name.endsWith(".new") || entry.name.endsWith(".drop") || entry.name.endsWith(".dropped"))) {
                entry.deleteRecursively()
            }
        }
        File(cores, ".tmp").deleteRecursively()
        return done
    }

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
        val url = runCatching { URL(address) }.getOrNull()
            ?: throw CoreError("unsupported download address")
        val scheme = url.protocol.lowercase()
        if (scheme != "https" && scheme != "http") {
            throw CoreError("unsupported download address")
        }
        to.parentFile?.mkdirs()
        var http: HttpURLConnection? = null
        try {
            val connection = url.openConnection()
            http = connection as? HttpURLConnection
            connection.connectTimeout = 15_000
            connection.readTimeout = 30_000
            http?.let {
                it.instanceFollowRedirects = true
                if (it.responseCode !in 200..299) throw CoreError("server returned HTTP ${it.responseCode}. Try again later")
            }
            connection.getInputStream().use { input ->
                to.outputStream().use { output ->
                    val buffer = ByteArray(1 shl 16)
                    var total = 0L
                    while (true) {
                        if (cancelled()) throw Cancelled()
                        val got = input.read(buffer)
                        if (got < 0) break
                        output.write(buffer, 0, got)
                        total += got
                        progress(total)
                    }
                }
            }
        } catch (e: Exception) {
            to.delete()
            throw when (e) {
                is Cancelled, is CoreError -> e
                else -> CoreError("the download stopped (${e.message ?: e.javaClass.simpleName}). Check the connection and try again")
            }
        } finally {
            http?.disconnect()
        }
    }

    /** Whether `cores` has room for a download of `size` that unpacks to `unpacked`. */
    fun roomFor(cores: File, size: Long, unpacked: Long): Boolean {
        cores.mkdirs()
        val s = size.coerceAtLeast(0L)
        val u = unpacked.coerceAtLeast(0L)
        val estUnpacked = if (s > Long.MAX_VALUE / 3) Long.MAX_VALUE else s * 3 / 2
        val maxUnpacked = maxOf(u, estUnpacked)
        val add1 = if (s > Long.MAX_VALUE - maxUnpacked) Long.MAX_VALUE else s + maxUnpacked
        val margin = 16L shl 20
        val need = if (add1 > Long.MAX_VALUE - margin) Long.MAX_VALUE else add1 + margin
        return cores.usableSpace >= need
    }

    /**
     * Unpacks `zip` into the new folder `into`, refusing an entry whose path is absolute, has a
     * backslash, a drive letter or "..", or lands outside `into`, and stopping past `cap` bytes
     * unpacked. Entries are always written as regular files, never symlinks. A zip whose files are
     * all in one folder is unpacked without it. The core's libraries are made read-only, as
     * Android loads no code the app can still write.
     */
    fun safeUnpack(zip: File, into: File, cap: Long) {
        if (cap <= 0L) throw CoreError("the zip file unpacks to more than a core can be")
        into.deleteRecursively()
        try {
            ZipFile(zip).use { archive ->
                val entries = archive.entries().toList()
                if (entries.isEmpty()) throw CoreError("the zip file is empty")
                var declared = 0L
                var top: String? = null
                var oneTop = true
                for (entry in entries) {
                    val name = entry.name
                    if (name.isEmpty() || name.contains('\u0000') || name.startsWith("/") || name.contains('\\') ||
                        (name.length > 1 && name[1] == ':') || name.split('/').contains("..")
                    ) throw CoreError("the zip file has a path outside its folder ($name)")
                    if (entry.size > 0) {
                        if (entry.size > cap - declared) throw CoreError("the zip file unpacks to more than a core can be")
                        declared += entry.size
                    }
                    if (!name.contains('/')) oneTop = false
                    else if (top == null) top = name.substringBefore('/')
                    else if (top != name.substringBefore('/')) oneTop = false
                }
                val strip = oneTop && !top.isNullOrEmpty()
                if (!into.mkdirs() && !into.isDirectory) throw CoreError("couldn't make the folder ${into.path}")
                val root = into.canonicalPath + File.separator
                var written = 0L
                val buffer = ByteArray(1 shl 16)
                for (entry in entries) {
                    val name = if (strip) entry.name.substringAfter('/') else entry.name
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
                                if (got.toLong() > cap - written) throw CoreError("the zip file unpacks to more than a core can be")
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
                val entry = archive.entries().toList()
                    .filter { it.name == "core.json" || (it.name.count { c -> c == '/' } == 1 && it.name.endsWith("/core.json")) }
                    .minByOrNull { it.name.length }
                    ?: throw CoreError("it isn't a Furoshiki core (it has no core.json)")
                val text = archive.getInputStream(entry).use { readBounded(it, 1 shl 20).toString(Charsets.UTF_8) }
                val about = parseInstalled(text) ?: throw CoreError("it isn't a Furoshiki core (its core.json can't be read)")
                if (!usableId(about.id)) throw CoreError("its core.json has no usable id")
                return about
            }
        } catch (e: java.util.zip.ZipException) {
            throw CoreError("the file isn't a zip file")
        }
    }

    fun usableId(id: String): Boolean {
        if (id.isEmpty() || id.length > 64) return false
        val first = id[0]
        if (first !in 'a'..'z' && first !in 'A'..'Z' && first !in '0'..'9') return false
        return id.all { it in 'a'..'z' || it in 'A'..'Z' || it in '0'..'9' || it == '_' || it == '-' }
    }

    /** Checks that `folder` holds a core of this program (its id, interface and library). */
    fun checkFolder(folder: File, wantId: String?, program: String): Installed {
        val text = runCatching { File(folder, "core.json").readText() }.getOrNull()
            ?: throw CoreError("it isn't a Furoshiki core (it has no core.json)")
        val about = parseInstalled(text) ?: throw CoreError("it isn't a Furoshiki core (its core.json can't be read)")
        if (!usableId(about.id)) throw CoreError("its core.json has no usable id")
        if (!usableId(about.key)) throw CoreError("its core.json has no usable console key")
        if (wantId != null && about.id != wantId) throw CoreError("it is the ${about.id} core, not $wantId")
        if (about.apiVersion != API_VERSION) {
            throw CoreError(if (about.apiVersion > API_VERSION) "This core needs a newer version of Furoshiki." else "This core needs an older version of Furoshiki.")
        }
        if (!File(folder, coreFile(about.id)).isFile) throw CoreError("it has no ${coreFile(about.id)}. It may be for another device")
        if (!supportsCore(program, about.minProgram)) throw CoreError("it needs Furoshiki ${about.minProgram} or newer. Update Furoshiki first")
        return about
    }

    /** Marks the core in `folder` as installed from a file (core.json's "source": "local"). */
    fun markLocal(folder: File) {
        val file = File(folder, "core.json")
        runCatching { file.writeText(JSONObject(file.readText()).put("source", "local").toString(1)) }
    }

    /** Puts `<id>.new` in place as `<id>`, the one before kept as `<id>.prev`. Under the lock. */
    fun place(cores: File, id: String) {
        if (!usableId(id)) throw CoreError("not a usable core id")
        val fresh = File(cores, "$id.new")
        val now = File(cores, id)
        val before = File(cores, "$id.prev")
        if (now.isDirectory) {
            before.deleteRecursively()
            if (!now.renameTo(before)) throw CoreError("couldn't back up the installed core")
        }
        if (!fresh.renameTo(now)) {
            if (before.isDirectory && !now.exists()) before.renameTo(now)
            throw CoreError("couldn't move the new core into place")
        }
        File(cores, "$id.loading").delete()
    }

    /**
     * Removes the installed copy of a core and its revision before. Under the lock. `<id>.remove`
     * marks the removal until it is done: one that stops half way is finished by [cleanUp], and
     * the revision before is never taken for one to put back.
     */
    fun remove(cores: File, id: String) {
        if (!usableId(id)) throw CoreError("not a usable core id")
        val mark = File(cores, "$id.remove")
        val askedBefore = mark.isFile
        if (!askedBefore && runCatching { mark.writeText("") }.isFailure) throw CoreError("couldn't write in the cores folder")
        // Stop before touching the active copy if its backup cannot be removed.
        if (!File(cores, "$id.new").deleteRecursively() || !File(cores, "$id.prev").deleteRecursively() ||
            !File(cores, id).deleteRecursively()) {
            // Still installed: a removal asked for now is given up.
            if (!askedBefore) mark.delete()
            throw CoreError("couldn't remove it. Close any game and try again")
        }
        File(cores, "$id.loading").delete()
        if (!mark.renameTo(File(cores, "$id.disabled"))) throw CoreError("couldn't finish removal")
    }

    /** Puts the revision before back, the current one dropped. Under the lock. */
    fun rollBack(cores: File, id: String) {
        if (!usableId(id)) throw CoreError("not a usable core id")
        val before = File(cores, "$id.prev")
        val now = File(cores, id)
        if (!before.isDirectory) throw CoreError("no previous revision available")
        val dropped = File(cores, "$id.drop")
        dropped.deleteRecursively()
        if (now.isDirectory && !now.renameTo(dropped)) throw CoreError("couldn't replace the installed core")
        if (!before.renameTo(now)) {
            dropped.renameTo(now)
            throw CoreError("couldn't restore the previous revision")
        }
        dropped.deleteRecursively()
        File(cores, "$id.loading").delete()
    }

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
