// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A game file's console and ID, read from the file itself without any core: a disc's boot file
// or header (plain and raw images, .cso, cue sheets, GD-ROM sheets, CHD, playlists), a PSP's
// PARAM.SFO, a 3DS or DS cartridge's header, a Vita package's param.sfo. Each ID is the one the
// console's core reports for the game (reader_core_api.identify), so the two can stand in for
// each other. Plain C++ with libchdr: the desktop program and the Android app build the same
// files.

#include <string>

namespace Identify {

/// What a file was found to be.
enum class Result {
    Found,    ///< A game: `console` and `id` are set, `title` where the file has one
    NotAGame, ///< A file this reader can read that is no game of any console (a BIOS, a zip
              ///< of something else, a disc without a boot file)
    Unknown,  ///< A kind of file this reader does not read (.zso, .cdi, .nsp...): its core's
              ///< identify has to answer
};

struct Game {
    std::string console; ///< The console's key, as its core's info names it: ps1, ps2, psp, dc,
                         ///< 3ds, nds, psvita
    std::string id;      ///< SLPS-01645, ULJM05887, HDR-0072, 0004000000123400, PCSG00488
    std::string title;   ///< As the file names the game (PARAM.SFO's TITLE...), else empty
};

/// Reads `path` (UTF-8; a file, or a folder for a dumped Vita game).
[[nodiscard]] Result IdentifyFile(const std::string& path, Game& game);

/// The console a file's type belongs to alone, where only one console has such files (".nsp"
/// is the Switch's, ".ain" System 4's), else empty. `extension` is lower case without the dot.
[[nodiscard]] std::string ConsoleOfExtension(const std::string& extension);

/// The PC engine whose game this program is, as its core's key ("bgi", "lucifen", "kirikiri", "nscripter",
/// "catsystem2", "siglus"); empty for any other program, an engine's settings program or uninstaller among them. The core gives the ID.
[[nodiscard]] std::string EngineOfProgram(const std::string& path);

} // namespace Identify
