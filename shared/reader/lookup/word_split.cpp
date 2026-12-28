// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/lookup/word_split.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include "reader/lookup/function_words.h"
#include "reader/lookup/spellings.h"

namespace ReaderLookup {

namespace {

// The costs were chosen by trying many values on the text of two visual novels and comparing the
// words with those of a morphological analyser (UniDic), then checked on a third one. A frequency
// list's rank counts by its logarithm.
namespace Ranked { // a frequency dictionary ranks at least one word of the line
constexpr double Word = 9.3;           // every word, so that few long words win over many short ones
constexpr double NoRank = 11.8;        // a word that no list has
constexpr double KanaSpelling = 2.9;   // a word with kanji, found by its reading, not ranked in kana
constexpr double LoneKana = 2.1;       // one hiragana that is no particle
constexpr double Inflection = 4.1;     // each inflection undone, two at most
constexpr double RareInflection = 5.0; // a word no list has, by its reading and inflected: をした is not 織す
constexpr double Unknown = 22.7;       // a character in no match
constexpr double Name = 100;           // the rank that a name of the running game is given
} // namespace Ranked
namespace Unranked { // no frequency dictionary is installed
constexpr double Word = 14.7;
constexpr double KanaSpelling = 1.6;
constexpr double LoneKana = 1.0;
constexpr double Particle = 5.5;       // taken off for a particle of one kana
constexpr double Scored = 1.5;         // taken off for a word that a dictionary gives a score
constexpr double Everyday = 3.1;       // taken off for an everyday word
constexpr double Character = 0.5;      // each character after the first
constexpr double Inflection = 2.3;
constexpr double RareInflection = 4.0; // of a word without a score, found by its reading
constexpr double Unknown = 22.3;
constexpr double Name = 4.0;           // taken off for a name of the running game
} // namespace Unranked
/// Dividing between two kanji: 返事|は is likelier than 返|事は, though 事はない is an entry too.
constexpr double BetweenKanji = 7.6;
// What the tokenizer's words change, set with the same texts.
namespace Grammar {
constexpr double Inside = 16.0;     // a division inside one of its words
constexpr double InsideGuess = 4.0; // the same in a word that it only guesses at
constexpr double Agrees = 2.0;      // taken off for an entry that is what it sees
constexpr double Other = 8.0;       // an entry that is another word
} // namespace Grammar

bool IsHiragana(char16_t unit) {
    return unit >= 0x3041 && unit <= 0x309F;
}

bool IsKana(char16_t unit) {
    return unit >= 0x3040 && unit <= 0x30FF;
}

bool IsKanji(char16_t unit) {
    return (unit >= 0x4E00 && unit <= 0x9FFF) || unit == u'\u3005';
}

bool AllKana(std::u16string_view text) {
    return std::all_of(text.begin(), text.end(), IsKana);
}

/// The kana that are often a word alone.
bool IsParticle(char16_t unit) {
    static constexpr std::u16string_view particles = u"がはをにでともへのねよかなさやわぞぜだ";
    return particles.find(unit) != std::u16string_view::npos;
}

/// Everyday words often written in kana, beside those of IsFunctionWord. Only for lines without
/// frequency figures.
bool IsEveryday(std::u16string_view word) {
    static const std::unordered_set<std::u16string_view> words{
        u"なぜ", u"どうして", u"いつも", u"とても", u"ずっと", u"ちょっと", u"もっと", u"やっと", u"きっと", u"やはり", u"やっぱり", u"たぶん",
        u"なかなか", u"すぐ", u"すぐに", u"ただ", u"まるで", u"まったく", u"とにかく", u"ともかく", u"やがて", u"いきなり", u"しばらく",
        u"たくさん", u"いっぱい", u"ほとんど", u"とっても", u"ちゃんと", u"そっと", u"じっと", u"ふと", u"つい", u"いろいろ", u"いったい",
        u"むしろ", u"あまり", u"あんまり", u"かなり", u"ずいぶん", u"すごく", u"すごい", u"よく", u"よほど", u"さすが", u"さすがに",
        u"せっかく", u"せめて", u"どうせ", u"もちろん", u"もしかして", u"もし", u"たとえ", u"まさか", u"まさに", u"なるほど", u"しかし",
        u"ところで", u"ところが", u"すると", u"つまり", u"または", u"それとも", u"それから", u"そこで", u"それなら", u"それでも", u"あるいは",
        u"なんで", u"なんとか", u"なんだか", u"どうも", u"どうぞ", u"どうやら", u"わたし", u"あたし", u"あたしたち", u"おれ", u"ぼく",
        u"あなた", u"あんた", u"おまえ", u"きみ", u"みんな", u"みな", u"だれか", u"なにか", u"どこか", u"いつか", u"いつの間に", u"ひとつ",
        u"ふたつ", u"ひとり", u"ふたり", u"ほんと", u"ほんとう", u"ほんとに", u"ほんの", u"うち", u"ため", u"とき", u"ところ", u"わけ",
        u"はず", u"つもり", u"まま", u"ふう", u"あいつ", u"こいつ", u"そいつ", u"やつ", u"おじさん", u"おばさん", u"お母さん", u"お父さん",
        u"こども", u"さっき", u"あした", u"きょう", u"きのう", u"いま", u"わかる", u"わかった", u"しまう", u"みる", u"もらう", u"くれる",
        u"あげる", u"おく", u"やる", u"やめる", u"くださる", u"ください", u"ほしい", u"うれしい", u"おいしい", u"かわいい", u"おかしい",
        u"つまらない", u"ありがとう", u"ごめん", u"ごめんなさい", u"すみません", u"おはよう", u"こんにちは", u"さようなら", u"おやすみ", u"おもう",
        u"しる", u"かける", u"かかる", u"つく", u"つける", u"でる", u"はいる", u"まつ", u"もつ", u"とる", u"そろそろ", u"だんだん",
        u"どんどん", u"はっきり", u"ゆっくり", u"しっかり",
    };
    return words.contains(word) || (word.size() > 1 && IsFunctionWord(word, word));
}

double RankedCost(const SplitMatch& match, std::u16string_view shown, bool kana_spelling) {
    double cost = Ranked::NoRank;
    if (match.scoped) {
        cost = std::log(Ranked::Name);
    } else if (kana_spelling && match.kana_rank > 0) {
        cost = std::log(static_cast<double>(match.kana_rank));
    } else if (match.rank > 0) {
        cost = std::log(static_cast<double>(match.rank)) + (kana_spelling ? Ranked::KanaSpelling : 0.0);
    } else if (match.scored && !kana_spelling) {
        cost -= 2.0;
    }
    if (!match.scoped && match.rank <= 0 && match.kana_rank <= 0 && kana_spelling && match.inflections > 0) {
        cost += Ranked::RareInflection;
    }
    cost += Ranked::Word + Ranked::Inflection * std::min(match.inflections, 2);
    if (shown.size() == 1 && IsHiragana(shown.front()) && !IsParticle(shown.front())) {
        cost += Ranked::LoneKana;
    }
    return cost;
}

double UnrankedCost(const SplitMatch& match, std::u16string_view shown, bool kana, bool kana_spelling) {
    double cost = Unranked::Word + Unranked::Inflection * std::min(match.inflections, 2) +
                  Unranked::Character * static_cast<double>(shown.size() - 1);
    if (match.scoped) {
        cost -= Unranked::Name;
    } else if (kana_spelling) {
        cost += Unranked::KanaSpelling;
        if (!match.scored && match.inflections > 0) {
            cost += Unranked::RareInflection;
        }
    }
    if (match.scored) {
        cost -= Unranked::Scored;
    }
    if (IsEveryday(match.expression) || (kana && IsEveryday(match.reading))) {
        cost -= Unranked::Everyday;
    }
    if (shown.size() == 1 && kana) {
        cost += IsParticle(shown.front()) ? -Unranked::Particle : Unranked::LoneKana;
    }
    return cost;
}

/// What the tokenizer says about the places and the words of a line.
class Advice {
public:
    Advice(std::u16string_view text_, const std::vector<Token>& tokens_)
        : text{text_}, tokens{tokens_}, starting(text_.size() + 1, -1), within(text_.size() + 1, 0.0) {
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            const Token& token = tokens[i];
            starting[static_cast<std::size_t>(token.first)] = static_cast<int>(i);
            for (int at = token.first + 1; at < token.first + token.length; ++at) {
                within[static_cast<std::size_t>(at)] = token.known ? Grammar::Inside : Grammar::InsideGuess;
            }
        }
    }

