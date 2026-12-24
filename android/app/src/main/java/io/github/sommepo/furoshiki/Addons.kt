// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.replaceText
import java.io.File
import org.json.JSONArray
import org.json.JSONObject

/**
 * Game add-on loader matching the desktop implementation (`home/src/addons.*`).
 *
 * Scans `Addons/<name>` folders alongside game directories for `addon.json` manifests. When a
 * matching game starts, differing script files are copied into the scripts directory (backing up
 * any pre-existing custom script once as `NAME.before-addon`), and per-game settings are applied
 * once without overwriting existing or later-modified values. Applied state is tracked in
 * [record] (`files/addons.json`).
 *
 * Desktop companion executables are not supported on Android.
 */
class Addons(private val record: File, private val scripts: File, private val play: PlaySettings) {
    class Addon(val name: String, val folder: File, val console: String, val games: List<String>, val scripts: String, val settings: Map<String, String>)

    private fun kept(): JSONObject = runCatching { JSONObject(record.readText()) }.getOrDefault(JSONObject())

    /** Does for a starting game what its add-ons ask. Returns the names of those that were its. */
    fun apply(found: List<Addon>, console: String, game: String): List<String> {
        val mine = found.filter { game in it.games && (it.console.isEmpty() || it.console == console) }
        if (mine.isEmpty()) return emptyList()
        val kept = kept()
        val owned = kept.optJSONObject("scripts") ?: JSONObject().also { kept.put("scripts", it) }
        val set = kept.optJSONObject("settings") ?: JSONObject().also { kept.put("settings", it) }
        for (addon in mine) {
            // Its scripts, where they differ from what is there.
            val from = File(addon.folder, addon.scripts)
            if (addon.scripts.isNotEmpty() && from.isDirectory) {
                scripts.mkdirs()
                for (file in from.listFiles().orEmpty().filter { it.isFile }) {
                    val to = File(scripts, file.name)
                    if (to.isFile && to.readBytes().contentEquals(file.readBytes())) continue
                    // Back up any pre-existing custom script once before overwriting with an add-on script.
                    val aside = File(scripts, file.name + ".before-addon")
                    if (to.isFile && !owned.has(file.name) && !aside.exists()) to.copyTo(aside)
                    file.copyTo(to, overwrite = true)
                    owned.put(file.name, addon.name)
                }
            }
            // Its settings, each once in this game's layer.
            val games = set.optJSONObject(addon.name) ?: JSONObject().also { set.put(addon.name, it) }
            val done = games.optJSONArray(game) ?: JSONArray().also { games.put(game, it) }
            val had = (0 until done.length()).map { done.getString(it) }.toSet()
            for ((key, value) in addon.settings) {
                if (key in had) continue
                if (play.raw(key, console, game).isEmpty()) play.set(key, value, console, game)
                done.put(key)
            }
        }
        record.replaceText(kept.put("format", 1).toString())
        return mine.map { it.name }
    }

    companion object {
        /** The add-ons in the folders `Addons` of [roots]: each folder with an `addon.json` that names its games. */
        fun find(roots: List<File>): List<Addon> {
            val found = ArrayList<Addon>()
            for (root in roots) {
                for (folder in File(root, "Addons").listFiles().orEmpty().filter { it.isDirectory }.sortedBy { it.name }) {
                    val about = runCatching { JSONObject(File(folder, "addon.json").readText()) }.getOrNull() ?: continue
                    val games = about.optJSONArray("games") ?: continue
                    val name = about.optString("name").ifEmpty { folder.name }
                    if (about.optInt("format", 1) > 1 || games.length() == 0 || found.any { it.name == name }) continue
                    val settings = about.optJSONObject("settings") ?: JSONObject()
                    found.add(
                        Addon(
                            name, folder, about.optString("console"), List(games.length()) { games.getString(it) },
                            about.optString("scripts"), settings.keys().asSequence().associateWith { settings.optString(it) }
                        )
                    )
                }
            }
            return found
        }
    }
}
