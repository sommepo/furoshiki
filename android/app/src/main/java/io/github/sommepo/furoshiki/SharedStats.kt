// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.os.Build
import android.os.Environment
import java.io.File
import java.util.UUID
import io.github.sommepo.furoshiki.reader.ReaderSettings
import org.json.JSONArray
import org.json.JSONObject

/**
 * Cross-device reading statistics synchronized through an externally synced folder (e.g.
 * Syncthing) and through the save sync service ([takeFromService]), sharing the same format as
 * desktop `home/src/shared_stats.h`. Each device writes
 * only its own `<folder>/<device id>.json` to avoid sync conflicts and aggregates all other device
 * files for the Statistics page. Reading goals live in `goals.json` (newest `written` timestamp
 * wins). Files include the save sync `install` ID so `service-<install>.json` snapshots written by
 * a desktop are not double-counted.
 */
object SharedStats {
    private const val FORMAT = "furoshiki.stats"
    private const val KEY_FOLDER = "stats_folder"
    private const val KEY_DEVICE = "stats_device_id"
    private const val KEY_GOALS_WRITTEN = "goals_written"

    /** One day of reading totals for a single game on another device. */
    data class Day(val day: String, val game: String, val title: String, val chars: Long, val activeMs: Long)

    private fun prefs(context: Context) = context.getSharedPreferences("home", Context.MODE_PRIVATE)

    /** Returns the configured shared stats folder, defaulting to `Furoshiki/Stats` on shared storage. */
    fun folder(context: Context): File {
        val chosen = prefs(context).getString(KEY_FOLDER, "").orEmpty().trim()
        return if (chosen.isNotEmpty()) File(chosen) else File(Environment.getExternalStorageDirectory(), "Furoshiki/Stats")
    }

    fun setFolder(context: Context, path: String) = prefs(context).edit().putString(KEY_FOLDER, path.trim()).apply()

    fun deviceId(context: Context): String {
        val kept = prefs(context).getString(KEY_DEVICE, "").orEmpty()
        if (kept.isNotEmpty()) return kept
        val made = UUID.randomUUID().toString()
        prefs(context).edit().putString(KEY_DEVICE, made).apply()
        return made
    }

    /** This device's reading as a file, from the database's own record (`ReaderDatabase.statsRecord`). */
    fun record(context: Context, own: JSONObject): JSONObject {
        val days = JSONArray()
        val source = own.optJSONArray("days") ?: JSONArray()
        for (i in 0 until source.length()) {
            val one = source.getJSONObject(i)
            val chars = one.optLong("chars")
            val active = one.optLong("active_ms")
            if (chars <= 0 && active <= 0) continue
            days.put(JSONObject().put("day", one.optString("day")).put("game", one.optString("game"))
                .put("chars", chars).put("active_ms", active))
        }
        return JSONObject().put("format", FORMAT).put("version", 1).put("device", deviceId(context))
            .put("name", Build.MODEL).put("platform", "android").put("install", ownInstall(context))
            .put("games", own.optJSONObject("games") ?: JSONObject()).put("systems", JSONObject()).put("days", days)
    }

    /** This install's ID on the save sync service, as StatsSync sends it (read fresh across processes). */
    private fun ownInstall(context: Context): String =
        ReaderSettings.fresh(context).getString(ReaderSettings.KEY_STATS_INSTALL, null).orEmpty().lowercase()

    /** Writes the record when it differs from what is there; false when the folder cannot be written. */
    fun writeOwn(context: Context, record: JSONObject): Boolean = runCatching {
        val dir = folder(context)
        if (!dir.isDirectory && !dir.mkdirs()) return false
        val file = File(dir, record.getString("device") + ".json")
        val was = runCatching { JSONObject(file.readText()).apply { remove("written") } }.getOrNull()
        if (was != null && was.toString() == record.toString()) return true
        val out = JSONObject(record.toString()).put("written", System.currentTimeMillis())
        val part = File(dir, file.name + ".part")
        part.writeText(out.toString(1))
        part.renameTo(file)
    }.getOrDefault(false)

