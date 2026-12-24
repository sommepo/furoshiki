// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// How a KiriKiri game's program is told apart from other programs, and where its engine starts.
// The library's scan (game_id.cpp) and the KiriKiri core (kirikiri/) use the same rule.
//
// A game is one of these, beside its program or in it:
//   data.xp3             the archive the engine opens first
//   startup.tjs          the scripts as plain files, or data/startup.tjs
//   an archive in the program itself, just after its last section
// The folder often has other programs: a settings program, an uninstaller, a patch. The engine's
// program names "startup.tjs"; where no program does (a packed one hides its texts), it is the
// largest of those that are not named as a tool.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <istream>
#include <string>
#include <string_view>
#include <vector>

#include "pc_game_id.h"

namespace Identify::Kirikiri {

inline std::string LowerName(const std::filesystem::path& path) {
    const auto name = path.filename().u8string();
    std::string out(name.begin(), name.end());
    std::transform(out.begin(), out.end(), out.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return out;
}

/// The entry with this name (lower case), whatever its case; empty where there is none.
inline std::filesystem::path Entry(const std::filesystem::path& folder, std::string_view name) {
    std::error_code error;
    for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        if (LowerName(entry->path()) == name) {
            return entry->path();
        }
    }
    return {};
}

/// Where a program's last section ends in the file, from its section table; 0 where it has none.
inline std::uint64_t EndOfSections(std::istream& program) {
    std::vector<unsigned char> head(4096);
    program.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(program.gcount()));
    program.clear();
    const auto number = [&head](std::size_t at, std::size_t bytes) {
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < bytes && at + bytes <= head.size(); ++i) {
            value |= static_cast<std::uint32_t>(head[at + i]) << (8 * i);
        }
        return value;
    };
    const std::size_t header = number(0x3c, 4);
    if (number(0, 2) != 0x5a4d /* MZ */ || number(header, 4) != 0x4550 /* PE */) {
        return 0;
    }
    const std::size_t table = header + 24 + number(header + 20, 2);
    std::uint64_t end = 0;
    for (std::size_t i = 0; i < number(header + 6, 2); ++i) {
        end = std::max(end, std::uint64_t{number(table + 40 * i + 16, 4)} + number(table + 40 * i + 20, 4));
    }
    return end;
}

/// Where an archive begins that follows the program's last section, where the engine's packer puts
/// it; 0 where there is none. Only the program's header and the 64 KB after its sections are read.
inline std::uint64_t ArchiveIn(const std::filesystem::path& program) {
    // The archive's first bytes; the engine looks for them at every 16th byte.
    static constexpr std::array<char, 11> Archive{'X', 'P', '3', '\r', '\n', ' ', '\n', '\x1a', '\x8b', 'g', '\x01'};
    std::ifstream in;
    in.rdbuf()->pubsetbuf(nullptr, 0); // else each read takes whole buffers
    in.open(program, std::ios::binary);
    const std::uint64_t end = EndOfSections(in);
    if (end == 0) {
        return 0;
    }
    const std::uint64_t first = end & ~std::uint64_t{15};
    std::vector<char> data(64u << 10);
    in.seekg(static_cast<std::streamoff>(first));
    in.read(data.data(), static_cast<std::streamsize>(data.size()));
    const auto size = static_cast<std::size_t>(in.gcount());
    for (std::size_t at = 0; at + Archive.size() <= size; at += 16) {
        if (std::equal(Archive.begin(), Archive.end(), data.begin() + static_cast<std::ptrdiff_t>(at))) {
            return first + at;
        }
    }
    return 0;
}

/// Whether the program names the script the engine starts with. Read in parts, up to 64 MB of its
/// sections: an archive after them can be larger than the memory.
inline bool NamesScript(const std::filesystem::path& program) {
    static constexpr char Script[] = {'s', 0, 't', 0, 'a', 0, 'r', 0, 't', 0, 'u', 0,
                                      'p', 0, '.', 0, 't', 0, 'j', 0, 's', 0};
    constexpr std::size_t Part = 1u << 20, Overlap = 32;
    std::uint64_t most = 64u << 20;
    std::ifstream in(program, std::ios::binary);
    if (const std::uint64_t end = EndOfSections(in); end != 0) {
        most = std::min(most, end);
    }
    in.seekg(0);
    std::vector<char> data(Part + Overlap);
    std::size_t kept = 0;
    for (std::uint64_t start = 0; in && start < most;) {
        in.read(data.data() + kept, static_cast<std::streamsize>(Part));
        const std::size_t size = kept + static_cast<std::size_t>(in.gcount());
        if (start == 0 && (size < 2 || data[0] != 'M' || data[1] != 'Z')) {
            return false;
        }
        const auto end = data.begin() + static_cast<std::ptrdiff_t>(size);
        if (std::search(data.begin(), end, std::begin(Script), std::end(Script)) != end) {
            return true;
        }
        if (size < Part + kept || size <= Overlap) {
            break;
        }
        std::copy(end - Overlap, end, data.begin());
        start += size - Overlap;
        kept = Overlap;
    }
    return false;
}

