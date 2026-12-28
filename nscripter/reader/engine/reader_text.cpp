// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader_text.h"

#include <algorithm>
#include <cstring>
#include <mutex>

namespace ReaderText {
namespace {

// The block, little endian, 32 bits a field:
//   0 magic "NSCR"   4 version    8 changes   12 width   16 height   20 flags
//  24 page number   28 page glyphs   32 pieces   36 rubies   40 backlog glyphs
//  44 choice glyphs   48 cursor   52 saves loaded
// Then the tables, each at a fixed place (PageAt and the rest). A ruby of no characters is a tag:
// the text from its place on is a line that the script tagged so.
constexpr uint32_t Magic = 0x5243534E;
constexpr uint32_t Version = 1;
constexpr uint32_t PageVisible = 1, Waiting = 2, Backlog = 4, Choice = 8;
constexpr size_t PageMax = 4096, PieceMax = 512, RubyMax = 512, PickMax = 2048;
constexpr size_t GlyphBytes = 20, PieceBytes = 8, RubyBytes = 64;
constexpr size_t PageAt = 256;
constexpr size_t PieceAt = PageAt + PageMax * GlyphBytes;
constexpr size_t RubyAt = PieceAt + PieceMax * PieceBytes;
constexpr size_t BacklogAt = RubyAt + RubyMax * RubyBytes;
constexpr size_t PickAt = BacklogAt + PageMax * GlyphBytes;
constexpr size_t Size = PickAt + PickMax * GlyphBytes;

struct Piece {
    uint32_t end = 0; ///< glyphs of the page up to here
    uint32_t skipped = 0;
};
struct Ruby {
    uint32_t start = 0, count = 0;
    std::string reading;
};

std::mutex g_mutex;
bool g_changed = true;
std::vector<ReaderGlyph> g_page, g_backlog;
std::vector<Piece> g_pieces;
std::vector<Ruby> g_rubies;
uint32_t g_page_number = 0, g_loads = 0;
size_t g_ruby_start = 0;
bool g_in_backlog = false;
Shown g_shown;

std::vector<uint8_t> g_block(Size);
uint32_t g_changes = 0;

void Put(size_t at, uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        g_block[at + i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

uint32_t PutGlyphs(size_t at, const std::vector<ReaderGlyph>& glyphs, size_t max) {
    const size_t count = std::min(glyphs.size(), max);
    for (size_t i = 0; i < count; ++i, at += GlyphBytes) {
        Put(at, static_cast<uint32_t>(glyphs[i].x));
        Put(at + 4, static_cast<uint32_t>(glyphs[i].y));
        Put(at + 8, static_cast<uint32_t>(glyphs[i].w));
        Put(at + 12, static_cast<uint32_t>(glyphs[i].h));
        Put(at + 16, glyphs[i].code);
    }
    return static_cast<uint32_t>(count);
}

void PutText(size_t at, const std::string& text, size_t max) {
    size_t size = std::min(text.size(), max - 1);
    while (size > 0 && size < text.size() && (static_cast<uint8_t>(text[size]) & 0xC0) == 0x80) {
        --size;
    }
    std::memset(&g_block[at], 0, max);
    std::memcpy(&g_block[at], text.data(), size);
}

} // namespace

void PageCleared() {
    const std::lock_guard<std::mutex> lock{g_mutex};
    if (g_in_backlog) {
        return;
    }
    g_page.clear();
    g_pieces.clear();
    g_rubies.clear();
    ++g_page_number;
    g_changed = true;
}

void PageGlyph(const ReaderGlyph& glyph) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    std::vector<ReaderGlyph>& page = g_in_backlog ? g_backlog : g_page;
    if (page.size() < PageMax) {
        page.push_back(glyph);
        g_changed = true;
    }
}

void PageBreak() {
    ReaderGlyph glyph;
    glyph.code = 10;
    PageGlyph(glyph);
}

void PieceEnd(bool last, bool skipped) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    const auto end = static_cast<uint32_t>(g_page.size());
    if (g_pieces.size() < PieceMax && end != 0 && (g_pieces.empty() || g_pieces.back().end != end)) {
        g_pieces.push_back({end, skipped ? 1u : 0u});
        g_changed = true;
    }
    (void)last;
}

void Tag(const std::string& tag) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    if (g_rubies.size() < RubyMax) {
        g_rubies.push_back({static_cast<uint32_t>(g_page.size()), 0, tag});
        g_changed = true;
    }
}