    /**
     * The other Furoshikis' reading as the save sync service has it (`GET /v1/stats`, each
     * device's own record), kept as `service-<install>.json` in this app's own storage, in the
     * folder's format, so that [others] adds them as it adds a synced device's file. The same
     * as desktop `SharedStats::TakeFromService`: only Furoshiki's records (app "reader-home" and
     * "furoshi..."), and not this install's own. A file is written only when its reading changed.
     * Returns how many files changed.
     */
    fun takeFromService(context: Context, stats: String): Int =
        takeFromService(serviceFolder(context), stats, ownInstall(context))

    /** Where [takeFromService] keeps the service's records: this app's own storage, so no access to shared storage is needed. */
    fun serviceFolder(context: Context) = File(context.filesDir, "stats-service")

    private val INSTALL_FORM = Regex("^[0-9a-f]{8,64}$")

    internal fun takeFromService(folder: File, stats: String, ownInstall: String): Int {
        val devices = runCatching { JSONObject(stats).optJSONArray("devices") }.getOrNull() ?: return 0
        if (devices.length() == 0 || (!folder.isDirectory && !folder.mkdirs())) return 0
        var changed = 0
        for (i in 0 until devices.length()) {
            val record = devices.optJSONObject(i) ?: continue
            val app = record.optString("app")
            val install = record.optString("id").lowercase()
            if ((app != "reader-home" && !app.startsWith("furoshi")) || !INSTALL_FORM.matches(install) ||
                install == ownInstall.lowercase()) continue
            val days = JSONArray()
            val source = record.optJSONArray("days") ?: JSONArray()
            for (d in 0 until source.length()) {
                val day = source.optJSONObject(d) ?: continue
                days.put(JSONObject().put("day", day.optString("day")).put("game", day.optString("game"))
                    .put("chars", day.optLong("chars")).put("active_ms", day.optLong("active_ms")))
            }
            val name = record.optString("device").trim()
            val made = JSONObject().put("format", FORMAT).put("version", 1).put("device", "service-$install")
                .put("install", install).put("name", name.ifEmpty { app }).put("platform", record.optString("platform"))
                .put("from", "save sync service").put("games", record.optJSONObject("games") ?: JSONObject())
                .put("systems", JSONObject()).put("days", days)
            val file = File(folder, "service-$install.json")
            val was = runCatching { JSONObject(file.readText()).apply { remove("written") } }.getOrNull()
            if (was != null && was.toString() == made.toString()) continue
            val out = JSONObject(made.toString()).put("written", record.optLong("sent"))
            val part = File(folder, file.name + ".part")
            if (runCatching { part.writeText(out.toString()); part.renameTo(file) }.getOrDefault(false)) changed++
        }
        return changed
    }

    /**
     * Every other device's reading in the folder, and how many devices that is. Left out:
     * Syncthing's conflict copies (`*.sync-conflict-*`), `service-<this install>.json` (this device
     * as the service has it, written by a desktop), a device's service file when its own file is
     * there too (by the file's "install"), and a device id met twice.
     */
    fun others(context: Context, withFolder: Boolean = true): Pair<List<Day>, Int> =
        others(listOfNotNull(if (withFolder) folder(context) else null, serviceFolder(context)), deviceId(context), ownInstall(context))

    internal fun others(folder: File, own: String, ownInstall: String): Pair<List<Day>, Int> = others(listOf(folder), own, ownInstall)

