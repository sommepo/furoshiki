// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A card's fields from templates such as "{expression}" or "{sentence}<br>{url}", without Qt. The
// browser add-on makes its cards with this. The desktop's CardBuilder (reader/desktop) gives the
// same fields, which reader/desktop/tests/card_fields.cpp checks.

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "reader/lookup/dictionary.h"

namespace Anki {

struct Frequency {
    std::string dictionary;
    std::string display;
    /// The word's rank, where the list ranks words.
    std::optional<double> rank;
};

struct Pitch {
    std::string reading;
    std::vector<int> positions;
};

struct Word {
    std::string expression, reading, matched;
    std::vector<std::string> reasons;
    std::vector<ReaderLookup::TermEntry> entries;
    std::vector<Frequency> frequencies;
    std::vector<Pitch> pitches;
    /// How many of `entries`, from the first, were chosen for the card (Pick); 0: none.
    int picked{};
};

struct Card {
    std::string line;
    /// Readings over the line: first character, how many characters, reading.
    struct Ruby {
        int start{}, length{};
        std::string reading;
    };
    std::vector<Ruby> ruby;
    /// The word's first and last UTF-16 unit in the line, or -1.
    int first{-1}, last{-1};
    /// The title and address of what is read, for {source} and {url}.
    std::string title, url;
    std::string console, speaker, translation;
    /// The lines before this one, oldest first.
    std::vector<std::string> before;
    /// Names of files in Anki's media.
    std::string picture, audio, word_audio;
    std::optional<Word> word;
    /// What was set for a dictionary by its title: its kind ("word", "grammar", "kanji", "name")
    /// and its category ("monolingual", "bilingual", "exclude", "none"). By the title otherwise.
    std::map<std::string, std::string> kinds, categories;
    /// The titles of the dictionaries in use, for {single-glossary-NAME}; empty: the word's own.
    std::vector<std::string> dictionaries;
};

using Fields = std::vector<std::pair<std::string, std::string>>;

/// `templates` (field name, template) with the markers filled in. An unknown marker is left as it is.
[[nodiscard]] Fields BuildFields(const Fields& templates, const Card& card);
/// The entries numbered in `chosen` first, so that the markers of one definition give those.
void Pick(Word& word, const std::vector<int>& chosen);
/// The names of the markers in `text`.
[[nodiscard]] std::vector<std::string> MarkersIn(std::string_view text);

/// Templates for a note type with `fields`: a known mining note type's own, else by the fields'
/// names. A field that says nothing gets an empty one.
[[nodiscard]] Fields SuggestFields(const std::vector<std::string>& fields);
/// The name of the known mining note type that has `fields`, or "".
[[nodiscard]] std::string KnownNoteType(const std::vector<std::string>& fields);
/// The marker of one dictionary's definitions, without its braces: "single-glossary-jmdict-english".
[[nodiscard]] std::string DictionaryMarker(std::string_view title);
/// A deck to begin with: one named for mining, else the first that is not Anki's default.
[[nodiscard]] std::string ChooseDeck(const std::vector<std::string>& decks);
/// The note type most used in the deck, else the first with a field for the word.
struct NoteType {
    std::string name;
    std::size_t notes{};
    std::vector<std::string> fields;
};
[[nodiscard]] std::string ChooseNoteType(const std::vector<NoteType>& types);

/// A combined rank of all lists that rank the word (their harmonic mean).
[[nodiscard]] std::optional<long long> HarmonicRank(const std::vector<Frequency>& frequencies);

} // namespace Anki
