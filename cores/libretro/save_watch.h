// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Tells when a game has written its saves, for a core whose engine writes its save files itself
// with no one place to hear it from: the folder is looked at every two seconds, and a file added,
// taken away or changed since the last look is a write. The core says which folder, and whether
// the folders inside it count.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>

namespace ReaderLibretro {

/// Used from one thread. Throws nothing, so that an engine's C code can call it.
class SaveWatch {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds Between{2};

    explicit SaveWatch(bool subfolders_) : subfolders{subfolders_} {}

    /// A game is about to start: what its folder holds at the next look is not a write.
    void Reset() noexcept {
        last = {};
        known = false;
        next = {};
    }

    /// Whether a save was written since the last look. False where it is too soon to look again,
    /// and at the first look. A folder that is not there yet has no files; one that cannot be read
    /// to its end is looked at again later, against the same files as before.
    bool Changed(const std::filesystem::path& folder, Clock::time_point now = Clock::now()) noexcept {
        if (folder.empty() || now < next) {
            return false;
        }
        next = now + Between;
        Seen seen;
        try {
            if (!Look(folder, seen)) {
                return false;
            }
        } catch (...) {
            return false;
        }
        const bool changed = known && (seen.count != last.count || seen.bytes != last.bytes || seen.newest != last.newest);
        last = seen;
        known = true;
        return changed;
    }

    /// The same for a folder named in UTF-8, as the engines name theirs.
    bool ChangedUtf8(const char* folder) noexcept {
        try {
            const std::string name{folder};
            return Changed(std::filesystem::path{std::u8string{name.begin(), name.end()}});
        } catch (...) {
            return false;
        }
    }

private:
    struct Seen {
        std::size_t count = 0;
        std::uintmax_t bytes = 0;
        std::filesystem::file_time_type newest{};
    };

    template <typename Iterator>
    static bool Walk(const std::filesystem::path& folder, Seen& seen) {
        std::error_code error;
        for (Iterator it{folder, error}, end; !error && it != end; it.increment(error)) {
            if (!it->is_regular_file(error)) {
                error.clear(); // a folder, or a link to nothing
                continue;
            }
            const std::uintmax_t size = it->file_size(error);
            if (error) {
                return false;
            }
            const auto written = it->last_write_time(error);
            if (error) {
                return false;
            }
            seen.newest = seen.count == 0 ? written : std::max(seen.newest, written);
            ++seen.count;
            seen.bytes += size;
        }
        return !error;
    }

    bool Look(const std::filesystem::path& folder, Seen& seen) const {
        std::error_code error;
        if (!std::filesystem::exists(folder, error)) {
            return !error;
        }
        return subfolders ? Walk<std::filesystem::recursive_directory_iterator>(folder, seen)
                          : Walk<std::filesystem::directory_iterator>(folder, seen);
    }

    bool subfolders;
    Seen last;
    bool known = false;
    Clock::time_point next{};
};

} // namespace ReaderLibretro
