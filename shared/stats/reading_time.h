// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Works reading time out again from when the lines came, so that time a game was played with no
// new text does not lower the reading speed. The databases are each app's own.
//
// A line is read from when it comes until the next one does. The reader's own pace is taken
// from the gaps that look like reading (no longer than LineLimit, no word looked up in them): a fixed part (pressing on, the box opening, a voice) and a part per character, each a
// median, so a few long gaps do not move it; and how much slower than that a line read at a
// slow but real pace still is (the gaps' ninetieth percentile against the pace, between 1.5
// and 3 times). A line then counts its gap, but at most what that slow pace would take for its
// characters (never less than four seconds, never more than LineLimit). A word looked up within a
// gap shows the reader was there: up to it the gap counts in steps of at most LineLimit, and the
// slow pace counts from it. The last line of a session counts that slow
// pace. A session with too few gaps to tell takes the pace of the others (`fallback`), else
// 6,000 characters an hour.
//
// This never adds time: a day keeps the smaller of what was counted and what comes out here.

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace ReadingTime {

struct Event {
    std::int64_t ts{};
    int characters{}; ///< Narrative or choice characters counted; 0 for a word looked up
    bool line{true};  ///< false: a word looked up
};

struct Pace {
    double fixed_ms{1500};
    double ms_per_character{600}; ///< 6,000 characters an hour
    double slow_factor{2.0};
    int samples{};
};

inline constexpr int MinSamples = 8;
inline constexpr std::int64_t MinLineMs = 4000;
inline constexpr std::int64_t MaxIdleTimeoutMs = 5 * 60 * 1000;

/// How long after a line of `characters` appeared, or after a word was looked up in it, its reader
/// is still taken to be there. The idle timeout is enough for a line of up to 15 characters. A
/// longer one gets a tenth of the timeout and 6% of it a character more: at 30 seconds that is
/// 3 seconds and 1.8 a character, a pace of 2,000 characters an hour. Never above MaxIdleTimeoutMs.
/// Both apps' clocks stop at it while a game is read, and the correction afterwards uses it too.
[[nodiscard]] std::int64_t LineLimit(int characters, std::int64_t idle_timeout_ms);

/// The reader's pace in `events` (sorted by time), or `fallback` with too few gaps.
[[nodiscard]] Pace PaceOf(const std::vector<Event>& events, std::int64_t idle_timeout_ms, const Pace& fallback = {});

/// The longest a line of `characters` is believed to be read for.
[[nodiscard]] std::int64_t Allowance(const Pace& pace, int characters, std::int64_t idle_timeout_ms);

/// The reading time of each line of `events` (sorted by time), as (its time, credited ms).
[[nodiscard]] std::vector<std::pair<std::int64_t, std::int64_t>> Credit(const std::vector<Event>& events, const Pace& pace,
                                                                       std::int64_t idle_timeout_ms);

/// A counted line of a game's backlog.
struct Line {
    std::int64_t ts{};
    int characters{};
    std::int64_t session{};
};

/// The reading time of each line of one game (sorted by time), in the same order. `lookups` are
/// the moments words were looked up, in any order. With `only`, the other sessions still give the
/// game's pace but their lines come back as -1.
[[nodiscard]] std::vector<std::int64_t> CreditLines(const std::vector<Line>& lines, std::vector<std::int64_t> lookups,
                                                    std::int64_t idle_timeout_ms, std::optional<std::int64_t> only = {});

} // namespace ReadingTime
