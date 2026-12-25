// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "dict/zip_reader.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <zlib.h>
#ifdef READER_LIBDEFLATE
#include <libdeflate.h>
#include <memory>
#endif

namespace Dict {

namespace {

std::uint16_t U16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::uint32_t U32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint64_t U64(const std::uint8_t* p) {
    return static_cast<std::uint64_t>(U32(p)) | (static_cast<std::uint64_t>(U32(p + 4)) << 32);
}

constexpr std::uint32_t EndSignature = 0x06054b50;
constexpr std::uint32_t End64Signature = 0x06064b50;
constexpr std::uint32_t End64LocatorSignature = 0x07064b50;
constexpr std::uint32_t CentralSignature = 0x02014b50;
constexpr std::uint32_t LocalSignature = 0x04034b50;

} // namespace

bool ZipArchive::Open(const std::string& path, std::string& error) {
    entries.clear();
    by_name.clear();
    MappedFile::NewRead();
    if (!file.Open(path)) {
        error = "Couldn't open the file";
        return false;
    }
    const std::uint64_t size = file.Size();
    if (size < 22) {
        error = "This file isn't a zip file";
        return false;
    }
    // The end record is the last thing in the file, before a comment of at most 64 kB.
    std::uint64_t end = std::numeric_limits<std::uint64_t>::max();
    const std::uint64_t lowest = size > 22 + 65535 ? size - 22 - 65535 : 0;
    const std::uint8_t* tail = file.At(lowest, static_cast<std::size_t>(size - lowest));
    for (std::uint64_t at = size - 22 + 1; at-- > lowest;) {
        const std::uint8_t* record = tail + (at - lowest);
        if (U32(record) == EndSignature && at + 22 + U16(record + 20) == size) {
            end = at;
            break;
        }
    }
    if (end == std::numeric_limits<std::uint64_t>::max()) {
        error = "This file isn't a complete zip file (it may not have finished downloading)";
        return false;
    }
    const std::uint8_t* last = tail + (end - lowest);
    std::uint64_t count = U16(last + 10);
    bool count_is_whole = false; // the 16-bit count of an archive without a ZIP64 record may have wrapped
    std::uint64_t directory_size = U32(last + 12);
    std::uint64_t directory = U32(last + 16);
    const std::uint8_t* locator = end >= 20 ? file.At(end - 20, 20) : nullptr;
    if (locator != nullptr && U32(locator) == End64LocatorSignature) {
        const std::uint64_t end64 = U64(locator + 8);
        const std::uint8_t* whole = end64 <= size && size - end64 >= 56 ? file.At(end64, 56) : nullptr;
        if (whole != nullptr && U32(whole) == End64Signature) {
            count = U64(whole + 32);
            count_is_whole = true;
            directory_size = U64(whole + 40);
            directory = U64(whole + 48);
        }
    }
    if (directory > size || directory_size > size - directory) {
        error = "This zip file is damaged";
        return false;
    }
    entries.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(count, 1u << 22)));
    // Offsets in the directory from here on.
    const std::uint8_t* base = file.At(directory, static_cast<std::size_t>(directory_size));
    std::uint64_t at = 0;
    const std::uint64_t stop = directory_size;
    std::uint64_t records = 0; // every record of the directory, folders too
    while (stop - at >= 46 && U32(base + at) == CentralSignature) {
        const std::uint8_t* h = base + at;
        Entry entry;
        entry.method = U16(h + 10);
        entry.crc = U32(h + 16);
        entry.compressed_size = U32(h + 20);
        entry.size = U32(h + 24);
        const std::uint16_t name_length = U16(h + 28);
        const std::uint16_t extra_length = U16(h + 30);
        const std::uint16_t comment_length = U16(h + 32);
        entry.header_offset = U32(h + 42);
        const std::uint64_t header_rest = static_cast<std::uint64_t>(name_length) + extra_length + comment_length;
        if (header_rest > stop - at - 46) {
            break;
        }
        entry.name.assign(reinterpret_cast<const char*>(h + 46), name_length);
        // ZIP64: the sizes and the offset that did not fit are in an extra field, in this order.
        const std::uint8_t* extra = h + 46 + name_length;
        for (std::uint32_t e = 0; e + 4 <= extra_length;) {
            const std::uint16_t id = U16(extra + e);
            const std::uint16_t length = U16(extra + e + 2);
            if (length > extra_length - e - 4u) {
                break;
            }
            if (id == 0x0001) {
                const std::uint8_t* v = extra + e + 4;
                const std::uint8_t* v_end = v + length;
                if (entry.size == 0xFFFFFFFF && v + 8 <= v_end) {
                    entry.size = U64(v);
                    v += 8;
                }
                if (entry.compressed_size == 0xFFFFFFFF && v + 8 <= v_end) {
                    entry.compressed_size = U64(v);
                    v += 8;
                }
                if (entry.header_offset == 0xFFFFFFFF && v + 8 <= v_end) {
                    entry.header_offset = U64(v);
                }
            }
            e += 4u + length;
        }
        if (!entry.name.empty() && entry.name.back() != '/') {
            entries.push_back(std::move(entry));
        }
        at += 46u + header_rest;
        ++records;
    }
    // The directory must hold as many records as the end record says. A directory that stops
    // early (a damaged record, a file cut short) would otherwise pass for a smaller archive.
    if (count_is_whole ? records != count : (records & 0xFFFF) != count) {
        error = "This zip file is damaged. Download it again";
        return false;
    }
    by_name.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        by_name[entries[i].name] = i; // a name given twice: the last one
    }
    return true;
}

