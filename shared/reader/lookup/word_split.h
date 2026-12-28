// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// How Lookup mode divides a line into words. Taking the longest dictionary match at each place goes
// wrong where a line has much hiragana: in ことはなかなかに難しい the rare word 異花 (ことはな) takes the
// first kana of なかなか. Here every way to divide the line is compared, and the most likely one is
// taken: each word has a cost, lower for a common word, and the division with the lowest sum wins.

#include <cstdint>
#include <string_view>
#include <vector>
#include "reader/lookup/tokenizer.h"

namespace ReaderLookup {

/// A word that the dictionaries have at a place in the line.
struct SplitMatch {
    /// Where it begins and how much of the line it covers, in UTF-16 units.
    int offset{};
    int length{};
    /// Its headword.
    std::u16string_view expression;
    std::u16string_view reading;
    /// Its place in the frequency dictionaries, 1 the most common; 0: they do not have it.
    std::int64_t rank{};
    /// The same for the word written in kana (the figures that a list marks with ㋕); 0: none.
    std::int64_t kana_rank{};
    /// How many inflections were undone to find it.
    int inflections{};
    /// A dictionary gives it a score above 0, which most do for common words.
    bool scored{};
    /// It is in a dictionary for the running game only (a names dictionary).
    bool scoped{};
};

/// A stretch of the line, by its first and last UTF-16 unit.
struct SplitSpan {
    int first{};
    int last{};
    bool operator==(const SplitSpan&) const = default;
};

/// The mark that a frequency list puts after a figure for a word written in kana.
inline constexpr char16_t KanaRankMark = u'\u32D5'; // ㋕

/**
 * Where to cut the text for a second lookup at `offset`, or 0 for none. A lookup gives each headword only
 * with the longest form that it has there: 受けられるな for 受ける in 受けられるなど. When an inflected match of
 * `length` ends inside a token, the words that end with the token before it are looked for as well.
 */
[[nodiscard]] int ShorterEnd(const std::vector<Token>& tokens, int offset, int length);

/// Where the word begins that the pointer is on: for kana inside a token, the token's first unit
/// (だ of ください gives く). A kanji is looked up from itself, since it is often a word of its own.
[[nodiscard]] int WordStart(const std::vector<Token>& tokens, std::u16string_view text, int offset);

/// A place in the line to look up, and how much of the line from there on; 0: as far as a lookup goes.
struct SplitPlace {
    int offset{};
    int length{};
    bool operator==(const SplitPlace&) const = default;
};

/**
 * Where words may begin in a text of `size` units, from `from` on: the first units of the tokens, and every
 * unit of what the tokenizer only guesses at. Without tokens, every unit. Fewer than two in three units of a
 * line are looked up this way, and it is divided the same.
 */
[[nodiscard]] std::vector<int> PlacesToLookUp(const std::vector<Token>& tokens, int size, int from);

/// What is left to look up after those places gave `matches`: the shorter ends (ShorterEnd), and the
/// insides of the tokens that no match covers.
[[nodiscard]] std::vector<SplitPlace> PlacesLeft(const std::vector<Token>& tokens, const std::vector<SplitMatch>& matches, int from);

/**
 * The matches as a popup lists them, as indexes into `matches`, which are in a lookup's order. Place by
 * place: first the names of the running game and the entries that are the words the tokenizer sees, then
 * the others, those that end inside a token last. Of each kind the longest first, else as they were.
 */
[[nodiscard]] std::vector<int> OrderMatches(std::u16string_view text, const std::vector<SplitMatch>& matches,
                                            const std::vector<Token>& tokens);

/**
 * The words of `text` from `from` on, in order. `matches` are all the words found at every place,
 * in any order. `readable(offset)` says whether the character there is something to read; a space, a
 * line break, punctuation or a symbol belongs to no word unless a match covers it. A readable
 * character that is in no match is a word of its own.
 *
 * `tokens` is the same text as Tokenizer::Read divides it; empty without a tokenizer. The dictionaries
 * still say what the words are. The tokens make it dearer to divide inside one of them, and cheaper to
 * take an entry that is the word they see: 居る rather than 板 for いた after 住んで.
 */
[[nodiscard]] std::vector<SplitSpan> SplitWords(std::u16string_view text, const std::vector<SplitMatch>& matches,
                                                const std::vector<bool>& readable, int from = 0,
                                                const std::vector<Token>& tokens = {});

/**
 * Where the match from `first` to `last` begins when its start is moved by hand: a character back
 * (`by` -1), over a line break but not over punctuation or a space, and no longer than `longest`
 * units; or without its first character (1), at the next one that can be read. `first` when it
 * cannot go that way. `readable` as in SplitWords, for the whole text.
 */
[[nodiscard]] int MovedStart(std::u16string_view text, const std::vector<bool>& readable, int first, int last, int by, int longest);

} // namespace ReaderLookup
