// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "saves/psp_stick.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <system_error>
#include <vector>
#include "files/files.h"

namespace fs = std::filesystem;

namespace Saves {

namespace {

/// In the inner PSP folder once its saves were looked at: a save the player deletes in the game
/// afterwards is not brought back.
constexpr std::string_view Done = ".furoshiki-moved";
/// A copy being made, beside SAVEDATA, renamed when it is whole.
constexpr std::string_view Part = ".furoshiki-copy";

bool IsPsp(std::string_view name) {
    return name.size() == 3 && (name[0] | 0x20) == 'p' && (name[1] | 0x20) == 's' && (name[2] | 0x20) == 'p';
}

/// `path` without a separator at its end, whose last part would be empty.
fs::path Trimmed(const fs::path& path) {
    return path.has_filename() ? path : path.parent_path();
}

std::vector<fs::path> FoldersIn(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        if (it->is_directory(ignored)) {
            out.push_back(it->path());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

/// The files under `folder`. False when it could not be read whole.
bool FilesUnder(const fs::path& folder, std::vector<fs::path>& out) {
    std::error_code error;
    fs::recursive_directory_iterator it(folder, error), end;
    for (; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        if (it->is_regular_file(ignored)) {
            out.push_back(it->path());
        }
    }
    return !error;
}

std::optional<fs::file_time_type> Newest(const std::vector<fs::path>& files) {
    std::optional<fs::file_time_type> newest;
    for (const fs::path& file : files) {
        std::error_code error;
        const auto when = fs::last_write_time(file, error);
        if (!error && (!newest || when > *newest)) {
            newest = when;
        }
    }
    return newest;
}

/// A new file at `to` with the bytes and the time of `from`.
bool CopyFile(const fs::path& from, const fs::path& to) {
    std::error_code error;
    fs::create_directories(to.parent_path(), error);
    if (!fs::copy_file(from, to, fs::copy_options::none, error) || error) {
        return false;
    }
    // The time says which of two saves is the newer. A file system that refuses it leaves a copy
    // that counts as new, which it is.
    if (const auto when = fs::last_write_time(from, error); !error) {
        fs::last_write_time(to, when, error);
    }
    return true;
}

std::string Now() {
    const std::time_t now = std::time(nullptr);
    std::tm at{};
#ifdef _WIN32
    localtime_s(&at, &now);
#else
    localtime_r(&now, &at);
#endif
    char text[32];
    return std::string(text, std::strftime(text, sizeof(text), "%Y%m%d-%H%M%S", &at));
}

/// The save `from` in the place of `to`. A save there goes to `aside` first, and comes back when
/// the new one cannot take its place.
bool Put(const fs::path& from, const std::vector<fs::path>& files, const fs::path& to, const fs::path& part, const fs::path& aside) {
    std::error_code error;
    fs::remove_all(part, error);
    for (const fs::path& file : files) {
        if (!CopyFile(file, part / file.lexically_relative(from))) {
            fs::remove_all(part, error);
            return false;
        }
    }
    const bool there = Files::Exists(to);
    if (there) {
        fs::create_directories(aside.parent_path(), error);
        fs::rename(to, aside, error);
        if (error) {
            fs::remove_all(part, error);
            return false;
        }
    }
    fs::create_directories(to.parent_path(), error);
    fs::rename(part, to, error);
    if (error) {
        std::error_code ignored;
        if (there) {
            fs::rename(aside, to, ignored);
        }
        fs::remove_all(part, ignored);
        return false;
    }
    return true;
}

} // namespace

bool PspStickIsPspFolder(const fs::path& stick) {
    const auto name = Trimmed(stick).filename().u8string();
    return IsPsp(std::string_view(reinterpret_cast<const char*>(name.data()), name.size()));
}

fs::path PspFolder(const fs::path& stick) {
    return PspStickIsPspFolder(stick) ? Trimmed(stick) : stick / "PSP";
}

std::optional<std::string> PspCopyPath(const fs::path& from, const fs::path& to, std::string_view relative) {
    const bool out_of_psp = PspStickIsPspFolder(from);
    const std::string_view first = relative.substr(0, relative.find('/'));
    if (out_of_psp && (IsPsp(first) || first == PspReplacedFolder || first == Part)) {
        return std::nullopt;
    }
    if (out_of_psp == PspStickIsPspFolder(to)) {
        return std::string(relative);
    }
    if (out_of_psp) {
        // These two are at the root of the stick, whatever its name.
        const bool root = first == "PAUTH" || first == "EXDATA";
        return root ? std::string(relative) : "PSP/" + std::string(relative);
    }
    return std::string(IsPsp(first) && first.size() < relative.size() ? relative.substr(first.size() + 1) : relative);
}

PspRepair RepairPspStick(const fs::path& given) {
    PspRepair out;
    const fs::path stick = Trimmed(given);
    const fs::path inner = stick / "PSP";
    if (!PspStickIsPspFolder(stick) || !Files::Exists(inner) || Files::Exists(inner / Done)) {
        return out;
    }
    const fs::path part = stick / Part;
    const fs::path kept = stick / PspReplacedFolder / Now();
    bool any = false;
    for (const fs::path& save : FoldersIn(inner / "SAVEDATA")) {
        std::vector<fs::path> files, had;
        if (!FilesUnder(save, files)) {
            ++out.failed;
            any = true;
            continue;
        }
        if (files.empty()) {
            continue;
        }
        any = true;
        const fs::path target = stick / "SAVEDATA" / save.filename();
        std::error_code error;
        if (Files::Exists(target) && !FilesUnder(target, had)) {
            ++out.failed;
            continue;
        }
        const auto ours = Newest(files), theirs = Newest(had);
        if (had.empty()) {
            fs::remove(target, error); // an empty folder, or nothing
            if (Put(save, files, target, part, kept / save.filename())) {
                ++out.added;
            } else {
                ++out.failed;
            }
        } else if (!ours || !theirs || *ours <= *theirs + std::chrono::seconds(2)) {
            // Two seconds: how far a FAT card's times may be off. The same save is not "older".
            if (ours && theirs && *ours + std::chrono::seconds(2) < *theirs) {
                ++out.older;
            }
        } else if (Put(save, files, target, part, kept / save.filename())) {
            ++out.replaced;
            out.kept = kept;
        } else {
            ++out.failed;
        }
    }
    // What a game installed (PSP/GAME) and the rest: only where the core has no such file.
    std::vector<fs::path> others;
    if (!FilesUnder(inner, others)) {
        ++out.failed;
    }
    for (const fs::path& file : others) {
        const fs::path relative = file.lexically_relative(inner);
        if (*relative.begin() == fs::path("SAVEDATA")) {
            continue;
        }
        any = true;
        const fs::path target = stick / relative;
        std::error_code error;
        if (Files::Exists(target)) {
            continue;
        }
        fs::remove_all(part, error);
        if (CopyFile(file, part)) {
            fs::create_directories(target.parent_path(), error);
            fs::rename(part, target, error);
            if (!error) {
                continue;
            }
        }
        fs::remove_all(part, error);
        ++out.failed;
    }
    if (any && out.failed == 0) {
        (void)Files::WriteWhole(inner / Done, {});
    }
    return out;
}

} // namespace Saves
