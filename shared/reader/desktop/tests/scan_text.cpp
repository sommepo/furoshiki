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

TEST_CASE("ScanText: a lookup reads across the line's breaks", "[reader][scan]") {
    // A word the game wraps onto the next row (住宅 in 住\n宅) is looked up whole and stands for
    // three characters of the line, the break with it.
    const ScanText::Replaced wrapped = ScanText::ForLookup(QStringLiteral("住\n宅が増えてくる。"), {});
    REQUIRE(wrapped.text == QStringLiteral("住宅が増えてくる。"));
    REQUIRE(wrapped.SourceLength(1) == 1);
    REQUIRE(wrapped.SourceLength(2) == 3);
    REQUIRE(ScanText::ForLookup(QStringLiteral("あ\r\nい"), {}).text == QStringLiteral("あい"));
    // The setting's rules come after.
    const ScanText::Replaced ruled = ScanText::ForLookup(QStringLiteral("ああり\nがとう"), ScanText::Parse(QStringLiteral("(.)\\1+ => $1")));
    REQUIRE(ruled.text == QStringLiteral("ありがとう"));
    REQUIRE(ruled.SourceLength(5) == 7);
}

TEST_CASE("ScanText: a lookup in a choice stops at the end of its answer", "[reader][scan]") {
    TextLine line;
    line.text = QStringLiteral("はい\nいいえ\r\nもう一度");
    for (const QString& channel : {ChannelChoice(), ChannelMenu()}) {
        line.channel = channel;
        REQUIRE(ScanText::ForLookup(line, 0, {}).text == QStringLiteral("はい"));
        REQUIRE(ScanText::ForLookup(line, 1, {}).text == QStringLiteral("い"));
        REQUIRE(ScanText::ForLookup(line, 3, {}).text == QStringLiteral("いいえ"));
        REQUIRE(ScanText::ForLookup(line, 8, {}).text == QStringLiteral("もう一度"));
        // On the break itself there is nothing to look up.
        REQUIRE(ScanText::ForLookup(line, 2, {}).text.isEmpty());
        // A limit of the caller's shortens it further and never takes it past the answer.
        REQUIRE(ScanText::ForLookup(line, 3, {}, 2).text == QStringLiteral("いい"));
        REQUIRE(ScanText::ForLookup(line, 0, {}, 16).text == QStringLiteral("はい"));
    }
}

TEST_CASE("ScanText: a lookup in dialogue goes on over a wrap", "[reader][scan]") {
    TextLine line;
    line.channel = ChannelDialogue();
    line.text = QStringLiteral("なり……住\n宅が");
    const int at = static_cast<int>(line.text.indexOf(u'住'));
    const ScanText::Replaced wrapped = ScanText::ForLookup(line, at, {});
    REQUIRE(wrapped.text == QStringLiteral("住宅が"));
    REQUIRE(wrapped.SourceLength(2) == 3);
    // The limit counts the line's characters, the break with them.
    REQUIRE(ScanText::ForLookup(line, at, {}, 3).text == QStringLiteral("住宅"));
}
