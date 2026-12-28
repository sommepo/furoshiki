// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Plays a game without a window, from commands on standard input, to test the engine and its
// reading layer (tools/reader/play.sh). One command a line:
//   run N               N frames
//   move X Y            the pointer goes there
//   click [X Y]         a left click (and a right one: rclick)
//   hold NAME N         a button held for N frames: confirm cancel skip automatic up down
//                       wheel_up wheel_down
//   until N             frames until the page waits for the player, N at most
//   text                what the reading layer has
//   picture FILE        the picture, as a PPM file
//   open FOLDER SAVES   another game, or the same one again, in the same process
//   sound               the loudest sample since the last time

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "reader_engine.h"
#include "reader_text.h"

void ReaderLog(const std::string& message) {
    std::fprintf(stderr, "engine: %s\n", message.c_str());
}

namespace {

uint32_t g_width = 0, g_height = 0;
int g_loudest = 0;
ReaderInput g_input;
double g_worst = 0, g_total = 0;
long g_frames = 0;

uint32_t Number(uint64_t at) {
    uint32_t value = 0;
    ReaderText::ReadBlock(at, &value, 4);
    return value;
}

void Utf8(uint32_t code) {
    if (code < 0x80) {
        std::putchar(static_cast<int>(code));
    } else if (code < 0x800) {
        std::printf("%c%c", 0xC0 | code >> 6, 0x80 | (code & 0x3F));
    } else {
        std::printf("%c%c%c", 0xE0 | code >> 12, 0x80 | (code >> 6 & 0x3F), 0x80 | (code & 0x3F));
    }
}

constexpr uint64_t PageAt = 256, PieceAt = PageAt + 4096 * 20, RubyAt = PieceAt + 512 * 8,
                   BacklogAt = RubyAt + 512 * 64, PickAt = BacklogAt + 4096 * 20;

void Glyphs(uint64_t table, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t code = Number(table + i * 20 + 16);
        Utf8(code == 10 ? U'|' : code);
        if (i == 0) {
            std::printf("<%d,%d %dx%d>", Number(table), Number(table + 4), Number(table + 8), Number(table + 12));
        }
    }
    std::putchar('\n');
}

void Text() {
    const uint32_t flags = Number(20);
    std::printf("[page %u%s%s%s%s] glyphs %u pieces %u rubies %u cursor %d\n", Number(24), flags & 1 ? " shown" : "",
                flags & 2 ? " waiting" : "", flags & 4 ? " backlog" : "", flags & 8 ? " choice" : "", Number(28),
                Number(32), Number(36), static_cast<int>(Number(48)));
    Glyphs(PageAt, Number(28));
    for (uint32_t i = 0; i < Number(32); ++i) {
        std::printf("  piece to %u%s\n", Number(PieceAt + i * 8), Number(PieceAt + i * 8 + 4) ? " skipped" : "");
    }
    for (uint32_t i = 0; i < Number(36); ++i) {
        char reading[57] = {};
        ReaderText::ReadBlock(RubyAt + i * 64 + 8, reading, 56);
        std::printf("  ruby %u+%u %s\n", Number(RubyAt + i * 64), Number(RubyAt + i * 64 + 4), reading);
    }
    if (Number(40) != 0) {
        std::printf("  backlog: ");
        Glyphs(BacklogAt, Number(40));
    }
    if (Number(44) != 0) {
        std::printf("  lines: ");
        Glyphs(PickAt, Number(44));
    }
    std::fflush(stdout);
}

/// Draws each character's box into the picture.
void Boxes(std::vector<uint32_t>& pixels, uint32_t at, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        const int box[] = {static_cast<int>(Number(at + i * 20)), static_cast<int>(Number(at + i * 20 + 4)),
                           static_cast<int>(Number(at + i * 20 + 8)), static_cast<int>(Number(at + i * 20 + 12))};
        for (int y = box[1]; y < box[1] + box[3]; ++y) {
            for (int x = box[0]; x < box[0] + box[2]; ++x) {
                const bool edge = y == box[1] || y == box[1] + box[3] - 1 || x == box[0] || x == box[0] + box[2] - 1;
                if (edge && x >= 0 && y >= 0 && x < static_cast<int>(g_width) && y < static_cast<int>(g_height)) {
                    pixels[static_cast<size_t>(y) * g_width + static_cast<size_t>(x)] = 0xFFFF3030;
                }
            }
        }
    }
}

