// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import java.io.File
import org.json.JSONObject

/**
 * Box art source configuration matching the desktop implementation (`home/src/art_fetch.h`,
 * Sources). ScreenScraper requires account and developer credentials entered in settings; no
 * ScreenScraper credentials are bundled. Stored in `files/art.json` so the frontend process,
 * library scanner, and reader screens can all read it.
 */
data class ArtSources(
    val vndb: Boolean = true,
    /** The public collections that need no account (Covers.kt): xlenore's, libretro's, GameTDB. */
    val collections: Boolean = true,
    val screenScraper: Boolean = false,
    val ssUser: String = "",
    val ssPassword: String = "",
    val ssDevId: String = "",
    val ssDevPassword: String = "",
) {
    val screenScraperReady: Boolean get() = screenScraper && ssDevId.isNotEmpty() && ssDevPassword.isNotEmpty()

    fun save(context: Context) {
        val file = file(context)
        val partial = File(file.path + ".new")
        partial.writeText(
            JSONObject().put("vndb", vndb).put("collections", collections).put("screenscraper", screenScraper).put("ss_user", ssUser)
                .put("ss_password", ssPassword).put("ss_dev_id", ssDevId).put("ss_dev_password", ssDevPassword).toString()
        )
        if (!partial.renameTo(file)) partial.delete()
    }

    companion object {
        private fun file(context: Context) = File(context.filesDir, "art.json")

        fun load(context: Context): ArtSources = runCatching {
            val o = JSONObject(file(context).readText())
            ArtSources(
                o.optBoolean("vndb", true), o.optBoolean("collections", true), o.optBoolean("screenscraper", false), o.optString("ss_user"),
                o.optString("ss_password"), o.optString("ss_dev_id"), o.optString("ss_dev_password"),
            )
        }.getOrDefault(ArtSources())
    }
}
