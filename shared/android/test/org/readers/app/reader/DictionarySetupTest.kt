// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.dict.DictionarySetup
import org.robolectric.RobolectricTestRunner

/**
 * The dictionaries' setup as a file: written by title in the lookup order, read back against
 * another device's dictionaries, and the same file as the desktop's (home/tests, "dictionaries'
 * setup").
 */
@RunWith(RobolectricTestRunner::class)
class DictionarySetupTest {
    private fun one(id: Long, title: String, on: Boolean = true, names: Boolean = false) =
        DictionarySetup.Installed(id, title, "", on, names)

    @Test
    fun writesAndReadsBackOnAnotherDevice() {
        val here = listOf(one(1, "Jitendex"), one(2, "明鏡国語辞典"), one(3, "Grammar", on = false), one(4, "Names of a game", names = true))
        val own = mapOf(
            "Jitendex" to DictionarySetup.Own(category = "none"),
            "明鏡国語辞典" to DictionarySetup.Own(kind = "word", fold = "folded", category = "monolingual"),
            "Grammar" to DictionarySetup.Own(name = "文法", css = ".x{}"),
        )
        val file = DictionarySetup.write(here, { own[it] ?: DictionarySetup.Own() }, "2026-12-05T00:00:00Z")
        val written = JSONObject(file).getJSONArray("dictionaries")
        assertEquals(3, written.length())
        assertEquals("none", written.getJSONObject(0).getString("category"))
        assertFalse(written.getJSONObject(2).getBoolean("enabled"))

        val there = listOf(one(20, "Grammar"), one(21, "Own one"), one(22, "明鏡国語辞典", on = false), one(23, "Names of a game", names = true))
        val plan = DictionarySetup.read(file, there)
        assertNull(plan.problem)
        // The file's order; the device's own one stays after Grammar, the names dictionary after 明鏡.
        assertEquals(listOf(22L, 23L, 20L, 21L), plan.order)
        assertEquals(listOf("Jitendex"), plan.missing)
        assertEquals(1, plan.left)
        val meikyo = plan.settings.first { it.id == 22L }
        assertTrue(meikyo.enabled)
        assertEquals(DictionarySetup.Own(kind = "word", fold = "folded", category = "monolingual"), meikyo.own)
        val grammar = plan.settings.first { it.id == 20L }
        assertFalse(grammar.enabled)
        assertEquals("文法", grammar.own.name)

        val texts = DictionarySetup.applied(
            DictionarySetup.Texts("""{"Grammar":"word","Other":"kanji"}""", null, null, null, null), plan.settings
        )
        val kinds = JSONObject(texts.kinds!!)
        assertEquals(setOf("明鏡国語辞典", "Other"), kinds.keys().asSequence().toSet())
        assertEquals("word", kinds.getString("明鏡国語辞典"))
        assertEquals("文法", JSONObject(texts.names!!).getString("Grammar"))
        assertEquals("folded", JSONObject(texts.folds!!).getString("明鏡国語辞典"))
    }

    @Test
    fun theDesktopsFileIsRead() {
        // As home/src/dictionary_setup.cpp writes it.
        val desktop = """{"dictionaries":[{"category":"bilingual","enabled":true,"fold":"open","revision":"r1","title":"JMdict","type":"word"}],
            "format":1,"furoshiki":"dictionary-setup","written":"2026-12-05T11:30:00Z"}"""
        val plan = DictionarySetup.read(desktop, listOf(one(5, "JMdict", on = false)))
        assertEquals(DictionarySetup.Own(kind = "word", fold = "open", category = "bilingual"), plan.settings.single().own)
        assertEquals(DictionarySetup.Problem.NOT_A_SETUP, DictionarySetup.read("{}", emptyList()).problem)
        assertEquals(DictionarySetup.Problem.NONE_INSTALLED, DictionarySetup.read(desktop, listOf(one(6, "Other"))).problem)
    }
}
