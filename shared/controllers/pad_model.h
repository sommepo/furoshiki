// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The controllers of the button mapping screens: read from pads.bin (models/make.mjs) and drawn as
// clean lines over one light and one shadow tone. Without a GPU, so it is the same everywhere; the
// Android app draws the same file by the same rules in its page (pads.js).

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Controllers {

using Vec3 = std::array<float, 3>;

struct PadPart {
    std::string name; ///< An input's id in controllers.json ("south"), or "body", "cross", "screen", "detail", "stick"...
    int kind{};       ///< 0 round, 1 the case, 2 a flat button, 3 a shoulder button, 4 a flat handheld's case
    int group{};      ///< No line is drawn between two parts of one group (the arms of a cross)
    std::uint32_t first{}, count{};
    Vec3 lo{}, hi{};
};

struct PadModel {
    static constexpr int W = 184, H = 120; ///< The maps' grid, of Step units a cell; the buttons' heights have twice that
    static constexpr float Step = 0.06f;
    std::vector<PadPart> parts;
    std::vector<Vec3> points, normals;
    std::vector<std::uint16_t> corners;
    std::vector<std::int8_t> slope, height;
    std::vector<std::uint8_t> rise;
    std::vector<std::uint8_t> shaded; ///< Which cells of `rise`'s grid a button's shadow can reach
    float lean{0.8f}; ///< How far it leans forward to show a shoulder button

    [[nodiscard]] int PartOf(std::string_view name) const; ///< Its index, or -1
};

/// The model of a pad by its id in controllers.json; empty parts when the file has none.
[[nodiscard]] PadModel ReadPadModel(const void* file, std::size_t size, std::string_view pad);

/// How a pad is held: it drifts a little, leans forward for a shoulder button and turns to its side.
struct PadPose {
    float lean{0.1f}, yaw{-0.16f}; ///< Eased towards the chosen button by Follow
    double seconds{};              ///< On the drift's own clock
    bool still{};                  ///< No drift (reduced motion)

    void Follow(const PadModel& model, std::string_view chosen, double elapsed);
};

/// A part's colours, 0xRRGGBB.
struct PadPartLook {
    std::uint32_t light{}, dark{}, line{};
    float line_alpha{1};
};

/// The case's two tones for a theme, and a part's of any colour.
[[nodiscard]] PadPartLook PadTones(std::uint32_t ground, std::uint32_t raised, std::uint32_t ink);
[[nodiscard]] std::uint32_t MixColours(std::uint32_t from, std::uint32_t to, float by);

/// Draws into `out` (width * height, 0xAARRGGBB, premultiplied). `looks` has one for each part.
void DrawPad(const PadModel& model, const PadPose& pose, const std::vector<PadPartLook>& looks, int width, int height, std::uint32_t* out);

/// Where a mark goes on a button: a plane on its face, as [a b c d e f] from the button's own units
/// (its radius 1, y down) to the picture. `facing`: 1 seen from straight before, 0 from the side.
struct PadMark {
    std::array<float, 6> to{};
    float facing{};
};
[[nodiscard]] PadMark MarkOn(const PadModel& model, const PadPart& part, const PadPose& pose, int width, int height);

} // namespace Controllers
