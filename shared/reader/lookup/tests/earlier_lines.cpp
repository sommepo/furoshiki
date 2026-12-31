// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Which lines read before have a word, and how each is cut for the popup.

#include <catch2/catch_test_macros.hpp>
#include "reader/lookup/earlier_lines.h"

using namespace ReaderLookup;

namespace {
using Forms = std::vector<std::u16string>;

std::u16string Joined(const LineExcerpt& cut) {
    return cut.before + u"[" + cut.word + u"]" + cut.after;
}
} // namespace

TEST_CASE("EarlierLines: what a line's text must have", "[earlier]") {
    // The stem finds every form, so the longer forms are not asked for.
    CHECK(EarlierLines(u"食べる", u"たべる", u"").Stems() == Forms{u"食", u"たべ"});
    CHECK(EarlierLines(u"事件", u"じけん", u"").Stems() == Forms{u"事件", u"じけん"});
    CHECK(EarlierLines(u"きれい", u"きれい", u"").Stems() == Forms{u"きれ"});
    CHECK(EarlierLines(u"", u"", u"").Stems().empty());
    CHECK_FALSE(EarlierLines(u"", u"", u"").Worth(u"何か"));
}

TEST_CASE("EarlierLines: the word itself, not one that has its characters", "[earlier]") {
    EarlierLines lines(u"人", u"ひと", u"あの人は誰？");
    // The line the popup is over, wrapped otherwise, is not listed.
    CHECK_FALSE(lines.Worth(u"あの人は\n誰？"));
    CHECK(lines.Worth(u"大人になる"));
    CHECK_FALSE(lines.Take(u"大人になる", {{0, 1, u"大人"}, {2, 2, u"に"}, {3, 4, u"なる"}}).has_value());
    const auto place = lines.Take(u"知らない人だ", {{0, 3, u"知る"}, {4, 4, u"人"}, {5, 5, u"だ"}});
    REQUIRE(place.has_value());
    CHECK(place->first == 4);
    CHECK(place->last == 4);
    // The same words again are the same line. One that has not the word may be asked about again.
    CHECK_FALSE(lines.Worth(u"知らない\n人だ"));
    CHECK(lines.Worth(u"大人になる"));
}

TEST_CASE("EarlierLines: by the tokenizer's words, whether the word can be there", "[earlier]") {
    const Tokenizer* tokenizer = Tokenizer::BuiltIn();
    REQUIRE(tokenizer != nullptr);
    const auto begins = [&](const EarlierLines& lines, const char16_t* text) { return lines.Begins(text, tokenizer->Read(text)); };
    const EarlierLines person(u"人", u"ひと", u"");
    CHECK(begins(person, u"知らない人だ"));
    CHECK_FALSE(begins(person, u"大人になる"));
    CHECK(begins(person, u"大人が人を呼ぶ"));
    CHECK(person.Begins(u"大人になる", {}));
    CHECK(begins(EarlierLines(u"食べる", u"たべる", u""), u"もう食べ\nたの？"));
    CHECK(begins(EarlierLines(u"先生", u"せんせい", u""), u"校長先生だ"));
}

TEST_CASE("EarlierLines: no more than the popup lists", "[earlier]") {
    EarlierLines lines(u"事件", u"じけん", u"");
    for (int i = 0; i < EarlierLines::Most; ++i) {
        CHECK_FALSE(lines.Full());
        const std::u16string text = u"事件" + std::u16string(static_cast<std::size_t>(i + 1), u'。');
        CHECK(lines.Take(text, {{0, 1, u"事件"}}).has_value());
    }
    CHECK(lines.Full());
    CHECK_FALSE(lines.Worth(u"また事件だ"));
    CHECK_FALSE(lines.Take(u"また事件だ", {{2, 3, u"事件"}}).has_value());
}

TEST_CASE("EarlierLines: a line in one row, cut to what is near the word", "[earlier]") {
    CHECK(Joined(Excerpt(u"その事件を\nきっかけに", 2, 3)) == u"その[事件]をきっかけに");
    // A word over a line's end is whole; a space stays between Latin words only.
    CHECK(Joined(Excerpt(u"住\n宅だ", 0, 2)) == u"[住宅]だ");
    CHECK(Joined(Excerpt(u"Good\nbye 人", 9, 9)) == u"Good bye [人]");
    CHECK(Joined(Excerpt(u"ああいいううええおお", 4, 5, 6)) == u"…いい[うう]ええ…");
    // What one side does not need, the other has.
    CHECK(Joined(Excerpt(u"人ああいいううええ", 0, 0, 5)) == u"[人]ああいい…");
    CHECK(Joined(Excerpt(u"ああいいううええ人", 8, 8, 5)) == u"…ううええ[人]");
    // Begins at a sentence where one begins near the cut.
    CHECK(Joined(Excerpt(u"長い話だった。そう、人は言う。まだ続く話だ", 10, 10, 13)) == u"…そう、[人]は言う。まだ…");
    // A pair of units is not cut in two.
    CHECK(Joined(Excerpt(u"𠮷𠮷𠮷人𠮷𠮷𠮷", 6, 6, 4)) == u"…[人]𠮷…");
    // Places that are not in the text do no harm.
    CHECK(Joined(Excerpt(u"人", 4, 9)) == u"人[]");
}
