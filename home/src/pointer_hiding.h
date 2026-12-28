// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdlib>
#include <QPoint>

namespace Home {

/// Whether the mouse pointer is out of the way: hidden by a controller's button or by Lookup mode,
/// shown again once the mouse or a trackpad moves it or presses one of its buttons.
class PointerHiding {
public:
    /// A mouse nudged by the desk moves a few pixels: that is no use of it.
    static constexpr int Slop = 6;

    [[nodiscard]] bool Hidden() const {
        return hidden;
    }

    void Hide(const QPoint& at) {
        if (!hidden) {
            hidden = true;
            from = at;
        }
    }

    /// Where the pointer is now, and whether a mouse button is down.
    void Look(const QPoint& at, bool pressed) {
        if (hidden && (pressed || std::abs(at.x() - from.x()) > Slop || std::abs(at.y() - from.y()) > Slop)) {
            hidden = false;
        }
    }

private:
    bool hidden{};
    QPoint from;
};

} // namespace Home
