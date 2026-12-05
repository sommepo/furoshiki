// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <functional>
#include <initializer_list>
#include <tuple>
#include <utility>
#include "reader/desktop/deinflector.h"

namespace ReaderApp {

int WordClass::Parse(const QString& rules) {
    if (rules.isEmpty()) {
        return 0;
    }
    int flags = 0;
    for (const QString& rule : rules.split(u' ')) {
        if (rule.startsWith(QStringLiteral("v1"))) {
            flags |= V1;
        } else if (rule.startsWith(QStringLiteral("v5"))) {
            flags |= V5;
        } else if (rule.startsWith(QStringLiteral("vs"))) {
            flags |= VS;
        } else if (rule == QStringLiteral("vk")) {
            flags |= VK;
        } else if (rule == QStringLiteral("vz")) {
            flags |= VZ;
        } else if (rule == QStringLiteral("adj-i") || rule == QStringLiteral("adj-ix")) {
            flags |= ADJ_I;
        }
    }
    return flags;
}

namespace {

constexpr int MaxCandidates = 400;
constexpr int MaxDepth = 6;

// Godan verbs by dictionary ending.
const QString U = QStringLiteral("うくぐすつぬぶむる");
const QString A = QStringLiteral("わかがさたなばまら"); // negative stem
const QString I = QStringLiteral("いきぎしちにびみり"); // masu stem
const QString E = QStringLiteral("えけげせてねべめれ"); // potential / imperative / conditional
const QString O = QStringLiteral("おこごそとのぼもろ"); // volitional stem
// Kana by vowel, for the sound changes of casual and Kansai speech.
const QString EKana = QStringLiteral("えけげせぜてでねへべぺめれ");
const QString AKana = QStringLiteral("あかがさざただなはばぱまら");
const QString OKana = QStringLiteral("おこごそぞとどのほぼぽもろ");
const QString IKana = QStringLiteral("きぎちぢにひびぴみり");
const QString UKana = QStringLiteral("くぐつづぬふぶぷむる");
const QString OLong = QStringLiteral("おこごそぞとどのほぼぽもよろ"); // こうて, from
const QString ALong = QStringLiteral("あかがさざただなはばぱまやら"); // かって
const QStringList Honorific = {QStringLiteral("いらっしゃ"), QStringLiteral("おっしゃ"), QStringLiteral("仰"), QStringLiteral("くださ"), QStringLiteral("下さ"), QStringLiteral("なさ"), QStringLiteral("ござ"), QStringLiteral("御座")};
const QStringList TeForm = {QStringLiteral("って"), QStringLiteral("いて"), QStringLiteral("いで"),
                            QStringLiteral("して"), QStringLiteral("って"), QStringLiteral("んで"),
                            QStringLiteral("んで"), QStringLiteral("んで"), QStringLiteral("って")};

QString Key(const QString& term, int conditions) {
    return term + QChar(u'\0') + QString::number(conditions);
}

QString S(const char16_t* text) {
    return QString::fromUtf16(text);
}

/// A kanji of the basic plane, as JapaneseText's IsKanji has them.
bool IsKanjiUnit(char16_t u) {
    return (u >= 0x4E00 && u <= 0x9FFF) || (u >= 0x3400 && u <= 0x4DBF) ||
           (u >= 0xF900 && u <= 0xFAFF) || u == 0x3005 || u == 0x3007;
}

} // namespace

Deinflector::Deinflector() {
    using namespace WordClass;
    const auto rule = [this](const QString& reason, const QString& from, const QString& to,
                             int class_in, int class_out) {
        rules.append(Rule{reason, from, to, class_in, class_out});
    };
    // The same, for an ending that counts only right after a kanji: 高え, but not こえ.
    const auto kanji_rule = [this](const QString& reason, const QString& from, const QString& to,
                             int class_in, int class_out) {
        rules.append(Rule{reason, from, to, class_in, class_out, true});
    };
    // Adds `reason` for all godan endings: stem row + `suffix` goes back to the u row.
    const auto godan = [&rule](const QString& reason, const QString& row, const QString& suffix,
                               int class_in) {
        for (int i = 0; i < U.size(); ++i) {
            rule(reason, row.at(i) + suffix, QString(U.at(i)), class_in, V5);
        }
    };
    // Adds `reason` for forms built on the te/ta sound change, e.g. った / んだ.
    const auto godan_euphonic = [&rule](const QString& reason,
                                        const std::function<QString(const QString&)>& replace,
                                        int class_in) {
        for (int i = 0; i < U.size(); ++i) {
            rule(reason, replace(TeForm.at(i)), QString(U.at(i)), class_in, V5);
        }
        // 行く is the one godan verb in く with って.
        rule(reason, replace(S(u"行って")), S(u"行く"), class_in, V5);
        rule(reason, replace(S(u"いって")), S(u"いく"), class_in, V5);
    };
    // する, くる and their kanji forms: `suru` and `kuru` are the inflected spellings.
    const auto irregular = [&rule](const QString& reason, int class_in, const QString& suru,
                                   const QString& kuru) {
        if (!suru.isNull()) {
            rule(reason, suru, S(u"する"), class_in, VS);
            // じる / ずる verbs (感じる, 論ずる) share the し-stem pattern.
            if (suru.startsWith(u'し')) {
                rule(reason, u'じ' + suru.mid(1), S(u"ずる"), class_in, VZ);
            }
        }
        if (!kuru.isNull()) {
            rule(reason, kuru, S(u"くる"), class_in, VK);
            rule(reason, u'来' + kuru.mid(1), S(u"来る"), class_in, VK);
        }
    };
    // The te-form with its last kana replaced: って → った, んで → んだ.
    const auto ending = [](const QString& voiceless, const QString& voiced) {
        return [voiceless, voiced](const QString& te) {
            return te.left(te.size() - 1) + (te.endsWith(u'で') ? voiced : voiceless);
        };
    };
    // ---- Negative: ない behaves as an i-adjective ----
    rule(S(u"negative"), S(u"ない"), S(u"る"), ADJ_I, V1);
    godan(S(u"negative"), A, S(u"ない"), ADJ_I);
    irregular(S(u"negative"), ADJ_I, S(u"しない"), S(u"こない"));
    rule(S(u"negative"), S(u"くない"), S(u"い"), ADJ_I, ADJ_I);
    rule(S(u"negative"), S(u"ない"), S(u"ある"), ADJ_I, V5); // ある has the negative ない

    // ---- Past ----
    rule(S(u"past"), S(u"た"), S(u"る"), 0, V1);
    godan_euphonic(S(u"past"), ending(S(u"た"), S(u"だ")), 0);
    irregular(S(u"past"), 0, S(u"した"), S(u"きた"));
    rule(S(u"past"), S(u"かった"), S(u"い"), 0, ADJ_I);

    // ---- Te-form ----
    rule(S(u"-te"), S(u"て"), S(u"る"), TE, V1);
    godan_euphonic(S(u"-te"), [](const QString& te) { return te; }, TE);
    irregular(S(u"-te"), TE, S(u"して"), S(u"きて"));
    rule(S(u"-te"), S(u"くて"), S(u"い"), TE, ADJ_I);
    rule(S(u"-te"), S(u"ないで"), S(u"ない"), TE, ADJ_I);

    // ---- Progressive / perfect: built on the te-form, behaves as ichidan ----
    for (const auto& [from, to] : std::initializer_list<std::pair<QString, QString>>{
             {S(u"ている"), S(u"て")},
             {S(u"ておる"), S(u"て")},
             {S(u"てる"), S(u"て")},
             {S(u"とる"), S(u"て")},
             {S(u"でいる"), S(u"で")},
             {S(u"でおる"), S(u"で")},
             {S(u"でる"), S(u"で")},
             {S(u"どる"), S(u"で")}}) {
        rule(S(u"progressive or perfect"), from, to, V1, TE);
    }

    // ---- Auxiliaries on the te-form ----
    rule(S(u"-shimau"), S(u"てしまう"), S(u"て"), V5, TE);
    rule(S(u"-shimau"), S(u"でしまう"), S(u"で"), V5, TE);
    rule(S(u"-oku"), S(u"ておく"), S(u"て"), V5, TE);
    rule(S(u"-oku"), S(u"でおく"), S(u"で"), V5, TE);

    rule(S(u"-yagaru"), S(u"てやがる"), S(u"て"), V5, TE);
    rule(S(u"-yagaru"), S(u"でやがる"), S(u"で"), V5, TE);

    // ---- The te-form and past of verbs in う as the west and old texts have them: 買うて,
    // 問うた, こうて (買って), ゆうた (言った). The adjective likewise: 高うて, たこうて.
    for (const auto& [name, end, class_in] : std::initializer_list<std::tuple<QString, QString, int>>{
             {S(u"-te"), S(u"て"), TE},
             {S(u"past"), S(u"た"), 0},
             {S(u"-tara"), S(u"たら"), 0},
             {S(u"-tari"), S(u"たり"), 0}}) {
        rule(name, S(u"う") + end, S(u"う"), class_in, V5);
        for (int i = 0; i < OLong.size(); ++i) {
            rule(name, OLong.at(i) + S(u"う") + end, ALong.at(i) + S(u"う"), class_in, V5);
        }
        rule(name, S(u"ゆう") + end, S(u"いう"), class_in, V5);
    }
    rule(S(u"-te"), S(u"うて"), S(u"い"), TE, ADJ_I);
    rule(S(u"-te"), S(u"しゅうて"), S(u"しい"), TE, ADJ_I);
    for (int i = 0; i < OLong.size(); ++i) {
        rule(S(u"-te"), OLong.at(i) + S(u"うて"), ALong.at(i) + S(u"い"), TE, ADJ_I);
    }

    // ---- Contractions of てしまう and ておく ----
    for (const auto& [name, aux, voiced] :
         std::initializer_list<std::tuple<QString, QString, QString>>{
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
    for (const auto& [name, suffix] : std::initializer_list<std::pair<QString, QString>>{
             {S(u"polite"), S(u"ます")},
             {S(u"polite negative"), S(u"ません")},
             {S(u"polite past"), S(u"ました")},
             {S(u"polite past negative"), S(u"ませんでした")},
             {S(u"polite volitional"), S(u"ましょう")}}) {
        rule(name, suffix, S(u"る"), 0, V1);
        godan(name, I, suffix, 0);
        irregular(name, 0, u'し' + suffix, u'き' + suffix);
        // いらっしゃいます, くださいました: these five keep い where the others have り.
        for (const QString& stem : Honorific) {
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
    for (int i = 0; i < U.size(); ++i) {
        rule(S(u"volitional"), O.at(i) + S(u"う"), QString(U.at(i)), 0, V5);
    }
    irregular(S(u"volitional"), 0, S(u"しよう"), S(u"こよう"));
    rule(S(u"volitional"), S(u"かろう"), S(u"い"), 0, ADJ_I);

    // ---- Casual volitional: its う said as っ before か (しよっか, 行こっか, 食べよっか), and する
    // and くる with the う left off (しよ). A godan verb's bare stem (行こ) is left out: it would
    // match too many plain words that end in an お-row kana (ここ → こく).
    rule(S(u"casual volitional"), S(u"よっか"), S(u"る"), 0, V1);
    for (int i = 0; i < U.size(); ++i) {
        rule(S(u"casual volitional"), O.at(i) + S(u"っか"), QString(U.at(i)), 0, V5);
    }
    irregular(S(u"casual volitional"), 0, S(u"しよっか"), S(u"こよっか"));
    irregular(S(u"casual volitional"), 0, S(u"しよ"), S(u"こよ"));

    // ---- Negative volitional: 行くまい, 食べまい, 食べるまい ----
    rule(S(u"negative volitional"), S(u"まい"), QString(), 0, ANY_VERB);
    rule(S(u"negative volitional"), S(u"まい"), S(u"る"), 0, V1);

    // ---- Imperative ----
    rule(S(u"imperative"), S(u"ろ"), S(u"る"), 0, V1);
    rule(S(u"imperative"), S(u"よ"), S(u"る"), 0, V1);
    for (int i = 0; i < U.size(); ++i) {
        rule(S(u"imperative"), QString(E.at(i)), QString(U.at(i)), 0, V5);
    }
    rule(S(u"imperative"), S(u"しろ"), S(u"する"), 0, VS);
    rule(S(u"imperative"), S(u"せよ"), S(u"する"), 0, VS);
    rule(S(u"imperative"), S(u"こい"), S(u"くる"), 0, VK);
    rule(S(u"imperative"), S(u"来い"), S(u"来る"), 0, VK);
    rule(S(u"imperative negative"), S(u"な"), QStringLiteral(""), 0, ANY_VERB);
    rule(S(u"imperative negative"), S(u"んな"), S(u"る"), 0, ANY_VERB); // すんな, ふざけんな

    // ---- Request: なさい ----
    rule(S(u"-nasai"), S(u"なさい"), S(u"る"), 0, V1);
    godan(S(u"-nasai"), I, S(u"なさい"), 0);
    irregular(S(u"-nasai"), 0, S(u"しなさい"), S(u"きなさい"));

    // ---- Potential, passive, causative: all behave as ichidan verbs ----
    rule(S(u"potential or passive"), S(u"られる"), S(u"る"), V1, V1);
    rule(S(u"potential"), S(u"れる"), S(u"る"), V1, V1); // colloquial 食べれる
    for (int i = 0; i < U.size(); ++i) {
        rule(S(u"potential"), E.at(i) + S(u"る"), QString(U.at(i)), V1, V5);
    }
    godan(S(u"passive"), A, S(u"れる"), V1);
    rule(S(u"passive"), S(u"される"), S(u"する"), V1, VS);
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
    godan(S(u"causative passive"), A, S(u"される"), V1);
    rule(S(u"causative passive"), S(u"させられる"), S(u"る"), V1, V1);
    rule(S(u"causative passive"), S(u"させられる"), S(u"する"), V1, VS);

    // ---- Conditionals ----
    rule(S(u"-ba"), S(u"れば"), S(u"る"), 0, V1);
    for (int i = 0; i < U.size(); ++i) {
        rule(S(u"-ba"), E.at(i) + S(u"ば"), QString(U.at(i)), 0, V5);
    }
    rule(S(u"-ba"), S(u"すれば"), S(u"する"), 0, VS);
    rule(S(u"-ba"), S(u"くれば"), S(u"くる"), 0, VK);
    rule(S(u"-ba"), S(u"来れば"), S(u"来る"), 0, VK);
    rule(S(u"-ba"), S(u"ければ"), S(u"い"), 0, ADJ_I);
    rule(S(u"-ba"), S(u"きゃ"), S(u"い"), 0, ADJ_I); // なきゃ, colloquial ければ
    rule(S(u"-ba"), S(u"けりゃ"), S(u"い"), 0, ADJ_I);
    // The conditional said short: 行きゃ (行けば), 食べりゃ, すりゃ. 言や is left out: や ends too
    // many plain words.
    rule(S(u"-ba"), S(u"りゃ"), S(u"る"), 0, V1);
    for (int i = 1; i < U.size(); ++i) {
        rule(S(u"-ba"), I.at(i) + S(u"ゃ"), QString(U.at(i)), 0, V5);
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
    const auto negative_stem = [&rule, &godan](const QString& name, const QString& suffix, int class_in) {
        rule(name, suffix, S(u"る"), class_in, V1);
        godan(name, A, suffix, class_in);
        rule(name, u'せ' + suffix, S(u"する"), class_in, VS);
        rule(name, u'こ' + suffix, S(u"くる"), class_in, VK);
        rule(name, u'来' + suffix, S(u"来る"), class_in, VK);
    };
    for (const auto& [name, suffix] : std::initializer_list<std::pair<QString, QString>>{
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
    for (const QString& slang : {S(u"ねえ"), S(u"ねぇ"), S(u"ねー")}) {
        rule(S(u"slang"), slang, S(u"ない"), 0, ADJ_I);
    }
    for (const QString& slang : {S(u"てえ"), S(u"てぇ"), S(u"てー")}) {
        rule(S(u"slang"), slang, S(u"たい"), 0, ADJ_I);
    }

    // ---- The west's negative: 食べへん, 行かへん, 行けへん, 見いひん, せえへん, けえへん ----
    for (const auto& [name, tail] : std::initializer_list<std::pair<QString, QString>>{
             {S(u"Kansai negative"), S(u"ん")}, {S(u"Kansai negative past"), S(u"んかった")}}) {
        negative_stem(name, S(u"へ") + tail, 0);
        for (int i = 0; i < U.size(); ++i) {
            rule(name, E.at(i) + S(u"へ") + tail, QString(U.at(i)), 0, V5);
        }
        rule(name, S(u"ひ") + tail, S(u"る"), 0, V1);
        rule(name, S(u"いひ") + tail, S(u"る"), 0, V1);
        for (const QString& lengthened : {S(u"え"), S(u"ー")}) {
            rule(name, S(u"せ") + lengthened + S(u"へ") + tail, S(u"する"), 0, VS);
            rule(name, S(u"け") + lengthened + S(u"へ") + tail, S(u"くる"), 0, VK);
        }
        for (const QString& lengthened : {S(u"お"), S(u"ー")}) {
            rule(name, S(u"こ") + lengthened + S(u"へ") + tail, S(u"くる"), 0, VK);
            rule(name, S(u"来") + lengthened + S(u"へ") + tail, S(u"来る"), 0, VK);
        }
        for (const QString& lengthened : {S(u"い"), S(u"ー")}) {
            rule(name, S(u"し") + lengthened + S(u"ひ") + tail, S(u"する"), 0, VS);
            rule(name, S(u"き") + lengthened + S(u"ひ") + tail, S(u"くる"), 0, VK);
            rule(name, S(u"来") + lengthened + S(u"ひ") + tail, S(u"来る"), 0, VK);
        }
    }

    // ---- ら said as ん before ない: 分かんない, つまんねえ, 食べらんない. てる as てん: してんの ----
    rule(S(u"slang"), S(u"んない"), S(u"らない"), ADJ_I, ADJ_I);
    rule(S(u"slang"), S(u"らんない"), S(u"られない"), ADJ_I, ADJ_I);
    rule(S(u"progressive or perfect"), S(u"てん"), S(u"て"), 0, TE);
    rule(S(u"progressive or perfect"), S(u"でん"), S(u"で"), 0, TE);

    // ---- Adjectives said roughly: すげえ (すごい), うめえ (うまい), はええ (はやい), わりい (わるい),
    // and after a kanji 高え, 悪ぃ. い and し are left out of the い row: いい and しい would read as
    // 憂い and 酸い.
    for (const QString& end : {S(u"え"), S(u"ぇ"), S(u"ー")}) {
        for (int i = 0; i < EKana.size(); ++i) {
            rule(S(u"slang"), EKana.at(i) + end, AKana.at(i) + S(u"い"), 0, ADJ_I);
            rule(S(u"slang"), EKana.at(i) + end, OKana.at(i) + S(u"い"), 0, ADJ_I);
        }
        rule(S(u"slang"), S(u"え") + end, S(u"やい"), 0, ADJ_I);
        rule(S(u"slang"), S(u"え") + end, S(u"よい"), 0, ADJ_I);
    }
    for (const QString& end : {S(u"い"), S(u"ぃ"), S(u"ー")}) {
        for (int i = 0; i < IKana.size(); ++i) {
            rule(S(u"slang"), IKana.at(i) + end, UKana.at(i) + S(u"い"), 0, ADJ_I);
        }
    }
    for (const QString& end : {S(u"え"), S(u"ぇ"), S(u"ぃ")}) {
        kanji_rule(S(u"slang"), end, S(u"い"), 0, ADJ_I);
    }

    // ---- The emphatic negative: 行きやしない, 行きゃしない, ありはしない ----
    for (const auto& [tail, class_in] : std::initializer_list<std::pair<QString, int>>{
             {S(u"しない"), ADJ_I}, {S(u"しません"), 0}}) {
        for (const QString& particle : {S(u"や"), S(u"は")}) {
            const QString suffix = particle + tail;
            rule(S(u"emphatic negative"), suffix, S(u"る"), class_in, V1);
            godan(S(u"emphatic negative"), I, suffix, class_in);
            irregular(S(u"emphatic negative"), class_in, u'し' + suffix, u'き' + suffix);
        }
        for (int i = 1; i < U.size(); ++i) {
            rule(S(u"emphatic negative"), I.at(i) + S(u"ゃ") + tail, QString(U.at(i)), class_in, V5);
        }
    }

    // ---- Appearance and excess ----
    rule(S(u"-sou"), S(u"そう"), S(u"る"), 0, V1);
    godan(S(u"-sou"), I, S(u"そう"), 0);
    irregular(S(u"-sou"), 0, S(u"しそう"), S(u"きそう"));
    rule(S(u"-sou"), S(u"そう"), S(u"い"), 0, ADJ_I);
    for (const QString& sugiru : {S(u"すぎる"), S(u"過ぎる")}) {
        rule(S(u"-sugiru"), sugiru, S(u"る"), V1, V1);
        godan(S(u"-sugiru"), I, sugiru, V1);
        irregular(S(u"-sugiru"), V1, u'し' + sugiru, u'き' + sugiru);
        rule(S(u"-sugiru"), sugiru, S(u"い"), V1, ADJ_I);
    }

    // ---- Contempt: 食べやがる, 行きやがった ----
    rule(S(u"-yagaru"), S(u"やがる"), S(u"る"), V5, V1);
    godan(S(u"-yagaru"), I, S(u"やがる"), V5);
    irregular(S(u"-yagaru"), V5, S(u"しやがる"), S(u"きやがる"));

    // ---- Stems and adjective derivations ----
    rule(S(u"masu stem"), QStringLiteral(""), S(u"る"), 0, V1);
    for (int i = 0; i < U.size(); ++i) {
        rule(S(u"masu stem"), QString(I.at(i)), QString(U.at(i)), 0, V5);
    }
    rule(S(u"masu stem"), S(u"し"), S(u"する"), 0, VS);
    rule(S(u"masu stem"), S(u"き"), S(u"くる"), 0, VK);
    rule(S(u"masu stem"), S(u"来"), S(u"来る"), 0, VK);
    for (const QString& stem : Honorific) {
        rule(S(u"masu stem"), stem + S(u"い"), stem + S(u"る"), 0, V5);
    }
    rule(S(u"adverb"), S(u"く"), S(u"い"), 0, ADJ_I);
    // The west's adverb and negative: 高う, よろしゅう, 高うない, たこうない.
    kanji_rule(S(u"adverb"), S(u"う"), S(u"い"), 0, ADJ_I);
    rule(S(u"adverb"), S(u"しゅう"), S(u"しい"), 0, ADJ_I);
    rule(S(u"negative"), S(u"うない"), S(u"い"), ADJ_I, ADJ_I);
    rule(S(u"negative"), S(u"しゅうない"), S(u"しい"), ADJ_I, ADJ_I);
    for (int i = 0; i < OLong.size(); ++i) {
        rule(S(u"negative"), OLong.at(i) + S(u"うない"), ALong.at(i) + S(u"い"), ADJ_I, ADJ_I);
    }
    rule(S(u"noun"), S(u"さ"), S(u"い"), 0, ADJ_I);
    rule(S(u"-ki"), S(u"き"), S(u"い"), 0, ADJ_I);
    rule(S(u"-ge"), S(u"げ"), S(u"い"), 0, ADJ_I);
    rule(S(u"-garu"), S(u"がる"), S(u"い"), V5, ADJ_I);

    for (int i = 0; i < rules.size(); ++i) {
        const Rule& r = rules.at(i);
        if (r.suffix_in.isEmpty()) {
            unconditional.append(i);
        } else {
            by_last_char[r.suffix_in.back()].append(i);
        }
    }
}

QList<Deinflection> Deinflector::Deinflect(const QString& source) const {
    QList<Deinflection> results;
    QSet<QString> seen;
    results.append(Deinflection{source, 0, {}});
    seen.insert(Key(source, 0));
    int index = 0;
    while (index < results.size() && results.size() < MaxCandidates) {
        // A copy: the list grows while it is walked.
        const Deinflection current = results.at(index++);
        if (current.term.isEmpty() || current.reasons.size() >= MaxDepth) {
            continue;
        }
        const auto candidates = by_last_char.constFind(current.term.back());
        if (candidates != by_last_char.constEnd()) {
            Apply(*candidates, current, results, seen);
        }
        Apply(unconditional, current, results, seen);
    }
    return results;
}

void Deinflector::Apply(const QList<int>& candidates, const Deinflection& current,
                        QList<Deinflection>& results, QSet<QString>& seen) const {
    for (const int rule_index : candidates) {
        const Rule& rule = rules.at(rule_index);
        if (current.conditions != 0 && (current.conditions & rule.class_in) == 0) {
            continue;
        }
        if (current.conditions == 0 && !current.reasons.isEmpty()) {
            continue;
        }
        if (!current.term.endsWith(rule.suffix_in)) {
            continue;
        }
        const int stem_length = static_cast<int>(current.term.size() - rule.suffix_in.size());
        if (stem_length + rule.suffix_out.size() <= 0) {
            continue;
        }
        if (rule.after_kanji &&
            (stem_length == 0 || !IsKanjiUnit(current.term.at(stem_length - 1).unicode()))) {
            continue;
        }
        // A masu-stem guess must not grow out of nothing or repeat forever.
        if (rule.suffix_in.isEmpty() && !current.reasons.isEmpty()) {
            continue;
        }
        const QString term = current.term.left(stem_length) + rule.suffix_out;
        const QString key = Key(term, rule.class_out);
        if (seen.contains(key)) {
            continue;
        }
        seen.insert(key);
        if (results.size() >= MaxCandidates) {
            return;
        }
        QStringList reasons = current.reasons;
        reasons.append(rule.reason);
        results.append(Deinflection{term, rule.class_out, reasons});
    }
}

} // namespace ReaderApp
