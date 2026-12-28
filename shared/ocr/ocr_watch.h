// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// When a text area is to be read, on the desktop and Android: once it looks other than when it was
// read last, and has then stood still for a while, so that a line being written out, a window
// sliding in and a fade are not read half way. A small place that goes on moving, as the turning
// or blinking symbol that waits for a press does, counts as still. Plain C++.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "ocr_engine.h"

namespace Ocr {

/// What a text area looks like, small: its mean brightness and local contrast on a grid of 64 by 24.
struct Signature {
    static constexpr int Columns = 64;
    static constexpr int Rows = 24;
    static constexpr int Tolerance = 18; ///< a cell that differs by more has changed
    int columns{}, rows{};
    std::vector<uint8_t> cells;
    std::vector<uint8_t> spread;

    /// The part of `picture` from (left, top) to (right, bottom), each 0 to 1 of it.
    static Signature Of(const Picture& picture, float left, float top, float right, float bottom);
    /// Several areas as one: a change in any of them is a change.
    static Signature Joined(const std::vector<Signature>& parts);
    /// The share of the grid (0 to 1) that differs from `other` by more than a flicker, without
    /// the cells `but` skips; 1 for another shape.
    [[nodiscard]] float ChangedShare(const Signature& other, const class Restless* but = nullptr) const;
};

/// The cells of an area that move back and forth without rest while the others may stand still: a
/// symbol that turns, bobs or blinks. Text does not: a cell of it changes one way as a letter comes,
/// and back when the line goes. They count only while they are few; where more of the area moves
/// (a film behind the text) none does.
class Restless {
public:
    /// tolerance: a cell that differs by more has changed; most: more cells than this are not a symbol.
    Restless(int tolerance, int most) : tolerance(tolerance), most(most) {}

    /// The next look: brightness, and contrast where there is any (empty: none), `columns` to a row.
    void See(const std::vector<uint8_t>& cells, const std::vector<uint8_t>& spread, int columns, int64_t now);
    /// Whether the cell, or one beside it, is restless: what it shows is not to be compared.
    [[nodiscard]] bool Skips(std::size_t cell) const {
        return cell < skipped.size() && skipped[cell];
    }
    /// The area stood still: what moved before that is no sign of a symbol.
    void Rested();
    /// Something else changed: a cell that has not moved for a while may be part of it.
    void Moved(int64_t now);

private:
    static constexpr int64_t WindowMs = 2500; ///< three turns within this make a cell restless
    static constexpr int64_t QuietMs = 1000;  ///< this long without a change ends it
    static constexpr int64_t StepMs = 300;    ///< looks further apart say nothing of the time between
    /// The brightness or the contrast of a cell.
    struct Track {
        uint8_t value{};
        int8_t way{};                   ///< which way it changed last: 1 up, -1 down, 0 not yet
        int turned{};                   ///< how many times it turned back, up to three
        std::array<int64_t, 3> turns{}; ///< when, the oldest first
    };
    struct Cell {
        Track level, contrast;
        bool restless{};
        int64_t quiet{};
    };
    /// Follows `track` to `value`; whether it changed.
    bool Follow(Track& track, uint8_t value, int64_t now) const;
    void Mark();

    int tolerance, most;
    int columns{};
    int64_t seen_at{};
    std::vector<Cell> all;
    std::vector<bool> skipped;
};

class Watch {
public:
    enum class Verdict {
        Wait,    ///< nothing to do: as it was read, or still changing
        Changed, ///< it began to change from what was read: what was read there is gone
        Read,    ///< it changed and stands still: read it now
        Early,   ///< it changed and has stood still for a moment: it may be read ahead, and that
                 ///< read used at Read if the area still looks the same (Same)
    };

    /// settle_ms: how long it must stand still; min_change: the share that must differ from what
    /// was read; still_change: under this from one look to the next it stands still;
    /// longest_wait_ms: moving without a rest this long (a film behind the text), read anyway;
    /// early_ms: still this long, worth reading ahead (0: never).
    explicit Watch(int64_t settle_ms = 350, float min_change = 0.006f, float still_change = 0.004f, int64_t longest_wait_ms = 4000,
                   int64_t early_ms = 150)
        : settle_ms(settle_ms), min_change(min_change), still_change(still_change), longest_wait_ms(longest_wait_ms), early_ms(early_ms), restless(Signature::Tolerance, Signature::Columns * Signature::Rows * 6 / 100) {}

    /// A look at the area at `now` (milliseconds of a clock that only goes forward). The cells
    /// `hidden` says (something of the program's own lies over them) count as unchanged.
    Verdict See(Signature signature, int64_t now, const std::vector<bool>& hidden = {});
    /// When the change under way began, on See's clock; -1 while nothing changes.
    [[nodiscard]] int64_t ChangingSince() const {
        return moving_since;
    }
    /// Whether two looks are alike, as two at an area that stands still are.
    [[nodiscard]] bool Same(const Signature& a, const Signature& b) const {
        return a.ChangedShare(b, &restless) <= still_change;
    }
    /// Whether the text that was read still stands in `now`, told by the cells it lies in (`text`).
    /// The game's pointer passing over it or a picture moving behind it changes few of them; another
    /// line changes many.
    [[nodiscard]] bool StillThere(const Signature& now, const std::vector<bool>& text) const;
    /// The area is read at its next look, whatever it shows.
    void Forget();
    /// The area was read on request at its look `signature`: not read again until it changes.
    void MarkRead(const Signature& signature);

private:
    int64_t settle_ms;
    float min_change, still_change;
    int64_t longest_wait_ms;
    int64_t early_ms;
    Signature read, last;
    Restless restless;
    bool has_read{}, has_last{};
    int64_t still_since{};
    int64_t moving_since{-1};
    int64_t early_for{-1}; ///< the rest (its still_since) that Early was said for
    bool told_changed{};
};

} // namespace Ocr
