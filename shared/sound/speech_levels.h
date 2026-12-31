// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <vector>

/// How loud the band of a voice (200 to 3400 Hz) is in a mono mix of `samples`, which are
/// interleaved: one value for each whole 20 ms. Bass, rumble and cymbals count for little in it.
[[nodiscard]] std::vector<double> SpeechLevels(const std::int16_t* samples, std::int64_t frames, int channels, int rate);
