// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A savestate's file, for the cores made from a libretro build (libretro_core.cpp): its name, and
// reading and writing it so that a failure never costs the state that was there before. Header
// only and without the libretro API, so that the tests build it on its own
// (shared/saves/tests/saves_test.cpp).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace ReaderCore::StateFile {

/// A game's ID as a part of a file name: letters, digits, '.', '_' and '-' kept, the rest '_'.
inline std::string SafeId(std::string_view id) {
    std::string out;
    for (const char c : id) {
        const bool kept = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
                          c == '-';
        out += kept ? c : '_';
    }
    return out;
}

/// The name of a slot's file: "<the game's file name>.id-<ID>.<slot>.state". Two games whose
/// files have the same name ("game.iso" in two folders) then keep their states apart. Without an
/// ID it is "<the game's file name>.<slot>.state", which is also what every state was called
/// before the ID was added (Saves::ReadStateName reads both).
inline std::string Name(std::string_view game_file, std::string_view id, int slot) {
    std::string name(game_file);
    if (const std::string safe = SafeId(id); !safe.empty()) {
        name += ".id-" + safe;
    }
    return name + "." + std::to_string(slot) + ".state";
}

/// Writes a state beside `file` and puts it in the file's place only when all of it was written
/// and closed without an error. On failure the file that was there is untouched and `why` says
/// what went wrong.
inline bool Write(const std::filesystem::path& file, const void* data, std::size_t size, std::string& why) {
    std::filesystem::path part = file;
    part += ".part";
    std::error_code error;
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out) {
            why = "the state's file could not be made";
            return false;
        }
        out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
        out.flush();
        const bool written = static_cast<bool>(out);
        out.close();
        if (!written || out.fail()) {
            std::filesystem::remove(part, error);
            why = "the state could not be written (is the disk full?)";
            return false;
        }
    }
    if (std::filesystem::file_size(part, error) != size || error) {
        std::filesystem::remove(part, error);
        why = "the state was not written whole";
        return false;
    }
    std::filesystem::rename(part, file, error);
    if (error) {
        std::filesystem::remove(part, error);
        why = "the state could not be put in its slot";
        return false;
    }
    return true;
}

/// Reads a state whole into `out`: its size is asked first and refused above `most` bytes, the
/// memory is taken once, and a file that ends early is an error.
inline bool Read(const std::filesystem::path& file, std::uint64_t most, std::vector<std::uint8_t>& out, std::string& why) {
    out.clear();
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(file, error);
    if (error || size == 0) {
        why = "nothing in that slot";
        return false;
    }
    if (size > most) {
        why = "the file is too large to be a state of this game";
        return false;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        why = "the state's file could not be opened";
        return false;
    }
    out.resize(static_cast<std::size_t>(size));
    std::size_t done = 0;
    while (done < out.size()) {
        const std::size_t block = std::min<std::size_t>(out.size() - done, std::size_t{1} << 20);
        in.read(reinterpret_cast<char*>(out.data() + done), static_cast<std::streamsize>(block));
        const std::size_t got = static_cast<std::size_t>(in.gcount());
        done += got;
        if (got < block) {
            break;
        }
    }
    if (done != out.size()) {
        out.clear();
        why = "the state's file ends early";
        return false;
    }
    return true;
}

} // namespace ReaderCore::StateFile
