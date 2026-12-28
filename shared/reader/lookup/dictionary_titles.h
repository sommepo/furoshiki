// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What a dictionary's title says: which installed dictionary a card marker means
// ({single-glossary-NAME}), and what kind of dictionary it is. Cases for both apps'
// tests: testdata/dictionary_titles.json.

#include <string>
#include <string_view>
#include <vector>

namespace ReaderLookup {

/// A dictionary's name in a marker without the date at its end, if it has one
/// ("jitendexorg-2026-11-23" gives "jitendexorg").
[[nodiscard]] std::string WithoutDate(std::string_view name);

/**
 * The position in `names` of the dictionary that `wanted` means, or -1. Both are in the form that
 * markers have. The same name comes first. Many dictionaries have the date of their release in
 * their title, which changes with each update: without the same name, it is the dictionary of the
 * same name but for that date, the latest where there are several.
 */
[[nodiscard]] int NamedDictionary(std::string_view wanted, const std::vector<std::string>& names);

/**
 * The kind of dictionary a title is for: "grammar", "name", "kanji", or empty for words. Yomitan's
 * format has no field for it.
 */
[[nodiscard]] std::string KindOfTitle(std::string_view title);

/**
 * Whether a title is of a "bilingual" or a "monolingual" dictionary, for the card markers of those
 * names; empty where it does not say, and for a grammar, names or kanji dictionary.
 */
[[nodiscard]] std::string CategoryOfTitle(std::string_view title);

} // namespace ReaderLookup
