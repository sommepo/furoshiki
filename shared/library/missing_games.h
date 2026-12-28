// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The games with a published script that are not in the library, which the library can show beside
// those that are (Settings › Library).

#include <cstddef>
#include <string>
#include <vector>

namespace Library {

/// A game of a published script list.
struct PublishedGame {
    std::string place;  ///< Its console's key; one word for all PC engines, whose games are PC games alike
    std::string id;
    std::string title;
    std::string record; ///< The key of its title record, or empty (docs/titles.md)
};

/// A game that is not to be shown as missing: one in the library, or one the user took off it.
struct HeldGame {
    std::string place;
    std::string id;
    std::string record;
};

/**
 * Of `published`, one entry for each game that is not held, in the lists' order. The IDs of one
 * title record on one console are one game: its discs and editions. Without a record, those with
 * the same title but for the disc's number are. A game is held when any of its IDs is, or its
 * record is held on the same console.
 */
[[nodiscard]] std::vector<std::size_t> MissingGames(const std::vector<PublishedGame>& published, const std::vector<HeldGame>& held);

} // namespace Library
