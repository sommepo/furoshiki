// SPDX-FileCopyrightText: PPSSPP Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The reader app's main screen: categories across, their entries below, in the manner of
// the PSP's own menu. It is built from the emulator's interface parts and replaces the
// contents of its main screen; the emulator's classic screen stays one entry away.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Common/File/Path.h"

namespace UI {
class ViewGroup;
}

namespace ReaderXmb {

/// Callbacks invoked by main screen menu entries.
struct Host {
	std::function<void(const Path &)> launch;
	std::function<void()> settings;
	std::function<void()> classic; ///< Switch to PPSSPP's classic main screen
	std::function<void()> folder;  ///< Open the game directory picker
	std::function<void()> save_sync; ///< Open the save sync screen
	std::function<void()> exit;
	std::function<void()> rebuild; ///< Rebuild the screen after an internal setting changes
};

/// Returns true when the reader XMB is active (false when the classic main screen is selected).
bool Enabled();
void SetEnabled(bool enabled);

/// Returns true when the Games list shows all detected games rather than only supported titles
/// (disabled by default).
bool AllGames();
void SetAllGames(bool all);

/// Adds a game directory to the persisted scan list.
void RememberFolder(const std::string &folder);

/// Returns the current month's background color (ABGR) for secondary emulator screens.
uint32_t GroundColor();

/// Builds the reader XMB view hierarchy.
UI::ViewGroup *Build(const Host &host);

/// Metadata for a supported game found in the configured game directories.
struct ReadableGame {
	std::string id, title, path;
};
/// Returns supported games discovered so far; newly added files appear once background ID
/// scanning completes.
std::vector<ReadableGame> ReadableGames();

}  // namespace ReaderXmb