/// A tool that games are packed with, by its name.
inline bool NamedAsTool(const std::string& lower) {
    static constexpr std::string_view names[] = {"unins", "setup", "config", "install", "krkrrel", "xp3", "patch", "update",
                                                 "redist", "dxsetup", "crash", "launcher", "\xe8\xa8\xad\xe5\xae\x9a" /* 設定 */};
    return std::any_of(std::begin(names), std::end(names),
                       [&](std::string_view name) { return lower.find(name) != std::string::npos; });
}

inline bool IsProgram(const std::filesystem::path& file) {
    std::error_code error;
    const std::string name = LowerName(file);
    return name.size() > 4 && name.ends_with(".exe") && std::filesystem::is_regular_file(file, error);
}

/// What the engine is started with for a game's program: an archive, a folder (it ends with a
/// slash) or the program itself. Empty for a program that is no KiriKiri game's.
inline std::filesystem::path Start(const std::filesystem::path& program) {
    if (!IsProgram(program)) {
        return {};
    }
    const std::filesystem::path folder = program.parent_path();
    std::error_code error;
    std::filesystem::path start = Entry(folder, "data.xp3");
    if (start.empty() || !std::filesystem::is_regular_file(start, error)) {
        start.clear();
        if (!Entry(folder, "startup.tjs").empty()) {
            start = folder / "";
        } else if (const auto data = Entry(folder, "data"); !data.empty() && !Entry(data, "startup.tjs").empty()) {
            start = data / "";
        }
    }
    if (start.empty()) {
        return ArchiveIn(program) != 0 && NamesScript(program) ? program : std::filesystem::path{};
    }
    const std::string name = LowerName(program);
    if (NamesScript(program)) {
        // The engine's tools are made with the engine.
        return NamedAsTool(name) ? std::filesystem::path{} : start;
    }
    if (NamedAsTool(name)) {
        return {};
    }
    const auto size = std::filesystem::file_size(program, error);
    for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        const auto& other = entry->path();
        if (LowerName(other) == name || !IsProgram(other) || NamedAsTool(LowerName(other))) {
            continue;
        }
        std::error_code inner;
        if (std::filesystem::file_size(other, inner) > size || NamesScript(other)) {
            return {};
        }
    }
    return start;
}

// ---- A game's ID ----

/// A number for the game itself: its archive's size and first bytes. A patch adds an archive of its
/// own and leaves this one alone. For scripts as plain files, the settings that every game has of
/// its own (system/Config.tjs), else the name of the program's folder.
inline std::uint32_t NumberOf(const std::filesystem::path& program, const std::filesystem::path& start) {
    std::error_code error;
    std::filesystem::path file = start;
    std::uint64_t from = 0;
    if (!std::filesystem::is_regular_file(start, error)) {
        const auto system = Entry(start, "system");
        file = system.empty() ? system : Entry(system, "config.tjs");
        if (file.empty()) {
            return PcGame::Hash(PcGame::Utf8(program.parent_path().filename()));
        }
    } else if (start == program) {
        from = ArchiveIn(program);
    }
    const std::uint64_t size = std::filesystem::file_size(file, error) - from;
    std::ifstream in(file, std::ios::binary);
    in.seekg(static_cast<std::streamoff>(from));
    std::string bytes(4096, '\0');
    in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<std::size_t>(in.gcount()));
    return PcGame::Hash(bytes, PcGame::Hash(std::to_string(size)));
}

/// Whether a program's name says which game it is: not the engine's own or a word any game may have.
inline bool NamesGame(const std::string& stem, const std::string& letters) {
    static constexpr std::string_view Common[] = {"KRKR", "KRKRZ", "TVPWIN32", "GAME", "START", "PLAY", "MAIN", "DATA"};
    return letters.size() >= (PcGame::Foreign(stem) ? 6u : 3u) &&
           std::find(std::begin(Common), std::end(Common), letters) == std::end(Common);
}

/// The ID of the game of `program`, which starts at `start` (Start).
inline std::string IdOf(const std::filesystem::path& program, const std::filesystem::path& start) {
    const std::string stem = PcGame::Utf8(program.stem()), letters = PcGame::Letters(stem);
    return PcGame::Numbered(NamesGame(stem, letters) ? letters : "KR", NumberOf(program, start));
}

/// The ID that earlier versions gave: the program's name alone, else the folder's. Saves are still
/// looked for under it (PcGame::CarrySaves).
inline std::string FormerIdOf(const std::filesystem::path& program) {
    const std::string stem = PcGame::Utf8(program.stem());
    std::string id = PcGame::Letters(stem);
    if (NamesGame(stem, id)) {
        return id;
    }
    const std::string named = PcGame::Foreign(stem) ? stem : PcGame::Utf8(program.parent_path().filename());
    id = PcGame::Letters(named);
    return !PcGame::Foreign(named) && NamesGame(named, id) ? id : PcGame::Numbered("KR", PcGame::Hash(named));
}

} // namespace Identify::Kirikiri
