// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The game that runs, as the engine's thread (reader_platform.cpp) uses it. There are two engines:
// OnscripterYuri for NScripter's own scripts, and Ponscripter for the scripts made for it.

#pragma once

#include <cstdint>
#include <string>

struct SDL_Window;

/// What each engine's game file gives (nscripter_game.cpp, reader/ponscripter/pons_game.cpp).
struct ReaderPlayer {
    void (*load)(uint32_t& width, uint32_t& height);
    SDL_Window* (*window)();
    void (*run)();
    void (*save_all)();
    void (*unload)();
    void (*look)();
    uint32_t break_event; ///< the event that ends a wait of no length, or 0
};
const ReaderPlayer& NScripterPlayer();
const ReaderPlayer& PonscripterPlayer();

namespace ReaderGame {

/// Reads the script, opens the window and the sound. Throws what is wrong.
void Load(uint32_t& width, uint32_t& height);
SDL_Window* Window();
/// Plays until the game ends, which is an exception (ReaderExit).
void Run();
/// Writes what the engine keeps for all saves: the settings, the read marks, the global variables.
void SaveAll();
void Unload();
/// Gathers what is on the screen besides the page (ReaderText::SetShown).
void Look();
uint32_t BreakEvent();
void Log(const std::string& message);

} // namespace ReaderGame

/// The front's log (reader/libretro/nscripter_libretro.cpp).
void ReaderLog(const std::string& message);
