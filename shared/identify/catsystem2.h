// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// CatSystem2 games: which program in a folder starts one, its title and its ID.
//
// A game's folder has the engine's program (cs2.exe, or the game's own name for it) with
// config/startup.xml, or startup.xml beside the program, and archives that end in .int. The
// settings file gives the title and the script that starts the game.

#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "nscripter.h"
#include "pc_game_id.h"

namespace Identify::CatSystem2 {

/// A program beside the engine's that starts no game.
inline bool NamedAsTool(const std::string& lower) {
    static constexpr std::string_view names[] = {"unins", "install", "cs2conf", "config", "setup", "update", "patch", "launcher"};
    return std::any_of(std::begin(names), std::end(names),
                       [&](std::string_view name) { return lower.find(name) != std::string::npos; });
}

/// The settings file of the game in `folder`; empty when it has none.
inline std::filesystem::path Settings(const std::filesystem::path& folder) {
    std::error_code error;
    const auto find = [&error](const std::filesystem::path& where, std::string_view name) {
        for (std::filesystem::directory_iterator entry(where, error), end; !error && entry != end; entry.increment(error)) {
            if (Nscripter::LowerName(entry->path()) == name) {
                return entry->path();
            }
        }
        return std::filesystem::path{};
    };
    if (auto file = find(folder, "startup.xml"); !file.empty()) {
        return file;
    }
    const auto config = find(folder, "config");
    return config.empty() ? config : find(config, "startup.xml");
}

inline std::string Text(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string data(1u << 20, '\0');
    in.read(data.data(), static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<std::size_t>(in.gcount()));
    return data;
}

/// What stands between <name> and </name> after `from`.
inline std::string Element(std::string_view xml, std::string_view name, std::size_t from = 0) {
    const std::string open = '<' + std::string(name) + '>', close = "</" + std::string(name) + '>';
    const auto start = xml.find(open, from);
    const auto end = start == std::string_view::npos ? start : xml.find(close, start);
    return end == std::string_view::npos ? std::string{}
                                         : std::string(xml.substr(start + open.size(), end - start - open.size()));
}

/// Whether bytes above ASCII are UTF-8. The settings of older games are Shift JIS, whose title is
/// then not taken.
inline bool IsUtf8(std::string_view text) {
    for (std::size_t at = 0; at < text.size();) {
        const auto lead = static_cast<unsigned char>(text[at]);
        const std::size_t size = lead < 0x80 ? 1 : lead >> 5 == 6 ? 2 : lead >> 4 == 14 ? 3 : lead >> 3 == 30 ? 4 : 0;
        if (size == 0 || at + size > text.size()) {
            return false;
        }
        for (std::size_t next = 1; next < size; ++next) {
            if (static_cast<unsigned char>(text[at + next]) >> 6 != 2) {
                return false;
            }
        }
        at += size;
    }
    return true;
}

inline bool IsGame(const std::filesystem::path& program) {
    if (!Nscripter::IsProgram(program) || NamedAsTool(Nscripter::LowerName(program))) {
        return false;
    }
    const auto folder = program.parent_path(), settings = Settings(folder);
    if (settings.empty()) {
        return false;
    }
    const std::string xml = Text(settings);
    if (xml.find("<SCRIPT>") == std::string::npos || xml.find("<APP>") == std::string::npos) {
        return false;
    }
    // Another program beside the engine's is a game's only when it is the largest there.
    std::error_code error;
    const auto size = std::filesystem::file_size(program, error);
    for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        const std::string name = Nscripter::LowerName(entry->path());
        std::error_code inner;
        if (Nscripter::IsProgram(entry->path()) && !NamedAsTool(name) && std::filesystem::file_size(entry->path(), inner) > size) {
            return false;
        }
    }
    return true;
}

struct Game {
    std::string id;
    std::string title;
};

/// The game of `program`: no ID when it starts none. The number in the ID is made from the title
/// without its version, or from the folder's name, so a patch does not change it.
inline Game GameOf(const std::filesystem::path& program) {
    if (!IsGame(program)) {
        return {};
    }
    const std::string xml = Text(Settings(program.parent_path()));
    std::string title = Element(xml, "title", xml.find("<APP>"));
    title.erase(0, title.find_first_not_of(" \t\r\n"));
    title.erase(title.find_last_not_of(" \t\r\n") + 1);
    const std::string folder = PcGame::Utf8(program.parent_path().filename());
    const std::string hashed = title.empty() ? folder : PcGame::WithoutVersion(title);
    const std::string stem = PcGame::Utf8(program.stem()), letters = PcGame::Letters(stem);
    const bool named = letters.size() >= 4 && !PcGame::Foreign(stem);
    if (title.empty() || !IsUtf8(title)) {
        title = folder;
    }
    return {PcGame::Numbered(named ? letters : "CS2", PcGame::Hash(hashed)), title};
}

} // namespace Identify::CatSystem2
