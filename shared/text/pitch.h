// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// How a dictionary writes a pitch accent, read as the one number the apps draw and put on cards.

#include <string_view>

namespace Text {

/// How many morae a reading has: every kana but a small one after another.
[[nodiscard]] int MoraCount(std::string_view reading);

/// The mora of `reading` after which the pitch falls, 0 for none, from a dictionary's text:
/// high and low by mora ("LHHL"), or the number itself. Some dictionaries add to these:
///  - "-" at the end, for a pitch that stays high ("LHHH-");
///  - the word as it is said, after a space ("3 センセー", "3 センセ(ー)").
/// -1 for anything else, and where one number would be wrong: several phrases, each with its own
/// fall ("HL.LHHH"), and a spoken form with another count of morae than the reading.
[[nodiscard]] int PitchPosition(std::string_view written, std::string_view reading);

} // namespace Text
