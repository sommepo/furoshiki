// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.companion

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class AppTitlesTest {
    @Test
    fun anIdOfItsOwn() {
        assertEquals("APP-PARANORMASIG", AppTitles.idOf("PARANORMASIGHT", JSONArray()))
        assertEquals("APP-DOUKUTSU", AppTitles.idOf("Doukutsu", JSONArray()))
        // A title of no Latin letters is named by its hash, the same each time.
        assertEquals(AppTitles.idOf("洞窟物語", JSONArray()), AppTitles.idOf("洞窟物語", JSONArray()))
        // Taken already: the next free one.
        val taken = JSONArray().put(JSONObject().put("id", "APP-DOUKUTSU")).put(JSONObject().put("id", "APP-DOUKUTSU-2"))
        assertEquals("APP-DOUKUTSU-3", AppTitles.idOf("doukutsu", taken))
    }

    @Test
    fun theAppOfAPath() {
        assertEquals("app.gamenative" to "app.gamenative.MainActivityAliasDefault",
            AppTitles.appOf("app:app.gamenative/app.gamenative.MainActivityAliasDefault#APP-X"))
        assertNull(AppTitles.appOf("/storage/emulated/0/Games/PSP/game.iso"))
        assertNull(AppTitles.appOf("app:only-a-package#APP-X"))
    }

    @Test
    fun anAppThatPlaysInATaskOfItsOwn() {
        val library = AppTitles.OneActivity("a.Library", "a", true)
        // Armbat: the game's activity is the app's own, in another task.
        assertTrue(AppTitles.playsInOwnTask("a.Library", listOf(library, AppTitles.OneActivity("a.Game", "a.guest", false))))
        // One task for both, as in most apps.
        assertFalse(AppTitles.playsInOwnTask("a.Library", listOf(library, AppTitles.OneActivity("a.Game", "a", false))))
        // Another task, but a door for other apps: no game's.
        assertFalse(AppTitles.playsInOwnTask("a.Library", listOf(library, AppTitles.OneActivity("a.SignIn", "", true))))
        // The launcher's activity is not among them (its icon was changed since): the app is started as before.
        assertFalse(AppTitles.playsInOwnTask("a.Old", listOf(library, AppTitles.OneActivity("a.Game", "a.guest", false))))
    }
}