const ZipArchive::Entry* ZipArchive::Find(const std::string& name) const {
    const auto found = by_name.find(name);
    return found != by_name.end() ? &entries[found->second] : nullptr;
}

void ZipArchive::Ahead(const std::vector<std::string>& names) const {
    constexpr std::uint64_t Most = 32 * 1024 * 1024;
    // A local header is 30 bytes, the name and an extra field, which is a few dozen bytes long.
    constexpr std::uint64_t HeaderRoom = 512;
    std::uint64_t from = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t to = 0;
    std::uint64_t used = 0;
    for (const std::string& name : names) {
        if (const Entry* entry = Find(name);
            entry != nullptr && entry->header_offset <= file.Size() && entry->compressed_size <= Most) {
            const std::uint64_t whole = entry->compressed_size + entry->name.size() + HeaderRoom;
            from = std::min(from, entry->header_offset);
            to = std::max(to, std::min<std::uint64_t>(file.Size(), entry->header_offset + whole));
            used += whole;
        }
    }
    // Entries spread over the archive are read one by one, as they are without this.
    const bool together = to > from && to - from <= Most && to - from <= 2 * used;
    file.Ahead(together ? from : 0, together ? static_cast<std::size_t>(to - from) : 0);
}

bool ZipArchive::ChecksumMatches(const Entry& entry, const std::string& bytes) {
    // zlib counts in 32 bits: a large entry goes through in pieces.
    uLong crc = crc32(0L, Z_NULL, 0);
    constexpr std::size_t Piece = std::size_t{1} << 30;
    for (std::size_t at = 0; at < bytes.size(); at += Piece) {
        crc = crc32(crc, reinterpret_cast<const Bytef*>(bytes.data() + at),
                    static_cast<uInt>(std::min(Piece, bytes.size() - at)));
    }
    return static_cast<std::uint32_t>(crc) == entry.crc;
}

