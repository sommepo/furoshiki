// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Goal arithmetic for the Statistics page's soroban control. Represents a goal as three digits
// on three rods (tens, ones, and tenths of its unit: thousands of characters per day, millions
// per year). Each rod has up to four 1-beads and one 5-bead across the bar; the daily goal's
// last rod has only the 5-bead (steps of 500), and the yearly goal's first rod has three 1-beads
// (max 30 million). Kept Qt-free for unit tests.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace GoalAbacus {

struct Rod {
    int earth;   ///< Beads worth one
    bool heaven; ///< Whether it has the bead worth five
    int cap;     ///< The highest digit it shows
};

struct Kind {
    int most;                ///< The highest goal
    int step;                ///< The smallest change
    int unit;                ///< What the middle rod counts
    std::array<Rod, 3> rods; ///< Tens, ones, tenths of the unit
};

inline constexpr Kind Daily{50000, 500, 1000, {{{4, true, 5}, {4, true, 9}, {0, true, 5}}}};
inline constexpr Kind Weekly{500000, 5000, 10000, {{{4, true, 5}, {4, true, 9}, {0, true, 5}}}};
inline constexpr Kind Monthly{3000000, 10000, 100000, {{{3, false, 3}, {4, true, 9}, {4, true, 9}}}};
inline constexpr Kind Yearly{30000000, 100000, 1000000, {{{3, false, 3}, {4, true, 9}, {4, true, 9}}}};

/// Snaps `goal` to the nearest valid step for `kind`, clamped to [0, kind.most].
inline int Snap(const Kind& kind, long long goal) {
    const long long stepped = (goal + kind.step / 2) / kind.step * kind.step;
    return static_cast<int>(std::clamp<long long>(stepped, 0, kind.most));
}

/// The goal's three digits: tens, ones and tenths of the unit.
inline std::array<int, 3> Digits(const Kind& kind, int goal) {
    const long long tenths = std::llround(goal * 10.0 / kind.unit);
    return {static_cast<int>(tenths / 100), static_cast<int>(tenths / 10 % 10), static_cast<int>(tenths % 10)};
}

/// Returns the value added by one bead on `rod`; when a rod has only a 5-bead, returns half a unit.
inline int Place(const Kind& kind, int rod) {
    if (rod == 0) {
        return kind.unit * 10;
    }
    if (rod == 1) {
        return kind.unit;
    }
    return kind.rods[2].earth == 0 ? kind.unit / 2 : kind.unit / 10;
}

/// Steps `goal` by `by` beads on `rod` (carrying into adjacent rods), clamped to valid bounds.
inline int Stepped(const Kind& kind, int goal, int rod, int by) {
    return Snap(kind, static_cast<long long>(goal) + static_cast<long long>(by) * Place(kind, rod));
}

/// Returns `goal` with `rod` set to `digit` while keeping the other rods unchanged.
inline int WithDigit(const Kind& kind, int goal, int rod, int digit) {
    std::array<int, 3> digits = Digits(kind, goal);
    digits[static_cast<std::size_t>(rod)] = std::clamp(digit, 0, kind.rods[static_cast<std::size_t>(rod)].cap);
    const long long tenths = digits[0] * 100LL + digits[1] * 10LL + digits[2];
    return Snap(kind, tenths * kind.unit / 10);
}

/// Returns the next round preset above `goal` (by > 0) or below it, or `goal` at either end.
inline int Round(const Kind& kind, int goal, int by) {
    static constexpr int DailyRound[] = {0, 5000, 10000, 15000, 20000, 25000, 30000, 40000, 50000};
    static constexpr int WeeklyRound[] = {0, 25000, 50000, 70000, 100000, 150000, 200000, 300000, 500000};
    static constexpr int MonthlyRound[] = {0, 100000, 200000, 300000, 500000, 750000, 1000000, 1500000, 2000000, 3000000};
    static constexpr int YearlyRound[] = {0, 500000, 1000000, 2000000, 3000000, 5000000, 8000000, 10000000, 15000000, 20000000, 30000000};
    const int* list = YearlyRound;
    int count = static_cast<int>(std::size(YearlyRound));
    if (kind.unit == Daily.unit) {
        list = DailyRound;
        count = static_cast<int>(std::size(DailyRound));
    } else if (kind.unit == Weekly.unit) {
        list = WeeklyRound;
        count = static_cast<int>(std::size(WeeklyRound));
    } else if (kind.unit == Monthly.unit) {
        list = MonthlyRound;
        count = static_cast<int>(std::size(MonthlyRound));
    }
    if (by > 0) {
        for (int i = 0; i < count; ++i) {
            if (list[i] > goal) {
                return list[i];
            }
        }
        return goal;
    }
    for (int i = count - 1; i >= 0; --i) {
        if (list[i] < goal) {
            return list[i];
        }
    }
    return goal;
}

} // namespace GoalAbacus
