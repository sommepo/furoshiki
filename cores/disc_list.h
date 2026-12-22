// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace ReaderCore {

/**
 * The discs of the running game, for a core whose emulator knows only the disc that is in: the one
 * the game was started with, then those added (disc_add), in that order. Adding one does not put it
 * in: the emulator changes discs only when disc_insert asks. Any thread.
 */
class DiscList {
public:
    /// A game starts with `file` as its only disc.
    void Start(std::string file) {
        std::scoped_lock lock{mutex};
        files.clear();
        if (!file.empty()) {
            files.push_back(std::move(file));
        }
    }

    /// Adds a disc; its index, the one it has already when it is in the list, -1 when there is no such file.
    int32_t Add(const std::string& file) {
        std::error_code error;
        if (file.empty() || !std::filesystem::exists(std::filesystem::u8path(file), error)) {
            return -1;
        }
        std::scoped_lock lock{mutex};
        const auto found = std::find(files.begin(), files.end(), file);
        if (found != files.end()) {
            return static_cast<int32_t>(found - files.begin());
        }
        files.push_back(file);
        return static_cast<int32_t>(files.size()) - 1;
    }

    [[nodiscard]] uint32_t Count() const {
        std::scoped_lock lock{mutex};
        return static_cast<uint32_t>(files.size());
    }

    /// The file of disc `index`, empty when there is none.
    [[nodiscard]] std::string File(int32_t index) const {
        std::scoped_lock lock{mutex};
        return index >= 0 && static_cast<std::size_t>(index) < files.size() ? files[index] : std::string{};
    }

    /// The index of `file`, -1 when it is not in the list.
    [[nodiscard]] int32_t Find(const std::string& file) const {
        std::scoped_lock lock{mutex};
        const auto found = std::find(files.begin(), files.end(), file);
        return found != files.end() ? static_cast<int32_t>(found - files.begin()) : -1;
    }

    /// Disc `index`'s name: its file's, without the folder and the ending.
    [[nodiscard]] std::string Label(int32_t index) const {
        const std::string file = File(index);
        const std::size_t slash = file.find_last_of("/\\");
        const std::string name = slash == std::string::npos ? file : file.substr(slash + 1);
        const std::size_t dot = name.find_last_of('.');
        return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
    }

private:
    mutable std::mutex mutex;
    std::vector<std::string> files;
};

} // namespace ReaderCore
