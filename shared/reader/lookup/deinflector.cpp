// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

// reader/desktop/deinflector.cpp without Qt: its rule table converted as it is, its search the
// same steps on standard containers.

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <tuple>
#include <utility>
#include "reader/lookup/deinflector.h"
#include "reader/lookup/spellings.h"

namespace ReaderLookup {

int WordClass::Parse(const std::string& rules) {
    int flags = 0;
    std::size_t at = 0;
    while (at <= rules.size()) {
        const std::size_t end = std::min(rules.find(' ', at), rules.size());
        const std::string rule = rules.substr(at, end - at);
        if (rule.starts_with("v1")) {
            flags |= V1;
        } else if (rule.starts_with("v5")) {
            flags |= V5;
        } else if (rule.starts_with("vs")) {
            flags |= VS;
        } else if (rule == "vk") {
            flags |= VK;
        } else if (rule == "vz") {
            flags |= VZ;
        } else if (rule == "adj-i" || rule == "adj-ix") {
            flags |= ADJ_I;
        }
        at = end + 1;
    }
    return flags;
}

namespace {

constexpr int MaxCandidates = 400;
constexpr int MaxDepth = 6;

// Godan verbs by dictionary ending.
const std::u16string U = u"うくぐすつぬぶむる";
const std::u16string A = u"わかがさたなばまら"; // negative stem
const std::u16string I = u"いきぎしちにびみり"; // masu stem
const std::u16string E = u"えけげせてねべめれ"; // potential / imperative / conditional
const std::u16string O = u"おこごそとのぼもろ"; // volitional stem
// Kana by vowel, for the sound changes of casual and Kansai speech.
const std::u16string EKana = u"えけげせぜてでねへべぺめれ";
const std::u16string AKana = u"あかがさざただなはばぱまら";
const std::u16string OKana = u"おこごそぞとどのほぼぽもろ";
const std::u16string IKana = u"きぎちぢにひびぴみり";
const std::u16string UKana = u"くぐつづぬふぶぷむる";
const std::u16string IStem = u"いきぎしじちにびみり"; // what an ichidan verb like 起きる has before る
const std::u16string OLong = u"おこごそぞとどのほぼぽもよろ"; // こうて, from
const std::u16string ALong = u"あかがさざただなはばぱまやら"; // かって
const std::vector<std::u16string> Honorific = {u"いらっしゃ", u"おっしゃ", u"仰", u"くださ", u"下さ", u"なさ", u"ござ", u"御座"};
const std::vector<std::u16string> TeForm = {u"って", u"いて", u"いで",
                            u"して", u"って", u"んで",
                            u"んで", u"んで", u"って"};

std::u16string Key(const std::u16string& term, int conditions) {
    const std::string number = std::to_string(conditions);
    return term + u'\0' + std::u16string(number.begin(), number.end());
}

std::u16string S(const char16_t* text) {
    return text;
}

std::u16string One(char16_t c) {
    return std::u16string(1, c);
}

/// A kanji of the basic plane, as JapaneseText's IsKanji has them.
bool IsKanjiUnit(char16_t u) {
    return (u >= 0x4E00 && u <= 0x9FFF) || (u >= 0x3400 && u <= 0x4DBF) ||
           (u >= 0xF900 && u <= 0xFAFF) || u == 0x3005 || u == 0x3007;
}

/**
 * How much of a rule's ending belongs to what stands before it: 飲んだ is 飲ん + だ, though the rule
 * is んだ for む, and 行かない is 行か + ない. What the two endings have in common is never the
 * inflection's; past that, the inflection starts at its own kana, where it has any.
 */
std::size_t OwnKana(const std::u16string& reason, const std::u16string& in, const std::u16string& out) {
    static const std::unordered_map<std::u16string, std::vector<std::u16string>> own = {
        {u"past", {u"た", u"だ"}},
        {u"-te", {u"て", u"で"}},
        {u"-tara", {u"たら", u"だら"}},
        {u"-tari", {u"たり", u"だり"}},
        {u"-cha", {u"ちゃ", u"じゃ"}},
        {u"-chau", {u"ちゃう", u"じゃう"}},
        {u"-chimau", {u"ちまう", u"じまう"}},
        {u"-toku", {u"とく", u"どく"}},
        {u"negative", {u"ない"}},
        {u"polite", {u"ます"}},
        {u"polite past", {u"ました"}},
        {u"polite negative", {u"ません"}},
        {u"polite past negative", {u"ませんでした"}},
        {u"polite volitional", {u"ましょう"}},
        {u"-tai", {u"たい"}},
        {u"volitional", {u"よう", u"う"}},
        {u"-karou", {u"かろう"}},
        {u"casual volitional", {u"よっか", u"っか"}},
        {u"-nasai", {u"なさい"}},
        {u"passive", {u"れる"}},
        {u"potential or passive", {u"られる"}},
        {u"causative", {u"せる", u"す"}},
        {u"causative passive", {u"せられる", u"される"}},
        {u"-ba", {u"ば"}},
        {u"-sou", {u"そう"}},
        {u"-ge", {u"げ"}},
        {u"-sugiru", {u"すぎる", u"過ぎる"}},
        {u"-yagaru", {u"やがる"}},
        {u"-zu", {u"ず"}},
        {u"-nu", {u"ぬ"}},
        {u"-n", {u"ん"}},
        {u"-neba", {u"ねば"}},
        {u"-zaru", {u"ざる"}},
        {u"-mu", {u"む"}},
        {u"-n bakari", {u"んばかり"}},
        {u"-n to suru", {u"んとする"}},
        {u"Kansai negative", {u"へん", u"ひん"}},
        {u"Kansai negative past", {u"へんかった", u"ひんかった"}},
        {u"emphatic negative", {u"やしない", u"はしない", u"やしません", u"はしません"}},
    };
    std::size_t common = 0;
    while (common < in.size() && common < out.size() && in[common] == out[common]) {
        ++common;
    }
    // させる and させられる after 食べ, する and 来る are one piece; 飲ませる has its ま, and
    // 話させる its first さ, from the verb.
    if ((reason == u"causative" || reason == u"causative passive") && out.ends_with(u'る')) {
        for (const std::u16string& whole : {S(u"させる"), S(u"させられる")}) {
            if (in == whole || in == u'こ' + whole || in == u'来' + whole) {
                return in.size() - whole.size();
            }
        }
    }
    if (reason == u"passive" && in == u"ぜられる") {
        return 1; // 論ぜ, られる
    }
    if (const auto found = own.find(reason); found != own.end()) {
        for (const std::u16string& kana : found->second) {
            if (in.ends_with(kana)) {
                return std::max(common, in.size() - kana.size());
            }
        }
    }
    return common < in.size() ? common : 0;
}

/// Whether the text after a で is the rest of です or でしょう, and not of 食べないですむ.
bool BeginsAfterDe(const std::u16string& following) {
    if (following.starts_with(u"しょ")) {
        return true;
    }
    return following.starts_with(u'す') &&
           (following.size() < 2 || std::u16string_view(u"まみむめもん").find(following[1]) == std::u16string_view::npos);
}

} // namespace

Deinflector::Deinflector() {
    using namespace WordClass;
    const auto rule = [this](const std::u16string& reason, const std::u16string& from, const std::u16string& to,
                             int class_in, int class_out) {
        rules.push_back(Rule{reason, from, to, class_in, class_out});
    };
    // The same, for an ending that counts only right after a kanji: 高え, but not こえ.
    const auto kanji_rule = [this](const std::u16string& reason, const std::u16string& from, const std::u16string& to,
                             int class_in, int class_out) {
        rules.push_back(Rule{reason, from, to, class_in, class_out, true});
    };
    // Adds `reason` for all godan endings: stem row + `suffix` goes back to the u row.
    const auto godan = [&rule](const std::u16string& reason, const std::u16string& row, const std::u16string& suffix,
                               int class_in) {
        for (std::size_t i = 0; i < U.size(); ++i) {
            rule(reason, row[i] + suffix, One(U[i]), class_in, V5);
        }
    };
    // Adds `reason` for forms built on the te/ta sound change, e.g. った / んだ.
    const auto godan_euphonic = [&rule](const std::u16string& reason,
                                        const std::function<std::u16string(const std::u16string&)>& replace,
                                        int class_in) {
        for (std::size_t i = 0; i < U.size(); ++i) {
            rule(reason, replace(TeForm[i]), One(U[i]), class_in, V5);
        }
        // 行く is the one godan verb in く with って.
        rule(reason, replace(S(u"行って")), S(u"行く"), class_in, V5);
        rule(reason, replace(S(u"いって")), S(u"いく"), class_in, V5);
    };
    // する, くる and their kanji forms: `suru` and `kuru` are the inflected spellings.
    const auto irregular = [&rule](const std::u16string& reason, int class_in, const std::u16string& suru,
                                   const std::u16string& kuru) {
        rule(reason, suru, S(u"する"), class_in, VS);
        // じる / ずる verbs (感じる, 論ずる) share the し-stem pattern.
        if (suru.starts_with(u'し')) {
            rule(reason, u'じ' + suru.substr(1), S(u"ずる"), class_in, VZ);
        }
        rule(reason, kuru, S(u"くる"), class_in, VK);
        rule(reason, u'来' + kuru.substr(1), S(u"来る"), class_in, VK);
    };
    // The te-form with its last kana replaced: って → った, んで → んだ.
    const auto ending = [](const std::u16string& voiceless, const std::u16string& voiced) {
        return [voiceless, voiced](const std::u16string& te) {
            return te.substr(0, te.size() - 1) + (te.ends_with(u'で') ? voiced : voiceless);
        };
    };
    // ---- Negative: ない behaves as an i-adjective ----
    rule(S(u"negative"), S(u"ない"), S(u"る"), ADJ_I | VERB_NAI, V1);
    godan(S(u"negative"), A, S(u"ない"), ADJ_I | VERB_NAI);
    irregular(S(u"negative"), ADJ_I | VERB_NAI, S(u"しない"), S(u"こない"));
    rule(S(u"negative"), S(u"くない"), S(u"い"), ADJ_I, ADJ_I);
    rule(S(u"negative"), S(u"ない"), S(u"ある"), ADJ_I, V5); // ある has the negative ない

    // ---- Past ----
    rule(S(u"past"), S(u"た"), S(u"る"), 0, V1);
    godan_euphonic(S(u"past"), ending(S(u"た"), S(u"だ")), 0);
    irregular(S(u"past"), 0, S(u"した"), S(u"きた"));
    rule(S(u"past"), S(u"かった"), S(u"い"), 0, ADJ_I);

    // ---- Te-form ----
    rule(S(u"-te"), S(u"て"), S(u"る"), TE, V1);
    godan_euphonic(S(u"-te"), [](const std::u16string& te) { return te; }, TE);
    irregular(S(u"-te"), TE, S(u"して"), S(u"きて"));
    rule(S(u"-te"), S(u"くて"), S(u"い"), TE, ADJ_I);
    rule(S(u"-te"), S(u"ないで"), S(u"ない"), TE, VERB_NAI);

    // ---- Progressive / perfect: built on the te-form; いる is ichidan, おる godan (見とった) ----
    for (const auto& [from, to, class_in] : std::initializer_list<std::tuple<std::u16string, std::u16string, int>>{
             {S(u"ている"), S(u"て"), V1},
             {S(u"ておる"), S(u"て"), V5},
             {S(u"てる"), S(u"て"), V1},
             {S(u"とる"), S(u"て"), V5},
             {S(u"でいる"), S(u"で"), V1},
             {S(u"でおる"), S(u"で"), V5},
             {S(u"でる"), S(u"で"), V1},
             {S(u"どる"), S(u"で"), V5}}) {
        rule(S(u"progressive or perfect"), from, to, class_in, TE);
    }

    // ---- Auxiliaries on the te-form ----
    rule(S(u"-shimau"), S(u"てしまう"), S(u"て"), V5, TE);
    rule(S(u"-shimau"), S(u"でしまう"), S(u"で"), V5, TE);
    rule(S(u"-oku"), S(u"ておく"), S(u"て"), V5, TE);
    rule(S(u"-oku"), S(u"でおく"), S(u"で"), V5, TE);

    // ていやがる without its い, so that the ている is told too.
    rule(S(u"-yagaru"), S(u"てやがる"), S(u"ている"), V5, V1);
    rule(S(u"-yagaru"), S(u"でやがる"), S(u"でいる"), V5, V1);

    // ---- The te-form and past of verbs in う as the west and old texts have them: 買うて,
    // 問うた, こうて (買って), ゆうた (言った). The adjective likewise: 高うて, たこうて.
    for (const auto& [name, end, class_in] : std::initializer_list<std::tuple<std::u16string, std::u16string, int>>{
             {S(u"-te"), S(u"て"), TE},
             {S(u"past"), S(u"た"), 0},
             {S(u"-tara"), S(u"たら"), 0},
             {S(u"-tari"), S(u"たり"), 0}}) {
        rule(name, S(u"う") + end, S(u"う"), class_in, V5);
        for (std::size_t i = 0; i < OLong.size(); ++i) {
            rule(name, OLong[i] + S(u"う") + end, ALong[i] + S(u"う"), class_in, V5);
        }
        rule(name, S(u"ゆう") + end, S(u"いう"), class_in, V5);
    }
    rule(S(u"-te"), S(u"うて"), S(u"い"), TE, ADJ_I);
    rule(S(u"-te"), S(u"しゅうて"), S(u"しい"), TE, ADJ_I);
    for (std::size_t i = 0; i < OLong.size(); ++i) {
        rule(S(u"-te"), OLong[i] + S(u"うて"), ALong[i] + S(u"い"), TE, ADJ_I);
    }

    // ---- Contractions of てしまう and ておく ----
    for (const auto& [name, aux, voiced] :
         std::initializer_list<std::tuple<std::u16string, std::u16string, std::u16string>>{
             {S(u"-chau"), S(u"ちゃう"), S(u"じゃう")},
             {S(u"-chimau"), S(u"ちまう"), S(u"じまう")}}) {
        rule(name, aux, S(u"る"), V5, V1);
        godan_euphonic(name, ending(aux, voiced), V5);
        irregular(name, V5, u'し' + aux, u'き' + aux);
    }
    rule(S(u"-toku"), S(u"とく"), S(u"る"), V5, V1);
    godan_euphonic(S(u"-toku"), ending(S(u"とく"), S(u"どく")), V5);
    irregular(S(u"-toku"), V5, S(u"しとく"), S(u"きとく"));

    // ---- Polite ----
    for (const auto& [name, suffix] : std::initializer_list<std::pair<std::u16string, std::u16string>>{
             {S(u"polite"), S(u"ます")},
             {S(u"polite negative"), S(u"ません")},
             {S(u"polite past"), S(u"ました")},
             {S(u"polite past negative"), S(u"ませんでした")},
             {S(u"polite volitional"), S(u"ましょう")}}) {
        rule(name, suffix, S(u"る"), 0, V1);
        godan(name, I, suffix, 0);
        irregular(name, 0, u'し' + suffix, u'き' + suffix);
        // いらっしゃいます, くださいました: these five keep い where the others have り.
        for (const std::u16string& stem : Honorific) {
            rule(name, stem + S(u"い") + suffix, stem + S(u"る"), 0, V5);
        }
    }
    rule(S(u"polite negative"), S(u"くありません"), S(u"い"), 0, ADJ_I);
    rule(S(u"polite past negative"), S(u"くありませんでした"), S(u"い"), 0, ADJ_I);

    // ---- Desire: たい behaves as an i-adjective ----
    rule(S(u"-tai"), S(u"たい"), S(u"る"), ADJ_I, V1);
    godan(S(u"-tai"), I, S(u"たい"), ADJ_I);
    irregular(S(u"-tai"), ADJ_I, S(u"したい"), S(u"きたい"));

    // ---- Volitional ----
    rule(S(u"volitional"), S(u"よう"), S(u"る"), 0, V1);
    for (std::size_t i = 0; i < U.size(); ++i) {
        rule(S(u"volitional"), O[i] + S(u"う"), One(U[i]), 0, V5);
    }
    irregular(S(u"volitional"), 0, S(u"しよう"), S(u"こよう"));
    rule(S(u"-karou"), S(u"かろう"), S(u"い"), 0, ADJ_I); // 高かろう: "probably is", no wish

    // ---- Casual volitional: its う said as っ before か (しよっか, 行こっか, 食べよっか), and する
    // and くる with the う left off (しよ). A godan verb's bare stem (行こ) is left out: it would
    // match too many plain words that end in an お-row kana (ここ → こく).
    rule(S(u"casual volitional"), S(u"よっか"), S(u"る"), 0, V1);
    for (std::size_t i = 0; i < U.size(); ++i) {
        rule(S(u"casual volitional"), O[i] + S(u"っか"), One(U[i]), 0, V5);
    }
    irregular(S(u"casual volitional"), 0, S(u"しよっか"), S(u"こよっか"));
    irregular(S(u"casual volitional"), 0, S(u"しよ"), S(u"こよ"));

    // ---- Negative volitional: 行くまい, 食べまい, 食べるまい ----
    rule(S(u"negative volitional"), S(u"まい"), std::u16string(), 0, ANY_VERB);
    rule(S(u"negative volitional"), S(u"まい"), S(u"る"), 0, V1);
    rule(S(u"negative volitional"), S(u"すまい"), S(u"する"), 0, VS);
    rule(S(u"negative volitional"), S(u"こまい"), S(u"くる"), 0, VK);
    rule(S(u"negative volitional"), S(u"来まい"), S(u"来る"), 0, VK);

    // ---- Imperative ----
    rule(S(u"imperative"), S(u"ろ"), S(u"る"), 0, V1);
    rule(S(u"imperative"), S(u"よ"), S(u"る"), 0, V1);
    for (std::size_t i = 0; i < U.size(); ++i) {
        rule(S(u"imperative"), One(E[i]), One(U[i]), 0, V5);
    }
    rule(S(u"imperative"), S(u"しろ"), S(u"する"), 0, VS);
    rule(S(u"imperative"), S(u"せよ"), S(u"する"), 0, VS);
    rule(S(u"imperative"), S(u"ぜよ"), S(u"ずる"), 0, VZ);
    rule(S(u"imperative"), S(u"こい"), S(u"くる"), 0, VK);
    rule(S(u"imperative"), S(u"来い"), S(u"来る"), 0, VK);
    rule(S(u"imperative negative"), S(u"な"), std::u16string(), 0, ANY_VERB);
    rule(S(u"imperative negative"), S(u"んな"), S(u"る"), 0, ANY_VERB); // すんな, ふざけんな

    // ---- Request: なさい ----
    rule(S(u"-nasai"), S(u"なさい"), S(u"る"), 0, V1);
    godan(S(u"-nasai"), I, S(u"なさい"), 0);
    irregular(S(u"-nasai"), 0, S(u"しなさい"), S(u"きなさい"));

    // ---- Potential, passive, causative: all behave as ichidan verbs ----
    rule(S(u"potential or passive"), S(u"られる"), S(u"る"), V1, V1);
    rule(S(u"potential"), S(u"れる"), S(u"る"), V1, V1); // colloquial 食べれる
    for (std::size_t i = 0; i < U.size(); ++i) {
        rule(S(u"potential"), E[i] + S(u"る"), One(U[i]), V1, V5);
    }
    godan(S(u"passive"), A, S(u"れる"), V1);
    rule(S(u"passive"), S(u"される"), S(u"する"), V1, VS);
    rule(S(u"passive"), S(u"ぜられる"), S(u"ずる"), V1, VZ);
    rule(S(u"potential or passive"), S(u"こられる"), S(u"くる"), V1, VK);
    rule(S(u"potential or passive"), S(u"来られる"), S(u"来る"), V1, VK);
    rule(S(u"potential"), S(u"これる"), S(u"くる"), V1, VK);
    rule(S(u"potential"), S(u"来れる"), S(u"来る"), V1, VK);
    rule(S(u"causative"), S(u"させる"), S(u"る"), V1, V1);
    godan(S(u"causative"), A, S(u"せる"), V1);
    rule(S(u"causative"), S(u"させる"), S(u"する"), V1, VS);
    rule(S(u"causative"), S(u"こさせる"), S(u"くる"), V1, VK);
    rule(S(u"causative"), S(u"来させる"), S(u"来る"), V1, VK);
    godan(S(u"causative"), A, S(u"す"), V5); // short causative 読ます
    // 読まされる; a verb in す has only the long form (話させられる).
    for (std::size_t i = 0; i < U.size(); ++i) {
        if (U[i] != u'す') {
            rule(S(u"causative passive"), A[i] + S(u"される"), One(U[i]), V1, V5);
        }
    }
    godan(S(u"causative passive"), A, S(u"せられる"), V1);
    rule(S(u"causative passive"), S(u"させられる"), S(u"る"), V1, V1);
    rule(S(u"causative passive"), S(u"させられる"), S(u"する"), V1, VS);
    rule(S(u"causative passive"), S(u"こさせられる"), S(u"くる"), V1, VK);
    rule(S(u"causative passive"), S(u"来させられる"), S(u"来る"), V1, VK);

    // ---- Conditionals ----
    rule(S(u"-ba"), S(u"れば"), S(u"る"), 0, V1);
    for (std::size_t i = 0; i < U.size(); ++i) {
        rule(S(u"-ba"), E[i] + S(u"ば"), One(U[i]), 0, V5);
    }
    rule(S(u"-ba"), S(u"すれば"), S(u"する"), 0, VS);
    rule(S(u"-ba"), S(u"ずれば"), S(u"ずる"), 0, VZ);
    rule(S(u"-ba"), S(u"くれば"), S(u"くる"), 0, VK);
    rule(S(u"-ba"), S(u"来れば"), S(u"来る"), 0, VK);
    rule(S(u"-ba"), S(u"ければ"), S(u"い"), 0, ADJ_I);
    rule(S(u"-ba"), S(u"きゃ"), S(u"い"), 0, ADJ_I); // なきゃ, colloquial ければ
    rule(S(u"-ba"), S(u"けりゃ"), S(u"い"), 0, ADJ_I);
    // The conditional said short: 行きゃ (行けば), 食べりゃ, すりゃ. 言や is left out: や ends too
    // many plain words.
    rule(S(u"-ba"), S(u"りゃ"), S(u"る"), 0, V1);
    for (std::size_t i = 1; i < U.size(); ++i) {
        rule(S(u"-ba"), I[i] + S(u"ゃ"), One(U[i]), 0, V5);
    }
    rule(S(u"-ba"), S(u"すりゃ"), S(u"する"), 0, VS);
    rule(S(u"-ba"), S(u"くりゃ"), S(u"くる"), 0, VK);
    rule(S(u"-ba"), S(u"来りゃ"), S(u"来る"), 0, VK);
    rule(S(u"-tara"), S(u"たら"), S(u"る"), 0, V1);
    godan_euphonic(S(u"-tara"), ending(S(u"たら"), S(u"だら")), 0);
    irregular(S(u"-tara"), 0, S(u"したら"), S(u"きたら"));
    rule(S(u"-tara"), S(u"かったら"), S(u"い"), 0, ADJ_I);
    rule(S(u"-tari"), S(u"たり"), S(u"る"), 0, V1);
    godan_euphonic(S(u"-tari"), ending(S(u"たり"), S(u"だり")), 0);
    irregular(S(u"-tari"), 0, S(u"したり"), S(u"きたり"));
    rule(S(u"-tari"), S(u"かったり"), S(u"い"), 0, ADJ_I);

    // ---- ては contractions ----
    rule(S(u"-cha"), S(u"ちゃ"), S(u"る"), 0, V1);
    godan_euphonic(S(u"-cha"), ending(S(u"ちゃ"), S(u"じゃ")), 0);
    irregular(S(u"-cha"), 0, S(u"しちゃ"), S(u"きちゃ"));
    rule(S(u"-cha"), S(u"くちゃ"), S(u"い"), 0, ADJ_I);

    // ---- Classical and colloquial negatives, and what else is built on the negative stem ----
    const auto negative_stem = [&rule, &godan](const std::u16string& name, const std::u16string& suffix, int class_in) {
        rule(name, suffix, S(u"る"), class_in, V1);
        godan(name, A, suffix, class_in);
        rule(name, u'せ' + suffix, S(u"する"), class_in, VS);
        rule(name, u'ぜ' + suffix, S(u"ずる"), class_in, VZ);
        rule(name, u'こ' + suffix, S(u"くる"), class_in, VK);
        rule(name, u'来' + suffix, S(u"来る"), class_in, VK);
    };
    for (const auto& [name, suffix] : std::initializer_list<std::pair<std::u16string, std::u16string>>{
             {S(u"-zu"), S(u"ず")},
             {S(u"-nu"), S(u"ぬ")},
             {S(u"-n"), S(u"ん")},
             {S(u"-neba"), S(u"ねば")},
             {S(u"-zaru"), S(u"ざる")},
             {S(u"-mu"), S(u"む")},
             {S(u"-n bakari"), S(u"んばかり")}}) {
        negative_stem(name, suffix, 0);
    }
    negative_stem(S(u"-n to suru"), S(u"んとする"), VS);
    for (const std::u16string& slang : {S(u"ねえ"), S(u"ねぇ"), S(u"ねー")}) {
        rule(S(u"slang"), slang, S(u"ない"), 0, ADJ_I);
    }
    for (const std::u16string& slang : {S(u"てえ"), S(u"てぇ"), S(u"てー")}) {
        rule(S(u"slang"), slang, S(u"たい"), 0, ADJ_I);
    }

    // ---- The west's negative: 食べへん, 行かへん, 行けへん, 見いひん, せえへん, けえへん ----
    for (const auto& [name, tail] : std::initializer_list<std::pair<std::u16string, std::u16string>>{
             {S(u"Kansai negative"), S(u"ん")}, {S(u"Kansai negative past"), S(u"んかった")}}) {
        negative_stem(name, S(u"へ") + tail, 0);
        for (std::size_t i = 0; i < U.size(); ++i) {
            rule(name, E[i] + S(u"へ") + tail, One(U[i]), 0, V5);
        }
        // 見いひん, 起きひん: ひ comes from the い before it, so 食べる has only へん.
        for (const std::u16string& hin : {S(u"ひ"), S(u"いひ")}) {
            for (const char16_t kana : IStem) {
                rule(name, kana + hin + tail, kana + S(u"る"), 0, V1);
            }
            kanji_rule(name, hin + tail, S(u"る"), 0, V1);
        }
        for (const std::u16string& lengthened : {S(u"え"), S(u"ー")}) {
            rule(name, S(u"せ") + lengthened + S(u"へ") + tail, S(u"する"), 0, VS);
            rule(name, S(u"け") + lengthened + S(u"へ") + tail, S(u"くる"), 0, VK);
        }
        for (const std::u16string& lengthened : {S(u"お"), S(u"ー")}) {
            rule(name, S(u"こ") + lengthened + S(u"へ") + tail, S(u"くる"), 0, VK);
            rule(name, S(u"来") + lengthened + S(u"へ") + tail, S(u"来る"), 0, VK);
        }
        for (const std::u16string& lengthened : {S(u"い"), S(u"ー")}) {
            rule(name, S(u"し") + lengthened + S(u"ひ") + tail, S(u"する"), 0, VS);
            rule(name, S(u"き") + lengthened + S(u"ひ") + tail, S(u"くる"), 0, VK);
            rule(name, S(u"来") + lengthened + S(u"ひ") + tail, S(u"来る"), 0, VK);
        }
    }

    // ---- ら said as ん before ない: 分かんない, つまんねえ, 食べらんない. てる as てん: してんの ----
    for (const int nai : {ADJ_I, VERB_NAI}) {
        rule(S(u"slang"), S(u"んない"), S(u"らない"), nai, nai);
        rule(S(u"slang"), S(u"らんない"), S(u"られない"), nai, nai);
    }
    rule(S(u"progressive or perfect"), S(u"てん"), S(u"て"), 0, TE);
    rule(S(u"progressive or perfect"), S(u"でん"), S(u"で"), 0, TE);

    // ---- Adjectives said roughly: すげえ (すごい), うめえ (うまい), はええ (はやい), わりい (わるい),
    // and after a kanji 高え, 悪ぃ. い and し are left out of the い row: いい and しい would read as
    // 憂い and 酸い.
    for (const std::u16string& end : {S(u"え"), S(u"ぇ"), S(u"ー")}) {
        for (std::size_t i = 0; i < EKana.size(); ++i) {
            rule(S(u"slang"), EKana[i] + end, AKana[i] + S(u"い"), 0, ADJ_I);
            rule(S(u"slang"), EKana[i] + end, OKana[i] + S(u"い"), 0, ADJ_I);
        }
        rule(S(u"slang"), S(u"え") + end, S(u"やい"), 0, ADJ_I);
        rule(S(u"slang"), S(u"え") + end, S(u"よい"), 0, ADJ_I);
    }
    for (const std::u16string& end : {S(u"い"), S(u"ぃ"), S(u"ー")}) {
        for (std::size_t i = 0; i < IKana.size(); ++i) {
            rule(S(u"slang"), IKana[i] + end, UKana[i] + S(u"い"), 0, ADJ_I);
        }
    }
    for (const std::u16string& end : {S(u"え"), S(u"ぇ"), S(u"ぃ")}) {
        kanji_rule(S(u"slang"), end, S(u"い"), 0, ADJ_I);
    }

    // ---- The emphatic negative: 行きやしない, 行きゃしない, ありはしない ----
    for (const auto& [tail, class_in] : std::initializer_list<std::pair<std::u16string, int>>{
             {S(u"しない"), ADJ_I | VERB_NAI}, {S(u"しません"), 0}}) {
        for (const std::u16string& particle : {S(u"や"), S(u"は")}) {
            const std::u16string suffix = particle + tail;
            rule(S(u"emphatic negative"), suffix, S(u"る"), class_in, V1);
            godan(S(u"emphatic negative"), I, suffix, class_in);
            irregular(S(u"emphatic negative"), class_in, u'し' + suffix, u'き' + suffix);
        }
        for (std::size_t i = 1; i < U.size(); ++i) {
            rule(S(u"emphatic negative"), I[i] + S(u"ゃ") + tail, One(U[i]), class_in, V5);
        }
        rule(S(u"emphatic negative"), S(u"りゃ") + tail, S(u"る"), class_in, V1); // 見りゃしない
        rule(S(u"emphatic negative"), S(u"しゃ") + tail, S(u"する"), class_in, VS);
        rule(S(u"emphatic negative"), S(u"きゃ") + tail, S(u"くる"), class_in, VK);
        rule(S(u"emphatic negative"), S(u"来ゃ") + tail, S(u"来る"), class_in, VK);
    }

    // ---- Appearance and excess ----
    rule(S(u"-sou"), S(u"そう"), S(u"る"), 0, V1);
    godan(S(u"-sou"), I, S(u"そう"), 0);
    irregular(S(u"-sou"), 0, S(u"しそう"), S(u"きそう"));
    rule(S(u"-sou"), S(u"そう"), S(u"い"), 0, ADJ_I);
    for (const std::u16string& sugiru : {S(u"すぎる"), S(u"過ぎる")}) {
        rule(S(u"-sugiru"), sugiru, S(u"る"), V1, V1);
        godan(S(u"-sugiru"), I, sugiru, V1);
        irregular(S(u"-sugiru"), V1, u'し' + sugiru, u'き' + sugiru);
        rule(S(u"-sugiru"), sugiru, S(u"い"), V1, ADJ_I);
        rule(S(u"-sugiru"), S(u"なさ") + sugiru, S(u"ない"), V1, ADJ_I);
        rule(S(u"-sugiru"), S(u"無さ") + sugiru, S(u"無い"), V1, ADJ_I);
    }
    // ない and よい take さ before these: なさそう, よさそう, 知らなさそう.
    for (const auto& [name, suffix] : std::initializer_list<std::pair<std::u16string, std::u16string>>{
             {S(u"-sou"), S(u"そう")}, {S(u"-ge"), S(u"げ")}}) {
        for (const std::u16string& stem : {S(u"な"), S(u"無"), S(u"よ"), S(u"良")}) {
            rule(name, stem + S(u"さ") + suffix, stem + S(u"い"), 0, ADJ_I);
        }
    }

    // ---- Contempt: 食べやがる, 行きやがった ----
    rule(S(u"-yagaru"), S(u"やがる"), S(u"る"), V5, V1);
    godan(S(u"-yagaru"), I, S(u"やがる"), V5);
    irregular(S(u"-yagaru"), V5, S(u"しやがる"), S(u"きやがる"));

    // ---- Stems and adjective derivations ----
    rule(S(u"masu stem"), std::u16string(), S(u"る"), 0, V1);
    for (std::size_t i = 0; i < U.size(); ++i) {
        rule(S(u"masu stem"), One(I[i]), One(U[i]), 0, V5);
    }
    rule(S(u"masu stem"), S(u"し"), S(u"する"), 0, VS);
    rule(S(u"masu stem"), S(u"き"), S(u"くる"), 0, VK);
    rule(S(u"masu stem"), S(u"来"), S(u"来る"), 0, VK);
    for (const std::u16string& stem : Honorific) {
        rule(S(u"masu stem"), stem + S(u"い"), stem + S(u"る"), 0, V5);
    }
    rule(S(u"adverb"), S(u"く"), S(u"い"), 0, ADJ_I);
    // The west's adverb and negative: 高う, よろしゅう, 高うない, たこうない.
    kanji_rule(S(u"adverb"), S(u"う"), S(u"い"), 0, ADJ_I);
    rule(S(u"adverb"), S(u"しゅう"), S(u"しい"), 0, ADJ_I);
    for (std::size_t i = 0; i < OLong.size(); ++i) {
        // だそう and もそう are verbs, and このう(さぎ) is not こない.
        if (OLong[i] != u'そ' && OLong[i] != u'の') {
            rule(S(u"adverb"), OLong[i] + S(u"う"), ALong[i] + S(u"い"), 0, ADJ_I); // はよう, たこう
        }
    }
    rule(S(u"negative"), S(u"うない"), S(u"い"), ADJ_I, ADJ_I);
    rule(S(u"negative"), S(u"しゅうない"), S(u"しい"), ADJ_I, ADJ_I);
    for (std::size_t i = 0; i < OLong.size(); ++i) {
        rule(S(u"negative"), OLong[i] + S(u"うない"), ALong[i] + S(u"い"), ADJ_I, ADJ_I);
    }
    rule(S(u"noun"), S(u"さ"), S(u"い"), 0, ADJ_I);
    rule(S(u"-ki"), S(u"き"), S(u"い"), 0, ADJ_I);
    rule(S(u"-ge"), S(u"げ"), S(u"い"), 0, ADJ_I);
    rule(S(u"-garu"), S(u"がる"), S(u"い"), V5, ADJ_I);

    for (int i = 0; i < static_cast<int>(rules.size()); ++i) {
        const Rule& r = rules[i];
        if (r.suffix_in.empty()) {
            unconditional.push_back(i);
        } else {
            by_last_char[r.suffix_in.back()].push_back(i);
        }
    }
}

std::vector<Deinflection> Deinflector::Deinflect(const std::u16string& source, const std::u16string& following) const {
    const bool cuts_desu = source.ends_with(u"ないで") && BeginsAfterDe(following);
    std::vector<Deinflection> results;
    std::unordered_set<std::u16string> seen;
    results.push_back(Deinflection{source, 0, {}});
    seen.insert(Key(source, 0));
    std::size_t index = 0;
    while (index < results.size() && static_cast<int>(results.size()) < MaxCandidates) {
        // A copy: the list grows while it is walked.
        const Deinflection current = results[index++];
        if (current.term.empty() || static_cast<int>(current.reasons.size()) >= MaxDepth) {
            continue;
        }
        const auto candidates = by_last_char.find(current.term.back());
        if (candidates != by_last_char.end()) {
            Apply(candidates->second, current, cuts_desu, results, seen);
        }
        Apply(unconditional, current, cuts_desu, results, seen);
    }
    return results;
}

bool Deinflector::Fits(const Rule& rule, const std::u16string& form, int conditions, std::size_t depth) {
    if (conditions != 0 ? (conditions & rule.class_in) == 0 : depth != 0) {
        return false;
    }
    if (!form.ends_with(rule.suffix_in)) {
        return false;
    }
    const std::size_t stem = form.size() - rule.suffix_in.size();
    if (stem + rule.suffix_out.size() == 0) {
        return false;
    }
    if (rule.after_kanji && (stem == 0 || !IsKanjiUnit(form[stem - 1]))) {
        return false;
    }
    // A masu-stem guess must not grow out of nothing or repeat forever.
    return !rule.suffix_in.empty() || depth == 0;
}

bool Deinflector::Walk(const std::u16string& form, int conditions, const std::u16string& term,
                       const std::vector<std::u16string>& reasons, std::vector<const Rule*>& path) const {
    if (path.size() == reasons.size()) {
        return form == term;
    }
    for (const Rule& rule : rules) {
        if (rule.reason != reasons[path.size()] || !Fits(rule, form, conditions, path.size())) {
            continue;
        }
        path.push_back(&rule);
        if (Walk(form.substr(0, form.size() - rule.suffix_in.size()) + rule.suffix_out, rule.class_out, term, reasons, path)) {
            return true;
        }
        path.pop_back();
    }
    return false;
}

std::vector<InflectionPart> Deinflector::Parts(const std::u16string& source, const std::u16string& term,
                                               const std::vector<std::u16string>& reasons) const {
    std::vector<const Rule*> path;
    if (reasons.empty() || reasons.size() > static_cast<std::size_t>(MaxDepth) || !Walk(source, 0, term, reasons, path)) {
        return {};
    }
    // Where each inflection's own kana begin: from the end, so that each piece ends at the next.
    std::vector<InflectionPart> parts;
    std::u16string form = source;
    std::size_t end = source.size();
    for (std::size_t i = 0; i < path.size(); ++i) {
        const Rule& rule = *path[i];
        const std::size_t stem = form.size() - rule.suffix_in.size();
        std::size_t start = rule.reason == u"masu stem" ? 0 : stem + OwnKana(rule.reason, rule.suffix_in, rule.suffix_out);
        form = form.substr(0, stem) + rule.suffix_out;
        // て before いる, しまう, おく: one piece with them, 待っ + てい + た.
        if (rule.class_out == WordClass::TE && i + 1 < path.size() && path[i + 1]->reason == u"-te") {
            const Rule& te = *path[++i];
            const std::size_t te_stem = form.size() - te.suffix_in.size();
            start = te_stem + OwnKana(te.reason, te.suffix_in, te.suffix_out);
            form = form.substr(0, te_stem) + te.suffix_out;
        }
        if (start < end) {
            parts.push_back(InflectionPart{source.substr(start, end - start), {rule.reason}});
            end = start;
        } else if (!parts.empty()) {
            // It has no kana left of its own: said together with the one after it.
            parts.back().names.insert(parts.back().names.begin(), rule.reason);
        } else {
            return {};
        }
    }
    if (end > 0) {
        parts.push_back(InflectionPart{source.substr(0, end), {}});
    }
    std::reverse(parts.begin(), parts.end());
    return parts;
}

void Deinflector::Apply(const std::vector<int>& candidates, const Deinflection& current, bool cuts_desu,
                        std::vector<Deinflection>& results,
                        std::unordered_set<std::u16string>& seen) const {
    for (const int rule_index : candidates) {
        const Rule& rule = rules[rule_index];
        if (!Fits(rule, current.term, current.conditions, current.reasons.size()) ||
            (cuts_desu && current.reasons.empty())) {
            continue;
        }
        // Nothing is built on the te-form of a ている: にとっておいた is no form of 似る.
        if (current.reasons.size() > 1 && current.reasons.back() == u"-te" && rule.reason == u"progressive or perfect") {
            continue;
        }
        const std::size_t stem_length = current.term.size() - rule.suffix_in.size();
        const std::u16string term = current.term.substr(0, stem_length) + rule.suffix_out;
        const std::u16string key = Key(term, rule.class_out);
        if (seen.contains(key)) {
            continue;
        }
        seen.insert(key);
        if (static_cast<int>(results.size()) >= MaxCandidates) {
            return;
        }
        std::vector<std::u16string> reasons = current.reasons;
        reasons.push_back(rule.reason);
        results.push_back(Deinflection{term, rule.class_out, reasons});
    }
}

std::u16string Utf16(const std::string& utf8) {
    std::u16string out;
    for (std::size_t i = 0; i < utf8.size();) {
        const unsigned char c = static_cast<unsigned char>(utf8[i]);
        char32_t code;
        int extra;
        if (c < 0x80) {
            code = c, extra = 0;
        } else if ((c >> 5) == 6) {
            code = c & 0x1F, extra = 1;
        } else if ((c >> 4) == 14) {
            code = c & 0x0F, extra = 2;
        } else if ((c >> 3) == 30) {
            code = c & 0x07, extra = 3;
        } else {
            ++i; // not UTF-8: skipped
            continue;
        }
        if (i + extra >= utf8.size()) {
            break; // a character cut short at the end
        }
        for (int k = 1; k <= extra; ++k) {
            code = (code << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3F);
        }
        i += extra + 1;
        if (code >= 0x10000) {
            code -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (code >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (code & 0x3FF)));
        } else {
            out.push_back(static_cast<char16_t>(code));
        }
    }
    return out;
}