bool Frame() {
    const auto start = std::chrono::steady_clock::now();
    const ReaderState state = ReaderRunFrame(g_input);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    g_worst = std::max(g_worst, ms);
    g_total += ms;
    ++g_frames;
    g_input.wheel = 0;
    int16_t samples[735 * 2];
    ReaderSound(samples, 735);
    for (const int16_t sample : samples) {
        g_loudest = std::max(g_loudest, std::abs(static_cast<int>(sample)));
    }
    if (state != ReaderState::Running) {
        std::printf("ended: %s %s\n", state == ReaderState::Quit ? "quit" : "failed", ReaderError().c_str());
        return false;
    }
    return true;
}

bool Run(int frames) {
    while (frames-- > 0) {
        if (!Frame()) {
            return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        return 2;
    }
    std::string error;
    if (!ReaderOpen(argv[1], argv[2], error)) {
        std::printf("not opened: %s\n", error.c_str());
        return 1;
    }
    ReaderSize(g_width, g_height);
    std::printf("open %ux%u\n", g_width, g_height);
    const std::map<std::string, bool ReaderInput::*> buttons{
        {"confirm", &ReaderInput::confirm}, {"cancel", &ReaderInput::cancel},     {"skip", &ReaderInput::skip},
        {"automatic", &ReaderInput::automatic}, {"up", &ReaderInput::up},         {"down", &ReaderInput::down},
        {"wheel_up", &ReaderInput::wheel_up}, {"wheel_down", &ReaderInput::wheel_down}};
    std::string line;
    bool going = true;
    while (going && std::getline(std::cin, line)) {
        std::istringstream words(line);
        std::string command, name;
        int x = 0, y = 0, count = 0;
        words >> command;
        if (command == "run" && words >> count) {
            going = Run(count);
        } else if (command == "move" || command == "click" || command == "rclick") {
            if (words >> x >> y) {
                g_input.pointer = true;
                g_input.x = x;
                g_input.y = y;
                going = Run(2);
            }
            if (command != "move") {
                bool& button = command == "click" ? g_input.left : g_input.right;
                button = true;
                going = going && Run(4);
                button = false;
                going = going && Run(2);
            }
        } else if (command == "hold" && words >> name >> count && buttons.contains(name)) {
            g_input.*buttons.at(name) = true;
            going = Run(count);
            g_input.*buttons.at(name) = false;
            going = going && Run(2);
        } else if (command == "until" && words >> count) {
            while (going && count-- > 0 && (Number(20) & 2) == 0) {
                going = Frame();
            }
        } else if (command == "text") {
            Text();
        } else if (command == "open") {
            std::string folder, saves;
            words >> folder >> saves;
            ReaderClose();
            g_input = {};
            going = ReaderOpen(folder, saves, error);
            ReaderSize(g_width, g_height);
            std::printf("open %ux%u %s\n", g_width, g_height, going ? "" : error.c_str());
        } else if (command == "sound") {
            std::printf("loudest %d\n", g_loudest);
            g_loudest = 0;
        } else if ((command == "picture" || command == "boxes") && words >> name) {
            std::vector<uint32_t> pixels(static_cast<size_t>(g_width) * g_height);
            ReaderPicture(pixels.data());
            if (command == "boxes") {
                Boxes(pixels, PageAt, Number(28));
                Boxes(pixels, PickAt, Number(44));
            }
            if (FILE* file = std::fopen(name.c_str(), "wb")) {
                std::fprintf(file, "P6\n%u %u\n255\n", g_width, g_height);
                for (const uint32_t pixel : pixels) {
                    const unsigned char rgb[] = {static_cast<unsigned char>(pixel >> 16), static_cast<unsigned char>(pixel >> 8),
                                                 static_cast<unsigned char>(pixel)};
                    std::fwrite(rgb, 1, 3, file);
                }
                std::fclose(file);
            }
        } else if (!command.empty() && command[0] != '#') {
            std::printf("unknown: %s\n", line.c_str());
        }
    }
    std::printf("%ld frames, %.2f ms each, %.1f ms the longest\n", g_frames, g_total / std::max(1L, g_frames), g_worst);
    ReaderClose();
    return 0;
}
