// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

/** Small Japanese text helpers used by dictionary lookup and card building. */
object JapaneseText {
    fun isHiragana(c: Char) = c in 'ぁ'..'ゖ' || c == 'ゝ' || c == 'ゞ'

    fun isKatakana(c: Char) = c in 'ァ'..'ヺ' || c == 'ヽ' || c == 'ヾ'

    /** Kana of either script, including the long-vowel mark. */
    fun isKana(c: Char) = isHiragana(c) || isKatakana(c) || c == 'ー'

    fun isKanji(codePoint: Int) = codePoint in 0x4E00..0x9FFF || codePoint in 0x3400..0x4DBF ||
        codePoint in 0xF900..0xFAFF || codePoint in 0x20000..0x2FA1F || codePoint == 0x3005 ||
        codePoint == 0x3007

    /** True for characters a dictionary term can contain: kana, kanji, letters and digits. */
    fun isTermChar(codePoint: Int): Boolean = isKanji(codePoint) ||
        (codePoint <= 0xFFFF && isKana(codePoint.toChar())) ||
        Character.isLetterOrDigit(codePoint) ||
        codePoint == 0x3099 || codePoint == 0x309A // a voicing mark written apart

    fun katakanaToHiragana(text: String): String {
        var changed = false
        val out = CharArray(text.length)
        for (i in text.indices) {
            val c = text[i]
            if (c in 'ァ'..'ヶ' || c == 'ヽ' || c == 'ヾ') {
                out[i] = c - 0x60
                changed = true
            } else {
                out[i] = c
            }
        }
        return if (changed) String(out) else text
    }

    fun hiraganaToKatakana(text: String): String {
        var changed = false
        val out = CharArray(text.length)
        for (i in text.indices) {
            val c = text[i]
            if (c in 'ぁ'..'ゖ' || c == 'ゝ' || c == 'ゞ') {
                out[i] = c + 0x60
                changed = true
            } else {
                out[i] = c
            }
        }
        return if (changed) String(out) else text
    }

    /** Full-width ASCII letters and digits to their ordinary forms; other text unchanged. */
    fun fullWidthToAscii(text: String): String {
        var changed = false
        val out = CharArray(text.length)
        for (i in text.indices) {
            val c = text[i]
            if (c in '！'..'～') {
                out[i] = c - 0xFEE0
                changed = true
            } else {
                out[i] = c
            }
        }
        return if (changed) String(out) else text
    }

    // ---- Other spellings of a piece of text that a dictionary may have it under. The desktop has
    // the same steps and tables in reader/lookup/spellings.h: change them together.
    //   half-width kana and separate voicing marks   ｶﾞｯｺｳ → ガッコウ
    //   old kanji and old kana                       讀む → 読む, ゐる → いる, 言ふ → 言う
    //   words drawn out for emphasis                 すっっごーい → すっごーい and すごい, おいしぃ → おいしい

    /** Full-width katakana for U+FF66..U+FF9D. */
    private const val HALF_WIDTH = "ヲァィゥェォャュョッーアイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワン"

    /** Kana that take a voicing mark: the voiced form is the next code point (ぱ the one after). */
    private const val VOICEABLE = "かきくけこさしすせそたちつてとはひふへほカキクケコサシスセソタチツテトハヒフヘホ"

    /** Old kanji and the form in use today, in pairs. */
    private const val OLD_NEW_KANJI =
        "亞亜惡悪壓圧圍囲爲為醫医壹壱稻稲飮飲隱隠營営榮栄衞衛驛駅圓円鹽塩奧奥應応橫横歐欧毆殴黃黄溫温穩穏假仮價価畫画會会囘回壞壊" +
        "懷懐繪絵擴拡殼殻覺覚學学嶽岳樂楽勸勧卷巻寬寛歡歓罐缶觀観關関陷陥顏顔氣気歸帰僞偽戲戯犧犠舊旧據拠擧挙峽峡挾挟狹狭鄕郷曉暁" +
        "區区驅駆勳勲徑径惠恵溪渓經経繼継莖茎螢蛍輕軽鷄鶏藝芸缺欠儉倹劍剣圈圏檢検權権獻献縣県險険顯顕驗験嚴厳效効廣広恆恒鑛鉱號号" +
        "國国濟済碎砕齋斎劑剤雜雑參参慘惨棧桟蠶蚕贊賛殘残絲糸齒歯兒児辭辞濕湿實実舍舎寫写釋釈壽寿收収從従澁渋獸獣縱縦肅粛處処敍叙" +
        "奬奨將将燒焼稱称證証乘乗剩剰壤壌孃嬢條条淨浄疊畳繩縄讓譲釀醸囑嘱觸触寢寝愼慎晉晋眞真盡尽圖図粹粋醉酔隨随髓髄數数樞枢聲声" +
        "靜静齊斉攝摂竊窃專専戰戦淺浅潛潜纖繊踐践錢銭禪禅雙双壯壮搜捜插挿爭争總総聰聡莊荘裝装騷騒增増臟臓藏蔵屬属續続墮堕體体對対" +
        "帶帯滯滞臺台瀧滝擇択澤沢單単擔担膽胆團団彈弾斷断癡痴遲遅晝昼蟲虫鑄鋳廳庁徵徴聽聴鎭鎮遞逓鐵鉄轉転點点傳伝黨党盜盗燈灯當当" +
        "鬪闘德徳獨独讀読屆届貳弐惱悩腦脳霸覇廢廃拜拝賣売麥麦發発髮髪拔抜蠻蛮祕秘濱浜甁瓶拂払佛仏倂併竝並變変邊辺辨弁瓣弁辯弁舖舗" +
        "寶宝豐豊沒没飜翻每毎萬万滿満默黙彌弥藥薬譯訳豫予餘余與与譽誉搖揺樣様謠謡來来賴頼亂乱覽覧龍竜兩両獵猟綠緑壘塁淚涙勵励禮礼" +
        "隸隷靈霊齡齢戀恋爐炉勞労樓楼祿禄錄録灣湾"

