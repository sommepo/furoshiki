// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The game's sound between the core that makes it and the output that plays it.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

namespace Reader {

/// A core makes its sound by its own clock and in uneven pieces; the output plays it by the sound
/// card's. The two never quite agree, so what waits grows or shrinks. Each piece is played slightly
/// faster or slower (at most MaxStretch, which is not heard) so that what waits stays near the
/// target. At the start, and after the sound ran out, nothing is given until a cushion is there.
/// Frames are pairs of 16-bit samples, left first. Any thread.
class SoundBuffer {
public:
    struct Shape {
        int cushion_ms; ///< What must wait before the sound starts
        int target_ms;  ///< What should wait here while it plays, beyond the output's own buffer
        int most_ms;    ///< What may wait at most (a paused core, a hitch): the oldest is cut
    };
    struct Counts {
        int dry;       ///< Times the sound ran out
        int cuts;      ///< Times it had to be cut
        int64_t given; ///< Frames the core gave
    };

    explicit SoundBuffer(Shape shape_) : shape{shape_} {}

    void Push(const int16_t* samples, size_t frames, uint32_t rate) {
        std::scoped_lock lock{mutex};
        if (rate != sound_rate) {
            sound_rate = rate;
            buffer.clear();
            primed = false;
            phase = 0;
        }
        const double target = rate * shape.target_ms / 1000.0;
        const double waiting = static_cast<double>(buffer.size() / 2);
        // Above the target: more input for each output frame, fewer frames out.
        const double step = 1.0 + std::clamp((waiting - target) / target, -1.0, 1.0) * MaxStretch;
        const auto at = [&](int64_t i, int channel) -> double {
            return i == 0 ? last[channel] : samples[(i - 1) * 2 + channel];
        };
        double position = phase; // 0 is the last frame of the piece before
        const auto count = static_cast<int64_t>(frames);
        while (position < static_cast<double>(count)) {
            const auto i = static_cast<int64_t>(position);
            const double fraction = position - static_cast<double>(i);
            for (int channel = 0; channel < 2; ++channel) {
                const double value = at(i, channel) * (1 - fraction) + at(i + 1, channel) * fraction;
                buffer.push_back(static_cast<int16_t>(std::clamp(value, -32768.0, 32767.0)));
            }
            position += step;
        }
        phase = position - static_cast<double>(count);
        if (count > 0) {
            last[0] = samples[(count - 1) * 2];
            last[1] = samples[(count - 1) * 2 + 1];
        }
        counts.given += count;
        const size_t most = Samples(shape.most_ms);
        if (buffer.size() > most) {
            buffer.erase(buffer.begin(), buffer.end() - static_cast<ptrdiff_t>(most));
            ++counts.cuts;
        }
    }

    /// Frames that Pull would give now: none until the cushion is there.
    [[nodiscard]] size_t Ready() {
        std::scoped_lock lock{mutex};
        return Prime() ? buffer.size() / 2 : 0;
    }

    /// Takes up to `frames` and returns how many there were; the rest of `out` is left as it is.
    size_t Pull(int16_t* out, size_t frames) {
        std::scoped_lock lock{mutex};
        if (!Prime()) {
            return 0;
        }
        const size_t have = std::min(frames, buffer.size() / 2);
        std::copy_n(buffer.begin(), have * 2, out);
        buffer.erase(buffer.begin(), buffer.begin() + static_cast<ptrdiff_t>(have * 2));
        if (starting && have > 0) {
            const size_t fade = std::min(FadeFrames, have);
            for (size_t i = 0; i < fade * 2; ++i) {
                out[i] = static_cast<int16_t>(out[i] * static_cast<int>(i / 2) / static_cast<int>(fade));
            }
            starting = false;
        }
        return have;
    }

    /// The output played all it had: the sound waits for the cushion again.
    void RanDry() {
        std::scoped_lock lock{mutex};
        if (primed) {
            ++counts.dry;
            primed = false;
        }
    }

    void Clear() {
        std::scoped_lock lock{mutex};
        buffer.clear();
        primed = false;
    }

    /// What happened since it was last asked.
    Counts TakeCounts() {
        std::scoped_lock lock{mutex};
        return std::exchange(counts, Counts{});
    }

    [[nodiscard]] int WaitingMs() {
        std::scoped_lock lock{mutex};
        return static_cast<int>(buffer.size() / 2 * 1000 / std::max<uint32_t>(sound_rate, 1));
    }

private:
    static constexpr double MaxStretch = 0.005;
    static constexpr size_t FadeFrames = 64;

    [[nodiscard]] size_t Samples(int ms) const {
        return static_cast<size_t>(sound_rate) * static_cast<size_t>(ms) / 1000 * 2;
    }
    bool Prime() {
        if (!primed && !buffer.empty() && buffer.size() >= Samples(shape.cushion_ms)) {
            primed = true;
            starting = true;
        }
        return primed;
    }

    const Shape shape;
    std::mutex mutex;
    std::vector<int16_t> buffer;
    uint32_t sound_rate{44100};
    double phase{};
    double last[2]{};
    bool primed{};
    bool starting{};
    Counts counts{};
};

} // namespace Reader