    /// What dividing before the character at `at` costs.
    [[nodiscard]] double Dividing(int at) const { return within[static_cast<std::size_t>(at)]; }

    /// What the tokens add to the cost of a match.
    [[nodiscard]] double Of(const SplitMatch& match) const {
        if (tokens.empty() || match.scoped) {
            return 0.0;
        }
        return Agrees(match) ? -Grammar::Agrees : Grammar::Other;
    }

    /// Whether the entry is one that a set phrase has made a word of its own: なければいけない, てはならない, によって.
    [[nodiscard]] bool InSetPhrase(const SplitMatch& match) const {
        const char16_t before = match.offset > 0 ? text[static_cast<std::size_t>(match.offset) - 1] : u'\0';
        const std::u16string_view word = match.expression;
        if (word == u"よって" || word == u"とって" || word == u"ついて") {
            return before == u'に';
        }
        return (word == u"いけない" || word == u"いけません" || word == u"ならない" || word == u"なりません") &&
               std::u16string_view{u"ばはとゃ"}.find(before) != std::u16string_view::npos;
    }

    /// Whether an entry that agrees is only spelled as an inflected word with its endings is: the entries
    /// written いた, where the line has い and た of 居る.
    [[nodiscard]] bool OnlySpelled(const SplitMatch& match) const {
        const int begin = starting[static_cast<std::size_t>(match.offset)];
        if (begin < 0 || match.scoped || match.inflections > 0) {
            return false;
        }
        const Token& token = tokens[static_cast<std::size_t>(begin)];
        return !InSetPhrase(match) && token.length < match.length && !token.base.empty() && token.shown != token.base && AllKana(match.expression);
    }

