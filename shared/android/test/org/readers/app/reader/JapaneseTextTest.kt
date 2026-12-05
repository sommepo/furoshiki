// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.readers.app.reader.dict.JapaneseText
import org.readers.app.reader.dict.JapaneseText.FuriganaSegment
import org.junit.Assert.assertEquals
import org.junit.Test

class JapaneseTextTest {
    @Test
    fun convertsBetweenKanaScripts() {
        assertEquals("こーひー", JapaneseText.katakanaToHiragana("コーヒー"))
        assertEquals("タベル", JapaneseText.hiraganaToKatakana("たべる"))
        assertEquals("漢字かな", JapaneseText.katakanaToHiragana("漢字カナ"))
        assertEquals("ABC123", JapaneseText.fullWidthToAscii("ＡＢＣ１２３"))
    }

    /** The same cases as the desktop's "Spellings" test: the two must agree. */
    @Test
    fun otherSpellingsOfAWord() {
        assertEquals("ガッコウ", JapaneseText.tidy("ｶﾞｯｺｳ"))
        assertEquals("パンとヴァ", JapaneseText.tidy("ﾊﾟﾝとｳﾞｧ"))
        assertEquals("がぱ", JapaneseText.tidy("か\u3099は\u309A"))
        assertEquals("読売と国体、いる、こえ", JapaneseText.tidy("讀賣と國體、ゐる、こゑ"))
        assertEquals("食べる", JapaneseText.tidy("食べる"))
        assertEquals("言う、思い、言えば、言わず", JapaneseText.oldVerbKana("言ふ、思ひ、言へば、言はず"))
        assertEquals("私は行く", JapaneseText.oldVerbKana("私は行く"))
        assertEquals("すっごーい", JapaneseText.emphatic("すっっごーーい", false))
        assertEquals("すごい", JapaneseText.emphatic("すっっごーーい", true))
        assertEquals("おいしい", JapaneseText.emphatic("おいしぃ", false))
        assertEquals("すごい", JapaneseText.emphatic("すごぉい", true))
        assertEquals("やっぱり", JapaneseText.emphatic("やっぱり", true))
        assertEquals("ふぁいと", JapaneseText.emphatic("ふぁいと", true))
        assertEquals("ーっと", JapaneseText.emphatic("ーっと", true))
        assertEquals(emptyList<String>(), JapaneseText.otherSpellings("食べる"))
        assertEquals(listOf("すごい"), JapaneseText.otherSpellings("スゴーイ"))
        assertEquals(listOf("読ム"), JapaneseText.otherSpellings("讀ﾑ"))
    }

    @Test
    fun distributesFuriganaOverKanjiOnly() {
        assertEquals(
            listOf(FuriganaSegment("食", "た"), FuriganaSegment("べ", null), FuriganaSegment("物", "もの")),
            JapaneseText.distributeFurigana("食べ物", "たべもの")
        )
        assertEquals(
            listOf(FuriganaSegment("お", null), FuriganaSegment("茶", "ちゃ")),
            JapaneseText.distributeFurigana("お茶", "おちゃ")
        )
        assertEquals(
            listOf(FuriganaSegment("取", "と"), FuriganaSegment("り", null), FuriganaSegment("引", "ひ"), FuriganaSegment("き", null)),
            JapaneseText.distributeFurigana("取り引き", "とりひき")
        )
        // No kana to anchor on: the whole reading sits over the whole word.
        assertEquals(listOf(FuriganaSegment("東京", "とうきょう")), JapaneseText.distributeFurigana("東京", "とうきょう"))
        // Kana words have nothing to annotate.
        assertEquals(listOf(FuriganaSegment("これ", null)), JapaneseText.distributeFurigana("これ", ""))
        assertEquals(listOf(FuriganaSegment("コーヒー", null)), JapaneseText.distributeFurigana("コーヒー", "こーひー"))
        // A reading that does not fit the kana falls back to one segment.
        assertEquals(listOf(FuriganaSegment("食べる", "のむ")), JapaneseText.distributeFurigana("食べる", "のむ"))
    }

    @Test
    fun formatsFuriganaForAnki() {
        assertEquals("食[た]べ 物[もの]", JapaneseText.ankiFurigana("食べ物", "たべもの"))
        assertEquals("お 茶[ちゃ]", JapaneseText.ankiFurigana("お茶", "おちゃ"))
        assertEquals("これ", JapaneseText.ankiFurigana("これ", ""))
        assertEquals("<ruby>食<rt>た</rt></ruby>べる", JapaneseText.rubyHtml("食べる", "たべる"))
    }
}
