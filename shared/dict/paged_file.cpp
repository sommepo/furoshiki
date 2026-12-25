// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// MappedFile where nothing can be mapped and memory is short (READER_DICT_PAGED): pages of the
// files read when they are used, in one cache, the least recently used dropped first. For one
// thread, as WebAssembly without shared memory has.

#ifdef READER_DICT_PAGED

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <list>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "dict/mapped_file.h"

namespace Dict {

namespace {

constexpr std::size_t PageSize = 16 * 1024;

struct Page {
    std::uint64_t key;
    std::uint64_t read; // the NewRead it was last used in
    std::unique_ptr<std::uint8_t[]> bytes;
};

struct Cache {
    std::list<Page> pages; // the most recently used first
    std::unordered_map<std::uint64_t, std::list<Page>::iterator> by_key;
    std::vector<std::unique_ptr<std::uint8_t[]>> copies; // what does not lie in one page
    std::size_t copied = 0;
    std::uint64_t read = 1;
    std::size_t limit = 64 * 1024 * 1024;
    std::uint32_t next_id = 1;
    std::vector<std::uint8_t> ahead; // of the file `ahead_id`, from `ahead_at` on
    std::uint32_t ahead_id = 0;
    std::uint64_t ahead_at = 0;
};

Cache& Shared() {
    static Cache cache;
    return cache;
}

void ReadFrom(int fd, std::uint64_t offset, std::uint8_t* to, std::size_t count) {
    while (count > 0) {
        const ssize_t got = pread(fd, to, count, static_cast<off_t>(offset));
        if (got <= 0) {
            throw std::runtime_error("Couldn't read a dictionary file");
        }
        offset += static_cast<std::uint64_t>(got);
        to += got;
        count -= static_cast<std::size_t>(got);
    }
}

} // namespace

void MappedFile::NewRead() {
    Cache& cache = Shared();
    ++cache.read;
    cache.copies.clear();
    cache.copied = 0;
}

void MappedFile::SetCacheLimit(std::size_t bytes) {
    Shared().limit = bytes;
}

std::size_t MappedFile::CacheBytes() {
    return Shared().pages.size() * PageSize + Shared().copied;
}

MappedFile::~MappedFile() {
    Close();
}

MappedFile::MappedFile(MappedFile&& other) noexcept {
    *this = std::move(other);
}

MappedFile& MappedFile::operator=(MappedFile&& other) noexcept {
    if (this != &other) {
        Close();
        fd = std::exchange(other.fd, -1);
        id = std::exchange(other.id, 0);
        size = std::exchange(other.size, 0);
        open = std::exchange(other.open, false);
    }
    return *this;
}

void MappedFile::Close() {
    if (fd >= 0) {
        ::close(fd);
        // Its pages are never asked for again (ids are not used twice): they go as others come.
    }
    fd = -1;
    id = 0;
    size = 0;
    open = false;
}

bool MappedFile::Open(const std::string& path) {
    Close();
    fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    struct stat info {};
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0 ||
        static_cast<std::uint64_t>(info.st_size) > SIZE_MAX) {
        Close();
        return false;
    }
    size = static_cast<std::size_t>(info.st_size);
    id = Shared().next_id++;
    open = true;
    return true;
}

const std::uint8_t* MappedFile::At(std::uint64_t offset, std::size_t count) const {
    Cache& cache = Shared();
    if (offset > size || count > size - offset) {
        throw std::runtime_error("Read past the end of a dictionary file");
    }
    if (cache.ahead_id == id && offset >= cache.ahead_at && offset - cache.ahead_at <= cache.ahead.size() &&
        count <= cache.ahead.size() - static_cast<std::size_t>(offset - cache.ahead_at)) {
        return cache.ahead.data() + (offset - cache.ahead_at);
    }
    const std::uint64_t number = offset / PageSize;
    const std::size_t inside = static_cast<std::size_t>(offset % PageSize);
    if (count > PageSize - inside) {
        auto bytes = std::make_unique_for_overwrite<std::uint8_t[]>(count);
        if (count > 4 * PageSize) {
            ReadFrom(fd, offset, bytes.get(), count);
        } else {
            for (std::size_t done = 0; done < count;) {
                const std::size_t now = std::min(count - done, PageSize - static_cast<std::size_t>((offset + done) % PageSize));
                std::memcpy(bytes.get() + done, At(offset + done, now), now);
                done += now;
            }
        }
        cache.copied += count;
        cache.copies.push_back(std::move(bytes));
        return cache.copies.back().get();
    }
    const std::uint64_t key = (static_cast<std::uint64_t>(id) << 32) | number;
    if (!cache.pages.empty() && cache.pages.front().key == key) {
        cache.pages.front().read = cache.read;
        return cache.pages.front().bytes.get() + inside;
    }
    if (const auto found = cache.by_key.find(key); found != cache.by_key.end()) {
        cache.pages.splice(cache.pages.begin(), cache.pages, found->second);
        found->second->read = cache.read;
        return found->second->bytes.get() + inside;
    }
    // The memory of the page that was not used for longest, unless this read uses it.
    std::unique_ptr<std::uint8_t[]> bytes;
    while ((cache.pages.size() + 1) * PageSize > cache.limit && !cache.pages.empty() &&
           cache.pages.back().read != cache.read) {
        bytes = std::move(cache.pages.back().bytes);
        cache.by_key.erase(cache.pages.back().key);
        cache.pages.pop_back();
    }
    if (!bytes) {
        bytes = std::make_unique_for_overwrite<std::uint8_t[]>(PageSize);
    }
    const std::uint64_t start = number * PageSize;
    ReadFrom(fd, start, bytes.get(), static_cast<std::size_t>(std::min<std::uint64_t>(PageSize, size - start)));
    cache.pages.push_front(Page{key, cache.read, std::move(bytes)});
    cache.by_key[key] = cache.pages.begin();
    return cache.pages.front().bytes.get() + inside;
}

void MappedFile::Ahead(std::uint64_t offset, std::size_t count) const {
    Cache& cache = Shared();
    cache.ahead_id = 0;
    cache.ahead = {};
    if (count == 0 || offset > size || count > size - offset) {
        return;
    }
    cache.ahead.resize(count);
    ReadFrom(fd, offset, cache.ahead.data(), count);
    cache.ahead_at = offset;
    cache.ahead_id = id;
}

void MappedFile::Copy(std::uint64_t offset, void* to, std::size_t count) const {
    if (offset > size || count > size - offset) {
        throw std::runtime_error("Read past the end of a dictionary file");
    }
    ReadFrom(fd, offset, static_cast<std::uint8_t*>(to), count);
}

} // namespace Dict

#endif // READER_DICT_PAGED
