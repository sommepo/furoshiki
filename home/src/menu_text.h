// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>

namespace Home::MenuText {

/// The sizes of the menus' text (Settings › Display): Normal, Large, Extra large.
inline constexpr std::array<double, 3> Sizes{1.0, 1.15, 1.3};
/// Text this large (in the sheet's units) is large enough at every size.
inline constexpr double Enough = 20;

inline int chosen = 0;

/// The size to draw text of `px` at. The small text grows and headings stay as they are, so that
/// the pages keep their layout.
[[nodiscard]] inline double Px(double px) {
    return px >= Enough ? px : std::min(Enough, px * Sizes[chosen]);
}

} // namespace Home::MenuText
