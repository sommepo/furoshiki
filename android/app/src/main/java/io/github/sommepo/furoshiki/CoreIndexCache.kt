// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.NativeLogic
import java.io.File
import java.io.RandomAccessFile
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.util.concurrent.locks.ReentrantLock
import kotlin.concurrent.withLock

/**
 * The list of cores as it was last fetched, kept for when there is no network:
 *   public.json      the published list's bytes (or CoreStore.EMPTY_INDEX where none is published)
 *   public.json.sig  its signature
 *   extra.json       a second, unsigned list that a build may add
 *   .lock            held while any of them is read or written
 * The home page and the Cores screen run in different processes and both fetch the list. Each
 * file is written beside itself and moved into place, and the list and its signature are read
 * and written under one lock, so no reader meets half a file or a list with the signature of
 * another.
 */
class CoreIndexCache(private val dir: File, private val publicKeyHex: String = NativeLogic.coreListKey()) {
    private val publicFile = File(dir, "public.json")
    private val sigFile = File(dir, "public.json.sig")
    private val extraFile = File(dir, "extra.json")

    private fun <T> locked(work: () -> T): T = inProcess.withLock {
        dir.mkdirs()
        RandomAccessFile(File(dir, ".lock"), "rw").use { file ->
            val lock = file.channel.lock()
            try {
                work()
            } finally {
                runCatching { lock.release() }
            }
        }
    }

    /** Writes [bytes] beside [file] and moves them over it. Under the lock. */
    private fun put(file: File, bytes: ByteArray) {
        val part = File.createTempFile("${file.name}-", ".part", dir)
        try {
            part.writeBytes(bytes)
            Files.move(part.toPath(), file.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
        } finally {
            part.delete()
        }
    }

    /** The published list as the files have it now; null when none is kept or it can't be trusted. Under the lock. */
    private fun readPublic(): List<CoreStore.IndexCore>? = runCatching {
        val bytes = publicFile.readBytes()
        val text = bytes.toString(Charsets.UTF_8)
        if (text.trim() != CoreStore.EMPTY_INDEX && !CoreStore.verifyIndex(bytes, sigFile.readText(), publicKeyHex)) {
            return@runCatching null
        }
        CoreStore.parseIndex(text)
    }.getOrNull()

    /**
     * The published list as kept: null when none is kept, it can't be read, or its signature is
     * not the list's.
     */
    fun keptPublic(): List<CoreStore.IndexCore>? = runCatching { locked { readPublic() } }.getOrNull()

    /** The extra list as kept; null when none is kept or it can't be read. */
    fun keptExtra(): List<CoreStore.IndexCore>? =
        runCatching { locked { CoreStore.parseIndex(extraFile.readText()) } }.getOrNull()

    /**
     * Fetches the published list from [address], checks its signature and keeps it. Throws what
     * the fetch threw (a CoreError for a list that can't be trusted or read); the kept copy then
     * stays as it was. Where the address has no list (HTTP 404), a list kept earlier is returned
     * and stays; only where none is kept is "no cores published" written down.
     */
    fun fetchPublic(address: String = CoreStore.INDEX_URL): List<CoreStore.IndexCore> {
        val fetched = CoreStore.fetchSignedIndex(address, publicKeyHex)
        if (fetched == null) {
            return runCatching {
                locked {
                    val last = readPublic()
                    if (last.isNullOrEmpty()) {
                        put(publicFile, CoreStore.EMPTY_INDEX.toByteArray())
                        sigFile.delete()
                    }
                    last.orEmpty()
                }
            }.getOrDefault(emptyList())
        }
        val (bytes, sig) = fetched
        val parsed = CoreStore.parseIndex(bytes.toString(Charsets.UTF_8))
        // A list that can't be kept (no room) is still the list to show now.
        runCatching {
            locked {
                put(publicFile, bytes)
                put(sigFile, (sig + "\n").toByteArray())
            }
        }
        return parsed
    }

    /** Fetches the extra, unsigned list from [address] and keeps it. Throws what the fetch threw. */
    fun fetchExtra(address: String): List<CoreStore.IndexCore> {
        val text = CoreStore.fetchText(address)
        val parsed = CoreStore.parseIndex(text)
        runCatching { locked { put(extraFile, text.toByteArray()) } }
        return parsed
    }

    companion object {
        /** A file lock is the whole process's: its threads take turns here first. */
        private val inProcess = ReentrantLock()

        fun of(filesDir: File) = CoreIndexCache(File(filesDir, "core-index"))
    }
}

/**
 * When the home page fetches the list of cores: once, and again after a fetch that failed, but
 * no sooner than [retryAfterMs] later, as the page asks every time it draws its Cores step.
 * Times are a clock's milliseconds.
 */
class CoreIndexFetch(private val retryAfterMs: Long = 20_000L) {
    /** A fetch is going. */
    @Volatile var fetching = false
        private set

    /** A fetch has ended, well or not: the page waits for this before it says what there is. */
    @Volatile var finished = false
        private set

    /** The last fetch that ended did not get the list. */
    @Volatile var failed = false
        private set

    private var endedAt = 0L

    /** Whether to fetch now; true marks the fetch as going, and [end] must follow. */
    @Synchronized
    fun begin(now: Long): Boolean {
        if (fetching) return false
        if (finished && (!failed || now - endedAt < retryAfterMs)) return false
        fetching = true
        return true
    }

    @Synchronized
    fun end(now: Long, failed: Boolean) {
        fetching = false
        finished = true
        this.failed = failed
        endedAt = now
    }
}
