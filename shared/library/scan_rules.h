// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Which files of a game folder are looked at. Walking the folders is each app's own.

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Library {

/// How many folders deep games are looked for: root, console, game, disc.
inline constexpr int GameFolderDepth = 4;

/// The consoles whose games can be found with no core installed.
[[nodiscard]] const std::vector<std::string>& ConsolesWithoutCore();

/// The types of file (lower case, no dot) a console's games come in, for a console with no core
/// installed: an installed core's own list (core.json's "types") is used before this. Empty for
/// a console not in ConsolesWithoutCore. Some of the types only a core can read (.cdi, .cia); a
/// search without one passes those files by.
[[nodiscard]] const std::vector<std::string>& GameTypes(std::string_view console);

/// A file that is a track of a disc whose cue sheet lies beside it is left to the sheet, when the
/// console's core takes sheets (`types`). These are the sheets to look for, by path. Empty when
/// the file stands for itself whatever is beside it.
[[nodiscard]] std::vector<std::string> SheetsFor(std::string_view path, const std::vector<std::string>& types);

/// Whether a file that is not there is on a drive that is not connected: it is in one of the game
/// folders (`folders`), and neither that folder nor the one above it is there. Such a game stays
/// in the library. Where only the folder is gone it was deleted, and its games are too. Paths have
/// '/' between their parts; `exists` says whether a folder is there.
[[nodiscard]] bool OnMissingDrive(std::string_view path, const std::vector<std::string>& folders,
                                  const std::function<bool(const std::string&)>& exists);

/// The type of a file in lower case without the dot, or empty.
[[nodiscard]] std::string FileType(std::string_view path);

} // namespace Library
