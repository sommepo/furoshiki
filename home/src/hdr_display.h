// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

class QWidget;

namespace Home {

/// What a window's display says of its HDR.
struct HdrDisplay {
    bool on = false;      ///< HDR is switched on there
    float white = 200.f;  ///< Paper white as the system draws it, in nits
    float peak = 0.f;     ///< The brightest it reaches, in nits, or 0 when it does not say
};

/// The display `window` stands on. Only Windows says it; elsewhere HDR is off.
[[nodiscard]] HdrDisplay HdrDisplayOf(const QWidget* window);

} // namespace Home
