// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.net.Uri
import android.os.Environment
import android.provider.DocumentsContract
import android.provider.MediaStore
import java.io.File

/**
 * Offline word audio (WordAudio.fromLocal): where the file the picker chose is on the device.
 * The add-on's android.db can be several gigabytes, so it is read in place, through its path,
 * which the app may open because it has access to all files; it is never copied.
 */
object LocalAudioFile {
    /** How many recordings the chosen file lists, counted when it was chosen. */
    const val KEY_COUNT = "reader_word_audio_local_count"

    /** The path of a file the picker chose, or null where the picker does not say it. */
    fun pathOf(context: Context, uri: Uri): String? {
        if (uri.scheme == "file") return uri.path
        val id = runCatching { DocumentsContract.getDocumentId(uri) }.getOrNull()
        if (id != null) {
            when (uri.authority) {
                "com.android.externalstorage.documents" -> return storagePath(id)
                "com.android.providers.downloads.documents" -> {
                    if (id.startsWith("raw:")) return id.removePrefix("raw:")
                    val number = id.substringAfter("msf:").toLongOrNull()
                    if (number != null) {
                        dataOf(context, android.content.ContentUris.withAppendedId(MediaStore.Files.getContentUri("external"), number))
                            ?.let { return it }
                    }
                }
                "com.android.providers.media.documents" -> {
                    val number = id.substringAfter(':').toLongOrNull()
                    if (number != null) {
                        dataOf(context, android.content.ContentUris.withAppendedId(MediaStore.Files.getContentUri("external"), number))
                            ?.let { return it }
                    }
                }
            }
        }
        return dataOf(context, uri)
    }

    /** "primary:Download/android.db" or "1234-5678:Audio/android.db" as a path. */
    fun storagePath(id: String): String? {
        val volume = id.substringBefore(':', "")
        if (volume.isEmpty()) return null
        val base = if (volume == "primary") Environment.getExternalStorageDirectory().path else "/storage/$volume"
        return File(base, id.substringAfter(':')).path
    }

    private fun dataOf(context: Context, uri: Uri): String? = runCatching {
        @Suppress("DEPRECATION")
        context.contentResolver.query(uri, arrayOf(MediaStore.MediaColumns.DATA), null, null, null)?.use {
            if (it.moveToFirst()) it.getString(0)?.takeIf { path -> path.isNotEmpty() } else null
        }
    }.getOrNull()
}
