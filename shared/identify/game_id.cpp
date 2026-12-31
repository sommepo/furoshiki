// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "game_id.h"

#include "catsystem2.h"
#include "siglus.h"
#include "kirikiri.h"
#include "nscripter.h"
#include "pc98.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <libchdr/chd.h>
#include <zlib.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace Identify {

namespace {

using Bytes = std::vector<uint8_t>;

constexpr uint32_t SectorBytes = 2048;
/// How far a directory or a small file is read: enough for any game's root folder and its
/// PARAM.SFO or SYSTEM.CNF, short of a damaged image sending the reader through gigabytes.
constexpr uint32_t MostSectors = 64;

// ---- Files with UTF-8 names ----

struct FileCloser {
    void operator()(std::FILE* file) const {
        if (file != nullptr) {
            std::fclose(file);
        }
    }
};
using FilePtr = std::shared_ptr<std::FILE>;

std::filesystem::path PathOf(const std::string& utf8) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

std::string Utf8Of(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

FilePtr Open(const std::string& utf8) {
#ifdef _WIN32
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (length <= 0) {
        return {};
    }
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide.data(), length);
    std::FILE* file = _wfopen(wide.c_str(), L"rb");
#else
    std::FILE* file = std::fopen(utf8.c_str(), "rb");
#endif
    return file != nullptr ? FilePtr(file, FileCloser{}) : FilePtr();
}

bool Seek(std::FILE* file, uint64_t offset) {
#ifdef _WIN32
    return _fseeki64(file, static_cast<__int64>(offset), SEEK_SET) == 0;
#else
    return fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
}

uint64_t SizeOf(std::FILE* file) {
#ifdef _WIN32
    if (_fseeki64(file, 0, SEEK_END) != 0) {
        return 0;
    }
    const __int64 size = _ftelli64(file);
#else
    if (fseeko(file, 0, SEEK_END) != 0) {
        return 0;
    }
    const off_t size = ftello(file);
#endif
    return size > 0 ? static_cast<uint64_t>(size) : 0;
}

bool ReadAt(std::FILE* file, uint64_t offset, void* out, size_t size) {
    return Seek(file, offset) && std::fread(out, 1, size, file) == size;
}

uint16_t Le16(const uint8_t* at) {
    return static_cast<uint16_t>(at[0] | at[1] << 8);
}

uint32_t Le32(const uint8_t* at) {
    return static_cast<uint32_t>(at[0]) | static_cast<uint32_t>(at[1]) << 8 | static_cast<uint32_t>(at[2]) << 16 |
           static_cast<uint32_t>(at[3]) << 24;
}

uint64_t Le64(const uint8_t* at) {
    return static_cast<uint64_t>(Le32(at)) | static_cast<uint64_t>(Le32(at + 4)) << 32;
}

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string Upper(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text;
}

bool SameName(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

std::string Trimmed(const char* field, size_t size) {
    std::string text(field, strnlen(field, size));
    while (!text.empty() && (text.back() == ' ' || text.back() == '\0')) {
        text.pop_back();
    }
    return text;
}

std::string Strip(std::string text) {
    const size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) {
        return {};
    }
    const size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(start, end - start + 1);
}

// ---- PARAM.SFO (PSP and Vita) ----

/// A string of a PARAM.SFO, as PPSSPP's and Vita3K's readers take it: up to its first NUL.
std::optional<std::string> SfoValue(const Bytes& data, std::string_view wanted) {
    const size_t size = data.size();
    if (size < 20 || std::memcmp(data.data(), "\0PSF", 4) != 0) {
        return std::nullopt;
    }
    const size_t keys = Le32(&data[8]), values = Le32(&data[12]), count = Le32(&data[16]);
    if (keys >= size || values >= size || 20 + count * 16 > size) {
        return std::nullopt;
    }
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* entry = &data[20 + i * 16];
        const size_t key_at = keys + Le16(entry);
        const size_t length = Le32(entry + 4);
        const size_t value_at = values + Le32(entry + 12);
        if (key_at >= size || value_at > size || length > size - value_at) {
            return std::nullopt;
        }
        const char* key = reinterpret_cast<const char*>(&data[key_at]);
        if (std::string_view(key, strnlen(key, size - key_at)) != wanted) {
            continue;
        }
        if (Le16(entry + 2) == 0x0404) {
            return std::nullopt; // a number, not text
        }
        const char* value = reinterpret_cast<const char*>(&data[value_at]);
        return std::string(value, strnlen(value, length));
    }
    return std::nullopt;
}

bool IsVitaId(const std::string& id) {
    if (id.size() != 9) {
        return false;
    }
    for (size_t i = 0; i < 9; ++i) {
        const char c = id[i];
        if (i < 4 ? !(c >= 'A' && c <= 'Z') : !(c >= '0' && c <= '9')) {
            return false;
        }
    }
    return true;
}

/// A PSP game's PARAM.SFO: DISC_ID and TITLE, as PPSSPP's core reports them.
Result PspOfSfo(const Bytes& sfo, Game& game) {
    const std::optional<std::string> disc = SfoValue(sfo, "DISC_ID");
    if (!disc || disc->empty()) {
        return Result::NotAGame;
    }
    game.console = "psp";
    game.id = *disc;
    game.title = SfoValue(sfo, "TITLE").value_or("");
    return Result::Found;
}

/// A Vita game's param.sfo: TITLE_ID of the form PCSG00488, and TITLE, as Vita3K's core reads them.
Result VitaOfSfo(const Bytes& sfo, Game& game) {
    const std::optional<std::string> id = SfoValue(sfo, "TITLE_ID");
    if (!id || !IsVitaId(*id)) {
        return Result::NotAGame;
    }
    game.console = "psvita";
    game.id = *id;
    game.title = SfoValue(sfo, "TITLE").value_or("");
    return Result::Found;
}

// ---- Discs: tracks of 2048-byte sectors ----

/// One track of a disc, read as its 2048 bytes of user data a sector.
class Track {
public:
    virtual ~Track() = default;
    /// `sector` counts from the track's first sector (its index 1).
    virtual bool Read(uint32_t sector, uint8_t* out) = 0;
};

/// Where a sector's user data begins: a raw sector's by its mode byte (mode 1 at 16, mode 2
/// form 1 at 24), else the fixed place of its format.
enum class Layout { Cooked, Raw, Mode2 };

