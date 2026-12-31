// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The NScripter engine as the libretro front uses it: one game at a time, a frame at a time.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

struct ReaderInput {
    int x = 0, y = 0; ///< in the game's own pixels
    bool pointer = false;
    bool left = false, right = false;
    int wheel = 0; ///< notches this frame, up is positive
    bool confirm = false, cancel = false, skip = false, automatic = false;
    bool up = false, down = false;
    bool wheel_up = false, wheel_down = false;
};

enum class ReaderState { Running, Quit, Failed };

/// Reads the game's script and starts it. The folders are UTF-8 paths, the first with the
/// script in it. On a failure `error` says what is wrong.
bool ReaderOpen(const std::string& folder, const std::string& saves, std::string& error);
void ReaderSize(uint32_t& width, uint32_t& height);
/// Runs the engine for 1/60 s, or for as long as it takes to wait for something, up to a limit.
ReaderState ReaderRunFrame(const ReaderInput& input, unsigned ticks = 1);
/// The picture as it was shown last, 0x00RRGGBB, width * height of them.
void ReaderPicture(uint32_t* pixels);
/// The mixer's next samples: 44100 Hz, 16 bits, two channels.
void ReaderSound(int16_t* samples, size_t count);
constexpr uint32_t ReaderSampleRate = 44100;
/// Ends the game as closing its window does: what the engine keeps for all saves is written.
void ReaderClose();
/// What ended the game, when ReaderRunFrame said Failed.
std::string ReaderError();

/// The font of games that bring none (reader/engine/font.cpp).
extern "C" const unsigned char reader_font_data[];
extern "C" const size_t reader_font_size;