    /** Hiragana by vowel: a small vowel after a kana of its own vowel only draws the sound out. */
    private val VOWELS = arrayOf(
        "あかがさざただなはばぱまやらわゃぁ",
        "いきぎしじちぢにひびぴみりぃ",
        "うくぐすずつづぬふぶぷむゆるゅぅ",
        "えけげせぜてでねへべぺめれぇ",
        "おこごそぞとどのほぼぽもよろをょぉ",
    )

    /** The rewrites that are always right: half-width kana, voicing marks, old kanji, ゐ and ゑ. */
    fun tidy(text: String): String {
        val out = StringBuilder(text.length)
        for (original in text) {
            var c = original
            if (c in '\uFF66'..'\uFF9D') {
                c = HALF_WIDTH[c - '\uFF66']
            } else if (c == '\uFF9E') {
                c = '\u3099'
            } else if (c == '\uFF9F') {
                c = '\u309A'
            }
            if ((c == '\u3099' || c == '\u309A') && out.isNotEmpty()) {
                val last = out[out.length - 1]
                if (c == '\u3099' && (last == 'う' || last == 'ウ')) {
                    out[out.length - 1] = if (last == 'う') 'ゔ' else 'ヴ'
                    continue
                }
                if (VOICEABLE.indexOf(last) >= 0) {
                    val hRow = last in 'は'..'ほ' || last in 'ハ'..'ホ'
                    if (c == '\u3099') {
                        out[out.length - 1] = last + 1
                        continue
                    }
                    if (hRow) {
                        out[out.length - 1] = last + 2
                        continue
                    }
                }
            }
            c = when (c) {
                'ゐ' -> 'い'
                'ゑ' -> 'え'
                'ヰ' -> 'イ'
                'ヱ' -> 'エ'
                else -> {
                    var modern = c
                    if (c.code >= 0x3400) {
                        var i = 0
                        while (i + 1 < OLD_NEW_KANJI.length) {
                            if (OLD_NEW_KANJI[i] == c) {
                                modern = OLD_NEW_KANJI[i + 1]
                                break
                            }
                            i += 2
                        }
                    }
                    modern
                }
            }
            out.append(c)
        }
        return out.toString()
    }

    /** Verbs in old kana: 言ふ → 言う, 思ひ → 思い, 言へば → 言えば, 言はず → 言わず. */
    fun oldVerbKana(text: String): String {
        val out = text.toCharArray()
        for (i in 1 until out.size) {
            val before = out[i - 1].code
            val kanji = before in 0x4E00..0x9FFF || before in 0x3400..0x4DBF || before in 0xF900..0xFAFF ||
                before == 0x3005
            if (!kanji) continue
            when (out[i]) {
                'ひ' -> out[i] = 'い'
                'ふ' -> out[i] = 'う'
                'へ' -> out[i] = 'え'
                'は' -> if (i + 1 < out.size && "ずぬなれせねん".indexOf(out[i + 1]) >= 0) out[i] = 'わ'
            }
        }
        return String(out)
    }

