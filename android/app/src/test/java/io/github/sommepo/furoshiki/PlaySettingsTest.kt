// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import java.io.File
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class PlaySettingsTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val volume = PlaySetting("sound.volume", "Volume", PlaySetting.NUMBER, "100", 0.0, 100.0, 1.0)
    private val blending =
        PlaySetting("ps2.blending", "Blending", PlaySetting.CHOICE, "basic", choices = listOf("basic", "full"))
    private val file: File get() = File(folder.root, "settings.json")

    @Test
    fun theFirstLayerThatHasItWins() {
        val play = PlaySettings(file)
        assertEquals(PlaySettings.Layer.DEFAULT, play.value(volume, "ps2", "SLPM-1").from)
        play.set("sound.volume", "80")
        assertEquals("80", play.value(volume, "ps2", "SLPM-1").value)
        assertEquals(PlaySettings.Layer.ALL, play.value(volume, "ps2", "SLPM-1").from)
        play.set("sound.volume", "60", "ps2")
        assertEquals("60", play.value(volume, "ps2", "SLPM-1").value)
        assertEquals("80", play.value(volume, "psp").value)
        play.set("sound.volume", "40", "ps2", "SLPM-1")
        assertEquals("40", play.value(volume, "ps2", "SLPM-1").value)
        assertEquals("60", play.value(volume, "ps2", "SLPM-2").value)
    }

    @Test
    fun anEmptyValueLetsTheNextLayerShow() {
        val play = PlaySettings(file)
        play.set("sound.volume", "80")
        play.set("sound.volume", "60", "ps2")
        play.set("sound.volume", "", "ps2")
        assertFalse(play.isSet("sound.volume", "ps2"))
        assertEquals("80", play.value(volume, "ps2").value)
    }

    @Test
    fun theDecksAndGamesItHas() {
        val play = PlaySettings(file)
        assertEquals(emptyList<String>(), play.values(PlaySetting.ANKI_DECK))
        play.set(PlaySetting.ANKI_DECK, "PSP", "psp")
        play.set(PlaySetting.ANKI_DECK, "PSP", "psp", "ULJM05887")
        play.set(PlaySetting.ANKI_DECK, "Tsubasa", "lucifen", "ore_tuba")
        play.set("sound.volume", "40", "ps2", "SLPM-1")
        assertEquals(setOf("PSP", "Tsubasa"), play.values(PlaySetting.ANKI_DECK).toSet())
        assertEquals(
            setOf("psp" to "ULJM05887", "lucifen" to "ore_tuba", "ps2" to "SLPM-1"), PlaySettings(file).games().toSet()
        )
    }

    @Test
    fun aConsolesOwnIsNeverTakenFromAllConsoles() {
        val play = PlaySettings(file)
        play.set("ps2.blending", "full")
        assertEquals("basic", play.value(blending, "ps2").value)
    }

    @Test
    fun theFileIsTheDesktopProgramsForm() {
        PlaySettings(file).apply {
            set("sound.volume", "80")
            set("picture.resolution", "3", "ps1")
            set("ps1.true_color", "1", "ps1", "SLPS-01645")
        }
        val root = JSONObject(file.readText())
        assertEquals(1, root.getInt("format"))
        assertEquals("80", root.getJSONObject("all").getString("sound.volume"))
        assertEquals("3", root.getJSONObject("consoles").getJSONObject("ps1").getString("picture.resolution"))
        assertEquals(
            "1",
            root.getJSONObject("games").getJSONObject("ps1").getJSONObject("SLPS-01645").getString("ps1.true_color"),
        )
    }

    @Test
    fun aSettingLastsAcrossAProcess() {
        PlaySettings(file).set("sound.volume", "70", "psp")
        assertTrue(PlaySettings(file).isSet("sound.volume", "psp"))
    }

    @Test
    fun anObjectMadeEarlierDoesNotUndoALaterChange() {
        // The login dialog's copy, made before another setting changes, then written twice.
        PlaySettings(file).set("sound.volume", "80")
        val early = PlaySettings(file)
        assertTrue(PlaySettings(file).set("ps2.blending", "full", "ps2"))
        assertTrue(PlaySettings(file).set("sound.volume", "30"))
        assertTrue(
            early.setAll(
                listOf(PlaySettings.Change("achievements.user", "reader"), PlaySettings.Change("achievements.token", "t0ken")),
            ),
        )
        val now = PlaySettings(file)
        assertEquals("full", now.raw("ps2.blending", "ps2"))
        assertEquals("30", now.raw("sound.volume"))
        assertEquals("reader", now.raw("achievements.user"))
        assertEquals("t0ken", now.raw("achievements.token"))
        // The early object answers from the file as it was written.
        assertEquals("30", early.raw("sound.volume"))
    }

    @Test
    fun writesFromSeveralThreadsAllLast() {
        val threads = (1..8).map { n ->
            Thread { repeat(20) { round -> PlaySettings(file).set("key.$n.$round", "v") } }
        }
        threads.forEach { it.start() }
        threads.forEach { it.join() }
        val now = PlaySettings(file)
        for (n in 1..8) for (round in 0 until 20) assertEquals("v", now.raw("key.$n.$round"))
    }

    @Test
    fun aFileThatCannotBeReadIsNotReplaced() {
        // A folder of the file's name: there, and unreadable whoever runs the test.
        assertTrue(file.mkdirs())
        val play = PlaySettings(file)
        assertEquals(PlaySettings.Found.UNREADABLE, play.found)
        assertFalse(play.set("sound.volume", "80"))
        assertTrue(file.isDirectory)
        assertEquals("80", play.raw("sound.volume")) // shown by this object meanwhile
        // Readable again: a write goes on top of what the file holds.
        assertTrue(file.delete())
        file.writeText("""{"format":1,"all":{"picture.aspect":"4:3"}}""")
        assertTrue(PlaySettings(file).set("sound.volume", "80"))
        assertEquals("4:3", PlaySettings(file).raw("picture.aspect"))
        assertEquals("80", PlaySettings(file).raw("sound.volume"))
    }

    @Test
    fun aDamagedFileIsKeptBesideTheNewOne() {
        val cut = """{"format":1,"all":{"picture.aspect":"4:"""
        file.writeText(cut)
        val play = PlaySettings(file)
        assertEquals(PlaySettings.Found.DAMAGED, play.found)
        assertTrue(play.set("sound.volume", "80"))
        assertEquals(cut, File(file.path + ".damaged").readText())
        assertEquals("80", PlaySettings(file).raw("sound.volume"))
        // A second damaged file does not replace the first copy.
        file.writeText("$cut!")
        assertTrue(PlaySettings(file).set("sound.volume", "70"))
        assertEquals(cut, File(file.path + ".damaged").readText())
        assertEquals("$cut!", File(file.path + ".damaged-2").readText())
        // No file and an empty one are nothing set, with nothing to keep.
        file.writeText("")
        assertEquals(PlaySettings.Found.MISSING, PlaySettings(file).found)
        assertTrue(PlaySettings(file).set("sound.volume", "60"))
        assertFalse(File(file.path + ".damaged-3").exists())
    }

    @Test
    fun aCoreIsHandedOnlyWhatWasSet() {
        val play = PlaySettings(file)
        val crt = PlaySetting("picture.crt", "CRT", PlaySetting.TEXT, "")
        play.set("picture.crt", "x")
        play.set("ps2.blending", "full", "ps2")
        assertEquals(listOf("ps2.blending" to "full"), play.valuesFor("ps2", "SLPM-1", listOf(volume, blending, crt)))
    }

    @Test
    fun thePageSaysWhereAValueComesFrom() {
        val play = PlaySettings(file)
        play.set("sound.volume", "80")
        val inherited = play.page(listOf(volume), "ps2").getJSONObject(0)
        assertEquals("All consoles", inherited.getString("from"))
        assertFalse(inherited.getBoolean("set"))
        play.set("sound.volume", "60", "ps2")
        val own = play.page(listOf(volume), "ps2").getJSONObject(0)
        assertEquals("", own.getString("from"))
        assertEquals("60", own.getString("value"))
        assertEquals("Console setting", play.page(listOf(volume), "ps2", "SLPM-1").getJSONObject(0).getString("from"))
    }

    @Test
    fun aCoresDescriptionBecomesItsSettings() {
        val info = JSONObject(
            """{"settings":[{"key":"picture.resolution","label":"","kind":1,"default":"1","low":1,"high":8,"step":1},
            {"key":"3ds.layout","label":"Layout (from the next game)","kind":2,"default":"top_bottom","choices":["top_bottom","large_screen"]},
            {"key":"picture.renderer","label":"","kind":2,"default":"opengl"}]}""",
        )
        val settings = PlaySetting.list("3ds", info)
        assertEquals("Internal resolution", settings[0].label)
        assertEquals("1", settings[0].default) // preserves core default: every console starts at 1×
        assertEquals("1", PlaySetting.list("psp", info)[0].default)
        assertEquals("Layout", settings[1].label)
        assertEquals(listOf("top_bottom", "large_screen"), settings[1].choices)
        assertTrue(settings[2].hidden)
        assertEquals("3×", settings[0].shown("3"))
        // The settings every console has, as the desktop program calls them; a switch reads On or Off.
        val common = PlaySetting.list(
            "psp",
            JSONObject("""{"settings":[{"key":"picture.aspect","label":"","kind":2,"default":"auto","choices":["auto","4:3"]},
            {"key":"picture.frame_limit","label":"","kind":0,"default":"1"},
            {"key":"picture.renderer","label":"","kind":2,"default":"vulkan","choices":["vulkan","opengl"]}]}"""),
        )
        assertEquals(listOf("Aspect ratio", "Limit frame rate", "Renderer"), common.map { it.label })
        assertEquals("On", common[1].shown("1"))
        assertEquals("Off", common[1].shown("0"))
    }

    @Test
    fun eachSettingHasItsGroupFromTheTable() {
        // The table the desktop program reads too (cores/setting_groups.json), as the app packs it.
        val table = JSONObject(File("../../cores/setting_groups.json").readText())
        val groups = PlaySetting.groups(table)
        assertEquals("Post-processing", groups["ps2.shade_boost"])
        assertEquals("Graphics", groups["ps2.blending"])
        val settings = PlaySetting.list(
            "ps2",
            JSONObject("""{"settings":[{"key":"ps2.shade_boost","label":"Shade boost","kind":0,"default":"0"},
            {"key":"sound.volume","label":"","kind":1,"default":"100"}]}"""),
            groups,
        )
        assertEquals("Post-processing", settings[0].group)
        assertEquals("", settings[1].group)
        assertEquals("Post-processing", settings[0].toJson().getString("group"))
    }

    /** A game's deck and tags: its own, else its console's, else Anki setup's; no core gets them. */
    @Test
    fun theDeckAndTagsOfAGamesCards() {
        val groups = PlaySetting.groups(JSONObject(File("../../cores/setting_groups.json").readText()))
        val (deck, tags) = PlaySetting.anki(groups)
        assertEquals("Anki", deck.group)
        assertEquals("Same as Anki setup", deck.shown(""))
        assertEquals("Mining::CLANNAD", deck.shown("Mining::CLANNAD"))
        val file = File.createTempFile("settings", ".json").apply { delete() }
        val kept = PlaySettings(file)
        kept.set(deck.key, "Mining::PS2", "ps2")
        kept.set(tags.key, "ps2", "ps2")
        kept.set(deck.key, "Mining::CLANNAD", "ps2", "SLPS-25088")
        assertEquals("Mining::CLANNAD", kept.value(deck, "ps2", "SLPS-25088").value)
        assertEquals("ps2", kept.value(tags, "ps2", "SLPS-25088").value)
        assertEquals("Mining::PS2", kept.value(deck, "ps2", "SLPM-1").value)
        assertEquals("", kept.value(deck, "psp", "SLPM-1").value)
        assertEquals(emptyList<Any>(), kept.valuesFor("ps2", "SLPS-25088", listOf(deck, tags)))
        file.delete()
    }

    /** Verifies setting values format as human-readable labels rather than raw keys (e.g. `top_bottom`, `ntsc-j`). */
    @Test
    fun aValueIsShownInWordsNeverAsItIsKept() {
        assertEquals("80%", volume.shown("80"))
        assertEquals("Basic", blending.shown("basic"))
        val layout = PlaySetting("3ds.layout", "Screens", PlaySetting.CHOICE, "top_bottom", choices = listOf("top_bottom", "large_screen"))
        assertEquals("Top bottom", layout.shown("top_bottom"))
        // The core's own names, where it gives them.
        val settings = PlaySetting.list(
            "ps1",
            JSONObject("""{"settings":[{"key":"ps1.region","label":"Region","kind":2,"default":"auto",
            "choices":["auto","ntsc-j"],"choice_labels":["Automatic","NTSC-J"]}]}"""),
        )
        assertEquals("NTSC-J", settings[0].shown("ntsc-j"))
        assertEquals("Automatic", settings[0].toJson().getJSONArray("labels").getString(0))
    }

    /** Widescreen is Settings › Display's one row: not on a console's page, but handed to the core all the same. */
    @Test
    fun aWidePictureIsNotOnTheConsolesPageButStillPlayed() {
        val wide = PlaySetting("switch.wide", "Wide picture", PlaySetting.CHOICE, "off", choices = listOf("off", "21:9"))
        assertFalse(wide.onPage)
        assertTrue(blending.onPage)
        val play = PlaySettings(file)
        play.set("switch.wide", "21:9", "switch")
        assertEquals(listOf("switch.wide" to "21:9"), play.valuesFor("switch", "", listOf(wide)))
    }
}