uint32_t UserOffset(Layout layout, const uint8_t* sector) {
    switch (layout) {
    case Layout::Raw:
        return sector[15] == 2 ? 24 : 16;
    case Layout::Mode2:
        return 8;
    default:
        return 0;
    }
}

class FileTrack final : public Track {
public:
    FileTrack(FilePtr file, uint64_t start, uint32_t sector_size, Layout layout)
        : file_(std::move(file)), start_(start), sector_size_(sector_size), layout_(layout) {}

    bool Read(uint32_t sector, uint8_t* out) override {
        uint8_t raw[2448];
        const uint32_t size = std::min<uint32_t>(sector_size_, sizeof(raw));
        if (!ReadAt(file_.get(), start_ + static_cast<uint64_t>(sector) * sector_size_, raw, size)) {
            return false;
        }
        const uint32_t at = UserOffset(layout_, raw);
        if (at + SectorBytes > size) {
            return false;
        }
        std::memcpy(out, raw + at, SectorBytes);
        return true;
    }

private:
    FilePtr file_;
    uint64_t start_;
    uint32_t sector_size_;
    Layout layout_;
};

struct ChdCloser {
    void operator()(chd_file* chd) const {
        if (chd != nullptr) {
            chd_close(chd);
        }
    }
};

/// A CHD file opened, its hunks read one at a time (a CD's frame is 2448 bytes, a DVD's unit 2048).
class Chd {
public:
    static std::shared_ptr<Chd> Open(const FilePtr& file) {
        chd_file* opened = nullptr;
        if (chd_open_file(file.get(), CHD_OPEN_READ, nullptr, &opened) != CHDERR_NONE) {
            return {};
        }
        auto chd = std::shared_ptr<Chd>(new Chd(file, opened));
        const chd_header* header = chd_get_header(opened);
        static constexpr uint32_t MaxHunkBytes = 16u << 20;
        if (header == nullptr || header->hunkbytes == 0 || header->hunkbytes > MaxHunkBytes) {
            return {};
        }
        chd->total_hunks_ = header->totalhunks;
        chd->hunk_.resize(header->hunkbytes);
        return chd;
    }

    chd_file* get() const { return chd_.get(); }
    uint32_t HunkBytes() const { return static_cast<uint32_t>(hunk_.size()); }

    /// `size` bytes at `offset` into the CHD's data, within one hunk.
    bool Read(uint64_t offset, uint8_t* out, uint32_t size) {
        const uint64_t hunk = offset / hunk_.size();
        const uint32_t at = static_cast<uint32_t>(offset % hunk_.size());
        if (size > hunk_.size() || at > hunk_.size() - size || hunk >= total_hunks_) {
            return false;
        }
        if (hunk != current_) {
            if (chd_read(chd_.get(), static_cast<uint32_t>(hunk), hunk_.data()) != CHDERR_NONE) {
                current_ = UINT64_MAX;
                return false;
            }
            current_ = hunk;
        }
        std::memcpy(out, hunk_.data() + at, size);
        return true;
    }

private:
    Chd(FilePtr file, chd_file* chd) : file_(std::move(file)), chd_(chd) {}

    FilePtr file_; // chd_open_file reads it and never closes it
    std::unique_ptr<chd_file, ChdCloser> chd_;
    Bytes hunk_;
    uint32_t total_hunks_ = 0;
    uint64_t current_ = UINT64_MAX;
};

class ChdTrack final : public Track {
public:
    ChdTrack(std::shared_ptr<Chd> chd, uint64_t first, uint32_t unit, Layout layout)
        : chd_(std::move(chd)), first_(first), unit_(unit), layout_(layout) {}

    bool Read(uint32_t sector, uint8_t* out) override {
        uint8_t raw[2448];
        const uint32_t size = std::min<uint32_t>(unit_, sizeof(raw));
        if (!chd_->Read((first_ + sector) * unit_, raw, size)) {
            return false;
        }
        const uint32_t at = UserOffset(layout_, raw);
        if (at + SectorBytes > size) {
            return false;
        }
        std::memcpy(out, raw + at, SectorBytes);
        return true;
    }

private:
    std::shared_ptr<Chd> chd_;
    uint64_t first_;
    uint32_t unit_;
    Layout layout_;
};

/// A compressed disc image (.cso): "CISO", the frames' size at 16, the version at 20 and the
/// places' shift at 21, then each frame's place in the file. The top bit marks a frame that is
/// stored as it is; the others are raw deflate data.
class CsoTrack final : public Track {
public:
    /// Null for what is no .cso of version 0 or 1 (version 2 mixes in LZ4).
    static std::unique_ptr<Track> Open(const FilePtr& file) {
        uint8_t header[24];
        if (!ReadAt(file.get(), 0, header, sizeof(header)) || std::memcmp(header, "CISO", 4) != 0 || header[20] > 1) {
            return {};
        }
        const uint32_t frame = Le32(header + 16);
        if (frame < SectorBytes || frame > (1u << 20) || (frame & (frame - 1)) != 0 || header[21] > 31) {
            return {};
        }
        return std::unique_ptr<Track>(new CsoTrack(file, Le64(header + 8), frame, header[21]));
    }

    bool Read(uint32_t sector, uint8_t* out) override {
        const uint64_t offset = static_cast<uint64_t>(sector) * SectorBytes;
        if (offset + SectorBytes > size_ || (offset / frame_.size() != current_ && !ReadFrame(offset / frame_.size()))) {
            return false;
        }
        std::memcpy(out, frame_.data() + offset % frame_.size(), SectorBytes);
        return true;
    }

private:
    CsoTrack(FilePtr file, uint64_t size, uint32_t frame, uint8_t shift)
        : file_(std::move(file)), size_(size), shift_(shift), frame_(frame) {}

