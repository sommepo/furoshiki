// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// What the libretro front (reader/libretro/lucifen_libretro.cpp) and the core's glue
// (lucifen_core.cpp) ask of each other. Paths are UTF-8; all on the game's thread.
#pragma once

#include <cstdint>
#include <string>

/// The running game's program; empty between games.
const std::string& LucifenProgram();
std::string LucifenError();

std::string LucifenGameFolder(const std::string& program);
/// Where the game's saves go: Lucifen/<its ID> in the program's save folder.
std::string LucifenSaveFolder(const std::string& program);
/// The game's save folder is known and nothing in it has been read yet.
void LucifenStarting();
/// How many sixtieths of a second the engine's next run covers: more than 1 when the game is late.
unsigned LucifenTicks();
/// The engine ran one frame: a script's on_frame runs now, with the text block as it left it.
void LucifenFrame(uint32_t width, uint32_t height);
void LucifenLogError(const std::string& message);
