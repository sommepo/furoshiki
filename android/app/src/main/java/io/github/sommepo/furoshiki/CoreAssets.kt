// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import java.io.File

/** A core's own files, which it reads as files: out of the APK once for each build of the app. */
object CoreAssets {
    /** What a console's core wants in its system folder before it starts. */
    fun forConsole(context: Context, key: String) {
        val system = File(Places.system(context, key))
        when (key) {
            "psp" -> unpackForCore(context, "ppsspp", "ppsspp", "cores/${Places.SYSTEM_PSP}", File(system, "PPSSPP"))
            "ps2" -> {
                unpackForCore(context, "armsx2", "pcsx2", "cores/pcsx2", File(system, "PCSX2/resources"))
                copyBios(context, key, system)
            }
            "psvita" -> {
                unpackForCore(context, "vita3k", "vita3k", "cores/vita3k", File(system, "vita3k"))
                copyBios(context, key, system)
            }
            "saturn" -> copyBios(context, key, system)
            "system4" -> unpackForCore(context, "xsystem4", "xsystem4", "cores/xsystem4", File(system, "xsystem4"))
            else -> if (Places.extraCore(key) != null) copyBios(context, key, system)
        }
    }

    /** Copies BIOS, firmware, and key files into the core's system directory (PCSX2 writes beside its BIOS, Vita3K installs firmware from here, and Eden reads keys from here). */
    private fun copyBios(context: Context, key: String, system: File) {
        Places.bios(context, key)?.listFiles()?.filter { it.isFile && it.extension != "zip" }?.forEach { file ->
            val copy = File(system, file.name)
            // Which file the copy was made from (its place, size and time): another BIOS of the
            // same name and size, from another folder or put in its place, is copied again. A
            // copy made before these notes were kept is compared byte for byte once.
            // Its name does not end as the file's does: Vita3K installs every .PUP it finds here.
            val note = File(system, ".from-${file.name}.txt")
            File(system, ".from-${file.name}").takeIf { it.isFile }?.renameTo(note)
            val from = "${file.path}\n${file.length()}\n${file.lastModified()}"
            val noted = runCatching { note.readText() }.getOrNull()
            val same = copy.isFile && copy.length() == file.length() && (noted == from || (noted == null && sameBytes(copy, file)))
            if (!same) {
                // Beside the copy first, then over it: a copy cut off leaves the old file whole.
                val part = File.createTempFile(".bios-", ".part", system)
                try {
                    file.copyTo(part, overwrite = true)
                    java.nio.file.Files.move(part.toPath(), copy.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING)
                } finally {
                    part.delete()
                }
            }
            if (noted != from) runCatching { note.writeText(from) }
        }
    }

    private fun sameBytes(a: File, b: File): Boolean = runCatching {
        a.inputStream().buffered().use { one ->
            b.inputStream().buffered().use { other ->
                val x = ByteArray(1 shl 16)
                val y = ByteArray(1 shl 16)
                var same = true
                while (same) {
                    val read = one.readNBytes(x, 0, x.size)
                    same = read == other.readNBytes(y, 0, y.size) && x.copyOf(read).contentEquals(y.copyOf(read))
                    if (read == 0) break
                }
                same
            }
        }
    }.getOrDefault(false)

    /** Unpacks core data from an installed core folder first, falling back to bundled APK assets. */
    fun unpackForCore(context: Context, coreId: String, coreSubdir: String, asset: String, to: File) {
        val installed = File(CoreStore.folder(context), "$coreId/$coreSubdir")
        if (installed.isDirectory) {
            val done = File(to, ".unpacked")
            val meta = File(CoreStore.folder(context), "$coreId/core.json")
            val stamp = "core:$coreId:${meta.lastModified()}:${meta.length()}"
            if (done.isFile && done.readText() == stamp) return
            copyDir(installed, to)
            done.writeText(stamp)
            return
        }
        if (context.assets.list(asset).orEmpty().isEmpty()) return
        unpack(context, asset, to)
    }

    private fun copyDir(from: File, to: File) {
        to.mkdirs()
        for (entry in from.listFiles().orEmpty()) {
            val target = File(to, entry.name)
            if (entry.isDirectory) {
                copyDir(entry, target)
            } else if (entry.isFile) {
                entry.copyTo(target, overwrite = true)
            }
        }
    }

    fun unpack(context: Context, asset: String, to: File) {
        val done = File(to, ".unpacked")
        val build = context.packageManager.getPackageInfo(context.packageName, 0).lastUpdateTime.toString()
        if (done.isFile && done.readText() == build) return
        copy(context, asset, to)
        done.writeText(build)
    }

    private fun copy(context: Context, asset: String, to: File) {
        val inside = context.assets.list(asset).orEmpty()
        if (inside.isEmpty()) {
            to.parentFile?.mkdirs()
            context.assets.open(asset).use { input -> to.outputStream().use { input.copyTo(it) } }
            return
        }
        to.mkdirs()
        for (name in inside) copy(context, "$asset/$name", File(to, name))
    }
}