    /** The same over several folders: the shared one first, then the service's records ([takeFromService]). */
    internal fun others(folders: List<File>, own: String, ownInstall: String): Pair<List<Day>, Int> {
        val out = ArrayList<Day>()
        var devices = 0
        val files = folders.flatMap { folder ->
            folder.listFiles { file ->
                file.isFile && file.name.endsWith(".json") && !file.name.contains(".sync-conflict-")
            }?.sortedBy { it.name }.orEmpty()
        }
        if (files.isEmpty()) return out to 0
        val roots = files.mapNotNull { file ->
            val root = runCatching { JSONObject(file.readText()) }.getOrNull() ?: return@mapNotNull null
            if (root.optString("format") != FORMAT || root.optInt("version") > 1) return@mapNotNull null
            val device = root.optString("device")
            if (device.isEmpty() || device == own) null else root
        }
        val ownFilesInstalls = roots.filter { !it.optString("device").startsWith("service-") }
            .map { it.optString("install").lowercase() }.filter { it.isNotEmpty() }.toSet()
        val counted = HashSet<String>()
        for (root in roots) {
            val device = root.optString("device")
            if (device.startsWith("service-")) {
                val install = device.removePrefix("service-").lowercase()
                if ((ownInstall.isNotEmpty() && install == ownInstall) || install in ownFilesInstalls) continue
            }
            if (!counted.add(device)) continue
            val games = root.optJSONObject("games") ?: JSONObject()
            val days = root.optJSONArray("days") ?: continue
            for (i in 0 until days.length()) {
                val one = days.getJSONObject(i)
                val game = one.optString("game")
                val chars = one.optLong("chars")
                val active = one.optLong("active_ms")
                if (chars <= 0 && active <= 0) continue
                out.add(Day(one.optString("day"), game, games.optString(game, game), chars, active))
            }
            devices++
        }
        return out to devices
    }

    /** The goals in the folder where they are newer than this device's, taken into `home`'s preferences. */
    fun takeGoals(context: Context) = runCatching {
        val root = JSONObject(File(folder(context), "goals.json").readText())
        val written = root.optLong("written")
        if (written <= prefs(context).getLong(KEY_GOALS_WRITTEN, 0)) return@runCatching
        prefs(context).edit().apply {
            for (kind in listOf("daily", "weekly", "monthly", "yearly")) putInt("goal_$kind", root.optInt(kind))
            putLong(KEY_GOALS_WRITTEN, written)
        }.apply()
        androidx.preference.PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putInt(io.github.sommepo.furoshiki.reader.ReaderSettings.KEY_DAILY_GOAL, root.optInt("daily").coerceAtLeast(0)).apply()
    }

    /**
     * A folder was just chosen: its goals are taken when it has `goals.json`, whoever wrote them
     * and when; only a folder without one gets this device's goals.
     */
    fun folderChosen(context: Context) {
        val file = File(folder(context), "goals.json")
        val root = runCatching { JSONObject(file.readText()) }.getOrNull()
        if (root == null || root.optLong("written") <= 0) {
            shareGoals(context)
            return
        }
        prefs(context).edit().apply {
            for (kind in listOf("daily", "weekly", "monthly", "yearly")) putInt("goal_$kind", root.optInt(kind))
            putLong(KEY_GOALS_WRITTEN, root.optLong("written"))
        }.apply()
        androidx.preference.PreferenceManager.getDefaultSharedPreferences(context).edit()
            .putInt(io.github.sommepo.furoshiki.reader.ReaderSettings.KEY_DAILY_GOAL, root.optInt("daily").coerceAtLeast(0)).apply()
    }

    /** Every goal of this device into the folder, so the other devices take them too. */
    fun shareGoals(context: Context) = runCatching {
        val now = System.currentTimeMillis()
        val p = prefs(context)
        p.edit().putLong(KEY_GOALS_WRITTEN, now).apply()
        val dir = folder(context).apply { mkdirs() }
        val goals = JSONObject().put("format", "furoshiki.goals").put("written", now)
        for (kind in listOf("daily", "weekly", "monthly", "yearly")) goals.put(kind, p.getInt("goal_$kind", 0))
        val part = File(dir, "goals.json.part")
        part.writeText(goals.toString(1))
        part.renameTo(File(dir, "goals.json"))
    }
}
