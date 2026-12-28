// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "library/missing_games.h"

#include <set>
#include "library/discs.h"
#include "text/unicode.h"

namespace Library {

std::vector<std::size_t> MissingGames(const std::vector<PublishedGame>& published, const std::vector<HeldGame>& held) {
    // A record's key and a title are told apart, so that a title is never taken for a key.
    const auto game_of = [](const PublishedGame& game) {
        return game.place + (game.record.empty() ? "\ntitle\n" + Text::Trimmed(WithoutDisc(game.title)) : "\nrecord\n" + game.record);
    };
    std::set<std::string> ids, done;
    for (const HeldGame& game : held) {
        if (!game.id.empty()) {
            ids.insert(Text::Lower(game.id));
        }
        if (!game.record.empty()) {
            done.insert(game.place + "\nrecord\n" + game.record);
        }
    }
    for (const PublishedGame& game : published) {
        if (ids.contains(Text::Lower(game.id))) {
            done.insert(game_of(game));
        }
    }
    std::vector<std::size_t> missing;
    for (std::size_t i = 0; i < published.size(); ++i) {
        if (!published[i].id.empty() && done.insert(game_of(published[i])).second) {
            missing.push_back(i);
        }
    }
    return missing;
}

} // namespace Library
