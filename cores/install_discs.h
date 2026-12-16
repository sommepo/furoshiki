// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string_view>

namespace InstallDiscs {

// Only verified install-to-play transitions belong here. Permission to open the
// drive alone does not identify a game's next disc.
struct Pair {
    std::string_view boot;
    std::string_view play;
    std::string_view data_folder;
};
inline constexpr Pair Sets[] = {
    {"ULJM06232", "ULJM06233", "ULJM06232PAK"},
};

inline constexpr const Pair* For(std::string_view id) {
    for (const Pair& pair : Sets) {
        if (id == pair.boot || id == pair.play) return &pair;
    }
    return nullptr;
}

} // namespace InstallDiscs
