// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "area_pad.h"

#include <algorithm>
#include <cmath>

namespace Ocr {

namespace {

constexpr float DeadZone = 0.18f;
/// Parts of the picture's width a second with the stick all the way over.
constexpr float MoveSpeed = 0.6f, SizeSpeed = 0.45f;
constexpr float PadStep = 0.01f, RepeatAfter = 0.3f, RepeatEvery = 0.05f;

/// A stick's push beyond its dead zone, 0 to 1, squared for fine control, along its direction.
void Curve(float& push_x, float& push_y) {
    const float length = std::hypot(push_x, push_y);
    if (!(length > DeadZone)) {
        push_x = push_y = 0;
        return;
    }
    const float beyond = std::min(1.0f, (length - DeadZone) / (1 - DeadZone));
    const float scale = beyond * beyond / length;
    push_x *= scale;
    push_y *= scale;
}

/// Grows or shrinks one side from its start; at the picture's edge it grows the other way.
void Size(float& start, float& length, float by) {
    length = std::clamp(length + by, AreaPad::Smallest, 1.0f);
    start = std::clamp(start, 0.0f, 1.0f - length);
}

} // namespace

bool AreaPad::Step(const Input& input, float seconds, float aspect, AreaBox& area) {
    seconds = std::clamp(seconds, 0.0f, 0.1f); // a stall does not throw the area across
    aspect = aspect > 0 ? aspect : 1.0f;
    const AreaBox before = area;

    float move_x = input.move_x, move_y = input.move_y;
    Curve(move_x, move_y);
    move_x *= MoveSpeed * seconds;
    move_y *= MoveSpeed * aspect * seconds;

    // The d-pad goes a hundredth at a press, and on while held.
    if (input.pad_x != pad_before_x || input.pad_y != pad_before_y) {
        move_x += input.pad_x != pad_before_x ? static_cast<float>(input.pad_x) * PadStep : 0;
        move_y += input.pad_y != pad_before_y ? static_cast<float>(input.pad_y) * PadStep : 0;
        repeat_in = RepeatAfter;
    } else if (input.pad_x != 0 || input.pad_y != 0) {
        repeat_in -= seconds;
        if (repeat_in <= 0) {
            move_x += static_cast<float>(input.pad_x) * PadStep;
            move_y += static_cast<float>(input.pad_y) * PadStep;
            repeat_in = RepeatEvery;
        }
    }
    pad_before_x = input.pad_x;
    pad_before_y = input.pad_y;
    if (move_x != 0 || move_y != 0) {
        area.x = std::clamp(area.x + move_x, 0.0f, std::max(0.0f, 1.0f - area.width));
        area.y = std::clamp(area.y + move_y, 0.0f, std::max(0.0f, 1.0f - area.height));
    }

    float size_x = input.size_x, size_y = input.size_y;
    Curve(size_x, size_y);
    if (size_x != 0) {
        Size(area.x, area.width, size_x * SizeSpeed * seconds);
    }
    if (size_y != 0) {
        Size(area.y, area.height, size_y * SizeSpeed * aspect * seconds);
    }
    return area.x != before.x || area.y != before.y || area.width != before.width || area.height != before.height;
}

} // namespace Ocr
