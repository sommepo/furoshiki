// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sound/speech_levels.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

std::vector<double> SpeechLevels(const std::int16_t* samples, std::int64_t frames, int channels, int rate) {
    if (channels <= 0 || rate <= 0) {
        return {};
    }
    const std::int64_t window = std::max<std::int64_t>(rate / 50, 1);
    constexpr double Pi = 3.14159265358979323846;
    const double hp_alpha = 1.0 / (1.0 + 2.0 * Pi * 200.0 / static_cast<double>(rate));
    const double lp_w = 2.0 * Pi * 3400.0 / static_cast<double>(rate);
    const double lp_alpha = lp_w / (1.0 + lp_w);
    double prev_x = 0.0, prev_hp = 0.0, prev_lp = 0.0;
    std::vector<double> levels(static_cast<std::size_t>(frames / window));
    for (double& level : levels) {
        double sum = 0.0;
        for (std::int64_t f = 0; f < window; ++f) {
            double mono = 0.0;
            for (int c = 0; c < channels; ++c) {
                mono += *samples++;
            }
            mono /= static_cast<double>(channels);
            const double hp = hp_alpha * (prev_hp + mono - prev_x);
            const double lp = prev_lp + lp_alpha * (hp - prev_lp);
            prev_x = mono;
            prev_hp = hp;
            prev_lp = lp;
            sum += lp * lp;
        }
        level = std::sqrt(sum / static_cast<double>(window));
    }
    return levels;
}
