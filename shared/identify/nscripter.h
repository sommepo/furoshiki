// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// How an NScripter game's program is told apart from other programs, and where its script is.
// The library's scan (game_id.cpp) and the NScripter core (nscripter/) use the same rule.
//
// A game's script lies beside its program: nscript.dat, nscr_sec.dat, or plain text in 0.txt or
// 00.txt. The games of Ponscripter, an engine made from NScripter's scripts, have pscript.dat, or
// plain text in 0.u, 00.u, 0.utf or 00.utf, all in UTF-8; the core plays them too. The engine's
// program names nscript.dat or pscript.dat; where no program in the folder does (a packed one hides
// its texts), it is the largest of those that are not named as a tool. nscript.___ is left out: it
// can only be read with a key from the game's program.

#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "pc_game_id.h"

namespace Identify::Nscripter {

inline std::string LowerName(const std::filesystem::path& path) {
    const auto name = path.filename().u8string();
    std::string out(name.begin(), name.end());
    std::transform(out.begin(), out.end(), out.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return out;
}

inline bool IsProgram(const std::filesystem::path& file) {
    std::error_code error;
    const std::string name = LowerName(file);
    return name.size() > 4 && name.ends_with(".exe") && std::filesystem::is_regular_file(file, error);
}

/// A tool that games are packed with, by its name.
inline bool NamedAsTool(const std::string& lower) {
    static constexpr std::string_view names[] = {"unins", "setup", "config", "install", "nsaarc", "sardec", "nsadec",
                                                 "patch", "update", "redist", "launcher", "\xe8\xa8\xad\xe5\xae\x9a" /* 設定 */};
    return std::any_of(std::begin(names), std::end(names),
                       [&](std::string_view name) { return lower.find(name) != std::string::npos; });
}

inline bool NamesScript(const std::filesystem::path& program) {
    std::error_code error;
    if (std::filesystem::file_size(program, error) > (16u << 20) || error) {
        return false;
    }
    std::ifstream in(program, std::ios::binary);
    const std::string data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return data.starts_with("MZ") &&
           (data.find("nscript.dat") != std::string::npos || data.find("pscript.dat") != std::string::npos);
}

/// Whether a script is one of Ponscripter's.
inline bool IsPonscripter(const std::string& lower) {
    return lower == "pscript.dat" || lower.ends_with(".u") || lower.ends_with(".utf");
}

/// The first of a folder's scripts, in the order the engine looks for them. Ponscripter's come first:
/// NScripter does not know them, and its own in the same folder may be left from an older edition.
inline std::filesystem::path ScriptIn(const std::filesystem::path& folder) {
    static constexpr std::string_view names[] = {"0.u", "00.u", "0.utf", "00.utf", "pscript.dat",
                                                 "0.txt", "00.txt", "nscr_sec.dat", "nscript.dat"};
    std::filesystem::path found;
    std::size_t best = std::size(names);
    std::error_code error;
    for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        const auto place = static_cast<std::size_t>(
            std::find(std::begin(names), std::end(names), LowerName(entry->path())) - std::begin(names));
        std::error_code inner;
        if (place < best && entry->is_regular_file(inner)) {
            best = place;
            found = entry->path();
        }
    }
    return found;
}

/// The script of a game's program; empty for a program that is no NScripter game's.
inline std::filesystem::path Script(const std::filesystem::path& program) {
    if (!IsProgram(program)) {
        return {};
    }
    const std::filesystem::path folder = program.parent_path(), script = ScriptIn(folder);
    const std::string name = LowerName(program);
    if (script.empty() || NamedAsTool(name)) {
        return {};
    }
    if (NamesScript(program)) {
        return script;
    }
    std::error_code error;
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
    return script;
}

// ---- A game's ID ----

/// Whether a program's name says which game it is: not the engine's own or a word any game may have.
inline bool NamesGame(const std::string& stem, const std::string& letters) {
    static constexpr std::string_view Common[] = {"NSCR", "NSCRIPTER", "NSCRIPT", "ONSCRIPTER", "ONSCRIPTER_EN", "ONS",
                                                  "GAME", "START", "PLAY", "MAIN"};
    return letters.size() >= (PcGame::Foreign(stem) ? 6u : 4u) &&
           std::find(std::begin(Common), std::end(Common), letters) == std::end(Common);
}

/// The ID of the game of `program`. `said` is the title that its script gives, or empty. The number
/// is made from the program's name, the title without its version and the engine's kind: a patch
/// replaces the script itself.
inline std::string IdOf(const std::filesystem::path& program, const std::filesystem::path& script, const std::string& said) {
    const std::string stem = PcGame::Utf8(program.stem()), letters = PcGame::Letters(stem);
    const bool named = NamesGame(stem, letters);
    std::string title = PcGame::WithoutVersion(said);
    if (title.empty() && !named) {
        title = PcGame::Utf8(program.parent_path().filename());
    }
    return PcGame::Numbered(named ? letters : "NS", PcGame::Hash(LowerName(program.stem()) + '\n' + title + '\n' +
                                                                 (IsPonscripter(LowerName(script)) ? 'p' : 'n')));
}

/// The ID that earlier versions gave: the program's name alone, else a number made from it or from
/// `title`, the game's title on the shelf. Saves are still looked for under it (PcGame::CarrySaves).
inline std::string FormerIdOf(const std::filesystem::path& program, const std::string& title) {
    const std::string stem = PcGame::Utf8(program.stem()), letters = PcGame::Letters(stem);
    return NamesGame(stem, letters) ? letters : PcGame::Numbered("NS", PcGame::Hash(PcGame::Foreign(stem) ? stem : title));
}

} // namespace Identify::Nscripter
