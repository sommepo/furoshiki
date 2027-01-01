// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "bios_files.h"

#include <array>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace {

/// The size NP2kai reads (bios/bios.c): any other file is passed by there without a word.
constexpr std::uintmax_t BIOS_SIZE = 0x18000;
constexpr std::array DRUMS{"2608_bd.wav", "2608_sd.wav", "2608_top.wav", "2608_hh.wav", "2608_tom.wav", "2608_rim.wav"};
/// The names of the files that were put there, one on a line.
constexpr const char* NOTE = "from-bios-folder.txt";
/// How far above the game a BIOS folder is looked for.
constexpr int LEVELS = 8;

std::string LowerName(const fs::path& path) {
    std::string name;
    for (const char8_t c : path.filename().u8string()) {
        name += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    return name;
}

/// What the core takes from `folder`, by the name it is read under.
std::map<std::string, fs::path> FilesIn(const fs::path& folder) {
    std::map<std::string, fs::path> found;
    std::error_code error;
    for (fs::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        const std::string name = LowerName(entry->path());
        std::error_code unread;
        const bool bios = name == "bios.rom" && entry->file_size(unread) == BIOS_SIZE && !unread;
        bool drum = false;
        for (const char* one : DRUMS) {
            drum = drum || name == one;
        }
        if ((bios || drum) && entry->is_regular_file(unread)) {
            found.emplace(name, entry->path());
        }
    }
    return found;
}

std::map<std::string, fs::path> FilesFor(const fs::path& game) {
    std::error_code error;
    fs::path folder = fs::absolute(game, error).parent_path();
    std::map<std::string, fs::path> found = FilesIn(folder);
    for (int level = 0; found.empty() && level < LEVELS && !folder.empty(); ++level) {
        // A folder above the game that may not be listed (Android's /storage/emulated) is passed by.
        for (fs::directory_iterator entry(folder, error), end; found.empty() && !error && entry != end; entry.increment(error)) {
            if (LowerName(entry->path()) != "bios") {
                continue;
            }
            std::error_code inner;
            for (fs::directory_iterator console(entry->path(), inner), last; found.empty() && !inner && console != last; console.increment(inner)) {
                if (const std::string name = LowerName(console->path()); name == "pc98" || name == "pc-98") {
                    found = FilesIn(console->path());
                }
            }
        }
        if (folder == folder.parent_path()) {
            break;
        }
        folder = folder.parent_path();
    }
    return found;
}

std::string Bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

/// Copies `from` over `to`, so that one stopped halfway is never taken for the whole.
bool Put(const fs::path& from, const fs::path& to) {
    std::error_code error, ignored;
    fs::path part = to;
    part += ".part";
    fs::copy_file(from, part, fs::copy_options::overwrite_existing, error);
    if (!error) {
        fs::permissions(part, fs::perms::owner_write, fs::perm_options::add, ignored);
        fs::rename(part, to, error);
    }
    if (error) {
        fs::remove(part, ignored);
    }
    return !error;
}

} // namespace

bool ReaderPlaceBios(const fs::path& game, const fs::path& into) {
    std::error_code error;
    const std::map<std::string, fs::path> found = FilesFor(game);
    std::set<std::string> ours;
    {
        std::ifstream in(into / NOTE);
        for (std::string line; std::getline(in, line);) {
            if (!line.empty()) {
                ours.insert(line);
            }
        }
    }
    std::set<std::string> now;
    for (const std::string& name : ours) {
        if (!found.contains(name) && (name == "bios.rom" || name.starts_with("2608_"))) {
            fs::remove(into / name, error);
        }
    }
    for (const auto& [name, file] : found) {
        const fs::path to = into / name;
        if (fs::exists(to, error) && !ours.contains(name)) {
            continue; // the user's own
        }
        fs::create_directories(into, error);
        if ((fs::exists(to, error) && Bytes(to) == Bytes(file)) || Put(file, to)) {
            now.insert(name);
        }
    }
    if (now.empty()) {
        fs::remove(into / NOTE, error);
    } else if (now != ours) {
        std::ofstream out(into / NOTE);
        for (const std::string& name : now) {
            out << name << '\n';
        }
    }
    return fs::file_size(into / "bios.rom", error) == BIOS_SIZE && !error;
}
