// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// A real PC-98's files, looked for near the game.
//
// Most games need none. Some older ones start through N88-BASIC, which is in the machine's ROM
// (bios.rom); without it NP2kai's stand-in only says that a system disk or BIOS.ROM is missing.

#pragma once

#include <filesystem>

/// Puts bios.rom and the YM2608's drum sounds in `into`, NP2kai's folder, under the names it reads.
/// They come from the first of these folders that has any: the game's own folder, then BIOS/PC98
/// beside or above it. A file that this put there earlier and no longer finds is removed; one that
/// the user put in `into` is left alone. True when `into` has a bios.rom afterwards.
bool ReaderPlaceBios(const std::filesystem::path& game, const std::filesystem::path& into);