bool ZipArchive::Read(const Entry& entry, std::string& out) const {
    out.clear();
    MappedFile::NewRead();
    const std::uint64_t size = file.Size();
    if (entry.header_offset > size || size - entry.header_offset < 30) {
        return false;
    }
    const std::uint8_t* h = file.At(entry.header_offset, 30);
    if (U32(h) != LocalSignature) {
        return false;
    }
    const std::uint64_t local_rest = static_cast<std::uint64_t>(U16(h + 26)) + U16(h + 28);
    if (local_rest > size - entry.header_offset - 30) {
        return false;
    }
    const std::uint64_t data_at = entry.header_offset + 30 + local_rest;
    if (entry.compressed_size > size - data_at) {
        return false;
    }
    constexpr std::uint64_t MaxEntryBytes = 2ull * 1024 * 1024 * 1024;
    const std::uint64_t max_allowed =
        std::min<std::uint64_t>(MaxEntryBytes, std::numeric_limits<std::size_t>::max());
    const std::uint8_t* data = file.At(data_at, static_cast<std::size_t>(entry.compressed_size));
    if (entry.method == 0) {
        if (entry.compressed_size > max_allowed) {
            return false;
        }
        out.assign(reinterpret_cast<const char*>(data), static_cast<std::size_t>(entry.compressed_size));
        if (!ChecksumMatches(entry, out)) {
            out.clear();
            return false;
        }
        return true;
    }
    if (entry.method != 8 || entry.size > max_allowed) {
        return false;
    }
    out.resize(static_cast<std::size_t>(entry.size));
#ifdef READER_LIBDEFLATE
    // The same rule as below, with a library that is faster and needs the whole entry at once.
    const std::unique_ptr<libdeflate_decompressor, decltype(&libdeflate_free_decompressor)> inflater(
        libdeflate_alloc_decompressor(), &libdeflate_free_decompressor);
    const bool inflated = inflater && libdeflate_deflate_decompress(inflater.get(), data, static_cast<std::size_t>(entry.compressed_size),
                                                                    out.data(), out.size(), nullptr) == LIBDEFLATE_SUCCESS;
    if (!inflated) {
        out.clear();
    }
    return inflated;
#else
    z_stream stream{};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
        out.clear();
        return false;
    }
    // zlib counts in 32 bits: a large entry goes through in pieces.
    std::uint64_t in_left = entry.compressed_size;
    std::uint64_t out_left = entry.size;
    std::uint64_t produced = 0;
    stream.next_in = const_cast<Bytef*>(data);
    stream.next_out = reinterpret_cast<Bytef*>(out.data());
    constexpr std::uint64_t Piece = 1u << 30;
    Bytef trailing = 0;
    bool extra_byte = false;
    int status = Z_OK;
    while (status == Z_OK) {
        if (stream.avail_in == 0 && in_left > 0) {
            stream.avail_in = static_cast<uInt>(std::min(in_left, Piece));
            in_left -= stream.avail_in;
        }
        if (stream.avail_out == 0) {
            if (out_left > 0) {
                stream.avail_out = static_cast<uInt>(std::min(out_left, Piece));
                out_left -= stream.avail_out;
            } else {
                // Allow deflate to consume the final end-of-block bits and flag any overflow byte.
                stream.next_out = &trailing;
                stream.avail_out = 1;
                extra_byte = true;
            }
        }
        const uInt out_before = stream.avail_out;
        status = inflate(&stream, Z_NO_FLUSH);
        const uInt made = out_before - stream.avail_out;
        if (extra_byte && made > 0) {
            status = Z_DATA_ERROR;
            break;
        }
        produced += made;
        if (status == Z_BUF_ERROR && stream.avail_in == 0 && in_left == 0) {
            break;
        }
    }
    inflateEnd(&stream);
    // A deflate stream that ends where its entry ends, at exactly the size the directory gives, is
    // whole: a damaged one breaks the stream's own blocks or comes out another length. Its CRC is
    // deliberately not required to match too: some published dictionaries carry a bank that was
    // changed after its CRC was written, and Yomitan, which does not check CRCs, imports them.
    // Requiring it refused those dictionaries in 0.6.6 and 0.7.0. Keep it so: shared/dict/README.md,
    // and the test "Zip: a deflated bank whose recorded CRC is wrong is still read". A stored entry
    // has only its CRC, which ChecksumMatches still checks above.
    const bool whole = status == Z_STREAM_END && produced == entry.size;
    if (!whole) {
        out.clear();
    }
    return whole;
#endif
}

} // namespace Dict