void RubyBegin() {
    const std::lock_guard<std::mutex> lock{g_mutex};
    g_ruby_start = g_page.size();
}

void RubyEnd(const std::string& reading) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    if (g_in_backlog || g_rubies.size() >= RubyMax || g_ruby_start >= g_page.size()) {
        return;
    }
    g_rubies.push_back({static_cast<uint32_t>(g_ruby_start), static_cast<uint32_t>(g_page.size() - g_ruby_start), reading});
    g_changed = true;
}

void BacklogBegin() {
    const std::lock_guard<std::mutex> lock{g_mutex};
    g_backlog.clear();
    g_in_backlog = true;
    g_changed = true;
}

void BacklogEnd() {
    const std::lock_guard<std::mutex> lock{g_mutex};
    g_in_backlog = false;
}

void SetShown(Shown shown) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    if (g_shown != shown) {
        g_shown = std::move(shown);
        g_changed = true;
    }
}

void Loaded() {
    const std::lock_guard<std::mutex> lock{g_mutex};
    ++g_loads;
    g_changed = true;
}

void Publish(uint32_t width, uint32_t height) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    if (!g_changed) {
        return;
    }
    g_changed = false;
    std::vector<ReaderGlyph> picks;
    for (const std::vector<ReaderGlyph>& line : g_shown.lines) {
        if (!picks.empty()) {
            ReaderGlyph glyph;
            glyph.code = 10;
            picks.push_back(glyph);
        }
        picks.insert(picks.end(), line.begin(), line.end());
    }
    Put(0, Magic);
    Put(4, Version);
    Put(8, ++g_changes);
    Put(12, width);
    Put(16, height);
    const bool waiting = !g_pieces.empty() && g_pieces.back().end == g_page.size();
    Put(20, (g_shown.page ? PageVisible : 0) | (waiting ? Waiting : 0) | (g_shown.backlog ? Backlog : 0) |
                (g_shown.choice ? Choice : 0));
    Put(24, g_page_number);
    Put(28, PutGlyphs(PageAt, g_page, PageMax));
    Put(32, static_cast<uint32_t>(g_pieces.size()));
    for (size_t i = 0; i < g_pieces.size(); ++i) {
        Put(PieceAt + i * PieceBytes, g_pieces[i].end);
        Put(PieceAt + i * PieceBytes + 4, g_pieces[i].skipped);
    }
    Put(36, static_cast<uint32_t>(g_rubies.size()));
    for (size_t i = 0; i < g_rubies.size(); ++i) {
        const size_t at = RubyAt + i * RubyBytes;
        Put(at, g_rubies[i].start);
        Put(at + 4, g_rubies[i].count);
        PutText(at + 8, g_rubies[i].reading, RubyBytes - 8);
    }
    Put(40, PutGlyphs(BacklogAt, g_backlog, PageMax));
    Put(44, PutGlyphs(PickAt, picks, PickMax));
    Put(48, static_cast<uint32_t>(g_shown.cursor));
    Put(52, g_loads);
}

void Clear() {
    const std::lock_guard<std::mutex> lock{g_mutex};
    g_page.clear();
    g_backlog.clear();
    g_pieces.clear();
    g_rubies.clear();
    g_shown = {};
    g_in_backlog = false;
    ++g_page_number;
    g_changed = true;
    std::fill(g_block.begin(), g_block.end(), static_cast<uint8_t>(0));
}

size_t BlockSize() {
    return Size;
}

size_t ReadBlock(uint64_t offset, void* buffer, size_t size) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    if (offset >= Size) {
        return 0;
    }
    const size_t count = std::min<uint64_t>(size, Size - offset);
    std::memcpy(buffer, &g_block[static_cast<size_t>(offset)], count);
    return count;
}

} // namespace ReaderText
