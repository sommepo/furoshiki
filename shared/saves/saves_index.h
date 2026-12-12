// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What a console's folders hold, for the Saves page of both apps: the savestates its core wrote
// (in `states`) and the games' own saves (in the folder where the core keeps them). Plain C++ with
// no Qt: the desktop program and Furoshiki for Android both call it, so a file is read the same
// way on both.

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Saves {

/// The slot the program keeps the state of a game quit with its place kept in.
inline constexpr int ResumeSlot = 99;

/// One savestate file.
struct State {
    std::filesystem::path file;
    /// What the file is named after: a serial (PS1, PS2) or the game file's name (the cores made
    /// from a libretro build: "SteinsGate.iso").
    std::string game;
    int slot = 0;
    int64_t bytes = 0;
    /// When it was written, in milliseconds since 1970.
    int64_t saved_ms = 0;
    /// The picture the desktop took as it was saved (`pictures/<game id>/<slot>.png`), when there is
    /// one; found by the caller, which knows the game's ID.
    std::filesystem::path picture;
};

/// Every savestate in a console's `states` folder, newest first. Backups and files no core of
/// Furoshiki's writes are passed over.
std::vector<State> ListStates(const std::filesystem::path& states);

/// What a state file's name says, or false for a file that is no state: the game and the slot.
bool ReadStateName(std::string_view name, std::string& game, int& slot);

/// One game's own save: a folder (or file) a core keeps for it.
struct GameSave {
    /// The game it belongs to, as the save names it: a serial, a product number, a title ID, a PC
    /// game's folder name, or for a DS game its file's name.
    std::string game;
    /// What kind of save it is, in the user's words: "Memory card", "Save data", "Save folder".
    std::string kind;
    /// The folders and files that make it up (the PSP keeps several folders a game).
    std::vector<std::filesystem::path> paths;
    int files = 0;
    int64_t bytes = 0;
    int64_t saved_ms = 0;
};

/// The games' saves of one console, by its key ("psp", "ps2", "3ds", "system4"...), in `saves`: the
/// folder that save sync names for that console (the PSP's SAVEDATA, the 3DS's `title` folder's
/// parent on the SD card, the Vita's savedata). Newest first.
std::vector<GameSave> ListSaves(std::string_view console, const std::filesystem::path& saves);

/// The states as JSON for Android: [{"file","game","slot","bytes","saved_ms"}].
std::string StatesJson(const std::vector<State>& states);

/// The saves as JSON for Android: [{"game","kind","paths":[...],"files","bytes","saved_ms"}].
std::string SavesJson(const std::vector<GameSave>& saves);

/// A game's name for a file named after its file ("SteinsGate.iso" for "/g/SteinsGate.iso"), as the
/// libretro cores name its states.
std::string FileName(std::string_view path);

}  // namespace Saves
