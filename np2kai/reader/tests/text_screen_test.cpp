// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// np2kai_text_test: text_screen.h with Japanese characters drawn into video memory as games draw them.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include <compiler.h>
#include <cpucore.h>
#include <pccore.h>
#include <io/iocore.h>
#include <font/font.h>
}
#include "reader/core/text_screen.h"

namespace {

int g_failed = 0;

struct Found {
    int x, y, w;
    uint32_t character;
    bool operator==(const Found&) const = default;
};

uint32_t FontOffset(int jis) {
    return static_cast<uint32_t>((jis & 0x7F) << 12 | ((jis >> 8) - 0x20) << 4);
}

enum class Style { Plain, Bold, BoldLeft, Shadow };

void Dot(int x, int y, int colour) {
    static const uint32_t planes[] = {0xA8000, 0xB0000, 0xB8000, 0xE0000};
    for (int plane = 0; plane < 4; ++plane) {
        uint8_t& byte = mem[planes[plane] + y * 80 + x / 8];
        const uint8_t bit = static_cast<uint8_t>(0x80 >> (x % 8));
        byte = static_cast<uint8_t>((colour >> plane & 1) != 0 ? byte | bit : byte & ~bit);
    }
}

/// Asks the font ROM for a character and draws it.
void Draw(int jis, int x, int y, Style style, int colour) {
    const uint32_t offset = FontOffset(jis);
    ReaderFontSet();
    ReaderFontRead(offset);
    const auto pass = [&](int dx, int dy, int with) {
        for (int row = 0; row < 16; ++row) {
            const unsigned bits = fontrom[offset + row] << 8 | fontrom[offset + 0x800 + row];
            for (int column = 0; column < 16; ++column) {
                if ((bits & (0x8000 >> column)) != 0) {
                    Dot(x + column + dx, y + row + dy, with);
                }
            }
        }
    };
    if (style == Style::Shadow) {
        pass(1, 1, 1);
    } else if (style == Style::Bold) {
        pass(1, 0, colour);
    } else if (style == Style::BoldLeft) {
        pass(-1, 0, colour);
    }
    pass(0, 0, colour);
}

void Clear(int colour) {
    for (int y = 0; y < 400; ++y) {
        for (int x = 0; x < 640; ++x) {
            Dot(x, y, colour);
        }
    }
}

std::vector<Found> Read() {
    uint32_t header[8];
    ReaderTextBytes(READER_TEXT_BASE, header, sizeof(header));
    std::vector<Found> found;
    for (uint32_t i = 0; i < header[5]; ++i) {
        uint8_t cell[20];
        ReaderTextBytes(READER_TEXT_BASE + 64 + i * 20, cell, sizeof(cell));
        int16_t place[4];
        uint32_t character;
        std::memcpy(place, cell, 8);
        std::memcpy(&character, cell + 8, 4);
        found.push_back({place[0], place[1], place[2], character});
    }
    return found;
}

void Check(const char* what, const std::vector<Found>& wanted) {
    const std::vector<Found> found = Read();
    size_t there = 0;
    for (const Found& one : wanted) {
        for (const Found& other : found) {
            there += one == other ? 1 : 0;
        }
    }
    const bool good = there == wanted.size() && found.size() == wanted.size();
    std::printf("%s: %s (%zu of %zu, %zu found)\n", good ? "ok  " : "FAIL", what, there, wanted.size(), found.size());
    g_failed += good ? 0 : 1;
}

} // namespace

int main(int, char** arguments) {
    if (arguments[1] == nullptr) {
        std::puts("np2kai_text_test <font.bmp>");
        return 2;
    }
    font_initialize();
    if (font_load(arguments[1], TRUE, "") == 0) {
        std::puts("the font could not be read");
        return 1;
    }
    gdcs.grphdisp = GDCSCRN_ENABLE;
    // 日本語の一、朝。 with plain characters between fuller ones.
    const int jis[] = {0x467C, 0x4B5C, 0x386C, 0x244E, 0x306C, 0x2122, 0x442B, 0x2123};
    const uint32_t unicode[] = {0x65E5, 0x672C, 0x8A9E, 0x306E, 0x4E00, 0x3001, 0x671D, 0x3002};
    struct Case {
        const char* name;
        Style style;
        int x, colour, ground;
    };
    for (const Case& one : {Case{"white on black", Style::Plain, 80, 15, 0}, Case{"on a blue window", Style::Plain, 80, 7, 1},
                            Case{"black on white", Style::Plain, 80, 0, 7}, Case{"thickened to the right", Style::Bold, 80, 15, 1},
                            Case{"thickened to the left", Style::BoldLeft, 80, 15, 1}, Case{"with a shadow", Style::Shadow, 80, 15, 4},
                            Case{"between whole bytes", Style::Plain, 83, 15, 0}}) {
        ReaderTextReset();
        Clear(one.ground);
        ReaderTextFrame();
        std::vector<Found> wanted;
        for (int i = 0; i < 8; ++i) {
            const int x = one.x + i * 16;
            Draw(jis[i], x, 300, one.style, one.colour);
            wanted.push_back({x, 300, 16, unicode[i]});
            ReaderTextFrame();
        }
        for (int i = 0; i < 12; ++i) {
            ReaderTextFrame();
        }
        Check(one.name, wanted);
        Clear(one.ground);
        ReaderTextFrame();
        Check("gone with the picture", {});
    }
    return g_failed == 0 ? 0 : 1;
}
