// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Activity
import android.app.ActivityManager
import android.content.ClipData
import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Process
import androidx.core.content.FileProvider
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * Collects diagnostic logs for bug reports (Settings › About › Share log).
 *
 * The `:game` process writes its own logcat stream to `files/logs/game.log` because Android's
 * system log buffer rolls over quickly and often drops core startup output before settings are
 * opened. [startGameLog] launches `logcat` rotating up to two 1 MB files and preserves the
 * previous session as `game-before.log`.
 *
 * [build] assembles app version, device details, game and BIOS folder summaries (file extensions
 * and sizes only, omitting game names), the game logs, and recent app logcat lines, redacting
 * stored credentials and server hosts ([redact]). [share] writes the report and opens the share sheet.
 */
object LogReport {
    private const val MAX_FILE = 1024 // kB, logcat's -r
    private const val MAX_LINES = 4000
    private var gameLog: java.lang.Process? = null

    private fun logs(context: Context) = File(context.filesDir, "logs")

    /** Starts a per-process `logcat` capture into `files/logs/game.log` once per `:game` process. */
    @Synchronized
    fun startGameLog(context: Context) {
        if (gameLog?.isAlive == true) return
        val folder = logs(context).apply { mkdirs() }
        val log = File(folder, "game.log")
        // Preserve the previous process's rotated log chunks in chronological order.
        val before = File(folder, "game-before.log")
        if (log.isFile) {
            runCatching {
                before.writeText(File(folder, "game.log.1").takeIf { it.isFile }?.readText().orEmpty() + log.readText())
            }
        }
        log.delete()
        File(folder, "game.log.1").delete()
        gameLog = runCatching {
            ProcessBuilder(
                "logcat", "-v", "threadtime", "--pid", Process.myPid().toString(),
                "-f", log.path, "-r", MAX_FILE.toString(), "-n", "1",
            ).redirectErrorStream(true).start()
        }.getOrNull()
    }

    /** Builds the report, writes it to the cache and opens the share sheet. Off the main thread. */
    fun share(activity: Activity): Boolean {
        val text = build(activity)
        val folder = File(activity.cacheDir, "reader/export").apply { mkdirs() }
        folder.listFiles { file -> file.name.startsWith("furoshiki-log-") }?.forEach { it.delete() }
        val stamp = SimpleDateFormat("yyyyMMdd-HHmm", Locale.ROOT).format(Date())
        val file = File(folder, "furoshiki-log-$stamp.txt")
        if (runCatching { file.writeText(text) }.isFailure) return false
        val uri = FileProvider.getUriForFile(activity, activity.packageName + ".reader.files", file)
        val send = Intent(Intent.ACTION_SEND)
            .setType("text/plain")
            .putExtra(Intent.EXTRA_STREAM, uri)
            .putExtra(Intent.EXTRA_SUBJECT, "Furoshiki log")
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        send.clipData = ClipData.newRawUri(file.name, uri)
        activity.runOnUiThread {
            runCatching { activity.startActivity(Intent.createChooser(send, "Share log")) }
        }
        return true
    }

    /** The whole report as text. */
    fun build(context: Context): String {
        val secrets = secrets(context)
        val out = StringBuilder()
        out.appendLine("Furoshiki log, " + SimpleDateFormat("yyyy-MM-dd HH:mm:ss Z", Locale.ROOT).format(Date()))
        out.appendLine()
        out.append(about(context))
        out.appendLine()
        out.append(folders(context))
        val folder = logs(context)
        for ((title, name) in listOf("The last game (before this one)" to "game-before.log", "The game" to "game.log.1", "The game" to "game.log")) {
            val file = File(folder, name)
            if (!file.isFile) continue
            out.appendLine()
            out.appendLine("== $title: $name ==")
            out.appendLine(lastLines(folded(runCatching { file.readText() }.getOrDefault("")), MAX_LINES))
        }
        out.appendLine()
        out.appendLine("== This app's recent lines in Android's log ==")
        out.appendLine(lastLines(folded(appLogcat()), MAX_LINES))
        return redact(out.toString(), secrets)
    }

    private fun about(context: Context): String {
        val info = runCatching { context.packageManager.getPackageInfo(context.packageName, 0) }.getOrNull()
        val memory = ActivityManager.MemoryInfo().also {
            context.getSystemService(ActivityManager::class.java)?.getMemoryInfo(it)
        }
        val gb = { bytes: Long -> String.format(Locale.ROOT, "%.1f GB", bytes / 1e9) }
        val soc = if (Build.VERSION.SDK_INT >= 31) "${Build.SOC_MANUFACTURER} ${Build.SOC_MODEL}" else Build.HARDWARE
        return buildString {
            appendLine("App: ${info?.versionName} (${info?.longVersionCode}), ${context.packageName}" +
                (if (BuildConfig.FUROSHIKI_RELEASE.isNotEmpty()) ", release ${BuildConfig.FUROSHIKI_RELEASE}" else "") +
                (if (BuildConfig.READER_SAVE_SYNC) ", dev line" else ", public"))
            appendLine("Device: ${Build.MANUFACTURER} ${Build.MODEL} (${Build.DEVICE}), Android ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT})")
            appendLine("Processor: $soc, ${Build.SUPPORTED_ABIS.joinToString()}")
            appendLine("Memory: ${gb(memory.totalMem)}, ${gb(memory.availMem)} free")
        }
    }

