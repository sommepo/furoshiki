// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Files for the plain C++ modules under shared/. Paths are UTF-8, on Windows too.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Files {

[[nodiscard]] std::filesystem::path PathOf(std::string_view utf8);

/// Whether there is a file or a folder at `path`. False when that cannot be told.
[[nodiscard]] bool Exists(const std::filesystem::path& path);

/// A whole file, or nothing when it cannot be read.
[[nodiscard]] std::optional<std::string> Read(const std::filesystem::path& path);

/// Writes a new file beside `path`, on the disk before it takes `path`'s place, so that `path` is
/// never half written. False when it could not; `path` is then as it was.
[[nodiscard]] bool WriteWhole(const std::filesystem::path& path, std::string_view bytes);

/// A lock between processes, on a file made for it: Android's app and its game and search processes
/// change the same folders. It is held until the object goes. Nothing on Windows, where one program
/// has the folders, nor where the file cannot be made. Within a process use a mutex as well.
class ProcessLock {
public:
    /// Waits for the lock; with `wait` false it only tries (Held).
    explicit ProcessLock(const std::filesystem::path& file, bool wait = true);
    ~ProcessLock();
    ProcessLock(const ProcessLock&) = delete;
    ProcessLock& operator=(const ProcessLock&) = delete;

    /// False when another process has it.
    [[nodiscard]] bool Held() const { return held; }

private:
    int file = -1;
    bool held = true;
};

/// SHA-256 in lower-case hex.
[[nodiscard]] std::string Sha256(std::string_view bytes);

} // namespace Files
