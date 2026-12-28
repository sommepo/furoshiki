// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import java.io.File

/**
 * Checks whether consoles that require BIOS or firmware files have valid ones installed before
 * launching a game. Used to display status on library cards and during folder setup, and to
 * explain missing files instead of launching to a black screen. Validation rules match each
 * emulator core's requirements.
 */
object Bios {
    enum class State {
        PRESENT,

        /** No folder, an empty one, or files none of which the emulator takes. */
        MISSING,

        /** Only an archive is there: the emulators read the file itself, never a zip. */
        ZIPPED,
    }

    private val ARCHIVES = setOf("zip", "7z", "rar")

    /** DuckStation takes a file by its size alone: a PlayStation's BIOS, a PS2's or a PS3's copy of it (station/src/core/bios.h). */
    private val PS1_SIZES = setOf(0x80000L, 0x400000L, 0x3E66F0L)

    /** PCSX2 looks at files of this size for a BIOS (armsx2_core.cpp, HasBios). */
    private val PS2_SIZES = 256L * 1024..8L * 1024 * 1024

    /** Whether a file of this name and size is what [key]'s emulator takes as its BIOS (the Vita: Sony's firmware file). */
    fun usable(key: String, name: String, length: Long): Boolean {
        val extension = name.substringAfterLast('.', "").lowercase()
        return when (key) {
            "ps1" -> length in PS1_SIZES
            "saturn" -> length == 0x80000L
            "ps2" -> extension !in ARCHIVES && length in PS2_SIZES
            "psvita" -> extension == "pup"
            // Another console's files (keys): any file counts, as before.
            else -> true
        }
    }

    fun usable(key: String, file: File): Boolean = file.isFile && usable(key, file.name, file.length())

    /** What [folders] (each a `BIOS/<System>` of a games folder) hold for [key]. */
    fun state(key: String, folders: List<File>): State {
        var zipped = false
        for (folder in folders) {
            val files = folder.listFiles()?.filter { it.isFile } ?: continue
            if (files.any { usable(key, it) }) return State.PRESENT
            if (files.any { it.extension.lowercase() in ARCHIVES }) zipped = true
        }
        return if (zipped) State.ZIPPED else State.MISSING
    }

    /** The first of [folders] that holds only an archive, for the message that says where to unzip it. */
    fun zippedFolder(key: String, folders: List<File>): File? = folders.firstOrNull { folder ->
        folder.listFiles()?.any { it.isFile && it.extension.lowercase() in ARCHIVES } == true
    }

    /**
     * A folder as a message says it: without the device's own root ("Games/BIOS/PS1" for
     * /storage/emulated/0/Games/BIOS/PS1), and "SD card: Games/BIOS/PS1" on a card.
     */
    fun shown(path: String): String {
        Regex("^/storage/emulated/\\d+/(.+)$").find(path)?.let { return it.groupValues[1] }
        Regex("^/sdcard/(.+)$").find(path)?.let { return it.groupValues[1] }
        Regex("^/storage/[^/]+/(.+)$").find(path)?.let { return "SD card: " + it.groupValues[1] }
        return path
    }

    /**
     * Returns a human-readable explanation of any missing or zipped BIOS/firmware for [key]
     * (including the target folder and expected file type), or null if present or not required.
     */
    fun problem(context: Context, key: String): String? {
        val folder = Places.BIOS_FOLDERS[key] ?: return null
        val state = Places.biosState(context, key) ?: return null
        val usual = Places.chosenBios(context, key)?.let { shown(it) } ?: "Games/BIOS/$folder"
        return when (state) {
            State.PRESENT -> null
            State.MISSING -> when (key) {
                "ps1" -> context.getString(R.string.bios_missing_ps1, usual)
                "ps2" -> context.getString(R.string.bios_missing_ps2, usual)
                "saturn" -> context.getString(R.string.bios_missing_saturn, usual)
                "psvita" -> context.getString(R.string.bios_missing_psvita, usual)
                else -> context.getString(R.string.game_no_bios, folder)
            }
            State.ZIPPED -> {
                val where = zippedFolder(key, Places.biosFolders(context, key))?.let { shown(it.path) } ?: usual
                when (key) {
                    "ps1" -> context.getString(R.string.bios_zipped_ps1, where)
                    "ps2" -> context.getString(R.string.bios_zipped_ps2, where)
                    "saturn" -> context.getString(R.string.bios_zipped_saturn, where)
                    "psvita" -> context.getString(R.string.bios_zipped_psvita, where)
                    else -> context.getString(R.string.game_no_bios, folder)
                }
            }
        }
    }
}
