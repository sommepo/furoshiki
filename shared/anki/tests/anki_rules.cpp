// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "anki/decks.h"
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
