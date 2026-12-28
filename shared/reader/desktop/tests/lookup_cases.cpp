// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <optional>
#include <string>
#include <vector>
#include "reader/lookup/dictionary_titles.h"
#include "reader/lookup/frequency.h"
#include "reader/lookup/word_forms.h"
#include "testdata/test_data.h"

TEST_CASE("A frequency entry's reading, number and text", "[lookup]") {
    for (const auto& each : CasesOf(SharedCases("frequencies"), "cases")) {
        const std::string data = each.at(0).get<std::string>();
        INFO(data);
        const auto entry = ReaderLookup::ReadFrequency(data);
        const auto& expected = each.at(1);
        REQUIRE(entry.has_value() == !expected.is_null());
        if (entry) {
            CHECK(entry->reading == expected.at(0).get<std::string>());
            CHECK(entry->number == (expected.at(1).is_null() ? std::nullopt : std::optional(expected.at(1).get<double>())));
            CHECK(entry->display == expected.at(2).get<std::string>());
        }
    }
}

TEST_CASE("The spellings in a forms entry have no signs", "[lookup]") {
    for (const auto& each : CasesOf(SharedCases("spellings"), "cases")) {
        const std::string definition = each.at(0).get<std::string>();
        INFO(definition);
        CHECK(ReaderLookup::ListedSpellings(definition) == each.at(1).get<std::vector<std::string>>());
    }
}

TEST_CASE("A dictionary's kind and category by its title", "[lookup]") {
    for (const auto& each : CasesOf(SharedCases("dictionary_titles"), "titles")) {
        const std::string title = each.at(0).get<std::string>();
        INFO(title);
        CHECK(ReaderLookup::KindOfTitle(title) == each.at(1).get<std::string>());
        CHECK(ReaderLookup::CategoryOfTitle(title) == each.at(2).get<std::string>());
    }
}
