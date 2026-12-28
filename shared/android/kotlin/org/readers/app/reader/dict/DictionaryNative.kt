// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

/**
 * The dictionary engine (shared/dict), through shared/android/native/dictionary_jni.cpp: in
 * libfuroshiki.so in Furoshiki, and in libreader_logic.so in an app without native code of its own
 * (Furochibi). Where neither has it (Furoshiki's tests on a computer), [available] is false and the
 * dictionaries are in SQLite.
 *
 * Lists come back as one string: records apart by U+001E, fields by U+001F.
 */
internal object DictionaryNative {
    /** Told the banks done of an import, and asked whether it is to go on (from any thread). */
    interface Progress {
        fun step(done: Int, total: Int)
        fun keepGoing(): Boolean
        /** The dictionary's files are written; it joins the library when this returns (imports side by side wait here for their turn). */
        fun beforeJoin()
    }

    val available: Boolean by lazy {
        has { System.loadLibrary("furoshiki") } || has { org.readers.app.reader.NativeLogic }
    }

    /** Whether the engine answers once [load] has loaded a library; false where there is no such library. */
    private fun has(load: () -> Unit): Boolean = try {
        load()
        probe()
    } catch (e: Throwable) {
        false
    }

    /** A list's records, each as its fields. */
    fun records(text: String): List<List<String>> =
        if (text.isEmpty()) emptyList()
        else text.split('\u001e').filter { it.isNotEmpty() }.map { it.split('\u001f') }

    @JvmStatic external fun probe(): Boolean
    @JvmStatic external fun open(folder: String): Long
    @JvmStatic external fun close(handle: Long)
    @JvmStatic external fun dictionaries(handle: Long): String
    @JvmStatic external fun hasEnabled(handle: Long): Boolean
    @JvmStatic external fun setEnabled(handle: Long, ids: LongArray, enabled: Boolean)
    @JvmStatic external fun setOrder(handle: Long, ids: LongArray)
    /** Puts the dictionary `id` where `oldId` is, with its enabled state, and removes `oldId`; false when that could not be saved. */
    @JvmStatic external fun takePlace(handle: Long, id: Long, oldId: Long): Boolean
    @JvmStatic external fun delete(handle: Long, ids: LongArray)
    @JvmStatic external fun compact(handle: Long)
    @JvmStatic external fun uncovered(handle: Long): Int
    @JvmStatic external fun findTerms(handle: Long, keys: Array<String>, game: String): String
    @JvmStatic external fun definition(handle: Long, dictionary: Long, entry: Int): String
    /** Definitions of (dictionary shl 32 or entry), UTF-8, apart by U+001E. */
    @JvmStatic external fun definitions(handle: Long, ids: LongArray): ByteArray
    @JvmStatic external fun findMeta(handle: Long, expressions: Array<String>): String
    @JvmStatic external fun findKanji(handle: Long, character: String): String
    @JvmStatic external fun findKanjiMeta(handle: Long, character: String): String
    @JvmStatic external fun media(handle: Long, dictionary: Long, path: String): ByteArray?
    @JvmStatic external fun styles(handle: Long): String
    @JvmStatic external fun importZip(handle: Long, path: String, progress: Progress?, threads: Int, aheadMb: Int, replaceId: Long): String
}
