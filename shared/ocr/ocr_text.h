// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// From what meikiocr saw to the lines that are read, on the desktop and Android:
// furigana dropped, lines without Japanese dropped, the game's mark after its text
// taken off, upright columns from the right and rows from the top. Plain C++.

#include <array>
#include <string>
#include <vector>

#include "ocr_engine.h"

namespace Ocr {

/// A line to read: its text, and each code point's place, {x, y, width, height} 0-1 of the
/// picture that was read.
struct TextLine {
    std::u32string text;
    std::vector<std::array<float, 4>> boxes;
    bool upright{};
};

struct Text {
    std::vector<TextLine> lines;
    [[nodiscard]] std::u32string Joined() const;
    [[nodiscard]] std::vector<std::array<float, 4>> Boxes() const;
    /// Takes the speaker's name off the text and returns it; empty where the first row is none. A name
    /// is a short row without punctuation above a longer text, and set apart from it: it begins
    /// at another place, or its characters have another size.
    std::u32string TakeName();
};

[[nodiscard]] bool IsJapanese(char32_t c);
[[nodiscard]] bool HasJapanese(const std::u32string& text);
/// `lines` as the engine read them in a picture of width by height pixels, made the lines to read.
[[nodiscard]] Text Clean(const std::vector<Line>& lines, int width, int height);
/// Whether the last of `glyphs` stands after a sentence's end and is not text (a game's animated
/// mark read as a digit, a letter, ・ or ー, or a stop again).
[[nodiscard]] bool StrayAfterEnd(const std::u32string& glyphs);
/// How many of the last row's glyphs stand after its last sentence's end and are not text.
[[nodiscard]] int AfterLastEnd(const std::u32string& glyphs);
/// Whether `a` and `b` are one text read twice: the same, or (8 characters and more) apart by one
/// character in twenty at most.
[[nodiscard]] bool SameText(const std::u32string& a, const std::u32string& b);
/// The same where the picture says that the line still stands (Watch::StillThere), so that only a
/// pointer or a moving background can have changed what was read: one character in five at most.
[[nodiscard]] bool SameStanding(const std::u32string& a, const std::u32string& b);
/// Whether `whole` is the line `part` written further. The last two characters of `part` may
/// have been half drawn when it was read, and others a little misread.
[[nodiscard]] bool WrittenOn(const std::u32string& part, const std::u32string& whole);
/// A stable name for a text: "ocr:" and its 64-bit FNV-1a of the UTF-8, in hex.
[[nodiscard]] std::string SourceId(const std::string& utf8);

} // namespace Ocr
