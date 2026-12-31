// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sound/speech_detector.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace {

std::string Weights() {
    std::ifstream file(READER_SHARED_DIR "/sound/speech_detector.bin", std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

/// Something like a voice: a buzz of 140 Hz and what a throat makes of it for あ and い in turn, four
/// syllables a second, from the first second to the third of four.
std::vector<std::int16_t> Voice(int rate, int channels) {
    std::vector<std::int16_t> out;
    double turn = 0;
    for (int i = 0; i < rate * 4; ++i) {
        const double t = static_cast<double>(i) / rate;
        const double pitch = 140 + 15 * std::sin(2 * std::numbers::pi * 0.7 * t);
        turn += pitch / rate;
        const bool open = static_cast<int>(t * 4) % 2 == 0;
        double sum = 0;
        for (int harmonic = 1; harmonic * pitch < 3800; ++harmonic) {
            const auto peak = [&](double at, double width) { return 1 / (1 + std::pow((harmonic * pitch - at) / width, 2)); };
            const double throat = open ? peak(800, 90) + 0.6 * peak(1250, 110) + 0.2 * peak(2600, 160) : peak(300, 70) + 0.4 * peak(2300, 130) + 0.3 * peak(3000, 170);
            sum += throat / std::sqrt(harmonic) * std::sin(2 * std::numbers::pi * harmonic * turn);
        }
        const double syllable = std::pow(std::sin(std::numbers::pi * std::fmod(t * 4, 1.0)), 0.6);
        const double level = t >= 1 && t < 3 ? 9000 * syllable * sum : 0;
        out.insert(out.end(), static_cast<std::size_t>(channels), static_cast<std::int16_t>(std::clamp(level, -32000.0, 32000.0)));
    }
    return out;
}

} // namespace

TEST_CASE("SpeechDetector: a voice, music and silence", "[sound]") {
    const auto detector = SpeechDetector::Open(Weights());
    REQUIRE(detector);
    const auto share = [&](const std::vector<std::int16_t>& samples, int rate, int channels, double from, double to) {
        const std::vector<float> chances = detector->Listen(samples.data(), static_cast<std::int64_t>(samples.size()) / channels, channels, rate);
        const auto at = [](double seconds) { return static_cast<std::ptrdiff_t>(seconds / SpeechDetector::WindowSeconds); };
        const auto spoken = std::count_if(chances.begin() + at(from), chances.begin() + at(to), [](float chance) { return chance >= 0.5F; });
        return static_cast<double>(spoken) / static_cast<double>(at(to) - at(from));
    };
    for (const int rate : {16000, 32000, 44100, 48000}) {
        const std::vector<std::int16_t> voice = Voice(rate, 2);
        INFO(rate);
        CHECK(share(voice, rate, 2, 1.3, 2.9) > 0.8);
        CHECK(share(voice, rate, 2, 0, 0.9) == 0);
        CHECK(share(voice, rate, 2, 3.4, 3.9) == 0);
    }
    // A chord that goes on.
    std::vector<std::int16_t> chord;
    for (int i = 0; i < 48000 * 3; ++i) {
        const double t = 2 * std::numbers::pi * i / 48000;
        chord.push_back(static_cast<std::int16_t>(4000 * (std::sin(262 * t) + std::sin(330 * t) + std::sin(392 * t))));
    }
    CHECK(share(chord, 48000, 1, 0, 2.9) == 0);
}

TEST_CASE("SpeechDetector: the answers are the published model's", "[sound]") {
    const auto detector = SpeechDetector::Open(Weights());
    REQUIRE(detector);
    const std::vector<std::int16_t> voice = Voice(16000, 1);
    const std::vector<float> chances = detector->Listen(voice.data(), static_cast<std::int64_t>(voice.size()), 1, 16000);
    REQUIRE(chances.size() == 125);
    // Computed by ONNX Runtime from the model file that the weights are from.
    for (const auto& [window, chance] : std::initializer_list<std::pair<std::size_t, double>>{{10, 0.002}, {31, 0.599}, {33, 0.841}, {35, 0.623}, {38, 0.676}, {42, 0.998}, {60, 1.0}, {93, 0.999}, {95, 0.385}, {97, 0.018}, {110, 0.0}}) {
        INFO(window);
        CHECK(chances[window] == Catch::Approx(chance).margin(0.01));
    }
}

TEST_CASE("SpeechDetector: nothing to hear, and weights cut short", "[sound]") {
    const std::string weights = Weights();
    CHECK_FALSE(SpeechDetector::Open({}));
    CHECK_FALSE(SpeechDetector::Open(std::string_view(weights).substr(0, weights.size() - 1)));
    CHECK_FALSE(SpeechDetector::Open(weights + "x"));
    const auto detector = SpeechDetector::Open(weights);
    REQUIRE(detector);
    CHECK(detector->Listen(nullptr, 0, 2, 48000).empty());
    const std::int16_t sample[2]{};
    CHECK(detector->Listen(sample, 1, 2, 48000).empty());
}