    /** The game folders, what kinds of files each console folder has, and the BIOS folders. */
    private fun folders(context: Context): String = buildString {
        val roots = runCatching { Places.gameFolders(context) }.getOrDefault(emptyList())
        appendLine("Game folders:" + if (roots.isEmpty()) " none found" else "")
        for (root in roots) {
            appendLine("  ${root.path}")
            root.listFiles()?.filter { it.isDirectory && it.name != "BIOS" }?.sortedBy { it.name }?.forEach { console ->
                appendLine("    ${folderName(console.name)}: ${kinds(console)}")
            }
        }
        appendLine("BIOS folders:")
        for ((key, name) in Places.BIOS_FOLDERS) {
            val folder = Places.bios(context, key)
            if (folder == null) {
                appendLine("  $name: none (looked for Games/BIOS/$name)")
                continue
            }
            val files = folder.listFiles()?.filter { it.isFile }.orEmpty()
            appendLine("  $name: ${folder.path}")
            files.sortedBy { it.name }.take(40).forEach { appendLine("    ${it.name} (${size(it.length())})") }
            folder.listFiles()?.filter { it.isDirectory }?.forEach { appendLine("    ${it.name}/ (a folder: not looked in)") }
            if (files.isNotEmpty() && files.all { it.extension.lowercase() in setOf("zip", "7z", "rar") }) {
                appendLine("    Only archives: a BIOS has to be unpacked")
            }
        }
    }

    private val CONSOLE_WORDS = setOf(
        "ps1", "psx", "ps", "psone", "playstation", "playstation1", "ps2", "playstation2", "psp", "vita", "psvita", "psv",
        "dc", "dreamcast", "3ds", "n3ds", "nintendo3ds", "ds", "nds", "nintendods", "switch", "ns", "nintendoswitch",
        "roms", "games", "isos",
    )

    /**
     * Sanitizes a subfolder name for the report: keeps recognized console folder names and replaces
     * all others with "(a folder)" so individual game titles are never leaked.
     */
    internal fun folderName(name: String): String =
        if (name.lowercase().filter { it.isLetterOrDigit() } in CONSOLE_WORDS) name else "(a folder)"

    /** Summarizes file extension counts up to 3 directories deep (e.g. "12 files: .chd 10, .iso 2"). */
    internal fun kinds(folder: File): String {
        val count = sortedMapOf<String, Int>()
        var files = 0
        folder.walkTopDown().maxDepth(3).filter { it.isFile }.take(5000).forEach {
            files++
            val kind = it.extension.lowercase().ifEmpty { "(none)" }
            count[kind] = (count[kind] ?: 0) + 1
        }
        if (files == 0) return "empty"
        return "$files file${if (files == 1) "" else "s"}: " + count.entries.sortedByDescending { it.value }.take(8)
            .joinToString { (if (it.key == "(none)") it.key else "." + it.key) + " " + it.value }
    }

    private fun size(bytes: Long): String = when {
        bytes >= 1 shl 20 -> String.format(Locale.ROOT, "%.1f MB", bytes / 1048576.0)
        bytes >= 1024 -> "${bytes / 1024} kB"
        else -> "$bytes bytes"
    }

    /** This app's lines that Android still has (an app reads its own and no other's). */
    private fun appLogcat(): String = runCatching {
        val logcat = ProcessBuilder("logcat", "-d", "-v", "threadtime", "-b", "main,system,crash")
            .redirectErrorStream(true).start()
        val text = logcat.inputStream.bufferedReader().readText()
        logcat.waitFor()
        text
    }.getOrDefault("(Android's log could not be read)")

    /** The time at a line's start, with logcat's date and process and thread numbers. */
    private val LINE_TIME = Regex("""^(\d\d-\d\d )?\d\d:\d\d:\d\d\.\d+\s+(\d+\s+\d+\s+)?""")

