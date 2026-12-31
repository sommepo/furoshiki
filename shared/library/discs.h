// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The discs of one game as one entry of the library. Discs are files in one folder whose names
// differ only in "(Disc N)", as Redump names them, or as floppy sets do in "(Disk 3 of 9)(Disk C)" or
// "(Disk C)". Paths are UTF-8 with '/' between folders.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Library {

/// The disc's number in a file's name, or 0 for a game on one disc.
[[nodiscard]] int DiscNumber(std::string_view name);

/// A floppy disk as a game asks for it, by its letter, with its number: "Disk C (3)" for the third
/// file. A name in brackets in the file's name takes the letter's place: "(Disk 2)(Disk A)" is
/// "Disk A (2)" and "(Disk 1)(System Disk)" is "System Disk (1)". `position` counts from 1 and is the
/// number of a file whose name has none.
[[nodiscard]] std::string FloppyLabel(std::string_view name, int position);

/// A title without its "(Disc N)".
[[nodiscard]] std::string WithoutDisc(std::string_view title);

/// The path in lower case with the disc taken out of the file's name: alike for every disc of a
/// game. Both apps keep the disc last played under it, so its form must not change.
[[nodiscard]] std::string DiscGroupKey(std::string_view path);

/// A file found by a search for games.
struct FoundDisc {
    std::string path;
    std::string record; ///< The key of the title record of the game's ID, or empty (docs/titles.md)
};

/// The files as games, in the order their first file has: each game's files as positions in
/// `found`, by disc number. Files named as discs of one game are one only when their title records
/// agree, or when neither has a record.
[[nodiscard]] std::vector<std::vector<std::size_t>> JoinDiscs(const std::vector<FoundDisc>& found);

/// Of the files in the folder of `path`, those that are discs of its game (`path` among them), in
/// disc order; only `path` for a game on one disc. Discs are files of the same type.
[[nodiscard]] std::vector<std::string> DiscsBeside(const std::string& path, const std::vector<std::string>& files);

/// A disc of the game being started, with what its file says it is.
struct LaunchDisc {
    std::string path;
    std::string id;     ///< The game ID read from the file, or empty
    std::string record; ///< The key of the ID's title record, or empty
};

/// The discs to start a game with, the one to boot first. A game that installs from one disc and
/// plays from another (cores/install_discs.h) boots its install disc. Otherwise it is the disc
/// remembered from the last time, else the one chosen. A disc of another title is left out.
[[nodiscard]] std::vector<std::string> DiscsForLaunch(const std::vector<LaunchDisc>& discs, const std::string& chosen,
                                                      const std::string& remembered);

} // namespace Library
