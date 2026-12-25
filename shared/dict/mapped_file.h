// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstddef>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>

namespace Dict {

/**
 * A file read whole into the address space: mapped where the system can (POSIX, Windows), so
 * nothing is read until it is used and the system keeps in memory what is; read into memory
 * where it cannot (the PS Vita).
 *
 * Built with READER_DICT_PAGED (WebAssembly, which can map nothing and has 4 GB at most), a file
 * is read a page at a time into one cache that every file shares. There is no Data() then: At and
 * Copy, which every build has, are the only ways in.
 */
class MappedFile {
public:
    MappedFile() = default;
    ~MappedFile();
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
    MappedFile(MappedFile&& other) noexcept;
    MappedFile& operator=(MappedFile&& other) noexcept;

    /// Maps `path` (UTF-8). An empty file is open with no data. False when it cannot be read.
    bool Open(const std::string& path);
    void Close();

    [[nodiscard]] bool IsOpen() const {
        return open;
    }
#ifdef READER_DICT_PAGED
    /// `count` bytes from `offset`, which must be inside the file. They stay where they are until
    /// the next NewRead.
    [[nodiscard]] const std::uint8_t* At(std::uint64_t offset, std::size_t count) const;
    void Copy(std::uint64_t offset, void* to, std::size_t count) const;
    /// Nothing At returned so far is used any more: its memory may be taken for other pages.
    static void NewRead();
    /// Reads `count` bytes from `offset` in one go. At answers from them until the next Ahead, which
    /// a count of 0 only frees. For many small pieces that lie together: each read of a browser's
    /// file is a request to another process.
    void Ahead(std::uint64_t offset, std::size_t count) const;
    /// The most the pages may take, in bytes; the pages that one read needs may go over it.
    static void SetCacheLimit(std::size_t bytes);
    [[nodiscard]] static std::size_t CacheBytes();
#else
    [[nodiscard]] const std::uint8_t* Data() const {
        return data;
    }
    [[nodiscard]] const std::uint8_t* At(std::uint64_t offset, std::size_t) const {
        return data + offset;
    }
    void Copy(std::uint64_t offset, void* to, std::size_t count) const {
        std::memcpy(to, data + offset, count);
    }
    static void NewRead() {}
    void Ahead(std::uint64_t, std::size_t) const {}
#endif
    [[nodiscard]] std::size_t Size() const {
        return size;
    }

private:
    std::size_t size = 0;
    bool open = false;
#ifdef READER_DICT_PAGED
    int fd = -1;
    std::uint32_t id = 0;
#else
    const std::uint8_t* data = nullptr;
    bool mapped = false;
    std::vector<std::uint8_t> copy; // where nothing could be mapped
#ifdef _WIN32
    void* mapping = nullptr;
#endif
#endif
};

} // namespace Dict