    bool ReadFrame(uint64_t number) {
        current_ = UINT64_MAX;
        uint8_t places[8];
        if (!ReadAt(file_.get(), 24 + number * 4, places, sizeof(places))) {
            return false;
        }
        const uint64_t start = static_cast<uint64_t>(Le32(places) & 0x7FFFFFFF) << shift_;
        const uint64_t end = static_cast<uint64_t>(Le32(places + 4) & 0x7FFFFFFF) << shift_;
        if ((Le32(places) & 0x80000000) != 0) {
            // The image's last frame may be cut short.
            const size_t stored = static_cast<size_t>(std::min<uint64_t>(frame_.size(), size_ - number * frame_.size()));
            if (!ReadAt(file_.get(), start, frame_.data(), stored)) {
                return false;
            }
        } else {
            // Packed data is no longer than the frame, but for the padding that the shift makes.
            if (end <= start || end - start > frame_.size() + (uint64_t{1} << shift_) || end - start > (2u << 20)) {
                return false;
            }
            Bytes packed(static_cast<size_t>(end - start));
            if (!Seek(file_.get(), start)) {
                return false;
            }
            packed.resize(std::fread(packed.data(), 1, packed.size(), file_.get()));
            z_stream stream{};
            if (packed.empty() || inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
                return false;
            }
            stream.next_in = packed.data();
            stream.avail_in = static_cast<uInt>(packed.size());
            stream.next_out = frame_.data();
            stream.avail_out = static_cast<uInt>(frame_.size());
            const int said = inflate(&stream, Z_FINISH);
            inflateEnd(&stream);
            if (said != Z_STREAM_END) {
                return false;
            }
        }
        current_ = number;
        return true;
    }

    FilePtr file_;
    uint64_t size_;
    uint8_t shift_;
    Bytes frame_;
    uint64_t current_ = UINT64_MAX;
};

/// A disc's data tracks in their order (audio tracks are left out).
struct Disc {
    std::vector<std::unique_ptr<Track>> data;
    bool gd_rom = false; ///< A Dreamcast GD-ROM sheet: its high-density area is the last data track
};

/// What a track's mode in a cue sheet or a CHD says of its sectors; false for audio and for
/// sectors without 2048 bytes of data (mode 2 form 2).
bool LayoutOfMode(std::string mode, uint32_t& sector_size, Layout& layout) {
    mode = Upper(mode);
    if (mode == "AUDIO" || mode == "MODE2_FORM2" || mode == "MODE2/2324") {
        return false;
    }
    if (mode.find("RAW") != std::string::npos || mode.find("/2352") != std::string::npos) {
        sector_size = 2352;
        layout = Layout::Raw;
    } else if (mode == "MODE2" || mode == "MODE2/2336" || mode == "MODE2_FORM_MIX") {
        sector_size = 2336;
        layout = Layout::Mode2;
    } else if (mode.rfind("MODE1", 0) == 0 || mode == "MODE2_FORM1" || mode == "MODE2/2048") {
        sector_size = 2048;
        layout = Layout::Cooked;
    } else {
        return false;
    }
    return true;
}

bool IsSync(const uint8_t* at) {
    static constexpr uint8_t sync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
    return std::memcmp(at, sync, sizeof(sync)) == 0;
}

/// A plain image (.iso, .bin, .img, .mdf): cooked 2048-byte sectors, or raw ones of 2352 (2448
/// with subchannels), told by the sync pattern every raw sector begins with.
std::unique_ptr<Track> PlainTrack(const FilePtr& file) {
    uint8_t head[2448 + 12];
    if (!ReadAt(file.get(), 0, head, 12)) {
        return {};
    }
    if (IsSync(head)) {
        const bool subchannels = ReadAt(file.get(), 2448, head + 2448, 12) && IsSync(head + 2448) &&
                                 !(ReadAt(file.get(), 2352, head, 12) && IsSync(head));
        return std::make_unique<FileTrack>(file, 0, subchannels ? 2448 : 2352, Layout::Raw);
    }
    return std::make_unique<FileTrack>(file, 0, 2048, Layout::Cooked);
}

/// A line's words, a quoted one kept whole ("Track 01.bin").
std::vector<std::string> Words(const std::string& line) {
    std::vector<std::string> words;
    size_t at = 0;
    while (at < line.size()) {
        while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at]))) {
            ++at;
        }
        if (at >= line.size()) {
            break;
        }
        if (line[at] == '"') {
            const size_t end = line.find('"', at + 1);
            words.push_back(line.substr(at + 1, end == std::string::npos ? std::string::npos : end - at - 1));
            at = end == std::string::npos ? line.size() : end + 1;
        } else {
            size_t end = at;
            while (end < line.size() && !std::isspace(static_cast<unsigned char>(line[end]))) {
                ++end;
            }
            words.push_back(line.substr(at, end - at));
            at = end;
        }
    }
    return words;
}

std::optional<std::string> TextOf(const std::string& path, size_t most) {
    const FilePtr file = Open(path);
    if (!file) {
        return std::nullopt;
    }
    std::string text(most, '\0');
    text.resize(std::fread(text.data(), 1, most, file.get()));
    return text;
}

