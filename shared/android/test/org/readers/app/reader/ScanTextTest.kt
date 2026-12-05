// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.readers.app.reader.dict.ScanText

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
}
