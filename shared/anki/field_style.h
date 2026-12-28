// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <string>
#include <string_view>

namespace Anki {

/// Bold, italic, underline and highlight, as set for a whole field or for the looked-up word in it.
struct TextMarks {
    bool bold{};
    bool italic{};
    bool underline{};
    std::string highlight; ///< One of HighlightNames, empty: none

    bool operator==(const TextMarks&) const = default;
};

/**
 * How one field of a card is written. Kept as text, "word=bold,italic field=underline,yellow",
 * beside the field's template and never in it. A part left out is as it is by default: the word
 * bold, the field plain. "word=" alone is a word with nothing.
 */
struct FieldStyle {
    TextMarks word{.bold = true};
    TextMarks field;

    /// What is not known in `text` is left out.
    static FieldStyle Of(std::string_view text);
    /// Empty for the default.
    [[nodiscard]] std::string Text() const;
    bool operator==(const FieldStyle&) const = default;
};

inline constexpr std::array<std::string_view, 4> HighlightNames{"yellow", "green", "blue", "pink"};

/// The CSS colour of a highlight: see-through, so that text stays readable on a light and a dark
/// card. Empty for an unknown name.
[[nodiscard]] std::string_view HighlightColour(std::string_view name);

/// Whether a field with this template has text to style: not an empty one, or one of a sound or a picture alone.
[[nodiscard]] bool TakesStyle(std::string_view field_template);

/// Whether `mark` ("bold", "italic", "underline" or a highlight's name) is on for the word or the field.
[[nodiscard]] bool HasMark(std::string_view style, bool word, std::string_view mark);
/// The style with `mark` turned over. A highlight takes the place of another one.
[[nodiscard]] std::string ToggleMark(std::string_view style, bool word, std::string_view mark);

/// The value of {sentence}, whose looked-up word stands in <b>, with the word as the style has it.
[[nodiscard]] std::string StyleWord(std::string_view sentence, std::string_view style);
/// A field's whole value as the style has it. One without text (empty, a picture, a sound) is as given.
[[nodiscard]] std::string StyleField(std::string_view value, std::string_view style);

} // namespace Anki
