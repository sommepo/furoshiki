// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The windows of an X display (Linux: a desktop's X server, a Wayland desktop's XWayland, the X
// server gamescope gives its games on a Steam Deck): what window_list.h and hook_processes.h
// know a game's window by where there is no Windows. A game that Wine or Proton runs has an X
// window there, named by its Windows program ("rance01.exe") and carrying its Linux process.
//
// Asked over a connection of this file's own (libxcb, the display DISPLAY names), so it works
// whatever Qt draws with, also without a display of Qt's own. Where no display is reached, and
// where the program was built without libxcb, there are no windows.

#include <QList>
#include <QRect>
#include <QString>

namespace Home::X11 {

struct Window {
    quint32 id{};
    QString title;   ///< _NET_WM_NAME, else WM_NAME, else its program's name
    QString program; ///< The first name of WM_CLASS: under Wine the program file, "rance01.exe"
    qint64 pid{};    ///< _NET_WM_PID; 0 where it has none
    QRect place;     ///< Its inside on the display, in the display's own pixels
};

/// The windows shown now that a window manager would manage (no menus or tooltips), at least 64
/// pixels each way, the one in front first; none of this process's own.
[[nodiscard]] QList<Window> Windows();
/// Where that window's inside is now, in the display's pixels; empty when it is gone or not shown.
[[nodiscard]] QRect Place(quint32 id);
/// Whether the display is one of gamescope's (the Steam Deck's Game Mode, or gamescope run by
/// hand): it shows one window at a time, scaled, and one more window over it.
[[nodiscard]] bool Gamescope();
/// How ShowOver ended.
enum class Over {
    Done,  ///< The window is marked (or the display is not gamescope's, where nothing is needed)
    Later, ///< The window is not on the display yet: gamescope reads the marks of a shown window only
    Never, ///< No app could be named for the game
};

/// Under gamescope, has it draw a window of this program over another program's window. gamescope
/// lays a second window over the one it shows only when both belong to one app, which it reads
/// from each window's STEAM_GAME; so `own` is given the app of `game`: what the game's window says
/// already, else `steam_app` (the app Steam started the game as, 0 when it did not; the game's
/// window is given it too, unless Steam's mark is on this display), else, where
/// gamescope runs by hand without Steam, the game's own window number, which the game's window
/// is then given too. With `decoration` it is also marked as Wine marks a layered, click-through
/// window: gamescope then draws it over the game as a "decoration" and gives it neither the pointer
/// nor the keyboard, which stay with the game. Without, gamescope makes it its "override" window,
/// drawn over the game too, which takes the pointer where it lies and the whole keyboard (seen on a
/// Steam Deck, gamescope 3.16.30, 2026-12-03: Return then went to the popup, not the game). A
/// window is marked once it is shown, and again each time it is shown anew: gamescope listens to
/// a window's marks from then on (a mark set before was not acted on).
Over ShowOver(quint32 own, quint32 game, quint32 steam_app, bool decoration);

} // namespace Home::X11
