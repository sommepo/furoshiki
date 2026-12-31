// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The backlog's list of lines that have a word new to the player: which word the cursor goes to,
// what is left once a word was dealt with, and which lines' pictures are kept for cards made later.
// The app says which words are new; nothing here looks a word up.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace NewWords {

/// A new word of a line.
struct Word {
    int first{}; ///< Its first and last character in the line (UTF-16 units)
    int last{};
    std::string key; ///< The same text for the same word in every line
};

/// A line with its new words, in the order they stand in it.
struct Line {
    std::int64_t id{}; ///< Later lines have greater ones
    std::vector<Word> words;
};

/// Where a word is in a list of lines.
struct Place {
    std::size_t line{};
    std::size_t word{};
    bool operator==(const Place&) const = default;
};

/// The cursor: a character of a line. The line need not be in the list any more.
struct Cursor {
    std::int64_t line{};
    int at{};
    /// Before the first word of `line`, and after its last one.
    static constexpr int Before = -1, After = 0x7fffffff;
};

/**
 * The next (`by` 1) or previous (-1) new word from the cursor, across lines (oldest first). A word
 * that begins at the cursor is the one in hand and is passed over. Nothing at either end: the
 * cursor does not go round.
 */
[[nodiscard]] std::optional<Place> Step(const std::vector<Line>& lines, Cursor from, int by);

/// The new word that has the character `at` of line `line`.
[[nodiscard]] std::optional<Place> At(const std::vector<Line>& lines, Cursor at);

/**
 * Takes the word `key` out of every line, as after a card or once it is ignored, and each line
 * that has no new word left out of the list. Returns where the cursor goes on to: the next new
 * word after `from`, else the last one before it; nothing when none is left.
 */
std::optional<Place> Remove(std::vector<Line>& lines, const std::string& key, Cursor from);

/**
 * Which pictures of lines go, by their index. `has_new_word` says for each picture, oldest first,
 * whether its line has a new word; nothing where that is not known yet, and such a picture stays.
 * The newest `any` keep theirs whatever is in them. Older ones stay for their new word, until there
 * are `most` pictures together; then the oldest go first.
 */
[[nodiscard]] std::vector<std::size_t> PicturesToDrop(const std::vector<std::optional<bool>>& has_new_word,
                                                      std::size_t any, std::size_t most);

} // namespace NewWords
