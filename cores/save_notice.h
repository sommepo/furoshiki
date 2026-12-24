/* SPDX-FileCopyrightText: Reader fork contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * What a core tells the player (reader_core_host.notify) when a game's save could not be
 * written, in the same words for every console.
 */
#pragma once

namespace ReaderCore::SaveNotice {

/// While the game runs: the save is kept in memory and written again a few seconds later.
inline constexpr const char* FailedTitle = "Couldn't save the game";
inline constexpr const char* FailedText = "Trying again. Check the free space and the save folder";
/// As the game ends: it was tried one last time.
inline constexpr const char* LostTitle = "The last save couldn't be written";
inline constexpr const char* LostText = "Check the free space and the save folder";

/// A PlayStation game's card is there but cannot be read: its path is the text.
inline constexpr const char* UnreadableTitle = "The memory card can't be read";

} // namespace ReaderCore::SaveNotice
