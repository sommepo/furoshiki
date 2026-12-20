// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The CRT filter's older settings: a switch, ten presets and some two dozen values. Their text
// ("enabled=1;scanlines=0.55;...") is still met in two places: settings kept before there were
// kinds of screen, and cores built before then, which understand nothing else. Both ways of the
// conversion are here. Included by crt.cpp alone.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include "reader/core/crt.h"

namespace Reader::Crt::Old {

enum Place {
    Enabled,
    Scanlines,
    Beam,
    Lines,
    Sharpness,
    Mask,
    MaskStrength,
    Warp,
    Corners,
    Vignette,
    Glass,
    Glow,
    Halation,
    Bloom,
    Brightness,
    Warmth,
    Colour,
    Contrast,
    Convergence,
    Grain,
    Flicker,
    Frame,
    Hdr,
    Count
};

struct Row {
    const char* key;
    float initial;
    float span; ///< How far the value went from end to end, to compare two pictures
};

inline constexpr Row Rows[Count] = {
    {"enabled", 0, 1},          {"scanlines", 0.90f, 1},  {"beam", 0.55f, 1},       {"lines", 240, 720},
    {"sharpness", 0.55f, 1},    {"mask", 2, 4},           {"mask_strength", 0.70f, 1}, {"warp", 0.80f, 1},
    {"corners", 0.50f, 1},      {"vignette", 0.50f, 1},   {"glass", 0.45f, 1},      {"glow", 0.60f, 1},
    {"halation", 0.60f, 1},     {"bloom", 0.60f, 1},      {"brightness", 1.10f, 1}, {"warmth", 0.50f, 2},
    {"colour", 1.15f, 2},       {"contrast", 1.0f, 0.7f}, {"convergence", 0.40f, 1}, {"grain", 0.25f, 1},
    {"flicker", 0.20f, 1},      {"frame", 1, 3},          {"hdr", 0, 1},
};

using Picture = std::array<float, Count>;

/// The presets, from "scanlines" to "flicker" in the order above, and the screen each became.
struct Preset {
    Screen screen;
    float values[Flicker - Scanlines + 1];
};
inline constexpr Preset Presets[] = {
    // Old tube, strong
    {ScreenTelevision, {0.90f, 0.55f, 240, 0.55f, 2, 0.70f, 0.80f, 0.50f, 0.50f, 0.45f, 0.60f, 0.60f, 0.60f, 1.10f, 0.50f, 1.15f, 1.00f, 0.40f, 0.25f, 0.20f}},
    // Warm anime, soft
    {ScreenTelevision, {0.55f, 0.60f, 0, 0.70f, 2, 0.35f, 0.35f, 0.25f, 0.30f, 0, 0.35f, 0.30f, 0.50f, 1.05f, 0.35f, 1.05f, 1.00f, 0.15f, 0.10f, 0}},
    // Trinitron
    {ScreenTrinitron, {0.65f, 0.60f, 0, 0.85f, 1, 0.45f, 0.15f, 0.10f, 0.20f, 0, 0.25f, 0.20f, 0.50f, 1.05f, 0.10f, 1.05f, 1.00f, 0.05f, 0.05f, 0}},
    // Old television
    {ScreenTelevision, {0.45f, 0.75f, 0, 0.35f, 3, 0.40f, 0.60f, 0.45f, 0.45f, 0.40f, 0.50f, 0.50f, 0.50f, 1.05f, 0.45f, 1.05f, 1.00f, 0.40f, 0.30f, 0.30f}},
    // Arcade cabinet
    {ScreenArcade, {0.80f, 0.50f, 0, 0.60f, 2, 0.55f, 0.45f, 0.30f, 0.30f, 0, 0.40f, 0.35f, 0.60f, 1.10f, 0.20f, 1.20f, 1.00f, 0.15f, 0.10f, 0}},
    // Studio monitor
    {ScreenStudio, {0.85f, 0.45f, 0, 1.00f, 1, 0.30f, 0, 0, 0, 0, 0.15f, 0.10f, 0.40f, 1.05f, 0, 1.00f, 1.00f, 0, 0, 0}},
    // Vivid
    {ScreenTelevision, {0.90f, 0.55f, 0, 0.55f, 2, 0.30f, 0.80f, 0.50f, 0.55f, 0, 0.60f, 0.85f, 0.60f, 1.00f, 0.05f, 1.25f, 1.15f, 0.40f, 0.25f, 0.20f}},
    // Phosphor glow
    {ScreenTelevision, {0.75f, 0.55f, 0, 0.55f, 2, 0.35f, 0.80f, 0.50f, 0.60f, 0, 0.70f, 1.00f, 0.80f, 1.05f, 0.10f, 1.30f, 1.20f, 0.40f, 0.10f, 0}},
    // Bright tube (HDR)
    {ScreenTelevision, {0.90f, 0.60f, 0, 0.60f, 2, 0.85f, 0.70f, 0.45f, 0.45f, 0, 0.60f, 0.90f, 0.50f, 1.00f, 0.10f, 1.20f, 1.10f, 0.30f, 0.10f, 0}},
    // Scan lines only
    {ScreenLines, {0.60f, 0.60f, 0, 0.90f, 0, 0, 0, 0, 0, 0, 0.10f, 0, 0.50f, 1.00f, 0, 1.00f, 1.00f, 0, 0, 0}},
};

/// The older bend, of which the new curves are counted.
inline constexpr float BendX = 0.062f, BendY = 0.082f;

inline float Step(float value, float low, float high) {
    return std::clamp(std::round(value * 20.f) / 20.f, low, high);
}

/// The kind of screen an older picture is nearest to.
inline Screen Nearest(const Picture& old) {
    const bool no_pattern = old[Mask] < 0.5f || old[MaskStrength] < 0.05f;
    if (no_pattern && old[Warp] < 0.05f) {
        return ScreenLines;
    }
    const Preset* best = nullptr;
    float least = 1e9f;
    for (const Preset& preset : Presets) {
        float far = 0;
        for (int i = Scanlines; i <= Flicker; ++i) {
            // The pattern is a name, not an amount: the same or not.
            const float by = i == Mask ? (std::fabs(old[i] - preset.values[i - Scanlines]) > 0.5f ? 1.f : 0.f)
                                       : (old[i] - preset.values[i - Scanlines]) / Rows[i].span;
            far += by * by;
        }
        if (far < least) {
            least = far;
            best = &preset;
        }
    }
    return best->screen == ScreenLines ? ScreenTelevision : best->screen;
}

} // namespace Reader::Crt::Old
