// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// From what meikiocr saw to the lines that are read, as Furoshiki for Android does it
// (OcrText.kt): furigana dropped, lines without Japanese dropped, the game's mark after its text
// taken off, upright columns from the right and rows from the top. Plain C++.

#include <array>
#include <string>
#include <vector>

#include "meiki_ocr.h"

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
/// A stable name for a text: "ocr:" and its 64-bit FNV-1a of the UTF-8, in hex.
[[nodiscard]] std::string SourceId(const std::string& utf8);

} // namespace Ocr
