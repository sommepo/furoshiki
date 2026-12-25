// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What a refusal from Anki means, so that each app can say in its own words what to change.

#include <string>
#include <string_view>

namespace Anki {

enum class Refusal {
    Other,           ///< not one of these: show the text as it came
    MissingDeck,     ///< `name` is the deck
    MissingNoteType, ///< `name` is the note type
    EmptyFirstField, ///< nothing in the note type's first field
};

struct Advice {
    Refusal kind = Refusal::Other;
    std::string name;
};

/// `said` is AnkiConnect's text. `deck` and `note_type` are the ones the card was for, used where
/// the text does not name them.
[[nodiscard]] Advice RefusalAdvice(std::string_view said, std::string_view deck, std::string_view note_type);

} // namespace Anki
