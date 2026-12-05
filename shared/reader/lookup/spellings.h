// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Other spellings of a piece of text that a dictionary may have it under, for both lookups (the
// desktop's and reader/lookup's). The Android app has the same steps and tables in JapaneseText.kt:
// change them together.
//   half-width kana and separate voicing marks   ｶﾞｯｺｳ → ガッコウ
//   old kanji and old kana                       讀む → 読む, ゐる → いる, 言ふ → 言う
//   words drawn out for emphasis                 すっっごーい → すっごーい and すごい, おいしぃ → おいしい

#include <string>
#include <string_view>
#include <vector>

namespace ReaderSpellings {

// Full-width katakana for U+FF66..U+FF9D.
inline constexpr std::u16string_view HalfWidth =
    u"ヲァィゥェォャュョッーアイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワン";
// Kana that take a voicing mark: the voiced form is the next code point (ぱ the one after).
inline constexpr std::u16string_view Voiceable =
    u"かきくけこさしすせそたちつてとはひふへほカキクケコサシスセソタチツテトハヒフヘホ";
// Old kanji and the form in use today, in pairs.
inline constexpr std::u16string_view OldNewKanji =
    u"亞亜惡悪壓圧圍囲爲為醫医壹壱稻稲飮飲隱隠營営榮栄衞衛驛駅圓円鹽塩奧奥應応橫横歐欧毆殴黃黄溫温穩穏假仮價価畫画會会囘回壞壊"
    u"懷懐繪絵擴拡殼殻覺覚學学嶽岳樂楽勸勧卷巻寬寛歡歓罐缶觀観關関陷陥顏顔氣気歸帰僞偽戲戯犧犠舊旧據拠擧挙峽峡挾挟狹狭鄕郷曉暁"
    u"區区驅駆勳勲徑径惠恵溪渓經経繼継莖茎螢蛍輕軽鷄鶏藝芸缺欠儉倹劍剣圈圏檢検權権獻献縣県險険顯顕驗験嚴厳效効廣広恆恒鑛鉱號号"
    u"國国濟済碎砕齋斎劑剤雜雑參参慘惨棧桟蠶蚕贊賛殘残絲糸齒歯兒児辭辞濕湿實実舍舎寫写釋釈壽寿收収從従澁渋獸獣縱縦肅粛處処敍叙"
    u"奬奨將将燒焼稱称證証乘乗剩剰壤壌孃嬢條条淨浄疊畳繩縄讓譲釀醸囑嘱觸触寢寝愼慎晉晋眞真盡尽圖図粹粋醉酔隨随髓髄數数樞枢聲声"
    u"靜静齊斉攝摂竊窃專専戰戦淺浅潛潜纖繊踐践錢銭禪禅雙双壯壮搜捜插挿爭争總総聰聡莊荘裝装騷騒增増臟臓藏蔵屬属續続墮堕體体對対"
    u"帶帯滯滞臺台瀧滝擇択澤沢單単擔担膽胆團団彈弾斷断癡痴遲遅晝昼蟲虫鑄鋳廳庁徵徴聽聴鎭鎮遞逓鐵鉄轉転點点傳伝黨党盜盗燈灯當当"
    u"鬪闘德徳獨独讀読屆届貳弐惱悩腦脳霸覇廢廃拜拝賣売麥麦發発髮髪拔抜蠻蛮祕秘濱浜甁瓶拂払佛仏倂併竝並變変邊辺辨弁瓣弁辯弁舖舗"
    u"寶宝豐豊沒没飜翻每毎萬万滿満默黙彌弥藥薬譯訳豫予餘余與与譽誉搖揺樣様謠謡來来賴頼亂乱覽覧龍竜兩両獵猟綠緑壘塁淚涙勵励禮礼"
    u"隸隷靈霊齡齢戀恋爐炉勞労樓楼祿禄錄録灣湾";
// Hiragana by vowel: a small vowel after a kana of its own vowel only draws the sound out.
inline constexpr std::u16string_view Vowels[5] = {
    u"あかがさざただなはばぱまやらわゃぁ",
    u"いきぎしじちぢにひびぴみりぃ",
    u"うくぐすずつづぬふぶぷむゆるゅぅ",
    u"えけげせぜてでねへべぺめれぇ",
    u"おこごそぞとどのほぼぽもよろをょぉ",
};

inline bool IsKanji(char16_t c) {
    return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) ||
           (c >= 0xF900 && c <= 0xFAFF) || c == 0x3005;
}

