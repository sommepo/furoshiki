package io.github.sommepo.furoshiki

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.random.Random

/** Which VNDB screenshot the CRT filter's preview shows; the desktop's tests.cpp has the same cases. */
class PreviewShotsTest {
    private fun shot(url: String, sexual: Double, platform: String, vararg languages: String) = JSONObject()
        .put("url", url).put("sexual", sexual).put("violence", 0)
        .put("release", JSONObject().put("platforms", JSONArray().put(platform))
            .put("languages", JSONArray().also { list -> languages.forEach { list.put(JSONObject().put("lang", it)) } }))

    private fun entry(id: String, vararg shots: JSONObject) =
        JSONObject().put("id", id).put("screenshots", JSONArray().also { list -> shots.forEach { list.put(it) } })

    private val entries = JSONArray()
        .put(entry("v1", shot("one-title", .0, "ps2", "ja"), shot("one-pc", .0, "win", "ja"), shot("one-no", .2, "ps2", "ja")))
        .put(entry("v2", shot("two-en", .0, "ps2", "en"), shot("two-both", .0, "ps2", "en", "ja"), shot("two-a", .0, "ps2", "ja"),
            shot("two-b", .0, "ps2", "ja"), shot("two-c", .0, "ps2", "ja")))
        .put(entry("v3", shot("three", 1.0, "psp", "ja")))

    private fun game(vndb: String, platform: String = "ps2") = PreviewShots.Game("", "", vndb, platform)

    @Test fun severalScreenshotsComeBeforeASingleOne() {
        assertEquals("two-b", PreviewShots.pick(listOf(game("v1"), game("v2")), entries)?.url)
    }

    @Test fun aGameWithoutAnEntryIsPassedOver() {
        assertEquals(PreviewShots.Pick("one-title", "ps2"), PreviewShots.pick(listOf(game(""), game("v1")), entries))
    }

    @Test fun unsafeAndUnratedOnesAreNeverTaken() {
        assertNull(PreviewShots.pick(listOf(game("v3", "psp")), entries))
        val unrated = entry("v4", shot("x", .0, "ps2", "ja").apply { remove("sexual") })
        assertNull(PreviewShots.pick(listOf(game("v4")), JSONArray().put(unrated)))
    }

    @Test fun anotherIsNeverTheOneShownAndSafeUnlessAllowed() {
        val random = Random(7)
        val games = listOf(game("v1"), game("v2"), game("v3", "psp"))
        repeat(40) {
            val pick = PreviewShots.pickAnother(games, entries, nsfw = false, now = "two-a", random)!!
            assertTrue(pick.url in setOf("one-title", "two-b", "two-c") && !pick.nsfw)
        }
        val only = listOf(game("v3", "psp"))
        assertNull(PreviewShots.pickAnother(only, entries, nsfw = false, now = "", random))
        assertEquals(PreviewShots.Pick("three", "psp", nsfw = true), PreviewShots.pickAnother(only, entries, nsfw = true, now = "", random))
        assertNull(PreviewShots.pickAnother(only, entries, nsfw = true, now = "three", random))
    }

    @Test fun theConsolesOwnFirstThenTheGamesOtherReleases() {
        assertEquals(PreviewShots.Pick("one-pc", "psv"), PreviewShots.pick(listOf(game("v1", "psv")), entries))
        assertEquals("one-title", PreviewShots.pick(listOf(game("v1", "psv"), game("v1")), entries)?.url)
        assertNull(PreviewShots.pick(listOf(game("v1", "psv").copy(strict = true)), entries))
        assertEquals("one-pc", PreviewShots.pickAnother(listOf(game("v1")), entries, nsfw = false, now = "one-title", Random(7))?.url)
        assertEquals("one-pc", PreviewShots.pick(listOf(game("v1", "win")), entries)?.url)
    }
}
