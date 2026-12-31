// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "backlog/new_words.h"

#include <catch2/catch_test_macros.hpp>

using NewWords::Cursor;
using NewWords::Line;
using NewWords::Place;

namespace {

/// Three lines: two new words, one, and two of which the first is a word of the first line too.
std::vector<Line> Lines() {
    return {{10, {{2, 3, "a"}, {8, 9, "b"}}}, {14, {{0, 1, "c"}}}, {20, {{4, 5, "a"}, {11, 12, "d"}}}};
}

} // namespace

TEST_CASE("NewWords: the next and previous word across lines", "[backlog]") {
    const std::vector<Line> lines = Lines();
    CHECK(NewWords::Step(lines, {10, Cursor::Before}, 1) == Place{0, 0});
    CHECK(NewWords::Step(lines, {10, 2}, 1) == Place{0, 1});
    CHECK(NewWords::Step(lines, {10, 8}, 1) == Place{1, 0});
    CHECK(NewWords::Step(lines, {14, 0}, 1) == Place{2, 0});
    CHECK(NewWords::Step(lines, {20, 4}, -1) == Place{1, 0});
    CHECK(NewWords::Step(lines, {14, 0}, -1) == Place{0, 1});
    // No word in hand: back begins with the last of the line, forward with its first.
    CHECK(NewWords::Step(lines, {20, Cursor::After}, -1) == Place{2, 1});
    CHECK(NewWords::Step(lines, {20, Cursor::Before}, 1) == Place{2, 0});
    // From a line that is not in the list, and from between two words.
    CHECK(NewWords::Step(lines, {12, 5}, 1) == Place{1, 0});
    CHECK(NewWords::Step(lines, {12, 5}, -1) == Place{0, 1});
    CHECK(NewWords::Step(lines, {10, 5}, 1) == Place{0, 1});
    // It stops at both ends.
    CHECK_FALSE(NewWords::Step(lines, {20, 11}, 1));
    CHECK_FALSE(NewWords::Step(lines, {10, 2}, -1));
    CHECK_FALSE(NewWords::Step({}, {10, 2}, 1));
    CHECK_FALSE(NewWords::Step(lines, {14, 0}, 0));
}

TEST_CASE("NewWords: the word at a character", "[backlog]") {
    const std::vector<Line> lines = Lines();
    CHECK(NewWords::At(lines, {10, 3}) == Place{0, 0});
    CHECK_FALSE(NewWords::At(lines, {10, 4}));
    CHECK_FALSE(NewWords::At(lines, {12, 3}));
}

TEST_CASE("NewWords: a word that was dealt with leaves every line", "[backlog]") {
    std::vector<Line> lines = Lines();
    // The second line had no other new word and goes; the cursor is on what came after it.
    CHECK(NewWords::Remove(lines, "c", {14, 0}) == Place{1, 0});
    REQUIRE(lines.size() == 2);
    CHECK(lines[1].id == 20);
    // The word stood in both lines that are left.
    CHECK(NewWords::Remove(lines, "a", {20, 4}) == Place{1, 0});
    CHECK(lines[0].words.size() == 1);
    CHECK(lines[1].words.size() == 1);
    // The last of the list: back to the one before it.
    CHECK(NewWords::Remove(lines, "d", {20, 11}) == Place{0, 0});
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].words[0].key == "b");
    // A word that is not there changes nothing.
    CHECK(NewWords::Remove(lines, "z", {10, Cursor::Before}) == Place{0, 0});
    CHECK_FALSE(NewWords::Remove(lines, "b", {10, 8}));
    CHECK(lines.empty());
}

TEST_CASE("NewWords: pictures of lines with a new word stay longest", "[backlog]") {
    using Has = std::vector<std::optional<bool>>;
    const auto drop = [](const Has& has, std::size_t any, std::size_t most) { return NewWords::PicturesToDrop(has, any, most); };
    // Within the usual number all stay.
    CHECK(drop({false, false, true}, 3, 10).empty());
    // Older than that: those without a new word go; one not judged yet stays.
    CHECK(drop({false, true, std::nullopt, false, false, false}, 2, 10) == std::vector<std::size_t>{0, 3});
    // No more than `most` together, the oldest first.
    CHECK(drop({true, false, true, true, true, false}, 2, 4) == std::vector<std::size_t>{0, 1});
    CHECK(drop({true, true, true, true, false, false}, 2, 4) == std::vector<std::size_t>{0, 1});
    // A usual number at or above `most` is kept to as it is.
    CHECK(drop({true, true, true}, 2, 2) == std::vector<std::size_t>{0});
    CHECK(drop({true, false}, 0, 0) == std::vector<std::size_t>{0, 1});
}
