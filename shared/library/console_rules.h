// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What both apps know of a console by its key ("ps2", "psvita").

#include <string>
#include <string_view>
#include <vector>

namespace Library {

/// The key of the console a game's ID is of, as far as the ID says, or empty. For a game that
/// neither a script list nor the library names. tools/titles.py has the same rules for its
/// pictures (spine_platform); testdata/console_ids.json holds the cases both are tested with.
[[nodiscard]] std::string ConsoleOfId(std::string_view id);

/// A game as a list of the program's names it: its console's key and its ID as written there.
struct ListedGame {
    std::string console;
    std::string id;
};

/**
 * The console of the game `id`: the one it is listed under in `listed`, else what the ID says
 * (ConsoleOfId). A PC game's ID says nothing of its engine, or looks like another console's. The
 * lists come in the order they are believed; IDs are the same whatever their case. The ID in the
 * answer is the list's, or `id` itself where no list has it.
 */
[[nodiscard]] ListedGame PlaceOfGame(std::string_view id, const std::vector<ListedGame>& listed);

/// The console's or PC engine's name for {console} on a card, as its core has it
/// (reader_core_info::system); empty for a key that is not known.
[[nodiscard]] std::string ConsoleName(std::string_view console);

/// Whether a console's games are drawn through the CRT filter. The 3DS and DS have no television
/// to look like, and the PS Vita's core does not draw the filter.
[[nodiscard]] bool TakesCrt(std::string_view console);

} // namespace Library