std::vector<std::string> Lines(const std::string& text) {
    std::vector<std::string> lines;
    size_t at = 0;
    while (at <= text.size()) {
        size_t end = text.find_first_of("\r\n", at);
        if (end == std::string::npos) {
            end = text.size();
        }
        lines.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    return lines;
}

/// A file a sheet names, beside the sheet.
std::string Beside(const std::string& sheet, const std::string& name) {
    const std::filesystem::path given = PathOf(name);
    return Utf8Of(given.is_absolute() ? given : PathOf(sheet).parent_path() / given);
}

uint32_t FramesOfMsf(const std::string& msf) {
    unsigned m = 0, s = 0, f = 0;
    if (std::sscanf(msf.c_str(), "%u:%u:%u", &m, &s, &f) != 3) {
        return 0;
    }
    return (m * 60 + s) * 75 + f;
}

/// A cue sheet's data tracks, each from its INDEX 01.
bool OpenCue(const std::string& path, Disc& disc) {
    const std::optional<std::string> text = TextOf(path, 1 << 20);
    if (!text) {
        return false;
    }
    FilePtr file;
    uint32_t sector_size = 0;
    Layout layout = Layout::Cooked;
    bool in_data = false;
    for (const std::string& line : Lines(*text)) {
        const std::vector<std::string> words = Words(line);
        if (words.empty()) {
            continue;
        }
        const std::string keyword = Upper(words[0]);
        if (keyword == "FILE" && words.size() >= 2) {
            file = Open(Beside(path, words[1]));
            in_data = false;
        } else if (keyword == "TRACK" && words.size() >= 3) {
            in_data = LayoutOfMode(words[2], sector_size, layout);
        } else if (keyword == "INDEX" && words.size() >= 3 && words[1] == "01" && in_data && file) {
            disc.data.push_back(std::make_unique<FileTrack>(
                file, static_cast<uint64_t>(FramesOfMsf(words[2])) * sector_size, sector_size, layout));
            in_data = false;
        } else if (keyword == "REM" && words.size() >= 2 && Upper(words[1]) == "HIGH-DENSITY") {
            disc.gd_rom = true;
        }
    }
    return !disc.data.empty();
}

/// A GD-ROM sheet: "3 45000 4 2352 track03.bin 0", type 4 a data track.
bool OpenGdi(const std::string& path, Disc& disc) {
    const std::optional<std::string> text = TextOf(path, 1 << 16);
    if (!text) {
        return false;
    }
    const std::vector<std::string> lines = Lines(*text);
    for (size_t i = 1; i < lines.size(); ++i) {
        const std::vector<std::string> words = Words(lines[i]);
        if (words.size() < 5 || words[2] != "4") {
            continue;
        }
        const uint32_t sector_size = static_cast<uint32_t>(std::strtoul(words[3].c_str(), nullptr, 10));
        const uint64_t offset = words.size() >= 6 ? std::strtoull(words[5].c_str(), nullptr, 10) : 0;
        const FilePtr file = Open(Beside(path, words[4]));
        if (!file || (sector_size != 2048 && sector_size != 2352)) {
            continue;
        }
        disc.data.push_back(std::make_unique<FileTrack>(file, offset, sector_size,
                                                        sector_size == 2352 ? Layout::Raw : Layout::Cooked));
    }
    disc.gd_rom = true;
    return !disc.data.empty();
}

constexpr uint32_t Tag(char a, char b, char c, char d) {
    return static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24 | static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16 |
           static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8 | static_cast<uint32_t>(static_cast<uint8_t>(d));
}

/// A CHD: a CD's or GD-ROM's tracks as chdman lays them out (each padded to a multiple of four
/// frames, a pregap stored where its type begins with V), or a DVD's 2048-byte units.
bool OpenChd(const FilePtr& file, Disc& disc) {
    const std::shared_ptr<Chd> chd = Chd::Open(file);
    if (!chd) {
        return false;
    }
    uint64_t frame = 0;
    for (uint32_t index = 0;; ++index) {
        char meta[256] = {};
        uint32_t length = 0;
        char type[64] = {}, subtype[64] = {}, pgtype[64] = {}, pgsub[64] = {};
        int number = 0, frames = 0, pregap = 0, postgap = 0, pad = -1;
        if (chd_get_metadata(chd->get(), CDROM_TRACK_METADATA2_TAG, index, meta, sizeof(meta) - 1, &length, nullptr,
                             nullptr) == CHDERR_NONE) {
            if (std::sscanf(meta, "TRACK:%d TYPE:%63s SUBTYPE:%63s FRAMES:%d PREGAP:%d PGTYPE:%63s PGSUB:%63s POSTGAP:%d",
                            &number, type, subtype, &frames, &pregap, pgtype, pgsub, &postgap) != 8) {
                return false;
            }
        } else if (chd_get_metadata(chd->get(), GDROM_TRACK_METADATA_TAG, index, meta, sizeof(meta) - 1, &length,
                                    nullptr, nullptr) == CHDERR_NONE ||
                   chd_get_metadata(chd->get(), GDROM_OLD_METADATA_TAG, index, meta, sizeof(meta) - 1, &length,
                                    nullptr, nullptr) == CHDERR_NONE) {
            if (std::sscanf(meta,
                            "TRACK:%d TYPE:%63s SUBTYPE:%63s FRAMES:%d PAD:%d PREGAP:%d PGTYPE:%63s PGSUB:%63s POSTGAP:%d",
                            &number, type, subtype, &frames, &pad, &pregap, pgtype, pgsub, &postgap) != 9) {
                return false;
            }
            disc.gd_rom = true;
        } else if (chd_get_metadata(chd->get(), CDROM_TRACK_METADATA_TAG, index, meta, sizeof(meta) - 1, &length,
                                    nullptr, nullptr) == CHDERR_NONE) {
            if (std::sscanf(meta, "TRACK:%d TYPE:%63s SUBTYPE:%63s FRAMES:%d", &number, type, subtype, &frames) != 4) {
                return false;
            }
        } else {
            break;
        }
        if (frames < 0 || pregap < 0 || chd->HunkBytes() % 2448 != 0) {
            return false;
        }
        const uint64_t stored_pregap = pgtype[0] == 'V' ? static_cast<uint64_t>(pregap) : 0;
        uint32_t sector_size = 0;
        Layout layout = Layout::Cooked;
        if (LayoutOfMode(type, sector_size, layout)) {
            disc.data.push_back(std::make_unique<ChdTrack>(chd, frame + stored_pregap, 2448, layout));
        }
        // CHD aligns every track's stored data to a 4-frame boundary; GD-ROM's PAD is logical
        // trailing padding inside `frames`, not extra stored frames.
        frame += ((static_cast<uint64_t>(frames) + 3) / 4) * 4;
    }
    if (disc.data.empty()) {
        // No tracks: a DVD (chdman createdvd), whose units are its 2048-byte sectors.
        char meta[64];
        uint32_t length = 0;
        const bool dvd = chd_get_metadata(chd->get(), Tag('D', 'V', 'D', ' '), 0, meta, sizeof(meta), &length, nullptr,
                                          nullptr) == CHDERR_NONE;
        if (!dvd || chd->HunkBytes() % SectorBytes != 0) {
            return false;
        }
        disc.data.push_back(std::make_unique<ChdTrack>(chd, 0, SectorBytes, Layout::Cooked));
    }
    return true;
}

// ---- ISO 9660 ----

struct Entry {
    uint32_t extent = 0;
    uint32_t size = 0;
    bool folder = false;
};

class Iso {
public:
    explicit Iso(Track& track) : track_(track) {}

    bool Open() {
        uint8_t sector[SectorBytes];
        for (uint32_t at = 16; at < 32; ++at) {
            if (!track_.Read(at, sector) || std::memcmp(sector + 1, "CD001", 5) != 0 || sector[0] == 0xFF) {
                return false;
            }
            if (sector[0] == 1) {
                root_ = {Le32(sector + 156 + 2), Le32(sector + 156 + 10), true};
                return true;
            }
        }
        return false;
    }

    /// A file or folder by its path ("PSP_GAME/PARAM.SFO"), its names in any letter case.
    std::optional<Entry> Find(std::string_view path) {
        Entry at = root_;
        while (!path.empty()) {
            const size_t slash = path.find('/');
            const std::string_view name = path.substr(0, slash);
            path = slash == std::string_view::npos ? std::string_view() : path.substr(slash + 1);
            const std::optional<Entry> next = InFolder(at, name);
            if (!next) {
                return std::nullopt;
            }
            at = *next;
        }
        return at;
    }

    /// A file's first `most` bytes at most.
    std::optional<Bytes> Read(const Entry& entry, uint32_t most) {
        const uint32_t size = std::min(entry.size, most);
        Bytes out(size);
        uint8_t sector[SectorBytes];
        for (uint32_t done = 0; done < size; done += SectorBytes) {
            if (!track_.Read(entry.extent + done / SectorBytes, sector)) {
                return std::nullopt;
            }
            std::memcpy(out.data() + done, sector, std::min(SectorBytes, size - done));
        }
        return out;
    }

private:
    std::optional<Entry> InFolder(const Entry& folder, std::string_view wanted) {
        if (!folder.folder) {
            return std::nullopt;
        }
        uint8_t sector[SectorBytes];
        const uint32_t sectors = static_cast<uint32_t>(
            std::min<uint64_t>((static_cast<uint64_t>(folder.size) + SectorBytes - 1) / SectorBytes, MostSectors));
        for (uint32_t s = 0; s < sectors; ++s) {
            if (!track_.Read(folder.extent + s, sector)) {
                return std::nullopt;
            }
            for (uint32_t at = 0; at + 33 < SectorBytes && sector[at] != 0;) {
                const uint8_t length = sector[at];
                const uint8_t name_length = sector[at + 32];
                if (length < 34 || at + length > SectorBytes || 33u + name_length > length) {
                    break;
                }
                std::string_view name(reinterpret_cast<const char*>(sector + at + 33), name_length);
                if (const size_t version = name.find(';'); version != std::string_view::npos) {
                    name = name.substr(0, version);
                }
                if (!name.empty() && name.back() == '.') {
                    name.remove_suffix(1);
                }
                if (SameName(name, wanted)) {
                    return Entry{Le32(sector + at + 2), Le32(sector + at + 10), (sector[at + 25] & 2) != 0};
                }
                at += length;
            }
        }
        return std::nullopt;
    }

    Track& track_;
    Entry root_;
};

/// PCSX2's reading of SYSTEM.CNF (the PS2 core's SerialOf): "BOOT2 = cdrom0:\SLPM_663.02;1" is
/// SLPM-66302. Only the first 2048 bytes, as PCSX2 reads them.
std::string Ps2Serial(const std::string& cnf) {
    const std::string text = cnf.substr(0, SectorBytes);
    const size_t boot = text.find("BOOT2");
    if (boot == std::string::npos) {
        return {};
    }
    const size_t end = text.find_first_of("\r\n", boot);
    const std::string line = text.substr(boot, end == std::string::npos ? std::string::npos : end - boot);
    const size_t name_at = line.find_last_of("\\:/");
    if (name_at == std::string::npos) {
        return {};
    }
    std::string name = line.substr(name_at + 1);
    if (const size_t version = name.find(';'); version != std::string::npos) {
        name.resize(version);
    }
    std::string serial;
    for (const char c : name) {
        if (c == '_' || c == '-') {
            serial += '-';
        } else if (c != '.' && c != ' ') {
            serial += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
    }
    return serial;
}

/// DuckStation's reading of SYSTEM.CNF (GetGameCodeForImage): the BOOT line's file name,
/// "cdrom:\SLPS_016.45;1" is SLPS-01645. Every space in the file is passed over, as there.
std::string Ps1Serial(const std::string& cnf) {
    std::vector<std::pair<std::string, std::string>> lines;
    std::pair<std::string, std::string> current;
    bool value = false;
    for (const char ch : cnf) {
        if (ch == '\r' || ch == '\n') {
            if (!current.first.empty()) {
                lines.push_back(std::move(current));
                current = {};
                value = false;
            }
        } else if (ch == ' ' || (ch >= 0x09 && ch <= 0x0D)) {
            continue;
        } else if (ch == '=' && !value) {
            value = true;
        } else {
            (value ? current.second : current.first).push_back(ch);
        }
    }
    if (!current.first.empty()) {
        lines.push_back(std::move(current));
    }
    const auto boot = std::find_if(lines.begin(), lines.end(), [](const auto& line) { return SameName(line.first, "boot"); });
    if (boot == lines.end()) {
        return {};
    }
    std::string code = boot->second;
    if (size_t at = code.rfind('\\'); at != std::string::npos) {
        code.erase(0, at + 1);
    } else if (at = code.rfind(':'); at != std::string::npos) {
        code.erase(0, at + 1);
    }
    if (const size_t at = code.rfind(';'); at != std::string::npos) {
        code.erase(at);
    }
    std::string serial;
    for (const char c : code) {
        if (c == '.') {
            continue;
        }
        serial += c == '_' ? '-' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return serial;
}

/// A Dreamcast disc's IP.BIN at the first sector of a data track: the hardware ID, then the
/// product number at 0x40 and the software's name at 0x80 (Flycast's ip_meta_t).
bool DreamcastOf(Track& track, Game& game) {
    uint8_t sector[SectorBytes];
    if (!track.Read(0, sector) || std::memcmp(sector, "SEGA SEGAKATANA", 15) != 0) {
        return false;
    }
    const std::string product = Trimmed(reinterpret_cast<const char*>(sector + 0x40), 10);
    if (product.empty()) {
        return false;
    }
    game.console = "dc";
    game.id = product;
    game.title = Trimmed(reinterpret_cast<const char*>(sector + 0x80), 128);
    return true;
}


Result IdentifyDisc(Disc& disc, Game& game) {
    // A Dreamcast disc's header is on its last data track (a GD-ROM's high-density area, a
    // CD's second session), which is where Flycast reads it.
    for (auto it = disc.data.rbegin(); it != disc.data.rend(); ++it) {
        if (DreamcastOf(**it, game)) {
            return Result::Found;
        }
    }
    if (disc.gd_rom) {
        return Result::NotAGame;
    }
    Iso iso(*disc.data.front());
    if (!iso.Open()) {
        return Result::NotAGame;
    }
    if (const std::optional<Entry> sfo = iso.Find("PSP_GAME/PARAM.SFO"); sfo && !sfo->folder) {
        if (const std::optional<Bytes> data = iso.Read(*sfo, MostSectors * SectorBytes)) {
            return PspOfSfo(*data, game);
        }
        return Result::NotAGame;
    }
    const std::optional<Entry> cnf = iso.Find("SYSTEM.CNF");
    if (!cnf || cnf->folder) {
        return Result::NotAGame;
    }
    const std::optional<Bytes> data = iso.Read(*cnf, MostSectors * SectorBytes);
    if (!data) {
        return Result::NotAGame;
    }
    const std::string text(data->begin(), data->end());
    if (std::string serial = Ps2Serial(text); !serial.empty()) {
        game = {"ps2", std::move(serial), {}};
        return Result::Found;
    }
    if (std::string serial = Ps1Serial(text); !serial.empty()) {
        game = {"ps1", std::move(serial), {}};
        return Result::Found;
    }
    return Result::NotAGame;
}

// ---- Cartridges ----

/// UTF-16 text as UTF-8, up to its first nul.
std::string Utf8OfUtf16(const char16_t* text, size_t length) {
    std::string out;
    for (size_t i = 0; i < length && text[i] != 0; ++i) {
        uint32_t c = text[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < length && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (text[i + 1] - 0xDC00);
            ++i;
        }
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

/// A 3DS NCCH's program ID at 0x118 of its header, as sixteen capitals (Azahar's GameId).
bool NcchId(std::FILE* file, uint64_t at, Game& game) {
    uint8_t header[0x200];
    if (!ReadAt(file, at, header, sizeof(header)) || std::memcmp(header + 0x100, "NCCH", 4) != 0) {
        return false;
    }
    const uint64_t program = Le64(header + 0x118);
    if (program == 0) {
        return false;
    }
    char id[17];
    std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(program));
    game = {"3ds", id, {}};
    // The title, as Azahar reads it: the English short title of the icon (SMDH, the ExeFS's
    // "icon"), where the NCCH is not encrypted (its flags' NoCrypto bit).
    const uint64_t exefs = at + static_cast<uint64_t>(Le32(header + 0x1A0)) * 0x200;
    uint8_t files[0x200];
    if ((header[0x188 + 7] & 0x04) == 0 || Le32(header + 0x1A0) == 0 || !ReadAt(file, exefs, files, sizeof(files))) {
        return true;
    }
    for (int i = 0; i < 10; ++i) {
        const uint8_t* entry = files + i * 16;
        if (std::memcmp(entry, "icon\0\0\0\0", 8) != 0 || Le32(entry + 12) < 0x2000) {
            continue;
        }
        uint8_t smdh[8 + 0x200 * 2];
        if (ReadAt(file, exefs + 0x200 + Le32(entry + 8), smdh, sizeof(smdh)) && std::memcmp(smdh, "SMDH", 4) == 0) {
            char16_t name[0x40];
            for (size_t c = 0; c < 0x40; ++c) {
                name[c] = static_cast<char16_t>(Le16(smdh + 8 + 0x200 + c * 2)); // [1]: English
            }
            game.title = Utf8OfUtf16(name, 0x40);
        }
        break;
    }
    return true;
}

/// A .3ds or .cci (NCSD: its first partition's NCCH), or a .cxi or a title's .app (an NCCH).
Result Identify3ds(const std::string& path, Game& game) {
    const FilePtr file = Open(path);
    uint8_t header[0x200];
    if (!file || !ReadAt(file.get(), 0, header, sizeof(header))) {
        return Result::NotAGame;
    }
    if (std::memcmp(header + 0x100, "NCSD", 4) == 0) {
        const uint64_t partition = static_cast<uint64_t>(Le32(header + 0x120)) * 0x200;
        return NcchId(file.get(), partition, game) ? Result::Found : Result::NotAGame;
    }
    return NcchId(file.get(), 0, game) ? Result::Found : Result::NotAGame;
}

/// A DS cartridge, as melonDS's core reads it: the game code at 0x0C, the unit code at most 3,
/// the ARM9's code past the header; the banner's Japanese title, its lines but the last (the
/// publisher's) joined by a space, else the header's twelve letters.
Result IdentifyNds(const std::string& path, Game& game) {
    const FilePtr file = Open(path);
    uint8_t header[0x200];
    if (!file || !ReadAt(file.get(), 0, header, sizeof(header))) {
        return Result::NotAGame;
    }
    std::string code;
    for (int i = 0; i < 4; ++i) {
        const char c = static_cast<char>(header[0x0C + i]);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
            return Result::NotAGame;
        }
        code += c;
    }
    if (header[0x12] > 3 || Le32(header + 0x20) < 0x200) {
        return Result::NotAGame;
    }
    game = {"nds", code, Trimmed(reinterpret_cast<const char*>(header), 12)};
    const uint32_t banner = Le32(header + 0x68);
    char16_t japanese[128];
    if (banner != 0 && ReadAt(file.get(), banner + 0x240ull, japanese, sizeof(japanese))) {
        std::vector<std::string> lines(1);
        for (const char16_t c : japanese) {
            if (c == 0) {
                break;
            }
            if (c == u'\n') {
                lines.emplace_back();
            } else {
                lines.back() += Utf8OfUtf16(&c, 1);
            }
        }
        if (lines.size() > 1) {
            lines.pop_back();
        }
        std::string title;
        for (const std::string& line : lines) {
            if (!line.empty()) {
                title += (title.empty() ? "" : " ") + line;
            }
        }
        if (!title.empty()) {
            game.title = title;
        }
    }
    return Result::Found;
}

// ---- Zip packages (a Vita game's .vpk) ----

/// The first entry of a zip whose name ends in `suffix`, unpacked (stored or deflated), up to
/// `most` bytes; nothing when the file is no zip or has no such entry.
std::optional<Bytes> ZipEntry(const std::string& path, std::string_view suffix, uint32_t most, bool& is_zip) {
    is_zip = false;
    const FilePtr file = Open(path);
    if (!file) {
        return std::nullopt;
    }
    const uint64_t size = SizeOf(file.get());
    if (size < 22) {
        return std::nullopt;
    }
    // The end of central directory record, within the last 64 KiB and its own 22 bytes.
    const uint64_t tail_size = std::min<uint64_t>(size, 65557);
    Bytes tail(static_cast<size_t>(tail_size));
    if (!ReadAt(file.get(), size - tail_size, tail.data(), tail.size())) {
        return std::nullopt;
    }
    size_t end = std::string::npos;
    for (size_t at = tail.size() - 22 + 1; at-- > 0;) {
        if (Le32(&tail[at]) == 0x06054b50 && at + 22u + Le16(&tail[at + 20]) == tail.size()) {
            end = at;
            break;
        }
    }
    if (end == std::string::npos) {
        return std::nullopt;
    }
    uint64_t entries = Le16(&tail[end + 10]);
    uint64_t directory_size = Le32(&tail[end + 12]);
    uint64_t directory = Le32(&tail[end + 16]);
    // ZIP64: its locator just before, pointing at the larger record.
    if (end >= 20 && Le32(&tail[end - 20]) == 0x07064b50) {
        uint8_t record[56];
        if (ReadAt(file.get(), Le64(&tail[end - 20 + 8]), record, sizeof(record)) && Le32(record) == 0x06064b50) {
            entries = Le64(record + 32);
            directory_size = Le64(record + 40);
            directory = Le64(record + 48);
        }
    }
    if (directory > size || directory_size > size - directory || directory_size > (64u << 20)) {
        return std::nullopt;
    }
    Bytes list(static_cast<size_t>(directory_size));
    if (!ReadAt(file.get(), directory, list.data(), list.size())) {
        return std::nullopt;
    }
    is_zip = true;
    size_t at = 0;
    for (uint64_t i = 0; i < entries && at + 46 <= list.size(); ++i) {
        const uint8_t* entry = &list[at];
        if (Le32(entry) != 0x02014b50) {
            break;
        }
        const uint16_t method = Le16(entry + 10);
        uint64_t packed = Le32(entry + 20);
        uint64_t unpacked = Le32(entry + 24);
        const uint16_t name_length = Le16(entry + 28), extra_length = Le16(entry + 30), comment_length = Le16(entry + 32);
        uint64_t local = Le32(entry + 42);
        if (at + 46 + name_length + extra_length > list.size()) {
            break;
        }
        const std::string_view name(reinterpret_cast<const char*>(entry + 46), name_length);
        if (name.size() >= suffix.size() && name.substr(name.size() - suffix.size()) == suffix) {
            // ZIP64 sizes and offset in the extra field, in this order, for those that are full.
            for (size_t e = 0; e + 4 <= extra_length;) {
                const uint8_t* field = entry + 46 + name_length + e;
                const uint16_t id = Le16(field), length = Le16(field + 2);
                if (length > extra_length - e - 4u) {
                    break;
                }
                if (id == 0x0001) {
                    size_t f = 4;
                    if (unpacked == 0xFFFFFFFF && f + 8 <= 4u + length) { unpacked = Le64(field + f); f += 8; }
                    if (packed == 0xFFFFFFFF && f + 8 <= 4u + length) { packed = Le64(field + f); f += 8; }
                    if (local == 0xFFFFFFFF && f + 8 <= 4u + length) { local = Le64(field + f); }
                }
                e += 4u + length;
            }
            uint8_t local_header[30];
            if (unpacked > most || packed > (64u << 20) || (method == 0 && packed > most) ||
                !ReadAt(file.get(), local, local_header, sizeof(local_header)) ||
                Le32(local_header) != 0x04034b50) {
                return std::nullopt;
            }
            const uint64_t header_extra = 30u + Le16(local_header + 26) + Le16(local_header + 28);
            if (local > size || header_extra > size - local || packed > size - local - header_extra) {
                return std::nullopt;
            }
            Bytes data(static_cast<size_t>(packed));
            if (!ReadAt(file.get(), local + header_extra, data.data(), data.size())) {
                return std::nullopt;
            }
            if (method == 0) {
                return data;
            }
            if (method != 8) {
                return std::nullopt;
            }
            Bytes out(static_cast<size_t>(unpacked));
            z_stream stream{};
            if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
                return std::nullopt;
            }
            stream.next_in = data.data();
            stream.avail_in = static_cast<uInt>(data.size());
            stream.next_out = out.data();
            stream.avail_out = static_cast<uInt>(out.size());
            const int result = inflate(&stream, Z_FINISH);
            inflateEnd(&stream);
            if (result != Z_STREAM_END) {
                return std::nullopt;
            }
            out.resize(stream.total_out);
            return out;
        }
        at += 46u + name_length + extra_length + comment_length;
    }
    return std::nullopt;
}

std::optional<Bytes> WholeFile(const std::filesystem::path& path, uint32_t most) {
    const FilePtr file = Open(Utf8Of(path));
    if (!file) {
        return std::nullopt;
    }
    Bytes data(most);
    data.resize(std::fread(data.data(), 1, most, file.get()));
    return data;
}

/// Whether a file with this name (in lower case) is in the folder, whatever its case there: the
/// games are Windows', the file systems they are copied to tell capitals from small letters.
bool HasFile(const std::filesystem::path& folder, std::string_view name) {
    std::error_code error;
    for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        if (Lower(Utf8Of(entry->path().filename())) == name) {
            return true;
        }
    }
    return false;
}

/// A Lucifen game's program: an .exe with the engine's SCRIPT.LPK beside it and the name of the
/// file the engine reads first in it. The settings program beside it has not that name.
bool IsLucifenProgram(const std::string& path) {
    const std::filesystem::path file = PathOf(path);
    if (!HasFile(file.parent_path(), "script.lpk")) {
        return false;
    }
    const std::optional<Bytes> data = WholeFile(file, 16u << 20);
    // A game's settings program names the settings file as well, but loads no scripts.
    static constexpr std::string_view Settings{"SCRIPT\\LL_APP.INF\0", 18}, Scripts{".SOB\0", 5};
    const auto names = [&data](std::string_view name) {
        return std::search(data->begin(), data->end(), name.begin(), name.end()) != data->end();
    };
    return data && names(Settings) && names(Scripts);
}

/// A BGI (Ethornell) game's program: an .exe with the engine's sysprg.arc beside it and
/// "Ethornell" in its version information (UTF-16, as the resources keep it). Its ID is read by
/// the OpenBGI core from the game's archives; the other programs beside it (a movie player, an
/// uninstaller) are not games.
bool IsBgiProgram(const std::string& path) {
    const std::filesystem::path file = PathOf(path);
    std::error_code error;
    if (!std::filesystem::is_regular_file(file.parent_path() / "sysprg.arc", error)) {
        return false;
    }
    const std::optional<Bytes> data = WholeFile(file, 16u << 20);
    if (!data) {
        return false;
    }
    static constexpr uint8_t Name[] = {'E', 0, 't', 0, 'h', 0, 'o', 0, 'r', 0, 'n', 0, 'e', 0, 'l', 0, 'l', 0};
    return std::search(data->begin(), data->end(), std::begin(Name), std::end(Name)) != data->end();
}

Result VitaFolder(const std::filesystem::path& folder, Game& game) {
    const std::optional<Bytes> sfo = WholeFile(folder / "sce_sys" / "param.sfo", 1 << 16);
    return sfo ? VitaOfSfo(*sfo, game) : Result::NotAGame;
}

Result IdentifyPbp(const std::string& path, Game& game) {
    const FilePtr file = Open(path);
    uint8_t header[40];
    if (!file || !ReadAt(file.get(), 0, header, sizeof(header)) || std::memcmp(header, "\0PBP", 4) != 0) {
        return Result::NotAGame;
    }
    const uint32_t start = Le32(header + 8), end = Le32(header + 12);
    if (end <= start || end - start > (1u << 16)) {
        return Result::NotAGame;
    }
    Bytes sfo(end - start);
    if (!ReadAt(file.get(), start, sfo.data(), sfo.size())) {
        return Result::NotAGame;
    }
    // A PlayStation game made into a PSP eboot: the PlayStation's core reads its disc.
    if (SfoValue(sfo, "CATEGORY").value_or("") == "ME") {
        return Result::Unknown;
    }
    return PspOfSfo(sfo, game);
}

Result IdentifyPath(const std::string& path, Game& game, int depth);

/// A playlist's first disc, as the PlayStation's core takes a playlist.
Result IdentifyM3u(const std::string& path, Game& game, int depth) {
    const std::optional<std::string> text = TextOf(path, 1 << 16);
    if (!text) {
        return Result::NotAGame;
    }
    for (const std::string& raw : Lines(*text)) {
        const std::string line = Strip(raw);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        return IdentifyPath(Beside(path, line), game, depth + 1);
    }
    return Result::NotAGame;
}

Result IdentifyPath(const std::string& path, Game& game, int depth) {
    if (depth > 2) {
        return Result::NotAGame;
    }
    const std::filesystem::path file = PathOf(path);
    std::error_code error;
    if (std::filesystem::is_directory(file, error)) {
        return VitaFolder(file, game);
    }
    if (!std::filesystem::is_regular_file(file, error)) {
        return Result::NotAGame;
    }
    if (SameName(Utf8Of(file.filename()), "eboot.bin")) {
        return VitaFolder(file.parent_path(), game);
    }
    std::string extension = Lower(Utf8Of(file.extension()));
    if (!extension.empty()) {
        extension.erase(0, 1);
    }
    Disc disc;
    if (extension == "iso" || extension == "bin" || extension == "img" || extension == "mdf") {
        const FilePtr opened = Open(path);
        std::unique_ptr<Track> track = opened ? PlainTrack(opened) : nullptr;
        if (!track) {
            return Result::NotAGame;
        }
        disc.data.push_back(std::move(track));
        return IdentifyDisc(disc, game);
    }
    if (extension == "cso") {
        const FilePtr opened = Open(path);
        std::unique_ptr<Track> track = opened ? CsoTrack::Open(opened) : nullptr;
        if (track) {
            disc.data.push_back(std::move(track));
            if (IdentifyDisc(disc, game) == Result::Found) {
                return Result::Found;
            }
        }
        return Result::Unknown; // its core may read what this does not
    }
    if (extension == "cue") {
        return OpenCue(path, disc) ? IdentifyDisc(disc, game) : Result::NotAGame;
    }
    if (extension == "gdi") {
        return OpenGdi(path, disc) ? IdentifyDisc(disc, game) : Result::NotAGame;
    }
    if (extension == "chd") {
        const FilePtr opened = Open(path);
        return opened && OpenChd(opened, disc) ? IdentifyDisc(disc, game) : Result::NotAGame;
    }
    if (extension == "m3u") {
        return IdentifyM3u(path, game, depth);
    }
    if (extension == "pbp") {
        return IdentifyPbp(path, game);
    }
    if (extension == "3ds" || extension == "cci" || extension == "cxi" || extension == "app") {
        return Identify3ds(path, game);
    }
    if (extension == "nds") {
        return IdentifyNds(path, game);
    }
    if (extension == "vpk" || extension == "zip") {
        bool is_zip = false;
        const std::optional<Bytes> sfo = ZipEntry(path, "sce_sys/param.sfo", 1 << 16, is_zip);
        return sfo ? VitaOfSfo(*sfo, game) : Result::NotAGame;
    }
    if (extension == "exe" && !EngineOfProgram(path).empty()) {
        return Result::Unknown; // the engine's core gives its ID
    }
    if (Pc98::IsHardDisk(extension) || Pc98::IsFloppy(extension)) {
        const Pc98::Game disk = Pc98::GameOf(file);
        if (disk.id.empty()) {
            return Result::NotAGame;
        }
        game = {"pc98", disk.id, disk.title};
        return Result::Found;
    }
    // Programs and homebrew: no core gives them an ID a script could be for.
    if (extension == "elf" || extension == "prx" || extension == "exe" || extension == "psexe" ||
        extension == "axf" || extension == "3dsx") {
        return Result::NotAGame;
    }
    return Result::Unknown;
}

} // namespace

