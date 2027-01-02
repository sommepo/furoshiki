// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The core's glue (core_library/xsystem4_core.cpp) and the front of the engine
// (xsystem4_front.cpp). Every path is UTF-8.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

/// Where the engine's shaders and fonts are. Set before a game is loaded.
void Xsystem4SetDataFolder(const std::string& folder);
/// The loaded game's .ain file and save folder.
const std::string& Xsystem4Game();
std::string Xsystem4SaveFolder();
/// The engine libraries the loaded game's .ain names (SACT2, MsgLogManager, PartsEngine...).
void Xsystem4EachLibrary(void (*each)(void* context, const char* name), void* context);
/// The running game's text block.
size_t Xsystem4ReadText(uint64_t address, void* buffer, size_t size);
uint64_t Xsystem4TextSize();

/// The glue's: the engine presented a frame.
void Xsystem4Frame(unsigned width, unsigned height);
