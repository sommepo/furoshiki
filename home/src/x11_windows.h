// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// X11 window enumeration and gamescope overlay helpers for Linux (standard X11, XWayland, and
// gamescope on Steam Deck), used by window_list.h and hook_processes.h. Wine and Proton games
// expose X windows whose WM_CLASS names the Windows executable (e.g., "rance01.exe") and whose
// _NET_WM_PID holds the Linux process ID.
//
// Uses a dedicated libxcb connection to DISPLAY so it works regardless of Qt's active platform
// plugin. Returns empty results when DISPLAY is unreachable or libxcb is not compiled in.

#include <QList>
#include <QRect>
#include <QString>

namespace Home::X11 {

struct Window {
    quint32 id{};
    QString title;   ///< _NET_WM_NAME, falling back to WM_NAME, then program name
    QString program; ///< First WM_CLASS entry (under Wine, the executable name such as "rance01.exe")
    qint64 pid{};    ///< _NET_WM_PID, or 0 if unset
    QRect place;     ///< Window geometry in root display pixels
};

/// Lists currently viewable, window-manager-managed windows at least 64x64 pixels, ordered
/// front-to-back and excluding windows owned by this process.
[[nodiscard]] QList<Window> Windows();
/// Returns the window's geometry in root display pixels, or an empty rect if hidden or gone.
[[nodiscard]] QRect Place(quint32 id);
/// Asks the window manager to bring the window to the front (_NET_ACTIVE_WINDOW).
void Raise(quint32 id);
/// Returns true when connected to a gamescope X display (such as Steam Deck Game Mode).
[[nodiscard]] bool Gamescope();
/// Result of ShowOver().
enum class Over {
    Done,  ///< Properties applied (or not running under gamescope)
    Later, ///< Window is not viewable yet; gamescope only reads properties on mapped windows
    Never, ///< Could not determine an app ID for the target game window
};

/// Configures gamescope to composite `own` over `game`. Gamescope only overlays a second window
/// when both share the same STEAM_GAME app ID, so `own` receives `game`'s existing STEAM_GAME
/// property, or `steam_app` if launched by Steam (also applied to `game` unless Steam's control
/// property is present on this root window), or `game`'s window ID when running standalone under
/// gamescope without Steam. When `decoration` is true, `own` is also tagged with Wine's layered
/// click-through extended style so gamescope treats it as a non-interactive decoration overlay
/// and keeps pointer and keyboard focus on the game. When false, gamescope treats it as an
/// override window that captures pointer clicks within its bounds and all keyboard input
/// (observed on gamescope 3.16.30, where Return goes to the popup instead of the game). Must be
/// called after the window is mapped and repeated whenever it is shown again, because gamescope
/// ignores properties set prior to mapping.
Over ShowOver(quint32 own, quint32 game, quint32 steam_app, bool decoration);

} // namespace Home::X11