    /// Whether the entry is what the tokens from its place on are: the first in its dictionary form, or
    /// the first few with the last in its dictionary form or as it is in the line (男の子, 確かに).
    [[nodiscard]] bool Agrees(const SplitMatch& match) const {
        const int begin = starting[static_cast<std::size_t>(match.offset)];
        if (begin < 0) {
            return false;
        }
        const int end = match.offset + match.length;
        const std::u16string reading = ReaderSpellings::ToHiragana(std::u16string{match.reading});
        std::u16string spelled;
        std::u16string read;
        std::u16string kanji{text.substr(static_cast<std::size_t>(match.offset), static_cast<std::size_t>(match.length))};
        // Whether the entry's kanji are all in the line or in the words' usual spellings: 居る for いた, not 射る.
        const auto kanji_known = [&] {
            return std::all_of(match.expression.begin(), match.expression.end(),
                               [&](char16_t unit) { return !IsKanji(unit) || kanji.find(unit) != std::u16string::npos; });
        };
        for (std::size_t i = static_cast<std::size_t>(begin); i < tokens.size() && tokens[i].first + tokens[i].length <= end; ++i) {
            const Token& token = tokens[i];
            const auto is = [&](std::u16string_view form) {
                return !form.empty() && match.expression.size() == spelled.size() + form.size() &&
                       match.expression.starts_with(spelled) && match.expression.ends_with(form);
            };
            if (is(token.base) || is(token.lemma)) {
                return true;
            }
            kanji += token.lemma;
            kanji += token.base;
            const std::u16string sound = token.reading.empty() ? ReaderSpellings::ToHiragana(token.base) : token.reading;
            if (reading == read + sound && kanji_known()) {
                return true;
            }
            // The に of 確かに is a form of だ.
            const std::u16string as_shown = AllKana(token.shown) ? ReaderSpellings::ToHiragana(token.shown) : sound;
            if (static_cast<int>(i) > begin && (is(token.shown) || (reading == read + as_shown && kanji_known()))) {
                return true;
            }
            spelled += token.shown;
            read += as_shown;
        }
        return false;
    }

private:
    std::u16string_view text;
    const std::vector<Token>& tokens;
    std::vector<int> starting; // the token that begins at each place, or -1
    std::vector<double> within;
};

} // namespace

