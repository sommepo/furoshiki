// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "anki/decks.h"
#include "anki/field_style.h"
#include "anki/refusals.h"
#include "reader/lookup/dictionary_titles.h"
#include "testdata/test_data.h"

using Strings = std::vector<std::string>;

TEST_CASE("Decks: those a search in the usual one leaves out", "[anki]") {
    REQUIRE(Anki::OtherDecks("Mining", {}).empty());
    REQUIRE(Anki::OtherDecks("Mining", {"", "  ", "Mining", "mining", "Mining::PSP"}).empty());
    REQUIRE(Anki::OtherDecks("Mining", {"PSP", "Mining::PS2", "Mining 2", "PSP"}) == Strings{"PSP", "Mining 2"});
    // A deck inside another of them is searched with it, whichever comes first.
    REQUIRE(Anki::OtherDecks("Mining", {"Games::PSP", "PC", "games", "Games::PS2"}) == Strings{"PC", "games"});
}

TEST_CASE("Field styles: the text they are kept as", "[anki]") {
    REQUIRE(Anki::FieldStyle::Of("") == Anki::FieldStyle{});
    REQUIRE(Anki::HasMark("", true, "bold"));
    REQUIRE_FALSE(Anki::HasMark("", false, "bold"));
    REQUIRE_FALSE(Anki::HasMark("", false, ""));
    // The default is kept as nothing, and one mark turned over twice is the default again.
    for (const char* mark : {"bold", "italic", "underline", "yellow"}) {
        for (const bool word : {true, false}) {
            const std::string once = Anki::ToggleMark("", word, mark);
            INFO(once);
            REQUIRE_FALSE(once.empty());
            REQUIRE(Anki::HasMark(once, word, mark) != Anki::HasMark("", word, mark));
            REQUIRE(Anki::ToggleMark(once, word, mark).empty());
        }
    }
    REQUIRE(Anki::ToggleMark("", true, "bold") == "word=");
    REQUIRE(Anki::ToggleMark("word=bold,yellow field=italic", true, "blue") == "word=bold,blue field=italic");
    // What a later version wrote and this one does not know is left out.
    REQUIRE(Anki::FieldStyle::Of("word=bold,wavy,italic other=x field=red").Text() == "word=bold,italic");
    for (const std::string_view name : Anki::HighlightNames) {
        REQUIRE_FALSE(Anki::HighlightColour(name).empty());
    }
}

TEST_CASE("Field styles: which fields take one", "[anki]") {
    for (const char* bare : {"", "  ", "{audio}", "{word-audio} {screenshot}", "<br>"}) {
        REQUIRE_FALSE(Anki::TakesStyle(bare));
    }
    REQUIRE(Anki::TakesStyle("{sentence}"));
    REQUIRE(Anki::TakesStyle("{expression}{word-audio}"));
}

TEST_CASE("Field styles: the word and the field", "[anki]") {
    const std::string line = "\xE7\x8A\xAC<b>word</b> &lt;b&gt;";
    REQUIRE(Anki::StyleWord(line, "") == line);
    REQUIRE(Anki::StyleWord(line, "field=italic") == line);
    REQUIRE(Anki::StyleWord(line, "word=") == "\xE7\x8A\xACword &lt;b&gt;");
    REQUIRE(Anki::StyleWord(line, "word=bold,italic,underline") == "\xE7\x8A\xAC<b><i><u>word</u></i></b> &lt;b&gt;");
    REQUIRE(Anki::StyleWord(line, "word=pink") ==
            "\xE7\x8A\xAC<span style=\"background-color: rgba(255, 110, 170, 0.4)\">word</span> &lt;b&gt;");
    REQUIRE(Anki::StyleField(line, "field=italic") == "<i>" + line + "</i>");
    REQUIRE(Anki::StyleField(line, "word=italic") == line);
    // A field with nothing to read stays as it is: an empty one must stay empty.
    for (const char* bare : {"", " ", "<img src=\"a.webp\">", "[sound:a.ogg]", "<br>&nbsp;[sound:a.ogg] "}) {
        REQUIRE(Anki::StyleField(bare, "field=bold") == bare);
    }
    REQUIRE(Anki::StyleField("<ol><li>a</li></ol>", "field=blue,bold") ==
            "<div style=\"background-color: rgba(70, 160, 255, 0.4)\"><b><ol><li>a</li></ol></b></div>");
    REQUIRE(Anki::StyleField("a[sound:b.ogg]", "field=bold") == "<b>a[sound:b.ogg]</b>");
}

TEST_CASE("Dictionary markers: the dictionary meant", "[anki]") {
    for (const auto& c : CasesOf(SharedCases("dictionary_titles"), "named")) {
        INFO(c);
        const auto names = c.at(1).get<Strings>();
        const int at = ReaderLookup::NamedDictionary(c.at(0).get<std::string>(), names);
        REQUIRE((at < 0 ? std::string() : names.at(static_cast<std::size_t>(at))) == c.at(2).get<std::string>());
    }
}

TEST_CASE("Refusals: what Anki's text means", "[anki]") {
    const auto is = [](const char* said, Anki::Refusal kind, const std::string& name) {
        const Anki::Advice advice = Anki::RefusalAdvice(said, "Mining", "Vocab");
        return advice.kind == kind && advice.name == name;
    };
    REQUIRE(is("deck was not found: Games::PSP", Anki::Refusal::MissingDeck, "Games::PSP"));
    REQUIRE(is("deck was not found: ", Anki::Refusal::MissingDeck, "Mining"));
    REQUIRE(is("model was not found: Card: new", Anki::Refusal::MissingNoteType, "Card: new"));
    REQUIRE(is("cannot create note because it is empty", Anki::Refusal::EmptyFirstField, ""));
    REQUIRE(is("cannot create note because it is a duplicate", Anki::Refusal::Other, ""));
    REQUIRE(is("", Anki::Refusal::Other, ""));
}
