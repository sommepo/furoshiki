// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.readers.app.reader.dict.Deinflector
import org.readers.app.reader.dict.WordClass
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class DeinflectorTest {
    private val deinflector = Deinflector()

    /** The cases both apps' tests run: shared/testdata/deinflector.json. */
    private val cases = TestData.read("deinflector")

    /** True when [source] can be reduced to [term] as a word of [wordClass]. */
    private fun reaches(source: String, term: String, wordClass: Int): Boolean =
        deinflector.deinflect(source).any { it.term == term && (it.conditions and wordClass) != 0 }

    /** What a word is looked for by in plain text: shared/testdata/word_forms.json. */
    @Test
    fun aWordHasTheFormsBothAppsSearchFor() {
        val words = TestData.read("word_forms").getJSONArray("cases")
        assertTrue(words.length() > 0)
        for (i in 0 until words.length()) {
            val each = words.getJSONObject(i)
            val forms = each.getJSONArray("forms").let { list -> List(list.length()) { list.getString(it) } }
            assertEquals(each.getString("word"), forms, NativeLogic.wordForms(each.getString("word"), each.getString("reading")).toList())
        }
    }

    /** The spellings in a "forms" entry: shared/testdata/spellings.json. */
    @Test
    fun theSpellingsInAFormsEntryHaveNoSigns() {
        val cases = TestData.read("spellings").getJSONArray("cases")
        assertTrue(cases.length() > 0)
        for (i in 0 until cases.length()) {
            val definition = cases.getJSONArray(i).getString(0)
            val expected = cases.getJSONArray(i).getJSONArray(1).let { list -> List(list.length()) { list.getString(it) } }
            assertEquals(definition, expected, NativeLogic.listedSpellings(definition).toList())
        }
    }

    /** What a list of words to learn leaves out: shared/testdata/function_words.json. */
    @Test
    fun particlesAndNamesAndTheMostCommonWordsAreNotListed() {
        val data = TestData.read("function_words")
        for ((name, function) in listOf("function" to true, "words" to false)) {
            val words = data.getJSONArray(name)
            assertTrue(words.length() > 0)
            for (i in 0 until words.length()) {
                val each = words.getJSONArray(i)
                assertEquals(each.getString(0), function, NativeLogic.isFunctionWord(each.getString(0), each.getString(1)))
            }
        }
        val listed = data.getJSONArray("listed")
        assertTrue(listed.length() > 0)
        for (i in 0 until listed.length()) {
            val c = listed.getJSONObject(i)
            assertEquals(
                c.toString(), c.getBoolean("listed"),
                NativeLogic.isWorthListing(c.getString("word"), c.getString("reading"), c.getBoolean("name"), c.getLong("rank"), c.getLong("common"))
            )
        }
    }

    @Test
    fun keepsTheSourceItselfFirst() {
        val results = deinflector.deinflect("食べる")
        assertEquals("食べる", results[0].term)
        assertEquals(0, results[0].conditions)
        assertTrue(results[0].reasons.isEmpty())
    }

    @Test
    fun everyFormReachesItsDictionaryForm() {
        var ran = 0
        val groups = cases.getJSONArray("reaches")
        for (g in 0 until groups.length()) {
            val what = groups.getJSONObject(g).getString("what")
            val list = groups.getJSONObject(g).getJSONArray("cases")
            for (i in 0 until list.length()) {
                val c = list.getJSONArray(i)
                val wordClass = WordClass.parse(c.getString(2))
                assertTrue("$what: ${c.getString(2)} is a word class", wordClass != 0)
                assertTrue(
                    "$what: ${c.getString(0)} should reduce to ${c.getString(1)}",
                    reaches(c.getString(0), c.getString(1), wordClass)
                )
                ran++
            }
        }
        // A file that lost its cases must not pass as no failures.
        assertTrue("$ran cases", ran >= 255)
    }

    @Test
    fun wordClassKeepsUnrelatedFormsApart() {
        val list = cases.getJSONArray("never_as")
        assertTrue(list.length() >= 2)
        for (i in 0 until list.length()) {
            val c = list.getJSONArray(i)
            val wordClass = WordClass.parse(c.getString(2))
            assertTrue(wordClass != 0)
            assertFalse(
                "${c.getString(0)} must not reduce to ${c.getString(1)} as ${c.getString(2)}",
                reaches(c.getString(0), c.getString(1), wordClass)
            )
        }
        // The te-form marker is internal and never a class a dictionary entry could have.
        assertTrue(deinflector.deinflect("読んでいる").none { it.term == "読む" && it.conditions == WordClass.TE })
    }

    /** Endings that plain words share must not be read as inflections. */
    @Test
    fun plainWordsStayPlain() {
        val list = cases.getJSONArray("never")
        assertTrue(list.length() >= 8)
        for (i in 0 until list.length()) {
            val source = list.getJSONArray(i).getString(0)
            val term = list.getJSONArray(i).getString(1)
            assertTrue("$source must not reduce to $term", deinflector.deinflect(source).none { it.term == term })
        }
    }

    @Test
    fun theTextAfterAFormCounts() {
        val list = cases.getJSONArray("before")
        assertTrue(list.length() >= 8)
        for (i in 0 until list.length()) {
            val c = list.getJSONArray(i)
            val wordClass = WordClass.parse(c.getString(3))
            val found = deinflector.deinflect(c.getString(0), c.getString(1))
                .any { it.term == c.getString(2) && (it.conditions and wordClass) != 0 }
            assertEquals(c.toString(), c.getBoolean(4), found)
        }
    }

    @Test
    fun reasonsAreListedOutermostFirst() {
        val list = cases.getJSONArray("reasons")
        assertTrue(list.length() >= 2)
        for (i in 0 until list.length()) {
            val c = list.getJSONArray(i)
            val wordClass = WordClass.parse(c.getString(2))
            val result = deinflector.deinflect(c.getString(0))
                .first { it.term == c.getString(1) && it.conditions == wordClass }
            val steps = c.getJSONArray(3).let { s -> List(s.length()) { s.getString(it) } }
            assertEquals(c.getString(0), steps, result.reasons)
        }
    }

    @Test
    fun cutsAFormIntoItsPieces() {
        val list = cases.getJSONArray("parts")
        assertTrue(list.length() >= 8)
        for (i in 0 until list.length()) {
            val c = list.getJSONArray(i)
            val form = c.getString(0)
            val wordClass = WordClass.parse(c.getString(2))
            val found = deinflector.deinflect(form).first { it.term == c.getString(1) && it.conditions == wordClass }
            val pieces = deinflector.partsOf(form, c.getString(1), "", found.reasons)
            val wanted = c.getJSONArray(3)
            assertEquals(form, List(wanted.length()) { at -> wanted.getJSONArray(at).let { p -> List(p.length()) { p.getString(it) } } },
                pieces.map { listOf(it.text) + it.names })
        }
    }

    @Test
    fun aWordInKatakanaHasItsPartsToo() {
        val found = deinflector.deinflect("やんでる").first { it.term == "やむ" && it.conditions == WordClass.parse("v5") }
        assertEquals(listOf("ヤン", "デル"), deinflector.partsOf("ヤンデル", "止む", "やむ", found.reasons).map { it.text })
    }

    @Test
    fun staysBoundedOnLongInput() {
        val results = deinflector.deinflect("させられなかったらしくてならなかった")
        assertTrue(results.size <= 400)
    }

    @Test
    fun parsesDictionaryRules() {
        assertEquals(WordClass.V1, WordClass.parse("v1"))
        assertEquals(WordClass.V5, WordClass.parse("v5"))
        assertEquals(WordClass.V1 or WordClass.VS, WordClass.parse("v1 vs"))
        assertEquals(WordClass.ADJ_I, WordClass.parse("adj-i"))
        assertEquals(0, WordClass.parse(""))
        assertEquals(0, WordClass.parse("n"))
    }
}