Result IdentifyFile(const std::string& path, Game& game) {
    game = {};
    try {
        const Result result = IdentifyPath(path, game, 0);
        if (result != Result::Found) {
            game = {};
        }
        return result;
    } catch (...) {
        game = {};
        return Result::NotAGame;
    }
}

std::string ConsoleOfExtension(const std::string& extension) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 15> consoles{{
        {"nsp", "switch"}, {"xci", "switch"}, {"nca", "switch"}, {"nro", "switch"},
        {"ain", "system4"}, {"vpk", "psvita"}, {"3ds", "3ds"}, {"cci", "3ds"}, {"cxi", "3ds"},
        {"zcci", "3ds"}, {"cia", "3ds"}, {"cso", "psp"}, {"nds", "nds"}, {"gdi", "dc"}, {"cdi", "dc"},
    }};
    for (const auto& [type, console] : consoles) {
        if (extension == type) {
            return std::string(console);
        }
    }
    if (Pc98::IsHardDisk(extension) || Pc98::IsFloppy(extension)) {
        return "pc98";
    }
    return {};
}

std::string EngineOfProgram(const std::string& path) {
    if (IsBgiProgram(path)) {
        return "bgi";
    }
    if (IsLucifenProgram(path)) {
        return "lucifen";
    }
    if (!Nscripter::Script(PathOf(path)).empty()) {
        return "nscripter";
    }
    if (Siglus::IsGame(PathOf(path))) {
        return "siglus";
    }
    return {};
}

} // namespace Identify
