// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Steam Controller input translation for hooked PC games on Windows (when running without Steam).
// In lizard mode, the controller emits raw keyboard/mouse events that reach the game even while
// the dictionary popup is open. While a hooked game window is focused, Furoshiki takes ownership
// of the controller via SteamPad (right trackpad as pointer, trackpad clicks as mouse buttons) and
// translates its buttons into keyboard events for the game here, suppressing them whenever the
// popup owns controller input. No-op on non-Windows platforms.

#include <cstdint>
#include <QtGlobal>

namespace Home::PcKeys {

/// Whether the window in front belongs to process `pid`. False on other systems.
[[nodiscard]] bool InFront(qint64 pid);
/// Whether the window in front is `window` (a HWND), or a window of its own. False on other systems.
[[nodiscard]] bool WindowInFront(quintptr window);

/// The game's keys, as the controller's buttons say:
///   the d-pad and the left stick: the arrow keys
///   south (A): Enter          east (B): Escape
///   west (X): Space           Start: Escape
///   L1, R1: Page Up, Page Down
///   right trigger: Ctrl, held as long as it is
/// Each key goes down when its button does and up when it is let go.
class Player {
public:
    ~Player();
    /// The controller's state now: buttons by SDL's numbers (ReaderApp::SteamBridge::Button),
    /// the axes in SteamBridge::Axis's order. `on` false: every key held is let go and none is
    /// pressed (the popup has the controller, or the game is not in front).
    void Play(std::uint32_t buttons, const int* axes, bool on);

private:
    std::uint32_t down{}; ///< The keys sent down and not yet up, by their place in the table
};

} // namespace Home::PcKeys
