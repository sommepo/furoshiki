// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// text_screen.h: the characters on the PC-98's two screens.
//
// The block, little-endian, from READER_TEXT_BASE:
//   0  "P98T"          4  version (1)     8  serial, new whenever a character came or went
//   12 width           16 height          20 number of characters     24 frames since the start
//   64 the characters, 20 bytes each, in the order in which they came:
//      i16 x, y, w, h; u32 character (Unicode); u32 frame in which it came; u32 flags (1 text screen)

#include "text_screen.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <vector>

extern "C" {
#include <compiler.h>
#include <cpucore.h>
#include <pccore.h>
#include <io/iocore.h>
#include <vram/maketext.h>
#include <font/font.h>
#include <codecnv/codecnv.h>
}

namespace {

constexpr int Columns = 80, Lines = 400, Planes = 4;
constexpr size_t MostCells = 4096, HeaderBytes = 64, CellBytes = 20;
constexpr uint32_t OnTextScreen = 1;

struct Glyph {
    uint32_t offset{}; // in the font ROM
    int width{};       // 8 or 16 dots
    uint32_t character{};
    uint32_t read{};   // the frame in which the program last asked for it
    bool placed{};     // found in the picture since then
    std::array<uint16_t, 16> rows{};
    int ink{};
    int first{}, second{}; // the two rows that tell most
};

struct Cell {
    int16_t x, y, w, h;
    uint32_t character, born, flags;
    uint32_t offset;
    int ink;
};

struct State {
    std::vector<Glyph> wanted; // the characters asked for lately, the newest last
    std::vector<Cell> cells;
    std::vector<Cell> waiting; // too plain to be believed with nothing beside them
    uint8_t picture[Planes][Lines][Columns];
    uint8_t dirty[Lines][Columns];
    uint8_t pending[Lines][Columns]; // places to look at: 1 at whole bytes, 2 at the dots between
    int cursor;
    uint32_t frame, serial;
    uint32_t text_hash;
    bool chosen;
    std::vector<uint8_t> block;
};
State g;

// Some programs ask for each character as they draw it, others for a whole alphabet once.
constexpr size_t MostWanted = 400, MostWaiting = 1024;
// How many comparisons one frame may take. A picture that changes as a whole is gone through in the
// frames that follow.
constexpr long Budget = 700000;

uint32_t Unicode(unsigned row, unsigned cell) { // JIS row and cell, from 1
    if (row == 9) {
        return 0x20 + cell;
    }
    if (row == 10) {
        return cell <= 63 ? 0xFF60 + cell : 0;
    }
    if (row < 1 || row > 94 || cell < 1 || cell > 94 || row == 11 || row == 12) {
        return 0;
    }
    const char sjis[3] = {static_cast<char>((row - 1) / 2 + (row < 63 ? 0x81 : 0xC1)),
                          static_cast<char>(cell + (row % 2 == 0 ? 0x9E : cell < 64 ? 0x3F : 0x40)), 0};
    UINT16 out[4]{};
    codecnv_sjistoucs2(out, 3, sjis, 2);
    return out[0];
}

uint32_t UnicodeOfByte(unsigned code) {
    return code > 0x20 && code < 0x7F ? code : code > 0xA0 && code < 0xE0 ? 0xFEC0 + code : 0;
}

/// The character whose picture begins at `offset`, or false for one that is no text.
bool Describe(uint32_t offset, Glyph& glyph) {
    offset &= ~0xFu;
    if (offset >= 0x80000) {
        glyph.width = 8;
        glyph.character = UnicodeOfByte((offset >> 4) & 0xFF);
        glyph.offset = offset;
        return glyph.character != 0;
    }
    offset &= ~0x800u; // the right half
    const unsigned row = (offset >> 4) & 0x7F, cell = ((offset >> 12) & 0x7F) - 0x20;
    glyph.width = row >= 9 && row <= 11 ? 8 : 16;
    glyph.character = Unicode(row, cell);
    glyph.offset = offset;
    return glyph.character != 0 && glyph.character != 0x3000;
}

void Load(Glyph& glyph) {
    const uint8_t* left = fontrom + glyph.offset;
    glyph.ink = 0;
    std::array<int, 16> worth{};
    for (int y = 0; y < 16; ++y) {
        const unsigned row = glyph.width == 8 ? left[y] << 8 : left[y] << 8 | left[y + 0x800];
        glyph.rows[y] = static_cast<uint16_t>(row);
        glyph.ink += std::popcount(row);
        // A row tells most where ink and gaps change often.
        worth[y] = row == 0 ? 0 : 1 + 2 * std::popcount((row ^ (row >> 1)) & 0x7FFF);
    }
    glyph.first = static_cast<int>(std::max_element(worth.begin(), worth.end()) - worth.begin());
    worth[glyph.first] = -1;
    glyph.second = static_cast<int>(std::max_element(worth.begin(), worth.end()) - worth.begin());
}

/// The 16 dots from (x, y) of a plane. `x` may be up to 16 dots before the right edge.
inline unsigned Dots(int plane, int x, int y) {
    const uint8_t* line = g.picture[plane][y] + (x >> 3);
    const int left = Columns - (x >> 3);
    const unsigned bits = line[0] << 16 | (left > 1 ? line[1] << 8 : 0) | (left > 2 ? line[2] : 0);
    return (bits >> (8 - (x & 7))) & 0xFFFF;
}

/// Whether the character is drawn at (x, y): all its ink in one colour, and that colour nowhere
/// else in its box but on one side of the ink (bold). The box's edge may hold the end of a bold
/// character beside it.
bool Drawn(const Glyph& glyph, int x, int y) {
    for (const int row : {glyph.first, glyph.second}) {
        const unsigned ink = glyph.rows[row];
        for (int plane = 0; plane < Planes; ++plane) {
            const unsigned dots = Dots(plane, x, y + row) & ink;
            if (dots != 0 && dots != ink) {
                return false;
            }
        }
    }
    const unsigned box = glyph.width == 8 ? 0xFF00 : 0xFFFF;
    unsigned colour[Planes];
    for (int plane = 0; plane < Planes; ++plane) {
        colour[plane] = (Dots(plane, x, y + glyph.first) & glyph.rows[glyph.first]) != 0 ? 0xFFFF : 0;
    }
    int right = 0, left = 0; // dots that are neither ink nor its bold to that side
    for (int row = 0; row < 16; ++row) {
        unsigned same = box;
        for (int plane = 0; plane < Planes; ++plane) {
            same &= ~(Dots(plane, x, y + row) ^ colour[plane]);
        }
        const unsigned ink = glyph.rows[row];
        if ((same & ink) != ink) {
            return false;
        }
        right += std::popcount(same & ~ink & ~(ink >> 1) & 0x7FFF);
        left += std::popcount(same & ~ink & ~(ink << 1) & (glyph.width == 8 ? 0xFE00 : 0xFFFE));
        if (std::min(right, left) > glyph.width / 2) {
            return false;
        }
    }
    return true;
}

bool Plain(const Cell& cell) {
    return cell.ink < (cell.w == 8 ? 14 : 24);
}

bool Overlap(const Cell& a, const Cell& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

bool Beside(const Cell& a, const Cell& b) {
    return std::abs(a.y - b.y) <= 2 && a.x < b.x + b.w + 20 && b.x < a.x + a.w + 20;
}

/// Puts a character that was found on the screen, unless a fuller one is there already.
bool Put(const Cell& cell) {
    const auto graphic = [&](const Cell& other) { return other.flags == 0 && Overlap(other, cell); };
    for (const Cell& other : g.cells) {
        if (graphic(other) && other.ink >= cell.ink) {
            return other.offset == cell.offset && other.x == cell.x && other.y == cell.y;
        }
    }
    std::erase_if(g.cells, graphic);
    if (g.cells.size() < MostCells) {
        g.cells.push_back(cell);
        ++g.serial;
    }
    return true;
}

// ---- The picture ----

/// Takes the shown picture over and marks what is new in it.
bool TakePicture() {
    static const uint32_t At[Planes] = {0x0A8000, 0x0B0000, 0x0B8000, 0x0E0000};
    const uint8_t* page = mem + (gdcs.disp & 1 ? 0x100000 : 0);
    const uint32_t start = (LOADINTELWORD(gdc.s.para + GDC_SCROLL) & 0x3FFF) * 2;
    std::memset(g.dirty, 0, sizeof(g.dirty));
    bool any = false;
    const bool shown = (gdcs.grphdisp & GDCSCRN_ENABLE) != 0;
    for (int plane = 0; plane < Planes; ++plane) {
        for (int y = 0; y < Lines; ++y) {
            uint8_t line[Columns]{};
            if (shown) {
                const uint32_t from = (start + y * Columns) & 0x7FFF;
                const size_t first = std::min<size_t>(Columns, 0x8000 - from);
                std::memcpy(line, page + At[plane] + from, first);
                std::memcpy(line + first, page + At[plane], Columns - first);
            }
            uint8_t* had = g.picture[plane][y];
            if (std::memcmp(had, line, Columns) == 0) {
                continue;
            }
            any = true;
            for (int x = 0; x < Columns; ++x) {
                g.dirty[y][x] |= had[x] ^ line[x];
            }
            std::memcpy(had, line, Columns);
        }
    }
    return any;
}

bool Touched(const Cell& cell) {
    for (int y = cell.y; y < cell.y + cell.h && y < Lines; ++y) {
        for (int x = cell.x >> 3; x <= (cell.x + cell.w - 1) >> 3 && x < Columns; ++x) {
            if (g.dirty[y][x] != 0) {
                return true;
            }
        }
    }
    return false;
}

/// Takes away what is no longer drawn, and marks the places to look at.
void Changed() {
    const auto gone = [](const Cell& cell) {
        if (cell.flags != 0 || !Touched(cell)) {
            return false;
        }
        Glyph glyph;
        Describe(cell.offset, glyph);
        Load(glyph);
        return !Drawn(glyph, cell.x, cell.y);
    };
    if (std::erase_if(g.cells, gone) > 0) {
        ++g.serial;
    }
    std::erase_if(g.waiting, gone);
    for (int y = 0; y < Lines; ++y) {
        for (int x = 0; x < Columns; ++x) {
            if (g.dirty[y][x] == 0) {
                continue;
            }
            for (int up = std::max(0, y - 15); up <= std::min(y, Lines - 16); ++up) {
                g.pending[up][x] = 3;
                if (x > 0) {
                    g.pending[up][x - 1] = 3;
                }
                if (x > 1) {
                    g.pending[up][x - 2] |= 2;
                }
            }
        }
    }
}

bool Flat(int x, int y) {
    for (int plane = 0; plane < Planes; ++plane) {
        const unsigned first = Dots(plane, x, y);
        if (first != 0 && first != 0xFFFF) {
            return false;
        }
        for (int row = 1; row < 16; ++row) {
            if (Dots(plane, x, y + row) != first) {
                return false;
            }
        }
    }
    return true;
}

void Look(uint8_t kind) {
    long left = Budget;
    std::vector<Cell> found;
    const int places = (Lines - 15) * Columns;
    for (int step = 0; step < places && left > 0; ++step) {
        const int place = (g.cursor + step) % places, y = place / Columns, column = place % Columns;
        left -= 1;
        if ((g.pending[y][column] & kind) == 0) {
            continue;
        }
        g.pending[y][column] &= static_cast<uint8_t>(~kind);
        if (left <= 0) {
            g.cursor = place;
        }
        for (int shift = kind == 1 ? 0 : 1; shift < (kind == 1 ? 1 : 8); ++shift) {
            const int x = column * 8 + shift;
            left -= 16;
            if (Flat(x, y)) {
                continue;
            }
            // Between the bytes a plain character is looked for only beside another.
            const bool beside = kind == 2 && std::any_of(g.cells.begin(), g.cells.end(), [&](const Cell& cell) {
                return cell.flags == 0 && (cell.x & 7) != 0 && cell.y == y && std::abs(cell.x - x) <= 40;
            });
            for (Glyph& glyph : g.wanted) {
                if (glyph.ink == 0 || x + glyph.width > Columns * 8 || (kind == 2 && (glyph.placed || (glyph.ink < 24 && !beside)))) {
                    continue;
                }
                left -= 4;
                if (Drawn(glyph, x, y)) {
                    glyph.placed = true;
                    found.push_back({static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(glyph.width), 16,
                                     glyph.character, g.frame, 0, glyph.offset, glyph.ink});
                }
            }
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const Cell& a, const Cell& b) { return a.ink > b.ink; });
    for (const Cell& cell : found) {
        if (Plain(cell)) {
            const auto same = [&](const Cell& other) {
                return other.x == cell.x && other.y == cell.y && other.offset == cell.offset;
            };
            if (std::none_of(g.waiting.begin(), g.waiting.end(), same)) {
                // Pictures are full of dots and strokes: the oldest make room.
                if (g.waiting.size() >= MostWaiting) {
                    g.waiting.erase(g.waiting.begin(), g.waiting.begin() + MostWaiting / 4);
                }
                g.waiting.push_back(cell);
            }
        } else {
            Put(cell);
            if (kind == 2) {
                for (int column = std::max(0, cell.x / 8 - 4); column <= std::min(Columns - 1, cell.x / 8 + 5); ++column) {
                    g.pending[cell.y][column] |= 2;
                }
            }
        }
    }
    // A plain character ("一", "、") is believed once there is a character beside it.
    for (bool more = true; more;) {
        more = false;
        for (size_t i = 0; i < g.waiting.size(); ++i) {
            const Cell cell = g.waiting[i];
            const bool beside = std::any_of(g.cells.begin(), g.cells.end(), [&](const Cell& other) {
                return other.flags == 0 && !Overlap(other, cell) && Beside(other, cell);
            });
            if (beside) {
                g.waiting.erase(g.waiting.begin() + static_cast<long>(i--));
                more = Put(cell) || more;
            }
        }
    }
}

// ---- The text screen ----

void TakeText() {
    std::vector<Cell> now;
    if ((gdcs.textdisp & GDCSCRN_ENABLE) != 0) {
        const int start = LOADINTELWORD(gdc.m.para + GDC_SCROLL), pitch = gdc.m.para[GDC_PITCH] & 0xFE;
        const int height = std::clamp((gdc.m.para[GDC_CSRFORM] & 0x1F) + 1, 8, 20);
        // Of 40 columns each takes the room of two, and its character is in the first.
        const int step = (gdc.mode1 & 4) != 0 ? 2 : 1, wide = 8 * step;
        for (int y = 0; (y + 1) * height <= Lines; ++y) {
            for (int x = 0; x < Columns;) {
                const int at = ((start + y * pitch + x) & 0xFFF) * 2;
                const unsigned low = mem[0xA0000 + at], high = mem[0xA0001 + at] & gdc.bitac, look = mem[0xA2000 + at];
                const unsigned row = low & 0x7F;
                const bool whole = high != 0 && (row < 9 || row > 11);
                uint32_t character = 0;
                if ((look & TXTATR_ST) != 0) {
                    character = high == 0 ? UnicodeOfByte(low) : Unicode(row, (high & 0x7F) - 0x20);
                }
                if (character != 0 && character != 0x3000 && character != 0x20) {
                    now.push_back({static_cast<int16_t>(x * 8), static_cast<int16_t>(y * height),
                                   static_cast<int16_t>(wide * (whole ? 2 : 1)), static_cast<int16_t>(height), character,
                                   g.frame, OnTextScreen, 0, 0});
                }
                x += step * (whole ? 2 : 1);
            }
        }
    }
    uint32_t hash = 2166136261u;
    for (const Cell& cell : now) {
        for (const uint32_t part : {static_cast<uint32_t>(cell.x << 16 | cell.y), cell.character}) {
            hash = (hash ^ part) * 16777619u;
        }
    }
    if (hash == g.text_hash) {
        return;
    }
    g.text_hash = hash;
    ++g.serial;
    // One that was there keeps the frame in which it came.
    for (Cell& cell : now) {
        for (const Cell& other : g.cells) {
            if (other.flags != 0 && other.x == cell.x && other.y == cell.y && other.character == cell.character) {
                cell.born = other.born;
                break;
            }
        }
    }
    std::erase_if(g.cells, [](const Cell& cell) { return cell.flags != 0; });
    g.cells.insert(g.cells.end(), now.begin(), now.end());
}

// ---- The block ----

template <typename T>
void Store(size_t at, T value) {
    std::memcpy(g.block.data() + at, &value, sizeof(value));
}

void WriteBlock() {
    g.block.resize(HeaderBytes + MostCells * CellBytes);
    const size_t count = std::min(g.cells.size(), MostCells);
    std::memcpy(g.block.data(), "P98T", 4);
    Store<uint32_t>(4, 1);
    Store<uint32_t>(12, Columns * 8);
    Store<uint32_t>(16, Lines);
    Store<uint32_t>(24, g.frame);
    uint32_t written;
    std::memcpy(&written, g.block.data() + 8, 4);
    if (written == g.serial) {
        return;
    }
    Store<uint32_t>(8, g.serial);
    Store<uint32_t>(20, static_cast<uint32_t>(count));
    for (size_t i = 0; i < count; ++i) {
        const Cell& cell = g.cells[i];
        const size_t at = HeaderBytes + i * CellBytes;
        Store<int16_t>(at, cell.x);
        Store<int16_t>(at + 2, cell.y);
        Store<int16_t>(at + 4, cell.w);
        Store<int16_t>(at + 6, cell.h);
        Store<uint32_t>(at + 8, cell.character);
        Store<uint32_t>(at + 12, cell.born);
        Store<uint32_t>(at + 16, cell.flags);
    }
}

} // namespace

void ReaderFontSet(void) {
    g.chosen = true;
}

void ReaderFontRead(uint32_t offset) {
    if (!g.chosen || (offset & ~0xFu) == 0x7FFF0) { // the latter: the side that a half-width one has not
        return;
    }
    g.chosen = false;
    Glyph glyph;
    if (!Describe(offset, glyph)) {
        return;
    }
    for (auto known = g.wanted.rbegin(); known != g.wanted.rend(); ++known) {
        if (known->offset == glyph.offset) {
            // Programs choose a character again for each of its lines.
            if (known->read != g.frame) {
                known->read = g.frame;
                known->placed = false;
                std::rotate(known.base() - 1, known.base(), g.wanted.end());
            }
            return;
        }
    }
    Load(glyph);
    glyph.read = g.frame;
    if (g.wanted.size() >= MostWanted) {
        g.wanted.erase(g.wanted.begin());
    }
    g.wanted.push_back(glyph);
}

void ReaderTextFrame(void) {
    ++g.frame;
    if (TakePicture()) {
        Changed();
    }
    if (!g.wanted.empty()) {
        Look(1);
        if (std::any_of(g.wanted.begin(), g.wanted.end(), [](const Glyph& glyph) {
                return !glyph.placed && g.frame - glyph.read > 4 && g.frame - glyph.read < 120;
            })) {
            Look(2);
        }
    }
    TakeText();
    WriteBlock();
}

void ReaderTextReset(void) {
    g = State{};
}

size_t ReaderTextSize(void) {
    return HeaderBytes + MostCells * CellBytes;
}

size_t ReaderTextBytes(uint64_t address, void* buffer, size_t size) {
    if (address < READER_TEXT_BASE || address - READER_TEXT_BASE >= g.block.size()) {
        return 0;
    }
    const size_t at = static_cast<size_t>(address - READER_TEXT_BASE);
    const size_t take = std::min(size, g.block.size() - at);
    std::memcpy(buffer, g.block.data() + at, take);
    return take;
}
