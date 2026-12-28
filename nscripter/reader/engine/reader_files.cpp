// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader_files.h"

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <string_view>
#include <unordered_map>

namespace {

namespace fs = std::filesystem;

std::mutex g_mutex;
fs::path g_game, g_saves;

/// The files of each folder of the game that was looked in, by their names in small letters. The
/// game's folder does not change while it is played.
std::unordered_map<std::string, std::unordered_map<std::string, std::string>> g_folders;

fs::path FromUtf8(std::string_view text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

std::string ToUtf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::string Lower(std::string_view text) {
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return lower;
}

struct Place {
    bool known = false; ///< the path is under one of the two names
    bool saves = false;
    std::vector<std::string> parts;
};

Place Split(std::string_view path) {
    Place place;
    if (path.starts_with(ReaderGameFolder) || path.starts_with(ReaderSaveFolder)) {
        place.known = true;
        place.saves = path.starts_with(ReaderSaveFolder);
        path.remove_prefix(2);
    }
    std::string part;
    const auto end_part = [&] {
        if (!part.empty() && part != ".") {
            place.parts.push_back(part);
        }
        part.clear();
    };
    for (const char c : path) {
        if (c == '/' || c == '\\') {
            end_part();
        } else {
            part.push_back(c);
        }
    }
    end_part();
    // A script has no business outside the two folders.
    if (std::find(place.parts.begin(), place.parts.end(), "..") != place.parts.end()) {
        place.parts.clear();
    }
    return place;
}

const std::unordered_map<std::string, std::string>& Listing(const fs::path& folder) {
    const std::string key = ToUtf8(folder);
    const auto known = g_folders.find(key);
    if (known != g_folders.end()) {
        return known->second;
    }
    auto& names = g_folders[key];
    std::error_code error;
    for (fs::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        const std::string name = ToUtf8(entry->path().filename());
        names.emplace(Lower(name), name);
    }
    return names;
}

fs::path InSaves(const Place& place) {
    fs::path path = g_saves;
    for (const std::string& part : place.parts) {
        path /= FromUtf8(part);
    }
    return path;
}

/// The real path of a file or folder there is, or an empty one.
fs::path Find(const Place& place) {
    if (!place.known || place.parts.empty()) {
        return {};
    }
    std::error_code error;
    const fs::path written = InSaves(place);
    if (fs::exists(written, error)) {
        return written;
    }
    if (place.saves) {
        return {};
    }
    fs::path path = g_game;
    for (const std::string& part : place.parts) {
        const auto& names = Listing(path);
        const auto name = names.find(Lower(part));
        if (name == names.end()) {
            return {};
        }
        path /= FromUtf8(name->second);
    }
    return path;
}

FILE* Open(const fs::path& path, const char* mode) {
#ifdef _WIN32
    const std::wstring wide(mode, mode + std::strlen(mode));
    return _wfopen(path.c_str(), wide.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

} // namespace

void ReaderSetFolders(const std::string& game, const std::string& saves) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    g_game = FromUtf8(game);
    g_saves = FromUtf8(saves);
    g_folders.clear();
}

std::string ReaderFindFile(const std::string& path) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    return ToUtf8(Find(Split(path)));
}

FILE* ReaderFopen(const char* path, const char* mode) {
    try {
        const std::lock_guard<std::mutex> lock{g_mutex};
        const Place place = Split(path);
        if (!place.known || place.parts.empty()) {
            return nullptr;
        }
        const bool reads = std::strchr(mode, 'r') != nullptr && std::strchr(mode, '+') == nullptr;
        std::error_code error;
        if (reads) {
            const fs::path found = Find(place);
            return found.empty() || fs::is_directory(found, error) ? nullptr : Open(found, mode);
        }
        const fs::path written = InSaves(place);
        fs::create_directories(written.parent_path(), error);
        return Open(written, mode);
    } catch (const std::exception&) {
        return nullptr;
    }
}

SDL_RWops* ReaderRWFromFile(const char* path, const char* mode) {
    FILE* file = ReaderFopen(path, mode);
    return file != nullptr ? SDL_RWFromFP(file, SDL_TRUE) : nullptr;
}

int ReaderStat(const char* path, struct stat* out) {
    const std::string found = ReaderFindFile(path);
    if (found.empty()) {
        return -1;
    }
#ifdef _WIN32
    struct _stat64 whole {};
    if (_wstat64(FromUtf8(found).c_str(), &whole) != 0) {
        return -1;
    }
    std::memset(out, 0, sizeof *out);
    out->st_mode = whole.st_mode;
    out->st_mtime = static_cast<decltype(out->st_mtime)>(whole.st_mtime);
    return 0;
#else
    return ::stat(found.c_str(), out);
#endif
}

int ReaderMkdir(const char* path, int) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    const Place place = Split(path);
    if (!place.known || place.parts.empty()) {
        return -1;
    }
    std::error_code error;
    fs::create_directories(InSaves(place), error);
    return error ? -1 : 0;
}

bool ReaderReplaceFile(const char* from, const char* to) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    const Place source = Split(from), target = Split(to);
    if (!source.known || !target.known || source.parts.empty() || target.parts.empty()) {
        return false;
    }
    std::error_code error;
    fs::rename(InSaves(source), InSaves(target), error);
    return !error;
}
