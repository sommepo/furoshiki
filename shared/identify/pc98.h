// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// PC-98 games: which files are disks of one, and the game's title and ID.
// The library's scan (game_id.cpp) and the PC-98 core (np2kai/) use the same rule.
//
// A PC-98 disk says nothing of the game on it, so the ID is made from the file's name and from the
// disk's size and start. The core never writes to the file (it plays a copy), so the ID stays.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

#include "pc_game_id.h"

namespace Identify::Pc98 {

struct Game {
    std::string id, title;
};

inline std::string TypeOf(const std::filesystem::path& file) {
    std::string type = PcGame::Utf8(file.extension());
    std::transform(type.begin(), type.end(), type.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return type.empty() ? type : type.substr(1);
}

/// Hard disks. The types are the PC-98 emulators' own.
inline bool IsHardDisk(std::string_view type) {
    return type == "hdi" || type == "nhd" || type == "thd" || type == "hdn";
}

/// Floppy disks, of the types that no other console here has.
inline bool IsFloppy(std::string_view type) {
    static constexpr std::array types{"d88", "88d", "d98", "98d", "fdi", "xdf", "hdm", "nfd", "dcp", "dcu", "tfd", "2hd", "fdd"};
    return std::find(types.begin(), types.end(), type) != types.end();
}

/// A file's name without its type and what stands in brackets after it ("[T-En]", "(1996)(elf)",
/// "(Disk 1)").
inline std::string Title(const std::filesystem::path& file) {
    std::string name = PcGame::Utf8(file.stem());
    const std::size_t bracket = name.find_first_of("([", 1);
    if (bracket != std::string::npos) {
        name.resize(bracket);
    }
    while (!name.empty() && (name.back() == ' ' || name.back() == '_' || name.back() == '-')) {
        name.pop_back();
    }
    return name;
}

/// The game on the disk `file`. The ID is empty for a file that is no disk or cannot be read.
inline Game GameOf(const std::filesystem::path& file) {
    const std::string type = TypeOf(file);
    std::error_code error;
    if ((!IsHardDisk(type) && !IsFloppy(type)) || !std::filesystem::is_regular_file(file, error)) {
        return {};
    }
    const std::uintmax_t size = std::filesystem::file_size(file, error);
    std::ifstream in(file, std::ios::binary);
    std::string start(16384, '\0');
    in.read(start.data(), static_cast<std::streamsize>(start.size()));
    start.resize(static_cast<std::size_t>(in.gcount()));
    if (error || size < 65536 || start.size() < 16384) {
        return {};
    }
    Game game;
    game.title = Title(file);
    const std::string letters = PcGame::Letters(game.title);
    const std::uint32_t number = PcGame::Hash(game.title, PcGame::Hash(start, PcGame::Hash(std::to_string(size))));
    game.id = PcGame::Numbered(letters.empty() ? "PC98" : letters, number);
    return game;
}

} // namespace Identify::Pc98
