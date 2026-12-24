// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace Anki {

/**
 * The decks that cards go to beside the `usual` one, each once: those of `set` (the decks chosen
 * for consoles and games) without the ones a search in another deck covers, as Anki's deck: takes
 * the decks inside a deck too ("Mining::Games" in "Mining"). In the order given.
 */
[[nodiscard]] std::vector<std::string> OtherDecks(std::string_view usual, const std::vector<std::string>& set);

} // namespace Anki
