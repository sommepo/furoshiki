// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>
#include "reader/desktop/scan_text.h"

using namespace ReaderApp;

TEST_CASE("ScanText: rules change what is looked up and say how much of the line it stands for", "[reader][scan]") {
    const QList<ScanText::Rule> none = ScanText::Parse(QStringLiteral("# nothing\n\nno arrow here\n( => x"));
    REQUIRE(none.isEmpty());
    const ScanText::Replaced same = ScanText::Apply(QStringLiteral("食べる"), none);
    REQUIRE(same.text == QStringLiteral("食べる"));
    REQUIRE(same.SourceLength(3) == 3);

    // A space or a line break inside a word, furigana written into the line, a letter said twice.
    const QList<ScanText::Rule> rules = ScanText::Parse(QStringLiteral(
        "[\\s　]+ =>\n｜?([一-龠々]+)《[^》]*》 => $1\n(.)\\1+ => $1"));
    REQUIRE(rules.size() == 3);
    const ScanText::Replaced spaced = ScanText::Apply(QStringLiteral("食べ　ら\nれる。"), rules);
    REQUIRE(spaced.text == QStringLiteral("食べられる。"));
    // 食べられる is five characters of the changed text and seven of the line.
    REQUIRE(spaced.SourceLength(5) == 7);
    REQUIRE(spaced.SourceLength(2) == 2);
    REQUIRE(spaced.SourceLength(3) == 4);

    const ScanText::Replaced ruby = ScanText::Apply(QStringLiteral("｜風呂敷《ふろしき》を広げる"), rules);
    REQUIRE(ruby.text == QStringLiteral("風呂敷を広げる"));
    // The word stands for itself with its furigana: the particle after it begins at 10.
    REQUIRE(ruby.SourceLength(3) == 10);
    REQUIRE(ruby.SourceLength(7) == 14);

    const ScanText::Replaced twice = ScanText::Apply(QStringLiteral("ああありがとう"), rules);
    REQUIRE(twice.text == QStringLiteral("ありがとう"));
    REQUIRE(twice.SourceLength(5) == 7);

    const QList<ScanText::Rule> money = ScanText::Parse(QStringLiteral("円 => $$$0"));
    REQUIRE(ScanText::Apply(QStringLiteral("百円"), money).text == QStringLiteral("百$円"));
}
