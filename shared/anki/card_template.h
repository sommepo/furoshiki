// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Anki {

/// A note's fields in the note type's order: name and HTML.
using NoteFields = std::vector<std::pair<std::string, std::string>>;

/// One card type of a note type: its name and its two sides' templates.
struct CardType {
    std::string name;
    std::string front;
    std::string back;
};

/**
 * One side of a card as Anki fills it: {{Field}}, {{#Field}}, {{^Field}}, {{/Field}}, {{FrontSide}},
 * and the filters furigana, kana, kanji, text, cloze, hint and type. Another filter shows the field as
 * it is. A name that the note type has no field for stays as written, so that it is seen.
 */
[[nodiscard]] std::string FillCard(const CardType& type, const NoteFields& fields, bool back);

/**
 * The page that shows one side of a card with the note type's CSS. It loads nothing and runs
 * nothing: a picture, a sound and an input box have a stand-in in their place.
 */
[[nodiscard]] std::string CardPage(const CardType& type, std::string_view css, const NoteFields& fields, bool back);

/// The page that lists the fields with what goes in each, for a note type whose templates are not known.
[[nodiscard]] std::string FieldsPage(const NoteFields& fields);

/// Whether a side's template has a script, which the preview does not run.
[[nodiscard]] bool HasScript(const CardType& type);

} // namespace Anki
