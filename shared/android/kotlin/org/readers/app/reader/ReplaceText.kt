// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.File
import java.nio.file.Files
import java.nio.file.StandardCopyOption

/**
 * Writes [text] as the whole of this file, in one step: it is written beside the file and moved
 * over it, so a write that is cut off, or two at once from the app's two processes, leaves either
 * the old text or the new. The folder is made where it is missing. False when it could not be
 * written; the file is then as it was. The app's state and settings files are written with this,
 * never with [File.writeText].
 */
fun File.replaceText(text: String): Boolean {
    var part: File? = null
    return try {
        val folder = absoluteFile.parentFile!!
        folder.mkdirs()
        part = File.createTempFile("$name.", ".part", folder)
        part.writeText(text)
        Files.move(part.toPath(), toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
        true
    } catch (e: Exception) {
        ReaderLog.warning("[Files] $name was not written: $e")
        false
    } finally {
        part?.delete()
    }
}
