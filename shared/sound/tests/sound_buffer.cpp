// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/core/sound_buffer.h"

#include <vector>
#include <catch2/catch_test_macros.hpp>

using Reader::SoundBuffer;

namespace {

constexpr uint32_t Rate = 48000;
constexpr SoundBuffer::Shape Shape{.cushion_ms = 60, .target_ms = 60, .most_ms = 200};

std::vector<int16_t> Loud(size_t frames) {
    return std::vector<int16_t>(frames * 2, 1000);
}

} // namespace

TEST_CASE("Sound waits for its cushion, at the start and after it ran out") {
    SoundBuffer buffer{Shape};
    std::vector<int16_t> out(960 * 2);
    buffer.Push(Loud(1600).data(), 1600, Rate); // 33 ms
    CHECK(buffer.Ready() == 0);
    CHECK(buffer.Pull(out.data(), 960) == 0);
    buffer.Push(Loud(1600).data(), 1600, Rate);
    CHECK(buffer.Ready() > 3000);
    REQUIRE(buffer.Pull(out.data(), 960) == 960);
    CHECK(out[0] == 0); // fades in
    CHECK(out[959 * 2] == 1000);

    while (buffer.Pull(out.data(), 960) == 960) {
    }
    buffer.RanDry();
    buffer.RanDry(); // still dry: counted once
    buffer.Push(Loud(800).data(), 800, Rate);
    CHECK(buffer.Pull(out.data(), 960) == 0);
    const auto counts = buffer.TakeCounts();
    CHECK(counts.dry == 1);
    CHECK(counts.cuts == 0);
    CHECK(counts.given == 4000);
    CHECK(buffer.TakeCounts().given == 0);
}

TEST_CASE("Uneven pieces are played without a gap") {
    SoundBuffer buffer{Shape};
    std::vector<int16_t> out(480 * 2);
    int gaps = 0;
    bool started = false;
    // A piece every 33 ms with the sound of the time since the last one; once a second it is 20 ms
    // late. The output takes 10 ms at a time.
    int last = 0;
    int next = 33;
    for (int ms = 0; ms < 20000; ++ms) {
        if (ms == next) {
            const size_t piece = static_cast<size_t>(ms - last) * Rate / 1000;
            buffer.Push(Loud(piece).data(), piece, Rate);
            last = ms;
            next = ms + (ms % 1000 < 33 ? 53 : 33);
        }
        if (ms % 10 == 0) {
            const size_t have = buffer.Pull(out.data(), 480);
            started = started || have > 0;
            if (started && have < 480) {
                ++gaps;
                buffer.RanDry();
            }
        }
    }
    CHECK(started);
    CHECK(gaps == 0);
    CHECK(buffer.WaitingMs() <= 200);
}

TEST_CASE("A core that is far ahead has its oldest sound cut") {
    SoundBuffer buffer{Shape};
    for (int i = 0; i < 100; ++i) {
        buffer.Push(Loud(800).data(), 800, Rate);
    }
    CHECK(buffer.WaitingMs() == 200);
    CHECK(buffer.TakeCounts().cuts > 0);
    buffer.Clear();
    CHECK(buffer.Ready() == 0);
}
