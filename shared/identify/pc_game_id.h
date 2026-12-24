// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The IDs of PC engines' games, which have none of their own: the program's name in capitals and a
// number made from what tells the game from others with a program of that name (kirikiri.h,
// nscripter.h say what that is). The ID names the game's script, its title record and its saves.

#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace Identify::PcGame {

inline bool IsDigit(char c) {
    return c >= '0' && c <= '9';
}
inline bool IsLetter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

/// FNV-1a: the same on every machine.
inline std::uint32_t Hash(std::string_view bytes, std::uint32_t hash = 2166136261u) {
    for (const char c : bytes) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 16777619u;
    }
    return hash;
}

/// A number as eight capital hex digits, after `name` and an underscore.
inline std::string Numbered(std::string_view name, std::uint32_t number) {
    char text[16];
    std::snprintf(text, sizeof text, "_%08X", static_cast<unsigned>(number));
    // A list of scripts takes IDs of 32 characters at most.
    return std::string(name.substr(0, 23)) + text;
}

/// A name's letters, digits and underscores, in capitals.
inline std::string Letters(std::string_view name) {
    std::string out;
    for (const char c : name) {
        if (IsLetter(c) || IsDigit(c) || c == '_') {
            out.push_back(c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c);
        }
    }
    return out;
}

inline bool Foreign(std::string_view name) {
    for (const char c : name) {
        if (static_cast<unsigned char>(c) >= 0x80) {
            return true;
        }
    }
    return false;
}

inline std::string Utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

/// A title without its version ("ver1.0", "1.02a"), which a patch changes.
inline std::string WithoutVersion(std::string_view text) {
    const auto lower = [&text](std::size_t at, std::string_view word) {
        for (std::size_t i = 0; i < word.size(); ++i) {
            if (at + i >= text.size() || (text[at + i] | 0x20) != word[i]) {
                return false;
            }
        }
        return true;
    };
    std::string out;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t number = at;
        if ((at == 0 || !IsLetter(text[at - 1])) && lower(at, "ver")) {
            number += lower(at, "version") ? 7 : 3;
            while (number < text.size() && (text[number] == '.' || text[number] == ' ')) {
                ++number;
            }
        }
        std::size_t end = number;
        bool point = false;
        while (end < text.size() &&
               (IsDigit(text[end]) || (end > number && text[end] == '.' && end + 1 < text.size() && IsDigit(text[end + 1])))) {
            point = point || text[end] == '.';
            ++end;
        }
        if (end > number && (number > at || point)) {
            if (end < text.size() && IsLetter(text[end]) && (end + 1 == text.size() || !IsLetter(text[end + 1]))) {
                ++end;
            }
            at = end;
            continue;
        }
        // The whole number, so that its end is not taken for one of its own.
        do {
            out.push_back(text[at++]);
        } while (at < text.size() && IsDigit(text[at - 1]) && IsDigit(text[at]));
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

/// A game's save folder in `saves`. `former` is the ID that earlier versions gave the game: its
/// folder is used while there is none for `id` (CarrySaves).
inline std::filesystem::path SaveFolder(const std::filesystem::path& saves, const std::string& id, const std::string& former) {
    std::error_code error;
    if (!std::filesystem::exists(saves / id, error) && !former.empty() && std::filesystem::is_directory(saves / former, error)) {
        return saves / former;
    }
    return saves / id;
}

/// Copies the saves kept under a game's former ID to its own folder, once. Two games may have
/// shared the former folder, so each takes a copy and the folder stays. False when they could not
/// be copied: SaveFolder still gives the former folder then.
inline bool CarrySaves(const std::filesystem::path& saves, const std::string& id, const std::string& former) {
    namespace fs = std::filesystem;
    const fs::path from = SaveFolder(saves, id, former), to = saves / id;
    if (from == to) {
        return true;
    }
    fs::path part = to;
    part += ".part"; // one that was stopped halfway is never taken for the saves
    std::error_code error;
    fs::remove_all(part, error);
    fs::copy(from, part, fs::copy_options::recursive, error);
    // Load menus show when a save was written.
    for (fs::recursive_directory_iterator entry(from, error), end; !error && entry != end; entry.increment(error)) {
        std::error_code ignored;
        if (entry->is_regular_file(ignored)) {
            const auto written = entry->last_write_time(ignored);
            if (!ignored) {
                fs::last_write_time(part / entry->path().lexically_relative(from), written, ignored);
            }
        }
    }
    if (!error) {
        fs::rename(part, to, error);
    }
    if (error) {
        std::error_code ignored;
        fs::remove_all(part, ignored);
        return false;
    }
    return true;
}

} // namespace Identify::PcGame
