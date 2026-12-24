// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "files/files.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sha256.h>
#ifdef _WIN32
#include <io.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace Files {

namespace fs = std::filesystem;

fs::path PathOf(std::string_view utf8) {
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

bool Exists(const fs::path& path) {
    std::error_code error;
    return fs::exists(path, error);
}

std::optional<std::string> Read(const fs::path& path) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        return std::nullopt; // a folder opens as a file on some systems
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return in.bad() ? std::nullopt : std::optional(std::move(bytes));
}

bool WriteWhole(const fs::path& path, std::string_view bytes) {
    fs::path part = path;
    part += ".part";
#ifdef _WIN32
    std::FILE* const file = _wfopen(part.c_str(), L"wb");
#else
    std::FILE* const file = std::fopen(part.c_str(), "wb");
#endif
    std::error_code error;
    if (file == nullptr) {
        return false;
    }
    bool written = (bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size()) &&
                   std::fflush(file) == 0;
#ifdef _WIN32
    written = written && _commit(_fileno(file)) == 0;
#else
    written = written && fsync(fileno(file)) == 0;
#endif
    written = std::fclose(file) == 0 && written;
    if (written) {
        fs::rename(part, path, error);
    }
    if (!written || error) {
        fs::remove(part, error);
        return false;
    }
    return true;
}

ProcessLock::ProcessLock([[maybe_unused]] const fs::path& path, [[maybe_unused]] bool wait) {
#ifndef _WIN32
    file = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (file < 0) {
        return;
    }
    int result = 0;
    do {
        result = ::flock(file, wait ? LOCK_EX : LOCK_EX | LOCK_NB);
    } while (result != 0 && errno == EINTR);
    held = result == 0 || errno != EWOULDBLOCK;
#endif
}

ProcessLock::~ProcessLock() {
#ifndef _WIN32
    if (file >= 0) {
        ::close(file); // which lets the lock go
    }
#endif
}

std::string Sha256(std::string_view bytes) {
    sha256_context context{};
    sha256_starts(&context);
    // The routine counts a piece's length in 32 bits.
    for (std::string_view left = bytes; !left.empty();) {
        const std::size_t piece = std::min(left.size(), std::size_t{1} << 30);
        sha256_update(&context, reinterpret_cast<const std::uint8_t*>(left.data()), static_cast<std::uint32_t>(piece));
        left.remove_prefix(piece);
    }
    std::uint8_t digest[32];
    sha256_finish(&context, digest);
    std::string hex;
    for (const std::uint8_t byte : digest) {
        hex += "0123456789abcdef"[byte >> 4];
        hex += "0123456789abcdef"[byte & 15];
    }
    return hex;
}

} // namespace Files
