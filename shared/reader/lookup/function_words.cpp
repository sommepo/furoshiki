// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/lookup/function_words.h"

#include <algorithm>
#include <unordered_set>

namespace ReaderLookup {

namespace {

bool IsKana(char16_t unit) {
    return (unit >= 0x3041 && unit <= 0x309F) || (unit >= 0x30A1 && unit <= 0x30FF);
}

/// A kana, a kanji or half of a rare kanji (々 and 〆 with them).
bool IsJapanese(char16_t unit) {
    return IsKana(unit) || unit == u'々' || unit == u'〆' || (unit >= 0x3400 && unit <= 0x9FFF) ||
           (unit >= 0xF900 && unit <= 0xFAFF) || (unit >= 0xD840 && unit <= 0xDFFF);
}

const std::unordered_set<std::u16string_view>& Words() {
    static const std::unordered_set<std::u16string_view> words{
        // Particles, alone and joined.
        u"から", u"まで", u"より", u"だけ", u"しか", u"ほど", u"くらい", u"ぐらい", u"など", u"なんて", u"なんか",
        u"ばかり", u"ばっかり", u"こそ", u"さえ", u"すら", u"でも", u"ても", u"とか", u"って", u"には", u"では", u"とは",
        u"へは", u"への", u"との", u"での", u"からは", u"のに", u"ので", u"のは", u"のが", u"のを", u"のも", u"かも",
        u"かな", u"かしら", u"よね", u"なら", u"ながら", u"たり", u"だり", u"たら", u"だら", u"けど", u"けれど",
        u"けれども", u"っけ", u"もん", u"もの", u"こと", u"にも", u"とも", u"だって", u"ってば", u"じゃん",
        // Endings and the copula.
        u"です", u"でした", u"だった", u"だろう", u"でしょう", u"じゃ", u"じゃあ", u"じゃない", u"ではない", u"ます",
        u"ました", u"ません", u"ましょう", u"ない", u"なかった", u"たい", u"れる", u"られる", u"せる", u"させる", u"てる",
        u"ちゃう", u"よう", u"そう", u"みたい", u"らしい", u"まい", u"なの", u"なのだ", u"んだ", u"のだ", u"のです",
        // Verbs and adjectives that carry grammar.
        u"する", u"為る", u"いる", u"居る", u"ある", u"有る", u"在る", u"なる", u"成る", u"いう", u"くる", u"いく",
        u"いい", u"よい", u"無い", u"できる",
        // Words that point or ask.
        u"これ", u"それ", u"あれ", u"どれ", u"この", u"その", u"あの", u"どの", u"ここ", u"そこ", u"あそこ", u"どこ",
        u"こう", u"ああ", u"どう", u"こんな", u"そんな", u"あんな", u"どんな", u"こちら", u"そちら", u"あちら", u"どちら",
        u"こっち", u"そっち", u"あっち", u"どっち", u"だれ", u"なに", u"なん", u"いつ", u"此れ", u"其れ", u"此の", u"其の",
        // Interjections and the smallest linking words.
        u"うん", u"ううん", u"はい", u"いいえ", u"いや", u"ええ", u"えっ", u"あっ", u"おい", u"ねえ", u"まあ", u"さあ",
        u"ほら", u"あら", u"おお", u"へえ", u"ふん", u"もう", u"まだ", u"また", u"そして", u"だから", u"それで", u"それに",
        u"だが", u"だけど", u"なので", u"さん", u"ちゃん", u"くん", u"さま", u"たち",
    };
    return words;
}

} // namespace

bool IsFunctionWord(std::u16string_view expression, std::u16string_view reading) {
    if (std::none_of(expression.begin(), expression.end(), IsJapanese)) {
        return true;
    }
    if (expression.size() == 1 && IsKana(expression.front())) {
        return true;
    }
    // 事 and 物 are こと and もの as well as words of their own (事 as じ).
    if ((expression == u"事" && reading == u"こと") || (expression == u"物" && reading == u"もの")) {
        return true;
    }
    return Words().contains(expression);
}

bool IsWorthListing(std::u16string_view expression, std::u16string_view reading, bool is_name,
                    std::optional<std::int64_t> rank, std::int64_t common_rank) {
    return !is_name && !IsFunctionWord(expression, reading) && !(rank && common_rank > 0 && *rank <= common_rank);
}

} // namespace ReaderLookup
