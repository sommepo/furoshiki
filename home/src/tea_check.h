// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The tea check: a checkerboard behind the pages that fades from the upper left corner, whose
// tiles turn over now and then to a lighter back. It can stay on one colour or cycle slowly
// through all six. The numbers only, without Qt; shelf_page.inc (PaintTeaCheck) draws it.
// Furoshiki for Android draws the same in assets/front/tea.js: a change to a number here is made
// there too.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace Home::Tea {

struct Colour {
    int red, green, blue;
};

struct Flavour {
    const char* key;
    const char* name;
    Colour front, back;
};

/// The six checkerboard palettes, ordered around the hue wheel so cycling stays smooth:
/// sencha, genmaicha, hojicha, vermilion, sakura, indigo. They keep their colours on every theme.
inline constexpr std::array<Flavour, 6> Flavours{{
    {"sencha", "Sencha", {0x62, 0xad, 0x70}, {0xc4, 0xe3, 0xb8}},
    {"genmaicha", "Genmaicha", {0xa2, 0xa5, 0x7f}, {0xde, 0xdc, 0xc4}},
    {"hojicha", "Hojicha", {0xb9, 0x97, 0x5c}, {0xea, 0xd3, 0xa2}},
    {"vermilion", "Vermilion", {0xc9, 0x5d, 0x47}, {0xeb, 0xb4, 0xa4}},
    {"sakura", "Sakura", {0xcf, 0x7f, 0x92}, {0xf0, 0xcd, 0xd4}},
    {"indigo", "Indigo", {0x5a, 0x84, 0xb8}, {0xb8, 0xd1, 0xeb}},
}};

[[nodiscard]] inline const Flavour* Find(const char* key) {
    if (key == nullptr) {
        return nullptr;
    }
    for (const Flavour& one : Flavours) {
        if (std::strcmp(one.key, key) == 0) {
            return &one;
        }
    }
    return nullptr;
}

inline constexpr double Steep = 60;   ///< Seconds from one tea's colours to the next one's
inline constexpr double Side = 44;    ///< A tile's side on the 1280 by 720 sheet
inline constexpr double Round = 48;   ///< Seconds between two of a tile's turns to its back
inline constexpr double Turn = 2.3;   ///< Seconds a turn takes
inline constexpr double Away = 0.28;  ///< The share of the round a tile shows its back for
inline constexpr double Reach = 0.85; ///< Where the fade ends, as a share of the window's width

/// On a dark ground a tile is the tea in shade and nearly opaque: a thin tint would take the
/// ground's hue. The lighter back is shaded more than the front, because titles stand on it.
/// On a light ground a tile is a tint of the tea itself.
inline constexpr double DarkShade = 0.7, DarkBackShade = 0.6, DarkStrength = 0.92, LightStrength = 0.72;

[[nodiscard]] inline Colour Shown(const Colour& tea, bool light_ground, bool back) {
    if (light_ground) {
        return tea;
    }
    const double by = back ? DarkBackShade : DarkShade;
    const auto shade = [by](int channel) { return static_cast<int>(std::lround(channel * by)); };
    return {shade(tea.red), shade(tea.green), shade(tea.blue)};
}

/// The colours at `seconds`, on the way from one tea to the next; before 0 (motion is off) the first's.
[[nodiscard]] inline Flavour Now(double seconds) {
    if (seconds < 0) {
        return Flavours[0];
    }
    const double at = seconds / Steep;
    const double through = at - std::floor(at);
    const double eased = through * through * (3 - 2 * through);
    const auto which = static_cast<std::size_t>(at) % Flavours.size();
    const Flavour& from = Flavours[which];
    const Flavour& to = Flavours[(which + 1) % Flavours.size()];
    const auto mix = [eased](const Colour& a, const Colour& b) {
        const auto one = [eased](int x, int y) { return static_cast<int>(std::lround(x + (y - x) * eased)); };
        return Colour{one(a.red, b.red), one(a.green, b.green), one(a.blue, b.blue)};
    };
    return {"tea", "Tea check (cycle)", mix(from.front, to.front), mix(from.back, to.back)};
}

/// The colours for `key` at `seconds`: cycling when `key` is "tea", or the named flavour's own
/// colours. Returns false when `key` is not a tea-check background.
[[nodiscard]] inline bool Resolve(const char* key, double seconds, Flavour* out) {
    if (key == nullptr || out == nullptr) {
        return false;
    }
    if (std::strcmp(key, "tea") == 0) {
        *out = Now(seconds);
        return true;
    }
    if (const Flavour* fixed = Find(key)) {
        *out = *fixed;
        return true;
    }
    return false;
}

/// How strong the pattern is at a place of the window, given as shares of its width and height.
[[nodiscard]] inline double Fade(double across, double down) {
    return std::pow(std::clamp(1 - std::hypot(across, down * 0.75) / Reach, 0.0, 1.0), 1.2);
}

/// How much of that is left behind text, at a height of the sheet: the row of tabs always, and
/// everything by `page` (0 on the shelf, 1 on a page of text over it: settings, statistics...).
[[nodiscard]] inline double Behind(double y, double page) {
    const double tabs = 1 - std::clamp((y - 70) / 30, 0.0, 1.0);
    return 1 - 0.62 * std::max(tabs, page);
}

struct Face {
    double width{1};   ///< The share of its side that a tile is wide just now
    bool back{false};  ///< Whether it shows its lighter back
};

/// A tile at `seconds`; before 0 (motion is off) every tile lies still, front up.
[[nodiscard]] inline Face At(int column, int row, double seconds) {
    if (seconds < 0) {
        return {};
    }
    const auto part = [](double value) { return value - std::floor(value); };
    const double own = part(std::sin(column * 127.1 + row * 311.7) * 43758.5453);
    const double at = part(seconds / Round + own);
    const double turn = Turn / Round;
    const double through = at < turn ? at / turn : at >= Away && at < Away + turn ? (at - Away) / turn : 1;
    const bool going_back = at < Away;
    const double eased = through * through * (3 - 2 * through);
    return {std::max(std::fabs(std::cos(eased * 3.14159265358979323846)), 0.04), eased >= 0.5 ? going_back : !going_back};
}

} // namespace Home::Tea
