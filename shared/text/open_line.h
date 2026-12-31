// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// "Open up the line": where the letters of a line of a game go when it is opened, so that a
// reading fits above and a short meaning below each word that is new to the player. Plain
// geometry in any unit (pixels of a window, as a rule): nothing here knows of a picture, a font
// or a dictionary. The caller measures its own type, in ems, and draws what comes back.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace OpenLine {

struct Box {
    float x{};
    float y{};
    float width{};
    float height{};
    [[nodiscard]] float Right() const { return x + width; }
    [[nodiscard]] float Bottom() const { return y + height; }
    [[nodiscard]] float CentreX() const { return x + width / 2; }
    [[nodiscard]] float CentreY() const { return y + height / 2; }
    bool operator==(const Box&) const = default;
};

/// One letter of the line, in reading order: its character and the cell the game drew it in.
struct Letter {
    char32_t code{};
    /// The game's row (its column, in vertical text), counted from 0.
    int row{};
    Box at;
};

/// A reading that stands above some of a word's letters.
struct Reading {
    int first{}; ///< The first letter it stands above (an index into Line::letters)
    int last{};  ///< The last one
    float ems{}; ///< How wide it is in type of size 1. In vertical text: how tall, set downwards
};

/// A word of the line. Every word is given, also the known ones: rows are divided between words.
struct Word {
    int first{};
    int last{};
    std::vector<Reading> readings;
    float meaning_ems{}; ///< How wide its meaning is in type of size 1; 0 for none
};

struct Line {
    std::vector<Letter> letters;
    std::vector<Word> words;
    /// The room for text inside the game's text box, and the most that it may grow to.
    Box inside;
    Box limits;
    /// The letter the player is at, for a page with room to open one sentence only; -1: the last.
    int at{-1};
    /// The text runs in columns, from right to left. Words get their readings only.
    bool vertical{};
    /// Each row stands for itself, as the answers of a choice do: what has no room in it goes on in
    /// a row of its own, never in front of the next one.
    bool separate{};
    /// Readings and meanings are never set smaller than this.
    float least_type{11};
};

/// A reading or a meaning, set.
struct Set {
    int word{};    ///< An index into Line::words
    int reading{}; ///< An index into Word::readings; -1 for the meaning
    Box at;        ///< Its line of type: as wide as the text, as high as its size
    float size{};
};

struct Opened {
    /// Where each letter goes. The same size as Line::letters.
    std::vector<Box> letters;
    /// The row each letter is in now.
    std::vector<int> rows;
    std::vector<Set> readings;
    std::vector<Set> meanings;
    /// The room for text when open: Line::inside, or more where that was too small.
    Box inside;
    /// How large the letters are, 1 as the game drew them.
    float scale{1};
    /// Some of the words had no room: only the sentence the player is at was opened, or part of it.
    bool in_part{};
    /// Nothing to show: no word needs help, or there is no room for any.
    [[nodiscard]] bool Empty() const { return readings.empty() && meanings.empty(); }
};

[[nodiscard]] Opened Open(const Line& line);

/// The letters of the sentence that letter `at` is in, first and last. Sentences end with 。！？ and
/// the closing marks after them.
struct Stretch {
    int first{};
    int last{};
};
[[nodiscard]] Stretch SentenceAt(const std::vector<Letter>& letters, int at);

/// What is known of a word, for NeedsHelp.
struct Facts {
    bool found{};      ///< The dictionaries have it
    bool function{};   ///< A particle, an ending and the like
    bool ignored{};    ///< The player took it off the list of words to learn
    bool kanji{};      ///< It is written with a kanji
    bool one_kana{};   ///< It is a single kana, for which the dictionaries have words that are not meant
    bool anki{};       ///< The player's deck is known, so that `is_new` says whether they know it
    bool is_new{};     ///< Lookup mode counts it as a new word
    std::optional<std::int64_t> rank; ///< Its place in the frequency lists, 1 the most common
};

/**
 * Whether a word gets a reading and a meaning. With Anki: a new word. Without it: a word less
 * common than `limit` (0: every word), or one that no list ranks and that has a kanji. Where no
 * word of the line has a rank (`ranked` false: no frequency list is installed), a word with a kanji.
 */
[[nodiscard]] bool NeedsHelp(const Facts& word, std::int64_t limit, bool ranked);

/**
 * Two or three words out of a definition as the dictionary gives it, its glosses separated by
 * semicolons: "event; affair; incident" gives "event, affair", "to be surprised (by)" gives "be
 * surprised". A definition in Japanese is cut at its first full stop or comma. UTF-8.
 */
[[nodiscard]] std::string ShortMeaning(std::string_view definition);

/// How far a move has come at `progress` of its time, both from 0 to 1, eased at both ends.
[[nodiscard]] float Eased(float progress);

} // namespace OpenLine
