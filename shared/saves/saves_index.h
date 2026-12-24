// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What a console's folders hold, for the Saves page of both apps: the savestates its core wrote
// (in `states`) and the games' own saves (in the folder where the core keeps them). Plain C++ with
// no Qt: the desktop program and Furoshiki for Android both call it, so a file is read the same
// way on both.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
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
    /// The game's ID where the file's name has it (a state of a core made from a libretro build
    /// written since states are named "<file>.id-<ID>.<slot>.state"); empty in an older name.
    std::string id;
    /// The disc's checksum in a PS2 state's name ("7800DC84"): two revisions of a game share a
    /// serial and keep their states apart by it. Empty elsewhere.
    std::string edition;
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
/// The same with what else the name says: the game's ID and the disc's checksum (State::id,
/// State::edition).
bool ReadStateName(std::string_view name, State& state);

/// The name of a state of a core made from a libretro build: "<file>.id-<ID>.<slot>.state", or
/// "<file>.<slot>.state" without an ID (the name every such state had before). The same as
/// ReaderCore::StateFile::Name (cores/libretro/state_file.h), which the cores use.
std::string StateName(std::string_view game_file, std::string_view id, int slot);

/// Gives the states in `states` that are named after `game_file` alone the game's ID, so that
/// its core finds them: "<file>.<slot>.state" becomes "<file>.id-<ID>.<slot>.state". A slot that
/// already has a state with the ID keeps it, and the older file is left. Only for a file name
/// that one game of the console has: with two, the files cannot be told apart. Returns how
/// many were renamed.
int AdoptOldStates(const std::filesystem::path& states, std::string_view game_file, std::string_view id);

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

/// How many files under `from` have an older file of the same name in the same place under `to`:
/// the saves that a change of folder from `from` to `to` leaves behind, since a file already
/// there is kept. `place` says where under `to` a file goes, by its path under `from` ('/' between
/// folders; nothing: it is not copied); without it the place is the same.
int NewerFiles(const std::filesystem::path& from, const std::filesystem::path& to,
               const std::function<std::optional<std::string>(const std::string&)>& place = {});

/// The states as JSON for Android: [{"file","game","id","edition","slot","bytes","saved_ms"}].
std::string StatesJson(const std::vector<State>& states);

/// The saves as JSON for Android: [{"game","kind","paths":[...],"files","bytes","saved_ms"}].
std::string SavesJson(const std::vector<GameSave>& saves);

/// A game's name for a file named after its file ("SteinsGate.iso" for "/g/SteinsGate.iso"), as the
/// libretro cores name its states.
std::string FileName(std::string_view path);

// ---- Whether a game goes on from its resume state ----

/// Where a game keeps a save, as its core says it (reader_core_save_location).
struct SaveSpot {
    enum Kind { Folder = 0, File = 1, Prefix = 2 };
    int kind = Folder;
    /// For Prefix: the folders in `path` whose names begin with this (a PSP game's save data).
    std::string label;
    std::filesystem::path path;
};

/// The newest time a file of these saves was written (ms since 1970), 0 with none. Only the
/// game's own: of a PSP's SAVEDATA the folders that begin with the game's ID, so another game's
/// save changes nothing here.
int64_t NewestSave(const std::vector<SaveSpot>& spots);

/// The save a DS game has in the console's saves folder, by the name the DS core gives it: the
/// game file's, with ".sav" for its ending. For a DS core that does not say where it is.
SaveSpot DsSave(const std::filesystem::path& saves, std::string_view game_path);

/// What is known of a game's resume state when it is about to start, or as the shelf draws it.
struct ResumeFacts {
    bool note = false;         ///< the note written as the game was quit is there
    std::string note_path;     ///< the game file the note names
    int64_t note_saves_ms = 0; ///< the newest time of the game's saves as it was quit
    int64_t note_saved_ms = 0; ///< when the note was written
    /// The note's saves were found as `saves_ms` is now. False for a note written when the core
    /// did not say where they are and it says so now: the two times are not of the same files.
    bool note_measured = true;
    std::string game_path;     ///< the game file about to start
    bool state = false;        ///< a state is in the resume slot
    int64_t saves_ms = 0;      ///< the newest time of the game's saves now
};

enum class Resume {
    None,   ///< no state: the game starts as usual
    Offer,  ///< the state is the place the game was quit at, and nothing was saved since
    Manual, ///< a state is there but is not offered by itself (no note, another disc's, or the
            ///< saves changed since): the player may still ask for it
};

/// The one rule for both: the question at a game's start and the shelf's marks.
Resume DecideResume(const ResumeFacts& facts);

}  // namespace Saves
