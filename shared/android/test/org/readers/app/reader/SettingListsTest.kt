// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.dict.FindReplace
import org.readers.app.reader.mining.AudioSources
import org.readers.app.reader.mining.WordAudio
import org.readers.app.reader.ui.NumberSteps
import org.readers.app.reader.ui.ReaderSettingsActivity
import org.readers.app.reader.ui.SearchWords
import org.robolectric.RobolectricTestRunner

/** The rules behind the settings' rows: number steps, the two lists that were typed as text before, and the search. */
@RunWith(RobolectricTestRunner::class)
class SettingListsTest {
    private val context: Context get() = ApplicationProvider.getApplicationContext()

    @Test
    fun aNumberStepsFromItsLeastWorkingValueAndSkipsNone() {
        val seconds = NumberSteps(low = 5, high = 120, step = 5, apart = 0)
        assertEquals("from never to the least", 5, seconds.next(0, up = true))
        assertEquals("and back", 0, seconds.next(5, up = false))
        assertEquals(10, seconds.next(5, up = true))
        // A value between two steps goes to the next one, not past it.
        assertEquals(15, seconds.next(12, up = true))
        assertEquals(10, seconds.next(12, up = false))
        assertEquals(120, seconds.next(120, up = true))
        val width = NumberSteps(low = 240, high = 640, step = 20)
        assertEquals(240, width.next(240, up = false))
        assertEquals(260, width.next(240, up = true))
    }

    @Test
    fun aTypedNumberBecomesTheNearestAllowedOne() {
        val seconds = NumberSteps(low = 5, high = 120, step = 5, apart = 0)
        assertEquals(120, seconds.nearest(9_999_999_999))
        assertEquals(7, seconds.nearest(7))
        assertEquals(0, seconds.nearest(1))
        assertEquals(5, seconds.nearest(4))
        assertEquals(0, seconds.nearest(-3))
        assertEquals(240, NumberSteps(240, 640, 20).nearest(3))
    }

    @Test
    fun whatWasTypedAsReplacementsIsReadableAndUsed() {
        val typed = "# quotes\n「 => \\\\ x\n(?<=あ)ー => \$1\nabc => def\nno arrow here\na\\.b => c\$\$d"
        val list = FindReplace.of(typed)
        assertEquals("nothing is lost by opening the list", typed, list.store())
        assertEquals(listOf("「", "(?<=あ)ー", "abc", "a.b"), list.pairs.map { it.find })
        assertEquals(listOf(false, true, false, false), list.pairs.map { it.pattern })
        assertEquals("c\$d", list.pairs[3].replace)
        // Changed and removed by row; the comment keeps its place.
        list.set(2, FindReplace.Pair("1+1=2", "a\$b", false))
        list.remove(0)
        val again = FindReplace.of(list.store())
        assertEquals(listOf("(?<=あ)ー", "1+1=2", "a.b"), again.pairs.map { it.find })
        assertEquals("a\$b", again.pairs[1].replace)
        assertTrue(again.store().startsWith("# quotes"))
        assertFalse(FindReplace.Pair("(", "x", true).works)
        // A pair's text matches itself and nothing else.
        val written = again.store().lines().first { "=>" in it && "1" in it && "+" in it }.substringBefore("=>").trim()
        assertTrue(Regex(written).matches("1+1=2"))
    }

    @Test
    fun audioSourcesKeepTheirOrderAndTheOnesTurnedOff() {
        val none = AudioSources.of("")
        assertEquals(listOf(AudioSources.Source(WordAudio.JPOD, true)), none.sources)
        val typed = "https://one.example/{term}\n# a comment\nhttps://two.example/a"
        val list = AudioSources.of(typed)
        assertEquals(listOf("https://one.example/{term}", "https://two.example/a", WordAudio.JPOD), list.sources.map { it.address })
        assertFalse("own sources replaced it before", list.sources.last().on)
        assertEquals("one.example", AudioSources.name(list.sources[0].address))
        list.turn(0, false)
        list.move(1, -1)
        val again = AudioSources.of(list.store())
        assertEquals(listOf("https://two.example/a", "https://one.example/{term}"), again.sources.take(2).map { it.address })
        assertEquals(listOf(true, false), again.sources.take(2).map { it.on })
        assertEquals("only what is on is asked", listOf("https://two.example/a"), WordAudio.sourcesOf(list.store()))
        assertNull(AudioSources.off("# a comment"))
    }

    @Test
    fun aPopupThatClosedAfterTheOldDefaultStaysOpenNow() {
        val prefs = ReaderSettings.fresh(context)
        prefs.edit().clear().commit()
        assertEquals("never by default", 0, ReaderSettings(context).popupAutoHideSeconds)
        prefs.edit().clear().putInt(ReaderSettings.KEY_POPUP_AUTOHIDE, 15).commit()
        assertEquals("the default a page once stored", 0, ReaderSettings(context).popupAutoHideSeconds)
        prefs.edit().clear().putInt(ReaderSettings.KEY_POPUP_AUTOHIDE, 30).commit()
        assertEquals("a time somebody chose", 30, ReaderSettings(context).popupAutoHideSeconds)
        prefs.edit().putInt(ReaderSettings.KEY_POPUP_AUTOHIDE, 15).commit()
        assertEquals("chosen again later", 15, ReaderSettings(context).popupAutoHideSeconds)
    }

    @Test
    fun theSearchKnowsOtherWordsForASetting() {
        assertTrue(SearchWords.json(context).length > 2)
        for (typed in listOf("transparency", "rounded")) {
            assertTrue(typed, ReaderSettingsActivity.find(context, typed).isNotEmpty())
        }
        assertTrue(SearchWords.matches(SearchWords.split("popup trans"), "Popup opacity transparency"))
        assertFalse("a word's middle is no match", SearchWords.matches(listOf("parency"), "transparency"))
    }
}
