// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Writes what was read in one sitting as a picture scroll: one HTML file, read from right to left
// in vertical text, with a picture wherever the scene changed. The file has everything in itself
// (pictures, voices, the characters of its font) and is not allowed to load anything.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace PictureScroll {

/// A word that was looked up, at `first`..`last` of its line in UTF-16 units: its dictionary form
/// and reading.
struct Word {
    int first{};
    int last{};
    std::string expression;
    std::string reading;
};

struct Line {
    std::string source; ///< What the game knows the line by, where it does: the same line read again has the same
    std::string speaker;
    std::u16string text;
    bool choice{};
    std::vector<Word> words;
    std::string picture; ///< The new scene the line is the first of: a picture file's bytes, or empty
    std::string voice;   ///< Ogg, or empty
};

/// Each as "#rrggbb".
struct Colours {
    std::string paper, ink, dim, accent;
};

/// The two looks of a scroll: ink on paper, and light text on a dark ground.
[[nodiscard]] Colours PaperColours();
[[nodiscard]] Colours DarkColours();

struct Date {
    int year{}, month{}, day{};
};

/// The file grows to about this at most. Voices are left out first, from the oldest line on, then pictures.
constexpr std::size_t MostBytes = 80u << 20;

/// `lines` in the order they were read. A line that was read again is there once. `font`: a
/// TrueType file with Japanese for vertical text, of which only the characters used go in; without
/// one, or with one it cannot take apart, the reader's own Mincho is asked for.
[[nodiscard]] std::string Html(std::string_view title, const Date& date, const Colours& colours, std::vector<Line> lines,
                               std::string_view font = {}, std::size_t most_bytes = MostBytes);

/// "二〇二六年十二月二十九日"
[[nodiscard]] std::string InKanji(const Date& date);

/// A picture made small, to tell whether the scene is another one. `rgb`: Side × Side pixels of the
/// picture's upper two thirds, three bytes each; below them are most games' text boxes.
constexpr int Side = 16;
/// Whether two of them show different scenes: most of the picture has changed. A person who comes
/// or goes, or another expression, does not make a new scene; nor does a black picture with next to
/// nothing on it.
/// Without one `before`: whether `rgb` shows anything.
[[nodiscard]] bool OtherScene(std::string_view rgb, std::string_view before);

} // namespace PictureScroll
