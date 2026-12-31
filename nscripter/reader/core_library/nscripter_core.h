// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Between the libretro front (reader/libretro/nscripter_libretro.cpp) and the core's part
// (reader/core_library/nscripter_core.cpp).

#pragma once

#include <cstdint>
#include <string>

/// The running game's file, as the program gave it.
const std::string& NscripterProgram();
/// The folders of a game's script and of its saves (UTF-8), or nothing.
std::string NscripterGameFolder(const std::string& program);
std::string NscripterSaveFolder(const std::string& program);
/// A game is about to read its saves.
void NscripterStarting();
/// How many sixtieths of a second the engine's next run covers: more than 1 when the game is late.
unsigned NscripterTicks();
/// A frame was run.
void NscripterFrame(uint32_t width, uint32_t height);
void NscripterLogError(const std::string& message);
void NscripterLogWarning(const std::string& message);