int WordStart(const std::vector<Token>& tokens, std::u16string_view text, int offset) {
    if (offset <= 0 || static_cast<std::size_t>(offset) >= text.size() || text[static_cast<std::size_t>(offset)] < u'\u3041' ||
        text[static_cast<std::size_t>(offset)] > u'\u30FF') {
        return offset;
    }
    for (const Token& token : tokens) {
        if (token.known && offset > token.first && offset < token.first + token.length) {
            return token.first;
        }
    }
    return offset;
}

int ShorterEnd(const std::vector<Token>& tokens, int offset, int length) {
    const int end = offset + length;
    const auto after = std::partition_point(tokens.begin(), tokens.end(),
                                            [&](const Token& token) { return token.first + token.length < end; });
    if (after == tokens.end() || after->first + after->length == end || after->first <= offset || after->first >= end) {
        return 0;
    }
    return after->first;
}

std::vector<int> PlacesToLookUp(const std::vector<Token>& tokens, int size, int from) {
    std::vector<bool> skipped(static_cast<std::size_t>(std::max(size, 0)));
    for (const Token& token : tokens) {
        for (int at = token.first + 1; token.known && token.first >= from && at < std::min(token.first + token.length, size); ++at) {
            skipped[static_cast<std::size_t>(at)] = true;
        }
    }
    std::vector<int> places;
    for (int at = std::max(from, 0); at < size; ++at) {
        if (!skipped[static_cast<std::size_t>(at)]) {
            places.push_back(at);
        }
    }
    return places;
}

std::vector<SplitPlace> PlacesLeft(const std::vector<Token>& tokens, const std::vector<SplitMatch>& matches, int from) {
    std::vector<SplitPlace> places;
    std::unordered_map<int, int> reach; // the longest match at each place
    for (const SplitMatch& match : matches) {
        int& longest = reach[match.offset];
        longest = std::max(longest, match.length);
        const int end = match.inflections > 0 ? ShorterEnd(tokens, match.offset, match.length) : 0;
        if (const SplitPlace place{match.offset, end - match.offset}; end > 0 && std::find(places.begin(), places.end(), place) == places.end()) {
            places.push_back(place);
        }
    }
    for (const Token& token : tokens) {
        if (token.known && token.first >= from && reach[token.first] < token.length) {
            for (int at = token.first + 1; at < token.first + token.length; ++at) {
                places.push_back({at, 0});
            }
        }
    }
    return places;
}

std::vector<int> OrderMatches(std::u16string_view text, const std::vector<SplitMatch>& matches, const std::vector<Token>& tokens) {
    const Advice advice{text, tokens};
    // Place, kind, length, whether it is a name, whether it is only spelled so; equal ones by their index: as they were.
    std::vector<std::tuple<int, int, int, int, int, int>> keys;
    keys.reserve(matches.size());
    for (std::size_t i = 0; i < matches.size(); ++i) {
        const SplitMatch& match = matches[i];
        const bool cuts = advice.Dividing(match.offset + match.length) > 0.0;
        const int kind = match.scoped || (!cuts && advice.Agrees(match)) ? 0 : cuts ? 2 : 1;
        keys.emplace_back(match.offset, kind, -match.length, match.scoped ? 0 : 1, kind == 0 && advice.OnlySpelled(match) ? 1 : 0,
                          static_cast<int>(i));
    }
    std::sort(keys.begin(), keys.end());
    std::vector<int> order;
    order.reserve(keys.size());
    for (const auto& key : keys) {
        order.push_back(std::get<5>(key));
    }
    return order;
}