    /**
     * A word drawn out for emphasis, pulled back together. Gently: a run of っ and ー becomes its
     * first mark, a small vowel after its own vowel becomes the full one (すっっごーーい → すっごーい,
     * おいしぃ → おいしい). Fully: the long marks, the runs and those small vowels go (すごい).
     */
    fun emphatic(hiragana: String, fully: Boolean): String {
        fun drawn(c: Char) = c == 'っ' || c == 'ー' || c == '〜' || c == '～'
        val out = StringBuilder(hiragana.length)
        var i = 0
        while (i < hiragana.length) {
            val c = hiragana[i]
            if (drawn(c) && out.isNotEmpty()) {
                var end = i
                while (end < hiragana.length && drawn(hiragana[end])) end++
                val keep = if (fully) end - i == 1 && c == 'っ' else true
                if (keep) out.append(c)
                i = end
                continue
            }
            if (c in 'ぁ'..'ぉ' && (c - 'ぁ') % 2 == 0 && out.isNotEmpty() &&
                VOWELS[(c - 'ぁ') / 2].indexOf(out[out.length - 1]) >= 0
            ) {
                if (!fully) out.append(c + 1)
                i++
                continue
            }
            out.append(c)
            i++
        }
        return out.toString()
    }

    /** The other spellings of [source] worth looking up, [source] itself left out. */
    fun otherSpellings(source: String): List<String> {
        val out = ArrayList<String>(4)
        fun add(value: String) {
            if (value != source && value !in out) out.add(value)
        }
        val tidy = tidy(source)
        add(tidy)
        add(oldVerbKana(tidy))
        val hiragana = katakanaToHiragana(tidy)
        val gently = emphatic(hiragana, false)
        val fully = emphatic(hiragana, true)
        if (gently != hiragana) add(gently)
        if (fully != hiragana) add(fully)
        return out
    }

    /** A piece of a term: [text] with the [reading] to print above it, or null for kana. */
    data class FuriganaSegment(val text: String, val reading: String?)

    /**
     * Splits [expression] into segments so that readings sit only over the kanji parts:
     * 食べ物 / たべもの gives 食(た) べ 物(もの). Kana inside the expression anchors the split.
     * When the kana cannot be matched against the reading, the whole reading goes over the whole
     * expression.
     */
    fun distributeFurigana(expression: String, reading: String): List<FuriganaSegment> {
        if (reading.isEmpty() || reading == expression) {
            return listOf(FuriganaSegment(expression, null))
        }
        val normalizedReading = katakanaToHiragana(reading)
        // Runs of kana and runs of everything else.
        val groups = ArrayList<Pair<String, Boolean>>()
        var start = 0
        while (start < expression.length) {
            val kana = isKana(expression[start])
            var end = start + 1
            while (end < expression.length && isKana(expression[end]) == kana) end++
            groups.add(expression.substring(start, end) to kana)
            start = end
        }
        if (groups.all { it.second }) return listOf(FuriganaSegment(expression, null))

        val result = match(groups, 0, normalizedReading, reading, 0)
        return result ?: listOf(FuriganaSegment(expression, reading))
    }

    private fun match(
        groups: List<Pair<String, Boolean>>,
        index: Int,
        normalized: String,
        original: String,
        position: Int
    ): List<FuriganaSegment>? {
        if (index == groups.size) {
            return if (position == normalized.length) emptyList() else null
        }
        val (text, kana) = groups[index]
        if (kana) {
            val plain = katakanaToHiragana(text)
            if (!normalized.startsWith(plain, position)) return null
            val rest = match(groups, index + 1, normalized, original, position + plain.length)
                ?: return null
            return listOf(FuriganaSegment(text, null)) + rest
        }
        // A non-kana group takes at least one reading character; try the shortest split first.
        val last = index == groups.size - 1
        val from = position + 1
        val to = normalized.length
        var end = if (last) to else from
        while (end <= to) {
            val rest = match(groups, index + 1, normalized, original, end)
            if (rest != null) {
                return listOf(FuriganaSegment(text, original.substring(position, end))) + rest
            }
            end++
        }
        return null
    }

    /** [distributeFurigana] in Anki's syntax: " 食[た]べ 物[もの]". */
    fun ankiFurigana(expression: String, reading: String): String = buildString {
        for (segment in distributeFurigana(expression, reading)) {
            if (segment.reading == null) {
                append(segment.text)
            } else {
                if (isNotEmpty()) append(' ')
                append(segment.text).append('[').append(segment.reading).append(']')
            }
        }
    }

    /** [distributeFurigana] as HTML ruby. */
    fun rubyHtml(expression: String, reading: String): String = buildString {
        for (segment in distributeFurigana(expression, reading)) {
            if (segment.reading == null) {
                append(escapeHtml(segment.text))
            } else {
                append("<ruby>").append(escapeHtml(segment.text)).append("<rt>")
                    .append(escapeHtml(segment.reading)).append("</rt></ruby>")
            }
        }
    }

    fun escapeHtml(s: String): String = buildString(s.length) {
        for (c in s) {
            when (c) {
                '&' -> append("&amp;")
                '<' -> append("&lt;")
                '>' -> append("&gt;")
                '"' -> append("&quot;")
                else -> append(c)
            }
        }
    }
}
