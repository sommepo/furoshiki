// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.readers.app.reader.dict.ScanText
import org.readers.app.reader.model.TextLine

/** Text replacements before a lookup (ScanText); the same cases as the desktop's tests/scan_text.cpp. */
class ScanTextTest {
    @Test
    fun rulesChangeWhatIsLookedUpAndSayHowMuchOfTheLineItStandsFor() {
        val none = ScanText.parse("# nothing\n\nno arrow here\n( => x")
        assertTrue(none.isEmpty())
        val same = ScanText.apply("食べる", none)
        assertEquals("食べる", same.text)
        assertEquals(3, same.sourceLength(3))

        val rules = ScanText.parse("[\\s　]+ =>\n｜?([一-龠々]+)《[^》]*》 => $1\n(.)\\1+ => $1")
        assertEquals(3, rules.size)
        val spaced = ScanText.apply("食べ　ら\nれる。", rules)
        assertEquals("食べられる。", spaced.text)
        assertEquals(7, spaced.sourceLength(5))
        assertEquals(2, spaced.sourceLength(2))
        assertEquals(4, spaced.sourceLength(3))

        val ruby = ScanText.apply("｜風呂敷《ふろしき》を広げる", rules)
        assertEquals("風呂敷を広げる", ruby.text)
        assertEquals(10, ruby.sourceLength(3))
        assertEquals(14, ruby.sourceLength(7))

        val twice = ScanText.apply("ああありがとう", rules)
        assertEquals("ありがとう", twice.text)
        assertEquals(7, twice.sourceLength(5))

        val money = ScanText.parse("円 => \$\$\$0")
        assertEquals("百\$円", ScanText.apply("百円", money).text)
    }

    @Test
    fun aLookupReadsAcrossTheLinesBreaks() {
        // 住宅 drawn as 住, a line break, 宅 is looked up whole and stands for three characters.
        val wrapped = ScanText.forLookup("住\n宅が増えてくる。", emptyList())
        assertEquals("住宅が増えてくる。", wrapped.text)
        assertEquals(1, wrapped.sourceLength(1))
        assertEquals(3, wrapped.sourceLength(2))
        assertEquals("あい", ScanText.forLookup("あ\r\nい", emptyList()).text)
        val ruled = ScanText.forLookup("ああり\nがとう", ScanText.parse("(.)\\1+ => \$1"))
        assertEquals("ありがとう", ruled.text)
        assertEquals(7, ruled.sourceLength(5))
    }

    private fun line(text: String, channel: String) = TextLine(
        sequence = 1, frame = 1, audioPosition = 0, channel = channel, speaker = "", text = text,
        ruby = emptyList(), sourceId = "made-up", meta = emptyMap(), timestamp = 1
    )

    @Test
    fun aLookupInAChoiceStopsAtTheEndOfItsAnswer() {
        for (channel in listOf(TextLine.CHANNEL_CHOICE, TextLine.CHANNEL_MENU)) {
            val line = line("はい\nいいえ\r\nもう一度", channel)
            assertEquals("はい", ScanText.forLookup(line, 0, emptyList()).text)
            assertEquals("い", ScanText.forLookup(line, 1, emptyList()).text)
            assertEquals("いいえ", ScanText.forLookup(line, 3, emptyList()).text)
            assertEquals("もう一度", ScanText.forLookup(line, 8, emptyList()).text)
            // On the break itself there is nothing to look up.
            assertEquals("", ScanText.forLookup(line, 2, emptyList()).text)
            // A limit of the caller's shortens it further and never takes it past the answer.
            assertEquals("いい", ScanText.forLookup(line, 3, emptyList(), 2).text)
            assertEquals("はい", ScanText.forLookup(line, 0, emptyList(), 16).text)
        }
    }

    @Test
    fun aLookupInDialogueGoesOnOverAWrap() {
        val line = line("なり……住\n宅が", TextLine.CHANNEL_DIALOGUE)
        val at = line.text.indexOf('住')
        val wrapped = ScanText.forLookup(line, at, emptyList())
        assertEquals("住宅が", wrapped.text)
        assertEquals(3, wrapped.sourceLength(2))
        // The limit counts the line's characters, the break with them.
        assertEquals("住宅", ScanText.forLookup(line, at, emptyList(), 3).text)
    }

    @Test
    fun aWrappedWordIsMadeLongerOverTheBreak() {
        val text = "なり……住\n宅が"
        val at = text.indexOf('住')
        val longer = org.readers.app.reader.screen.WordWalk.resized(text, org.readers.app.reader.screen.WordWalk.Span(at, at), 1, 16)
        assertEquals(at, longer.first)
        assertEquals(at + 2, longer.last)
    }
}
