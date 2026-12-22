// Copyright Azahar Reader fork contributors
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Copies the saves that earlier versions of this core wrote in Azahar's default folder into the
// folder the program gives the core. Standard library only, so that it is tested without Azahar.

#pragma once

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace ReaderCore::OldSaves {

struct Result {
    int copied = 0;  ///< Saves that are now in the new folder too
    int present = 0; ///< Saves left alone, since the new folder has one of its own
    int failed = 0;  ///< Saves that could not be copied; tried again at the next start
};

namespace Detail {
namespace fs = std::filesystem;

inline std::vector<fs::path> Entries(const fs::path& folder) {
    std::vector<fs::path> found;
    std::error_code error;
    for (fs::directory_iterator walk{folder, error}, end; !error && walk != end;
         walk.increment(error)) {
        found.push_back(walk->path());
    }
    return found;
}

/// A file, or a folder with everything in it, with the times of its files.
inline bool CopyAll(const fs::path& from, const fs::path& to) {
    std::error_code error;
    const fs::file_status status = fs::symlink_status(from, error);
    if (error) {
        return false;
    }
    if (fs::is_regular_file(status)) {
        if (!fs::copy_file(from, to, fs::copy_options::none, error) || error) {
            return false;
        }
        const auto time = fs::last_write_time(from, error);
        if (!error) {
            fs::last_write_time(to, time, error);
        }
        return true;
    }
    if (!fs::is_directory(status)) {
        return true;
    }
    fs::create_directories(to, error);
    if (error) {
        return false;
    }
    fs::directory_iterator walk{from, error}, end;
    while (!error && walk != end) {
        if (!CopyAll(walk->path(), to / walk->path().filename())) {
            return false;
        }
        walk.increment(error);
    }
    return !error;
}

/// One save, whole or not at all: it is copied to `coming` and then renamed into its place, so the
/// files of two saves are never mixed. `coming` is a short path: Windows limits a path's length.
inline void CopyOne(const fs::path& from, const fs::path& to, const fs::path& coming, Result& result) {
    std::error_code error;
    if (fs::is_directory(from, error) && Entries(from).empty()) {
        return;
    }
    const bool taken = fs::exists(to, error);
    if (error || (taken && !(fs::is_directory(to, error) && fs::is_empty(to, error)))) {
        error ? ++result.failed : ++result.present;
        return;
    }
    fs::create_directories(to.parent_path(), error);
    fs::remove_all(coming, error); // left by a copy that was cut short
    bool done = CopyAll(from, coming);
    if (done && taken) {
        done = fs::remove(to, error) && !error; // removes an empty folder only
    }
    if (done) {
        fs::rename(coming, to, error);
        done = !error;
    }
    if (!done) {
        fs::remove_all(coming, error);
    }
    done ? ++result.copied : ++result.failed;
}

/// Every `<folder>/<high>/<low>[/<last>]`, as title and extra data folders are laid out.
inline void CopyByTitle(const fs::path& from, const fs::path& to, const char* last,
                        const fs::path& coming, Result& result) {
    std::error_code error;
    for (const fs::path& high : Entries(from)) {
        for (const fs::path& low : Entries(high)) {
            const fs::path under = fs::path{high.filename()} / low.filename();
            const fs::path source = *last != '\0' ? from / under / last : from / under;
            if (fs::exists(source, error)) {
                CopyOne(source, *last != '\0' ? to / under / last : to / under, coming, result);
            }
        }
    }
}
} // namespace Detail

/// Copies each game's saves, the extra data and the console's own data from `from` to `to`, two
/// Azahar user folders. Nothing in `from` is changed, and nothing that `to` has is replaced. A
/// note in `to` says that it was done, so that a save deleted later does not come back.
inline Result Copy(const std::filesystem::path& from, const std::filesystem::path& to) {
    namespace fs = std::filesystem;
    Result result;
    std::error_code error;
    const fs::path note = to / "old-saves-copied.txt";
    if (!fs::is_directory(from, error) || fs::exists(note, error) ||
        fs::equivalent(from, to, error)) {
        return result;
    }
    const fs::path coming = to / "copying";
    const fs::path card = fs::path{"sdmc"} / "Nintendo 3DS";
    for (const fs::path& system : Detail::Entries(from / card)) {
        for (const fs::path& sd : Detail::Entries(system)) {
            const fs::path at = card / system.filename() / sd.filename();
            Detail::CopyByTitle(from / at / "title", to / at / "title", "data", coming, result);
            Detail::CopyByTitle(from / at / "extdata", to / at / "extdata", "", coming, result);
        }
    }
    const fs::path memory = fs::path{"nand"} / "data";
    for (const fs::path& system : Detail::Entries(from / memory)) {
        const fs::path at = memory / system.filename();
        Detail::CopyByTitle(from / at / "extdata", to / at / "extdata", "", coming, result);
        for (const fs::path& save : Detail::Entries(from / at / "sysdata")) {
            Detail::CopyOne(save, to / at / "sysdata" / save.filename(), coming, result);
        }
    }
    for (const fs::path& file : Detail::Entries(from / "sysdata")) {
        Detail::CopyOne(file, to / "sysdata" / file.filename(), coming, result);
    }
    if (result.failed == 0) {
        fs::create_directories(to, error);
        std::ofstream{note} << "The 3DS saves of an earlier version were copied here.\n";
    }
    return result;
}

} // namespace ReaderCore::OldSaves
