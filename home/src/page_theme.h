// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The shelf's theme as the pages, panels and windows beside it are drawn with it.

#include <functional>
#include <QColor>
#include <QFont>

namespace Home {

struct ThemeColours {
    QColor ground, raised, ink, muted, accent, rule;
};

/// For a screen over the window, or a window of its own.
struct PageTheme : ThemeColours {
    std::function<QFont(int face, double px, double spacing)> font; ///< 0 display, 1 text, 2 mono
};

/// For a line of the game's text over the desktop.
struct StripTheme : ThemeColours {
    QFont text, mono;
};

} // namespace Home