    /**
     * The text with a line that keeps coming (the same words after the time) kept [keep] times,
     * its last ones, so that the newest session's lines stay: where it first came a note says the
     * earlier ones are left out, and the end lists how many of each. One core line repeated
     * thousands of times would otherwise fill the report.
     */
    internal fun folded(text: String, keep: Int = 5): String {
        val lines = text.lines()
        val words = lines.map { LINE_TIME.replaceFirst(it, "").trim() }
        val seen = HashMap<String, Int>()
        for (one in words) if (one.isNotEmpty()) seen[one] = (seen[one] ?: 0) + 1
        val passed = HashMap<String, Int>()
        val repeated = ArrayList<String>()
        val out = ArrayList<String>()
        for ((at, line) in lines.withIndex()) {
            val one = words[at]
            val total = seen[one] ?: 0
            if (total <= keep) {
                out.add(line)
                continue
            }
            val count = (passed[one] ?: 0) + 1
            passed[one] = count
            if (count == 1) {
                repeated.add(one)
                out.add("(this line keeps coming; the earlier ones are left out and counted at the end: ${one.take(160)})")
            }
            if (count > total - keep) out.add(line)
        }
        while (out.isNotEmpty() && out.last().isBlank()) out.removeAt(out.size - 1)
        if (repeated.isNotEmpty()) {
            out.add("(lines left out because they repeat)")
            repeated.sortedByDescending { seen[it] ?: 0 }.take(20).forEach { out.add("  ${(seen[it] ?: 0) - keep} more: ${it.take(160)}") }
        }
        return out.joinToString("\n")
    }

    internal fun lastLines(text: String, count: Int): String {
        val lines = text.lines()
        return if (lines.size <= count) text.trimEnd()
        else "(the first ${lines.size - count} lines left out)\n" + lines.takeLast(count).joinToString("\n").trimEnd()
    }

    private val SECRET_KEY = Regex("(?i)token|password|passwd|secret|apikey|api_key|_key$|^key$|code$|auth")
    private val XML_PAIR = Regex("""<string name="([^"]+)">([^<]*)</string>""")
    private val JSON_PAIR = Regex(""""([^"\\]+)"\s*:\s*"((?:[^"\\]|\\.)*)"""")

    private val ADDRESS_KEY = Regex("(?i)address|server|url$|host")
    private val BETWEEN = Regex("[,;\\s]+")
    private val PLAIN_HOST = Regex("^[A-Za-z0-9.:-]+$")

    /** Decodes XML character entities so values from SharedPreferences XML match raw log output. */
    private fun unescaped(value: String) = value.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"")
        .replace("&apos;", "'").replace("&amp;", "&")

    /** Extracts non-loopback hostnames from a stored address or delimiter-separated list of addresses. */
    private fun hostsIn(value: String): Set<String> = value.split(BETWEEN).filter { it.isNotEmpty() }.mapNotNull { one ->
        val rest = one.substringAfter("://").substringBefore('/').substringBefore('?')
        val host = if (rest.startsWith("[")) rest.substringAfter("[").substringBefore("]") else rest.substringBeforeLast(':', rest).let {
            if (rest.count { c -> c == ':' } == 1) it else rest
        }
        host.takeIf { it.length >= 4 && PLAIN_HOST.matches(it) && it != "localhost" && !it.startsWith("127.") && it != "::1" }
    }.toSet()

    /**
     * Extracts stored credential values (passwords, tokens, keys) and configured service hostnames
     * (such as save sync or OCR servers) from XML or JSON preferences for redaction.
     */
    internal fun secretsIn(text: String): Set<String> {
        val found = mutableSetOf<String>()
        for (pattern in listOf(XML_PAIR, JSON_PAIR)) {
            for (match in pattern.findAll(text)) {
                val (key, kept) = match.destructured
                val value = if (pattern === XML_PAIR) unescaped(kept) else kept
                if (SECRET_KEY.containsMatchIn(key)) {
                    if (looksSecret(value)) found.add(value)
                } else if (ADDRESS_KEY.containsMatchIn(key)) {
                    found.addAll(hostsIn(value))
                }
            }
        }
        return found
    }

    private fun looksSecret(value: String) =
        value.length >= 6 && value.none { it.isWhitespace() } && !value.startsWith("/") && !value.startsWith("{") &&
            !value.startsWith("[") && !value.contains("://")

    private fun secrets(context: Context): Set<String> {
        val folders = listOf(File(context.applicationInfo.dataDir, "shared_prefs"), context.filesDir)
        return folders.flatMap { folder ->
            folder.listFiles { file -> file.isFile && file.length() < 512 * 1024 && file.extension in setOf("xml", "json") }.orEmpty().toList()
        }.flatMap { file -> runCatching { secretsIn(file.readText()) }.getOrDefault(emptySet()) }.toSet()
    }

    private val SAID_SECRET = Regex("""(?i)\b(\w*(?:token|password|passwd|secret|apikey|api_key)|authorization|bearer)(["'\s:=]+)(?:(?:bearer|basic)\s+)?([^\s"'&,;]{6,})""")
    private val QUERY_SECRET = Regex("""(?i)([?&](?:\w*(?:token|password|passwd|secret|key)|code|pass|t)=)[^&\s"']+""")

    /** The text without the [secrets] and without what reads as a password, a token or a key given in it. */
    internal fun redact(text: String, secrets: Set<String>): String {
        var out = text
        for (secret in secrets.sortedByDescending { it.length }) out = out.replace(secret, "[hidden]")
        out = SAID_SECRET.replace(out) { it.groupValues[1] + it.groupValues[2] + "[hidden]" }
        out = QUERY_SECRET.replace(out) { it.groupValues[1] + "[hidden]" }
        return out
    }
}