/// The rewrites that are always right: half-width kana, voicing marks, old kanji, ゐ and ゑ.
inline std::u16string Tidy(std::u16string_view text) {
    std::u16string out;
    out.reserve(text.size());
    for (char16_t c : text) {
        if (c >= 0xFF66 && c <= 0xFF9D) {
            c = HalfWidth[c - 0xFF66];
        } else if (c == 0xFF9E) {
            c = 0x3099;
        } else if (c == 0xFF9F) {
            c = 0x309A;
        }
        if ((c == 0x3099 || c == 0x309A) && !out.empty()) {
            char16_t& last = out.back();
            if (c == 0x3099 && (last == u'う' || last == u'ウ')) {
                last = last == u'う' ? u'ゔ' : u'ヴ';
                continue;
            }
            if (Voiceable.find(last) != std::u16string_view::npos) {
                const bool h_row = (last >= u'は' && last <= u'ほ') || (last >= u'ハ' && last <= u'ホ');
                if (c == 0x3099) {
                    last = static_cast<char16_t>(last + 1);
                    continue;
                }
                if (h_row) {
                    last = static_cast<char16_t>(last + 2);
                    continue;
                }
            }
        }
        switch (c) {
        case u'ゐ':
            c = u'い';
            break;
        case u'ゑ':
            c = u'え';
            break;
        case u'ヰ':
            c = u'イ';
            break;
        case u'ヱ':
            c = u'エ';
            break;
        default:
            if (c >= 0x3400) {
                for (std::size_t i = 0; i + 1 < OldNewKanji.size(); i += 2) {
                    if (OldNewKanji[i] == c) {
                        c = OldNewKanji[i + 1];
                        break;
                    }
                }
            }
        }
        out.push_back(c);
    }
    return out;
}

/// Verbs in old kana: 言ふ → 言う, 思ひ → 思い, 言へば → 言えば, 言はず → 言わず.
inline std::u16string OldVerbKana(std::u16string text) {
    for (std::size_t i = 1; i < text.size(); ++i) {
        if (!IsKanji(text[i - 1])) {
            continue;
        }
        switch (text[i]) {
        case u'ひ':
            text[i] = u'い';
            break;
        case u'ふ':
            text[i] = u'う';
            break;
        case u'へ':
            text[i] = u'え';
            break;
        case u'は':
            if (i + 1 < text.size() &&
                std::u16string_view(u"ずぬなれせねん").find(text[i + 1]) != std::u16string_view::npos) {
                text[i] = u'わ';
            }
            break;
        default:
            break;
        }
    }
    return text;
}

inline std::u16string ToHiragana(std::u16string text) {
    for (char16_t& c : text) {
        if ((c >= u'ァ' && c <= u'ヶ') || c == u'ヽ' || c == u'ヾ') {
            c = static_cast<char16_t>(c - 0x60);
        }
    }
    return text;
}

/// A word drawn out for emphasis, pulled back together. Gently: a run of っ and ー becomes its
/// first mark, a small vowel after its own vowel becomes the full one (すっっごーーい → すっごーい,
/// おいしぃ → おいしい). Fully: the long marks, the runs and those small vowels go (すごい).
inline std::u16string Emphatic(std::u16string_view hiragana, bool fully) {
    const auto drawn = [](char16_t c) { return c == u'っ' || c == u'ー' || c == u'〜' || c == u'～'; };
    std::u16string out;
    out.reserve(hiragana.size());
    std::size_t i = 0;
    while (i < hiragana.size()) {
        const char16_t c = hiragana[i];
        if (drawn(c) && !out.empty()) {
            std::size_t end = i;
            while (end < hiragana.size() && drawn(hiragana[end])) {
                ++end;
            }
            const bool keep = fully ? (end - i == 1 && c == u'っ') : true;
            if (keep) {
                out.push_back(c);
            }
            i = end;
            continue;
        }
        if (c >= u'ぁ' && c <= u'ぉ' && (c - u'ぁ') % 2 == 0 && !out.empty() &&
            Vowels[(c - u'ぁ') / 2].find(out.back()) != std::u16string_view::npos) {
            if (!fully) {
                out.push_back(static_cast<char16_t>(c + 1));
            }
            ++i;
            continue;
        }
        out.push_back(c);
        ++i;
    }
    return out;
}

/// The other spellings of `source` worth looking up, `source` itself left out.
inline std::vector<std::u16string> Others(const std::u16string& source) {
    std::vector<std::u16string> out;
    const auto add = [&](const std::u16string& value) {
        if (value == source) {
            return;
        }
        for (const std::u16string& have : out) {
            if (have == value) {
                return;
            }
        }
        out.push_back(value);
    };
    const std::u16string tidy = Tidy(source);
    add(tidy);
    add(OldVerbKana(tidy));
    const std::u16string hiragana = ToHiragana(tidy);
    const std::u16string gently = Emphatic(hiragana, false);
    const std::u16string fully = Emphatic(hiragana, true);
    if (gently != hiragana) {
        add(gently);
    }
    if (fully != hiragana) {
        add(fully);
    }
    return out;
}

} // namespace ReaderSpellings
