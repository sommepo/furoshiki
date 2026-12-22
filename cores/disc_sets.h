// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>

namespace ReaderCore {

/// A later disc of a game on several discs, and the game's first disc.
struct LaterDisc {
    std::string_view later;
    std::string_view first;
};

/// The first disc of the game that `serial` is a disc of, by a table sorted by the later disc
/// (a console's disc_sets.inc); a serial that is not a later disc's is returned as it is.
template <std::size_t Count>
[[nodiscard]] std::string FirstDiscOf(const LaterDisc (&table)[Count], std::string_view serial) {
    const auto found = std::lower_bound(std::begin(table), std::end(table), serial,
                                        [](const LaterDisc& disc, std::string_view key) { return disc.later < key; });
    return std::string(found != std::end(table) && found->later == serial ? found->first : serial);
}

} // namespace ReaderCore
