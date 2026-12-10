// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.companion.AppTitles
import io.github.sommepo.furoshiki.companion.FrontendExports
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Test

class AppArtTest {
    private fun exported(name: String, text: String): JSONObject = AppTitles.exportedEntries(
        listOf(AppTitles.FoundFile(name, "/storage/emulated/0/ROMs/steam/$name", text)),
        installed = setOf("app.gamenative"), launcherOf = { null }, hidden = emptySet(),
    ).getJSONObject(0)

    @Test
    fun aSteamGameIsFoundByItsNumber() {
        val title = exported("PARANORMASIGHT.steam", "2106840")
        assertEquals(2106840, AppArt.steamIdOf(title))
    }

    @Test
    fun otherStoresAndTitlesAddedByHandHaveNoSteamNumber() {
        assertEquals(0, AppArt.steamIdOf(exported("Broforce.epic", "274190")))
        // Added by hand (Add a title): no export, so no number; the store search finds it by name.
        assertEquals(0, AppArt.steamIdOf(JSONObject().put("id", "APP-X").put("title", "X")))
        assertEquals(0, AppArt.steamIdOf(null))
    }

    @Test
    fun theLaunchKeepsTheStore() {
        val launch = FrontendExports.launchOf(FrontendExports.Export.GameNative("PARANORMASIGHT", "STEAM", 2106840), emptySet())!!
        assertEquals("STEAM", launch.toJson().getJSONObject("strings").getString("game_source"))
        assertEquals(2106840, launch.toJson().getJSONObject("ints").getInt("app_id"))
    }
}
