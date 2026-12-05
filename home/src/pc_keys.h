// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The Steam Controller beside a PC game Furoshiki reads (Windows, without Steam). Left alone it
// is a keyboard and a mouse of its own, and its presses reached the game with Furoshiki's popup
// open over it (the maintainer, 2026-12-04, Rance 01 on the Z13: "cannot control popup with
// controller. down on dpad progresses text"). So while that game's window is in front, Furoshiki
// plays the controller as it does in its own window: the right pad is the pointer and the pads
// pressed are the mouse's buttons (SteamPad), and its buttons are the game's keys, sent from
// here. While the popup has the controller, no key goes to the game. Windows only; elsewhere
// this does nothing.

#include <cstdint>
#include <QtGlobal>

namespace Home::PcKeys {

/// Whether the window in front belongs to process `pid`. False on other systems.
[[nodiscard]] bool InFront(qint64 pid);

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
