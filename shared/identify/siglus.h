// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// SiglusEngine games: which program in a folder starts one, its title and its ID.
//
// A game's folder has the engine's program (SiglusEngine.exe, or another name for it) beside
// Scene.pck, the scripts, and Gameexe.dat, the settings. The settings hold the title but most games
// lock them with a key of their own, so the title comes from the folder, and the ID's number from
// the first bytes of the locked settings. Their beginning is the same text in every version of a
// game, packed and locked in the same way.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "nscripter.h"
#include "pc_game_id.h"

namespace Identify::Siglus {

/// A program beside the engine's that starts no game.
inline bool NamedAsTool(const std::string& lower) {
    static constexpr std::string_view names[] = {"unins", "install", "config", "setup", "update", "patch", "start", "launcher", "tracelog"};
    return std::any_of(std::begin(names), std::end(names),
                       [&](std::string_view name) { return lower.find(name) != std::string::npos; });
}

/// The file of `folder` called `name` in any mixture of capitals; empty when there is none.
inline std::filesystem::path Find(const std::filesystem::path& folder, std::string_view name) {
    std::error_code error;
    for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        if (Nscripter::LowerName(entry->path()) == name) {
            return entry->path();
        }
    }
    return {};
}

/// The bytes of the settings that tell games apart: after the header (version, whether a key locks
/// them) and the two sizes, which every version changes.
inline std::string Beginning(const std::filesystem::path& folder) {
    std::ifstream in(Find(folder, "gameexe.dat"), std::ios::binary);
    std::array<char, 64> data{};
    if (!in.read(data.data(), data.size()) || data[0] != 0 || data[1] != 0 || data[2] != 0 || data[3] != 0 ||
        (data[4] != 0 && data[4] != 1) || data[5] != 0 || data[6] != 0 || data[7] != 0) {
        return {};
    }
    return {data.begin() + 16, data.end()};
}

inline bool IsGame(const std::filesystem::path& program) {
    const std::string lower = Nscripter::LowerName(program);
    if (!Nscripter::IsProgram(program) || NamedAsTool(lower)) {
        return false;
    }
    const auto folder = program.parent_path();
    if (Find(folder, "scene.pck").empty() || Beginning(folder).empty()) {
        return false;
    }
    // Another program beside the engine's is a game's only when it is the largest there.
    std::error_code error;
    const auto size = std::filesystem::file_size(program, error);
    for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        std::error_code inner;
        if (Nscripter::IsProgram(entry->path()) && !NamedAsTool(Nscripter::LowerName(entry->path())) &&
            std::filesystem::file_size(entry->path(), inner) > size) {
            return false;
        }
    }
    return true;
}

struct Game {
    std::string id;
    std::string title;
};

/// The game of `program`: no ID when it starts none.
inline Game GameOf(const std::filesystem::path& program) {
    if (!IsGame(program)) {
        return {};
    }
    // Many games keep their files in StartData/GameData under the folder with the game's name.
    auto named = program.parent_path();
    while (named.has_parent_path() && named != named.parent_path()) {
        const std::string name = Nscripter::LowerName(named);
        if (name != "gamedata" && name != "startdata") {
            break;
        }
        named = named.parent_path();
    }
    return {PcGame::Numbered("SIGLUS", PcGame::Hash(Beginning(program.parent_path()))), PcGame::Utf8(named.filename())};
}

} // namespace Identify::Siglus
