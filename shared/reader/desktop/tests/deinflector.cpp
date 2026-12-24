// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <QJsonArray>
#include <QJsonObject>
#include "reader/desktop/deinflector.h"
#include "reader/desktop/tests/test_util.h"
#include "reader/lookup/function_words.h"
#include "reader/lookup/word_forms.h"

using namespace ReaderApp;

namespace {

/// The cases both apps' tests run: shared/testdata/deinflector.json.
const QJsonObject& Cases() {
    static const QJsonObject cases = TestData("deinflector");
    return cases;
}

/// True when `source` can be reduced to `term` as a word of `word_class`.
bool Reaches(const Deinflector& deinflector, const QString& source, const QString& term,
             int word_class) {
    const QList<Deinflection> results = deinflector.Deinflect(source);
    return std::any_of(results.begin(), results.end(), [&](const Deinflection& d) {
        return d.term == term && (d.conditions & word_class) != 0;
    });
}

const Deinflection* First(const QList<Deinflection>& results, const QString& term, int conditions) {
    for (const Deinflection& d : results) {
        if (d.term == term && d.conditions == conditions) {
            return &d;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("Deinflector: the source itself comes first", "[reader][deinflector]") {
    const Deinflector deinflector;
    const QList<Deinflection> results = deinflector.Deinflect(Q(u"食べる"));
    REQUIRE(results.at(0).term == Q(u"食べる"));
    REQUIRE(results.at(0).conditions == 0);
    REQUIRE(results.at(0).reasons.isEmpty());
}

TEST_CASE("Deinflector: every form reaches its dictionary form", "[reader][deinflector]") {
    const Deinflector deinflector;
    int ran = 0;
    for (const QJsonValue& group : Cases().value(QStringLiteral("reaches")).toArray()) {
        const QString what = group.toObject().value(QStringLiteral("what")).toString();
        for (const QJsonValue& value : group.toObject().value(QStringLiteral("cases")).toArray()) {
            const QJsonArray c = value.toArray();
            const int word_class = WordClass::Parse(c.at(2).toString());
            INFO(what.toStdString());
            INFO(c.at(0).toString().toStdString() << " should reduce to " << c.at(1).toString().toStdString());
            REQUIRE(word_class != 0);
            REQUIRE(Reaches(deinflector, c.at(0).toString(), c.at(1).toString(), word_class));
            ++ran;
        }
    }
    // A file that was not found, or lost its cases, must not pass as no failures.
    REQUIRE(ran >= 255);
}

TEST_CASE("Deinflector: word classes keep unrelated forms apart", "[reader][deinflector]") {
    const Deinflector deinflector;
    const QJsonArray cases = Cases().value(QStringLiteral("never_as")).toArray();
    REQUIRE(cases.size() >= 2);
    for (const QJsonValue& value : cases) {
        const QJsonArray c = value.toArray();
        INFO(c.at(0).toString().toStdString() << " must not reduce to " << c.at(1).toString().toStdString()
                                              << " as " << c.at(2).toString().toStdString());
        REQUIRE(WordClass::Parse(c.at(2).toString()) != 0);
        REQUIRE_FALSE(Reaches(deinflector, c.at(0).toString(), c.at(1).toString(),
                              WordClass::Parse(c.at(2).toString())));
    }
    // The te-form marker is internal and never a class a dictionary entry could have.
    REQUIRE(First(deinflector.Deinflect(Q(u"読んでいる")), Q(u"読む"), WordClass::TE) == nullptr);
}

TEST_CASE("Deinflector: plain words stay plain", "[reader][deinflector]") {
    const Deinflector deinflector;
    const QJsonArray cases = Cases().value(QStringLiteral("never")).toArray();
    REQUIRE(cases.size() >= 8);
    for (const QJsonValue& value : cases) {
        const QString form = value.toArray().at(0).toString();
        const QString term = value.toArray().at(1).toString();
        INFO(form.toStdString() << " must not reduce to " << term.toStdString());
        const QList<Deinflection> results = deinflector.Deinflect(form);
        REQUIRE(std::none_of(results.begin(), results.end(),
                             [&](const Deinflection& d) { return d.term == term; }));
    }
}

TEST_CASE("Deinflector: the text after a form counts", "[reader][deinflector]") {
    const Deinflector deinflector;
    const QJsonArray cases = Cases().value(QStringLiteral("before")).toArray();
    REQUIRE(cases.size() >= 8);
    for (const QJsonValue& value : cases) {
        const QJsonArray c = value.toArray();
        INFO(c.at(0).toString().toStdString() << " before " << c.at(1).toString().toStdString());
        const QList<Deinflection> results = deinflector.Deinflect(c.at(0).toString(), c.at(1).toString());
        const bool found = First(results, c.at(2).toString(), WordClass::Parse(c.at(3).toString())) != nullptr;
        REQUIRE(found == c.at(4).toBool());
    }
}

TEST_CASE("Deinflector: reasons are listed outermost first", "[reader][deinflector]") {
    const Deinflector deinflector;
    const QJsonArray cases = Cases().value(QStringLiteral("reasons")).toArray();
    REQUIRE(cases.size() >= 2);
    for (const QJsonValue& value : cases) {
        const QJsonArray c = value.toArray();
        INFO(c.at(0).toString().toStdString());
        const QList<Deinflection> results = deinflector.Deinflect(c.at(0).toString());
        const Deinflection* result = First(results, c.at(1).toString(), WordClass::Parse(c.at(2).toString()));
        REQUIRE(result != nullptr);
        QStringList steps;
        for (const QJsonValue& step : c.at(3).toArray()) {
            steps << step.toString();
        }
        REQUIRE(result->reasons == steps);
    }
}

TEST_CASE("Deinflector: cuts a form into its pieces", "[reader][deinflector]") {
    const Deinflector deinflector;
    const QJsonArray cases = Cases().value(QStringLiteral("parts")).toArray();
    REQUIRE(cases.size() >= 8);
    for (const QJsonValue& value : cases) {
        const QJsonArray c = value.toArray();
        const QString form = c.at(0).toString(), term = c.at(1).toString();
        INFO(form.toStdString());
        const QList<Deinflection> results = deinflector.Deinflect(form);
        const Deinflection* result = First(results, term, WordClass::Parse(c.at(2).toString()));
        REQUIRE(result != nullptr);
        QJsonArray pieces;
        for (const InflectionPart& part : deinflector.PartsOf(form, term, QString(), result->reasons)) {
            QJsonArray piece{part.text};
            for (const QString& name : part.names) {
                piece.append(name);
            }
            pieces.append(piece);
        }
        REQUIRE(pieces == c.at(3).toArray());
        // Steps that do not lead to the word give nothing; its reading does as well as its spelling.
        REQUIRE(deinflector.PartsOf(form, QStringLiteral("犬"), QString(), result->reasons).isEmpty());
        REQUIRE_FALSE(deinflector.PartsOf(form, QStringLiteral("犬"), term, result->reasons).isEmpty());
    }
}

TEST_CASE("Deinflector: a word's parts in another way of writing it", "[reader][deinflector]") {
    const Deinflector deinflector;
    const auto pieces = [&](const char16_t* text, const char16_t* found, const char16_t* expression, const char16_t* reading, int rules) {
        const QList<Deinflection> results = deinflector.Deinflect(Q(found));
        const Deinflection* result = First(results, Q(reading), rules);
        REQUIRE(result != nullptr);
        QStringList out;
        for (const InflectionPart& part : deinflector.PartsOf(Q(text), Q(expression), Q(reading), result->reasons)) {
            out.append(part.text);
        }
        return out.join(u'|');
    };
    // In katakana, with the text's own characters in the pieces.
    REQUIRE(pieces(u"ヤンデル", u"やんでる", u"止む", u"やむ", WordClass::V5) == Q(u"ヤン|デル"));
    REQUIRE(pieces(u"タベタ", u"たべた", u"食べる", u"たべる", WordClass::V1) == Q(u"タベ|タ"));
    REQUIRE(pieces(u"さぼった", u"さぼった", u"サボる", u"さぼる", WordClass::V5) == Q(u"さぼっ|た"));
    // Drawn out: the pieces are of the plain spelling, which is shorter.
    REQUIRE(pieces(u"すっっごかった", u"すごかった", u"凄い", u"すごい", WordClass::ADJ_I) == Q(u"すごかっ|た"));
}

TEST_CASE("Deinflector: stays bounded on long input", "[reader][deinflector]") {
    const Deinflector deinflector;
    REQUIRE(deinflector.Deinflect(Q(u"させられなかったらしくてならなかった")).size() <= 400);
}

TEST_CASE("Deinflector: dictionary rules are parsed", "[reader][deinflector]") {
    REQUIRE(WordClass::Parse(QStringLiteral("v1")) == WordClass::V1);
    REQUIRE(WordClass::Parse(QStringLiteral("v5")) == WordClass::V5);
    REQUIRE(WordClass::Parse(QStringLiteral("v1 vs")) == (WordClass::V1 | WordClass::VS));
    REQUIRE(WordClass::Parse(QStringLiteral("adj-i")) == WordClass::ADJ_I);
    REQUIRE(WordClass::Parse(QString()) == 0);
    REQUIRE(WordClass::Parse(QStringLiteral("n")) == 0);
}

TEST_CASE("Word forms: what a word is looked for by in plain text", "[reader][deinflector]") {
    // The cases both apps' tests run: shared/testdata/word_forms.json.
    const QJsonArray cases = TestData("word_forms")[QStringLiteral("cases")].toArray();
    REQUIRE(!cases.isEmpty());
    for (const QJsonValue& each : cases) {
        const QString word = each[QStringLiteral("word")].toString();
        QStringList forms;
        for (const std::u16string& form :
             ReaderLookup::WordForms(word.toStdU16String(), each[QStringLiteral("reading")].toString().toStdU16String())) {
            forms.append(QString::fromStdU16String(form));
        }
        CAPTURE(word.toStdString());
        REQUIRE(forms == each[QStringLiteral("forms")].toVariant().toStringList());
    }
}

TEST_CASE("Function words: what a list of words to learn leaves out", "[reader][deinflector]") {
    // The cases both apps' tests run: shared/testdata/function_words.json.
    const QJsonObject cases = TestData("function_words");
    for (const bool function : {true, false}) {
        const QJsonArray words = cases[function ? QStringLiteral("function") : QStringLiteral("words")].toArray();
        REQUIRE(!words.isEmpty());
        for (const QJsonValue& each : words) {
            CAPTURE(each[0].toString().toStdString());
            REQUIRE(ReaderLookup::IsFunctionWord(each[0].toString().toStdU16String(),
                                                 each[1].toString().toStdU16String()) == function);
        }
    }
    const QJsonArray listed = cases[QStringLiteral("listed")].toArray();
    REQUIRE(!listed.isEmpty());
    for (const QJsonValue& each : listed) {
        CAPTURE(each[QStringLiteral("word")].toString().toStdString());
        const qint64 rank = each[QStringLiteral("rank")].toInteger();
        REQUIRE(ReaderLookup::IsWorthListing(each[QStringLiteral("word")].toString().toStdU16String(),
                                             each[QStringLiteral("reading")].toString().toStdU16String(),
                                             each[QStringLiteral("name")].toBool(),
                                             rank > 0 ? std::optional<std::int64_t>(rank) : std::nullopt,
                                             each[QStringLiteral("common")].toInteger()) ==
                each[QStringLiteral("listed")].toBool());
    }
}