std::string Utf8(const std::u16string& utf16) {
    std::string out;
    for (std::size_t i = 0; i < utf16.size(); ++i) {
        char32_t code = utf16[i];
        if (code >= 0xD800 && code < 0xDC00 && i + 1 < utf16.size()) {
            code = 0x10000 + ((code - 0xD800) << 10) + (utf16[++i] - 0xDC00);
        }
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }
    return out;
}

std::vector<InflectionPart> Deinflector::PartsOf(const std::u16string& source, const std::u16string& expression,
                                                 const std::u16string& reading,
                                                 const std::vector<std::u16string>& reasons) const {
    if (reasons.empty()) {
        return {};
    }
    // The word as the text has it, then in the spellings that a lookup finds it by: ヤンデル is
    // やんでる, すっっごかった is すごかった (Variants in dictionary.cpp).
    std::vector<std::u16string> spellings{source, ReaderSpellings::ToHiragana(source)};
    for (const std::u16string& other : ReaderSpellings::Others(source)) {
        spellings.push_back(other);
        spellings.push_back(ReaderSpellings::ToHiragana(other));
    }
    std::vector<std::u16string> terms{expression};
    for (const std::u16string& term : {reading, ReaderSpellings::ToHiragana(expression), ReaderSpellings::ToHiragana(reading)}) {
        if (!term.empty() && std::find(terms.begin(), terms.end(), term) == terms.end()) {
            terms.push_back(term);
        }
    }
    for (std::size_t i = 0; i < spellings.size(); ++i) {
        if (std::find(spellings.begin(), spellings.begin() + i, spellings[i]) != spellings.begin() + i) {
            continue;
        }
        for (const std::u16string& term : terms) {
            std::vector<InflectionPart> parts = Parts(spellings[i], term, reasons);
            if (parts.empty()) {
                continue;
            }
            // The pieces show the text's own characters wherever the spelling is as long as it.
            if (spellings[i].size() == source.size()) {
                std::size_t at = 0;
                for (InflectionPart& part : parts) {
                    part.text = source.substr(at, part.text.size());
                    at += part.text.size();
                }
            }
            return parts;
        }
    }
    return {};
}

} // namespace ReaderLookup
