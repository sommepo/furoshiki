// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include "reader/lookup/tokenizer.h"

namespace ReaderLookup {

/// A word of a line, as the line's division gives it: where it is, both ends included, and its
/// headword in the dictionary (empty: none has it).
struct LinePlace {
    int first{};
    int last{};
    std::u16string expression;
};

/**
 * Which lines read before have a word, for the popup's list of them. The app reads its lines
 * newest first, a page at a time, and keeps those whose text has one of Stems. Each of them is
 * asked about here twice: Worth, which costs nothing, then Take with the line's words, which has
 * the line divided. So 人 is not found in 大人, and 食べた is found for 食べる.
 */
class EarlierLines {
public:
    /// The most lines shown, the longest the search goes on (ms) and how many lines a page has.
    static constexpr int Most = 5;
    static constexpr int TimeLimitMs = 2000;
    static constexpr int PageLines = 4000;

    /// `shown`: the line the popup stands over, which is not listed again.
    EarlierLines(std::u16string_view expression, std::u16string_view reading, std::u16string_view shown);

    /// Every line with the word has one of these in its text, however the word is inflected or
    /// written there. A line that has one may still have another word.
    [[nodiscard]] const std::vector<std::u16string>& Stems() const {
        return stems;
    }
    /// Whether the line is to be divided: it is not the shown one, nor one taken already in the
    /// same words (a scene read twice is listed once, where it was read last).
    [[nodiscard]] bool Worth(std::u16string_view text) const;
    /// Whether the word can be there by the tokenizer's words for the line, which cost a hundredth of
    /// dividing it: one of the stems is where a word begins. 人 of 大人 is not. True without tokens.
    [[nodiscard]] bool Begins(std::u16string_view text, const std::vector<Token>& tokens) const;
    /// Where the word is among the line's words, and the line counts as taken; else nothing.
    std::optional<LinePlace> Take(std::u16string_view text, const std::vector<LinePlace>& words);
    [[nodiscard]] bool Full() const {
        return taken >= Most;
    }

private:
    std::u16string expression;
    std::vector<std::u16string> stems;
    std::set<std::u16string> seen;
    int taken{};
};

/// A line as the list shows it: one row of text, cut at both ends to what is near the word.
struct LineExcerpt {
    std::u16string before, word, after;
};
/// `most`: how many characters are left of a line that is longer, an ellipsis where it was cut.
/// Line breaks go; a space stands for one only between letters that need it.
[[nodiscard]] LineExcerpt Excerpt(std::u16string_view text, int first, int last, std::size_t most = 72);

} // namespace ReaderLookup
