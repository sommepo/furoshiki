// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Where the PSP core keeps saves in the folder it is given as its memory stick. PPSSPP keeps
// them in the stick's PSP folder, but takes a stick whose own name is "PSP" (in any letter case)
// for that folder itself: saves chosen to be in "Saves/PSP" are in Saves/PSP/SAVEDATA, those in
// "saves" are in saves/PSP/SAVEDATA (Core/Util/PathUtil.cpp, GetPSPFolderOf).
//
// Furoshiki used to copy saves to Saves/PSP/PSP/SAVEDATA, where the core does not look. The
// repair here brings those to where it does.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Saves {

/// Whether the core takes `stick` for the PSP folder itself.
[[nodiscard]] bool PspStickIsPspFolder(const std::filesystem::path& stick);

/// The PSP folder of `stick`: SAVEDATA is in it.
[[nodiscard]] std::filesystem::path PspFolder(const std::filesystem::path& stick);

/// Where the file `relative` of the stick `from` goes in the stick `to` ('/' between folders).
/// Nothing for a file that the core does not read in `from`: the repair's folders.
[[nodiscard]] std::optional<std::string> PspCopyPath(const std::filesystem::path& from, const std::filesystem::path& to,
                                                     std::string_view relative);

/// What RepairPspStick did, in saves (a save is a folder of SAVEDATA).
struct PspRepair {
    int added = 0;    ///< copied to where the core looks, where there was none of that name
    int replaced = 0; ///< newer than the one the core had, which is kept in `kept`
    int older = 0;    ///< older than the one the core has: left where it is
    int failed = 0;   ///< could not be copied; tried again at the next call
    std::filesystem::path kept; ///< the folder with the saves that were replaced
};

/// The folder, in a stick named PSP, that keeps saves replaced by the repair.
inline constexpr std::string_view PspReplacedFolder = "Replaced saves";

/// Copies the saves in `stick`/PSP/SAVEDATA to `stick`/SAVEDATA where the core takes `stick` for
/// the PSP folder. Of two saves of one name the newer is used and the other is kept. Nothing is
/// deleted, and it is done once for a folder.
PspRepair RepairPspStick(const std::filesystem::path& stick);

} // namespace Saves
