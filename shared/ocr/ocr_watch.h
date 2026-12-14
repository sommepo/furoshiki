// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// When a text area is to be read, as Furoshiki for Android decides it (OcrWatch.kt): once it
// looks other than when it was read last, and has then stood still for a while, so that a line
// being written out, a window sliding in and a fade are not read half way. Plain C++.

#include <cstdint>
#include <vector>

#include "meiki_ocr.h"

namespace Ocr {

/// What a text area looks like, small: its mean brightness and local contrast on a grid of 64 by 24.
struct Signature {
    static constexpr int Columns = 64;
    static constexpr int Rows = 24;
    int columns{}, rows{};
    std::vector<uint8_t> cells;
    std::vector<uint8_t> spread;

    /// The part of `picture` from (left, top) to (right, bottom), each 0 to 1 of it.
    static Signature Of(const Picture& picture, float left, float top, float right, float bottom);
    /// Several areas as one: a change in any of them is a change.
    static Signature Joined(const std::vector<Signature>& parts);
    /// The share of the grid (0 to 1) that differs from `other` by more than a flicker; 1 for
    /// another shape.
    [[nodiscard]] float ChangedShare(const Signature& other) const;
};

class Watch {
public:
    enum class Verdict {
        Wait,    ///< nothing to do: as it was read, or still changing
        Changed, ///< it began to change from what was read: what was read there is gone
        Read,    ///< it changed and stands still: read it now
    };

    /// settle_ms: how long it must stand still; min_change: the share that must differ from what
    /// was read; still_change: under this from one look to the next it stands still;
    /// longest_wait_ms: moving without a rest this long (a film behind the text), read anyway.
    explicit Watch(int64_t settle_ms = 350, float min_change = 0.006f, float still_change = 0.004f, int64_t longest_wait_ms = 4000)
        : settle_ms(settle_ms), min_change(min_change), still_change(still_change), longest_wait_ms(longest_wait_ms) {}

    /// A look at the area at `now` (milliseconds of a clock that only goes forward).
    Verdict See(const Signature& signature, int64_t now);
    /// The area is read at its next look, whatever it shows.
    void Forget();
    /// The area was read on request at its look `signature`: not read again until it changes.
    void MarkRead(const Signature& signature);

private:
    int64_t settle_ms;
    float min_change, still_change;
    int64_t longest_wait_ms;
    Signature read, last;
    bool has_read{}, has_last{};
    int64_t still_since{};
    int64_t moving_since{-1};
    bool told_changed{};
};

} // namespace Ocr
