// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// front.h: a game's disks and the machine's start and end.
//
// PC-98 games save on their own disks. The game plays on copies in the saves folder
// (PC-98/<game ID>), made when it is first started, so the files in the library stay as they are.

#include "front.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "bios_files.h"
#include "identify/pc98.h"
#include "library/discs.h"
#include "text_screen.h"

extern "C" {
#include <compiler.h>
#include <dosio.h>
#include <pccore.h>

int np2_main(int argc, char* argv[]);
int np2_end(void);
extern unsigned int np2_main_disk_images_count;
extern const unsigned char reader_font_data[], reader_font_end[];
}

namespace fs = std::filesystem;

namespace {

std::string g_id, g_title, g_folder, g_error, g_disk;
bool g_runs = false;

fs::path PathOf(const std::string& utf8) {
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string Utf8(const fs::path& path) {
    return Identify::PcGame::Utf8(path);
}

/// Copies a file so that one stopped halfway is never taken for the whole.
bool Copy(const fs::path& from, const fs::path& to) {
    fs::path part = to;
    part += ".part";
    std::error_code error, ignored;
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

/// The copy of a disk in the game's folder, made when there is none.
std::string Playable(const std::string& disk) {
    std::error_code error;
    const fs::path from = PathOf(disk), to = PathOf(g_folder) / from.filename();
    if (fs::exists(to, error)) {
        return Utf8(to);
    }
    fs::create_directories(to.parent_path(), error);
    if (!Copy(from, to)) {
        g_error = "The game's disk could not be copied to the saves folder. There may not be enough free space.";
        return {};
    }
    return Utf8(to);
}

/// The disks named in a list (.m3u), or the disk with those beside it that differ only in "(Disk N)".
std::vector<std::string> DisksOf(const std::string& game) {
    const fs::path file = PathOf(game);
    std::vector<std::string> disks;
    if (Identify::Pc98::TypeOf(file) == "m3u") {
        std::ifstream in(file);
        for (std::string line; std::getline(in, line);) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
                line.pop_back();
            }
            if (!line.empty() && line[0] != '#') {
                const fs::path named = PathOf(line);
                disks.push_back(Utf8(named.is_absolute() ? named : file.parent_path() / named));
            }
        }
        return disks;
    }
    if (!Identify::Pc98::IsFloppy(Identify::Pc98::TypeOf(file))) {
        return {game};
    }
    std::error_code error;
    std::vector<std::string> beside;
    for (fs::directory_iterator entry(file.parent_path(), error), end; !error && entry != end; entry.increment(error)) {
        const std::string name = Utf8(entry->path().filename());
        if (Library::DiscNumber(name) > 0 && Library::DiscGroupKey(name) == Library::DiscGroupKey(Utf8(file.filename()))) {
            beside.push_back(name);
        }
    }
    if (beside.size() < 2) {
        return {game};
    }
    std::sort(beside.begin(), beside.end(),
              [](const std::string& a, const std::string& b) { return Library::DiscNumber(a) < Library::DiscNumber(b); });
    for (const std::string& name : beside) {
        disks.push_back(Utf8(file.parent_path() / PathOf(name)));
    }
    return disks;
}

/// The font, where NP2kai looks for it. A font that the user put there is kept.
bool WriteFont(const fs::path& folder) {
    const fs::path file = folder / "font.bmp";
    std::error_code error;
    fs::create_directories(folder, error);
    if (fs::exists(file, error)) {
        return true;
    }
    fs::path part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out.write(reinterpret_cast<const char*>(reader_font_data), reader_font_end - reader_font_data);
        if (!out.flush()) {
            return false;
        }
    }
    fs::rename(part, file, error);
    return !error;
}

} // namespace

void (*ReaderFrame)(int width, int height) = nullptr;

int ReaderStart(const char* game, const char* saves, const char* system) {
    g_error.clear();
    g_id.clear();
    try {
        const std::vector<std::string> disks = DisksOf(game);
        Identify::Pc98::Game found;
        if (!disks.empty()) {
            found = Identify::Pc98::GameOf(PathOf(disks.front()));
        }
        if (found.id.empty()) {
            g_error = "This file is not a PC-98 disk that can be played.";
            return -1;
        }
        g_id = found.id;
        g_title = found.title;
        g_folder = Utf8(PathOf(saves) / "PC-98" / PathOf(g_id));
        if (!WriteFont(PathOf(system) / "np2kai")) {
            g_error = "The PC-98's font could not be written to the system folder.";
            return -1;
        }
        ReaderPlaceBios(PathOf(game), PathOf(system) / "np2kai");
        std::vector<std::unique_ptr<char[]>> words;
        std::vector<char*> arguments;
        const auto add = [&](const std::string& word) {
            if (word.empty() || word.size() >= MAX_PATH) {
                return false;
            }
            words.push_back(std::make_unique<char[]>(MAX_PATH));
            std::memcpy(words.back().get(), word.c_str(), word.size() + 1);
            arguments.push_back(words.back().get());
            return true;
        };
        add("np2kai");
        for (const std::string& disk : disks) {
            if (!add(Playable(disk))) {
                return -1;
            }
        }
        ReaderTextReset();
        ReaderInputReset();
        dosio_init();
        np2_main_disk_images_count = 0;
        if (np2_main(static_cast<int>(arguments.size()), arguments.data()) != SUCCESS) {
            g_error = "The PC-98 could not be started.";
            return -1;
        }
        g_runs = true;
        return 0;
    } catch (const std::exception& error) {
        g_error = std::string("The game's disks could not be read: ") + error.what();
        return -1;
    }
}

const char* ReaderDisk(const char* path) {
    try {
        g_disk = Playable(path);
    } catch (const std::exception&) {
        g_disk.clear();
    }
    return g_disk.empty() || g_disk.size() >= MAX_PATH ? nullptr : g_disk.c_str();
}

void ReaderStop(void) {
    if (g_runs) {
        ReaderInputReset();
        np2_end();
        g_runs = false;
    }
    ReaderTextReset();
    g_id.clear();
    g_title.clear();
    g_folder.clear();
}

const char* ReaderGameId(void) {
    return g_id.c_str();
}
const char* ReaderGameTitle(void) {
    return g_title.c_str();
}
const char* ReaderGameFolder(void) {
    return g_folder.c_str();
}
const char* ReaderStartError(void) {
    return g_error.c_str();
}
