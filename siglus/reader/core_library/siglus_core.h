// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// What the libretro front (reader/libretro/siglus_libretro.cpp) and the core's glue
// (siglus_core.cpp) ask of each other. Paths are UTF-8; all on the game's thread.
#pragma once

#include <cstdint>
#include <string>

/// The running game's program; empty between games.
const std::string& SiglusProgram();
std::string SiglusError();

std::string SiglusGameFolder(const std::string& program);
/// Where the game's saves go: Siglus/<its ID> in the program's save folder.
std::string SiglusSaveFolder(const std::string& program);
/// Called before the engine opens the game: save sync puts the newest save in its folder.
void SiglusStarting();
/// How many sixtieths of a second the engine's next run covers: more than 1 when the game is late.
unsigned SiglusTicks();
/// The engine ran one frame: a script's on_frame runs now, with the text block as it left it.
void SiglusFrame(uint32_t width, uint32_t height);
void SiglusLogError(const std::string& message);
