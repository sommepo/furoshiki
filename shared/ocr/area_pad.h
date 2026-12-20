// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Placing a text area with a controller, for the desktop program and the Android app alike. The
// area starts as a box with the shape and place of most games' message window; the left stick or
// the d-pad moves it and the right stick sizes it. Each program reads its controller, paints, and
// keeps the areas. Plain C++.

namespace Ocr {

/// A text area: a box in the game's picture, each number 0 to 1 of it.
struct AreaBox {
    float x{}, y{}, width{}, height{};
};

class AreaPad {
public:
    /// No text area is narrower or lower than this.
    static constexpr float Smallest = 0.03f;

    /// The controller as it is now.
    struct Input {
        float move_x{}, move_y{}; ///< The left stick, -1 to 1 (right and down positive)
        float size_x{}, size_y{}; ///< The right stick
        int pad_x{}, pad_y{};     ///< The d-pad: -1, 0 or 1
    };

    /// Goes on by `seconds` with the controller as it is. `aspect` is the picture's width over its
    /// height, so that the area goes as fast down as across. True when `area` changed.
    bool Step(const Input& input, float seconds, float aspect, AreaBox& area);

private:
    int pad_before_x{}, pad_before_y{};
    float repeat_in{};
};

} // namespace Ocr