std::vector<SplitSpan> SplitWords(std::u16string_view text, const std::vector<SplitMatch>& matches,
                                  const std::vector<bool>& readable, int from,
                                  const std::vector<Token>& tokens) {
    const int size = static_cast<int>(text.size());
    from = std::max(from, 0);
    if (from >= size) {
        return {};
    }
    std::vector<std::vector<const SplitMatch*>> at(text.size());
    bool ranked = false;
    for (const SplitMatch& match : matches) {
        if (match.offset >= from && match.length > 0 && match.offset < size && match.length <= size - match.offset) {
            at[static_cast<std::size_t>(match.offset)].push_back(&match);
            ranked |= match.rank > 0 || match.kana_rank > 0;
        }
    }

    // The cheapest way to each place in the line, and the step that it came by.
    constexpr double Never = std::numeric_limits<double>::infinity();
    struct Step {
        double cost = Never;
        int before = -1;
        bool word = false;
    };
    const Advice advice{text, tokens};
    std::vector<Step> steps(text.size() + 1);
    steps[static_cast<std::size_t>(from)].cost = 0.0;
    for (int offset = from; offset < size; ++offset) {
        const double so_far = steps[static_cast<std::size_t>(offset)].cost;
        if (so_far == Never) {
            continue;
        }
        const auto go = [&](int length, double cost, bool word) {
            const int end = offset + length;
            if (word && end < size && IsKanji(text[static_cast<std::size_t>(end) - 1]) &&
                IsKanji(text[static_cast<std::size_t>(end)])) {
                cost += BetweenKanji;
            }
            if (word) {
                cost += advice.Dividing(end);
            }
            Step& step = steps[static_cast<std::size_t>(end)];
            if (so_far + cost < step.cost) {
                step = {so_far + cost, offset, word};
            }
        };
        const char16_t unit = text[static_cast<std::size_t>(offset)];
        const int one = unit >= 0xD800 && unit < 0xDC00 && offset + 1 < size ? 2 : 1;
        if (static_cast<std::size_t>(offset) < readable.size() && !readable[static_cast<std::size_t>(offset)]) {
            go(one, 0.0, false);
            continue;
        }
        go(one, ranked ? Ranked::Unknown : Unranked::Unknown, true);
        for (const SplitMatch* match : at[static_cast<std::size_t>(offset)]) {
            const std::u16string_view shown =
                text.substr(static_cast<std::size_t>(offset), static_cast<std::size_t>(match->length));
            const bool kana = AllKana(shown);
            const bool kana_spelling = kana && !AllKana(match->expression);
            go(match->length,
               (ranked ? RankedCost(*match, shown, kana_spelling) : UnrankedCost(*match, shown, kana, kana_spelling)) + advice.Of(*match),
               true);
        }
    }

    std::vector<SplitSpan> words;
    for (int end = size; end > from;) {
        const Step& step = steps[static_cast<std::size_t>(end)];
        if (step.before < 0) {
            break;
        }
        if (step.word) {
            words.push_back({step.before, end - 1});
        }
        end = step.before;
    }
    std::reverse(words.begin(), words.end());
    return words;
}

int MovedStart(std::u16string_view text, const std::vector<bool>& readable, int first, int last, int by, int longest) {
    const int size = static_cast<int>(text.size());
    if (first < 0 || last < first || last >= size || readable.size() < text.size()) {
        return first;
    }
    const auto unit = [&](int at) { return text[static_cast<std::size_t>(at)]; };
    const auto high = [&](int at) { return unit(at) >= 0xD800 && unit(at) < 0xDC00; };
    const auto low = [&](int at) { return unit(at) >= 0xDC00 && unit(at) < 0xE000; };
    if (by < 0) {
        int to = first - 1;
        while (to >= 0 && (unit(to) == u'\n' || unit(to) == u'\r')) {
            --to;
        }
        if (to > 0 && low(to) && high(to - 1)) {
            --to;
        }
        return to >= 0 && readable[static_cast<std::size_t>(to)] && last - to + 1 <= longest ? to : first;
    }
    if (by > 0) {
        int to = first;
        do {
            to += high(to) && to + 1 < size && low(to + 1) ? 2 : 1;
        } while (to <= last && !readable[static_cast<std::size_t>(to)]);
        return to <= last ? to : first;
    }
    return first;
}

} // namespace ReaderLookup
