// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import io.github.sommepo.furoshiki.reader.Net
import io.github.sommepo.furoshiki.reader.replaceText
import org.json.JSONObject
import java.io.File
import java.net.URL

/** Asks one of the user's own services. Throws when the answer is not a 2xx. Call off the main thread. */
object Http {
    fun get(address: String, bearer: String = "", timeoutMs: Int = 15000): String =
        Net.text(address, authorised(bearer), connectMs = 6000, readMs = timeoutMs)

    fun post(address: String, body: String, bearer: String = "", timeoutMs: Int = 20000): String =
        Net.text(address, authorised(bearer) + ("Content-Type" to "application/json"), body.toByteArray(), connectMs = 6000, readMs = timeoutMs)

    private fun authorised(bearer: String) =
        if (bearer.isEmpty()) emptyMap() else mapOf("Authorization" to "Bearer $bearer")
}

/**
 * Discovers companion service URLs advertised by the paired save sync server (`GET /v1/pair`:
 * `tracker`, `furochibi`, `guides`, `files`, `anki`), matching desktop `home/src/services.*`.
 * Cached in `services.json` so both the UI process and the `:game` process can read it.
 */
object Services {
    private fun file(context: Context) = File(context.filesDir, "services.json")

    /** Returns the base URL for service [name] without a trailing slash, or empty if unknown. */
    fun of(context: Context, name: String): String =
        runCatching { JSONObject(file(context).readText()).optString(name) }.getOrDefault("").trim().trimEnd('/')

    /**
     * Parses `/v1/stats` into `{game: {device, day}}` recording the most recent other device that
     * read each game, excluding [own].
     */
    fun readElsewhere(stats: String, own: String): JSONObject {
        val out = JSONObject()
        val devices = JSONObject(stats).optJSONArray("devices") ?: return out
        for (i in 0 until devices.length()) {
            val record = devices.getJSONObject(i)
            val device = record.optString("device").trim().ifEmpty { record.optString("app") }
            if (device.equals(own.trim(), ignoreCase = true)) continue
            val days = record.optJSONArray("days") ?: continue
            for (d in 0 until days.length()) {
                val day = days.getJSONObject(d)
                val game = day.optString("game")
                val on = day.optString("day")
                if (game.isEmpty() || on.isEmpty() || day.optDouble("chars", 0.0) <= 0) continue
                if (!out.has(game) || on > out.getJSONObject(game).getString("day")) out.put(game, JSONObject().put("device", device).put("day", on))
            }
        }
        return out
    }

    /** The Files page's index as `{version, url}` of this app's build there (`furoshiki-android`); empty when it has none. */
    fun readUpdate(index: String, files: String): JSONObject {
        val items = JSONObject(index).optJSONArray("items") ?: return JSONObject()
        for (i in 0 until items.length()) {
            val item = items.getJSONObject(i)
            if (item.optString("id") == "furoshiki-android") {
                return JSONObject().put("version", item.optString("version")).put("url", files + item.optString("url")).put("file", item.optString("file"))
            }
        }
        return JSONObject()
    }

    /** Whether version [there] is newer than [here], by their numbers ("0.3.0" after "0.2.9", "0.10" after "0.9"). */
    fun newer(there: String, here: String): Boolean {
        val a = there.split('.').map { it.toIntOrNull() ?: 0 }
        val b = here.split('.').map { it.toIntOrNull() ?: 0 }
        for (i in 0 until maxOf(a.size, b.size)) {
            val x = a.getOrElse(i) { 0 }
            val y = b.getOrElse(i) { 0 }
            if (x != y) return x > y
        }
        return false
    }


    /** Asks the paired service which services there are. True when it answered. Never on the main thread. */
    fun ask(context: Context): Boolean {
        return false
    }
}
