// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "anki/decks.h"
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
