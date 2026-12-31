// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Where somebody speaks in a recording, music and noises under the voice or not: the Silero VAD v5
// network (MIT) at 16 kHz, computed here without a runtime. Its weights are in
// speech_detector.bin, which tools/speech_weights.py writes from the published model.

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

class SpeechDetector {
public:
    /// How much sound one answer is about.
    static constexpr double WindowSeconds = 0.032;

    /// `weights` is the contents of speech_detector.bin. Null where they are not whole.
    [[nodiscard]] static std::unique_ptr<SpeechDetector> Open(std::string_view weights);
    ~SpeechDetector();

    /// How likely each window of the recording has speech in it, 0 to 1. `samples` are interleaved.
    /// Any number of threads may ask at once.
    [[nodiscard]] std::vector<float> Listen(const std::int16_t* samples, std::int64_t frames, int channels, int rate) const;

private:
    struct Network;
    explicit SpeechDetector(std::unique_ptr<Network> network);
    std::unique_ptr<Network> network;
};
