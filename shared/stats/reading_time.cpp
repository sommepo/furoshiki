// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "stats/reading_time.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>

namespace ReadingTime {

namespace {

double Median(std::vector<double> values) {
    if (values.empty()) {
        return 0;
    }
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

double Percentile(std::vector<double> values, double fraction) {
    if (values.empty()) {
        return 0;
    }
    std::sort(values.begin(), values.end());
    const auto at = static_cast<std::size_t>(
        std::clamp(fraction * static_cast<double>(values.size() - 1), 0.0, static_cast<double>(values.size() - 1)));
    return values[at];
}

/// The next line after `i`, or the end.
std::size_t NextLine(const std::vector<Event>& events, std::size_t i) {
    for (std::size_t j = i + 1; j < events.size(); ++j) {
        if (events[j].line) {
            return j;
        }
    }
    return events.size();
}

} // namespace

std::int64_t LineLimit(int characters, std::int64_t idle_timeout_ms) {
    const std::int64_t idle = std::clamp<std::int64_t>(idle_timeout_ms, 1000, MaxIdleTimeoutMs);
    // In hundredths of the timeout, so that both apps get the same whole number.
    const std::int64_t share = std::max<std::int64_t>(100, 10 + 6 * static_cast<std::int64_t>(std::max(0, characters)));
    return std::min(idle * share / 100, MaxIdleTimeoutMs);
}

Pace PaceOf(const std::vector<Event>& events, std::int64_t idle_timeout_ms, const Pace& fallback) {
    struct Sample {
        double characters;
        double ms;
    };
    std::vector<Sample> samples;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (!events[i].line || events[i].characters <= 0) {
            continue;
        }
        const std::size_t next = NextLine(events, i);
        if (next == events.size() || next != i + 1) {
            continue; // the last line, or a word looked up before the next: not plain reading
        }
        const std::int64_t gap = events[next].ts - events[i].ts;
        if (gap < 300 || gap > LineLimit(events[i].characters, idle_timeout_ms)) {
            continue;
        }
        samples.push_back({static_cast<double>(events[i].characters), static_cast<double>(gap)});
    }
    if (static_cast<int>(samples.size()) < MinSamples) {
        return fallback;
    }
    // At most 400 of them, spread over the whole, for the pairs below.
    if (samples.size() > 400) {
        std::vector<Sample> fewer;
        const double step = static_cast<double>(samples.size()) / 400.0;
        for (int k = 0; k < 400; ++k) {
            fewer.push_back(samples[static_cast<std::size_t>(k * step)]);
        }
        samples = std::move(fewer);
    }
    // A line's time as a fixed part and a part per character (Theil-Sen: the median slope of
    // every pair of lines of clearly different lengths, so long gaps do not pull it).
    std::vector<double> slopes;
    for (std::size_t a = 0; a < samples.size(); ++a) {
        for (std::size_t b = a + 1; b < samples.size(); ++b) {
            const double dc = samples[b].characters - samples[a].characters;
            if (std::abs(dc) >= 3) {
                slopes.push_back((samples[b].ms - samples[a].ms) / dc);
            }
        }
    }
    Pace pace;
    pace.samples = static_cast<int>(samples.size());
    std::vector<double> per;
    for (const Sample& sample : samples) {
        per.push_back(sample.ms / sample.characters);
    }
    // Between 1,200 and 120,000 characters an hour.
    pace.ms_per_character = std::clamp(slopes.size() >= 10 ? Median(slopes) : Median(per), 30.0, 3000.0);
    std::vector<double> rest;
    for (const Sample& sample : samples) {
        rest.push_back(sample.ms - pace.ms_per_character * sample.characters);
    }
    pace.fixed_ms = std::clamp(Median(rest), 0.0, 8000.0);
    std::vector<double> ratios;
    for (const Sample& sample : samples) {
        ratios.push_back(sample.ms / std::max(500.0, pace.fixed_ms + pace.ms_per_character * sample.characters));
    }
    pace.slow_factor = std::clamp(Percentile(ratios, 0.9), 1.5, 3.0);
    return pace;
}

std::int64_t Allowance(const Pace& pace, int characters, std::int64_t idle_timeout_ms) {
    const double slow = pace.slow_factor * (pace.fixed_ms + pace.ms_per_character * std::max(0, characters));
    const std::int64_t at_most = LineLimit(characters, idle_timeout_ms);
    return std::clamp(static_cast<std::int64_t>(std::llround(slow)), std::min(MinLineMs, at_most), at_most);
}

std::vector<std::pair<std::int64_t, std::int64_t>> Credit(const std::vector<Event>& events, const Pace& pace,
                                                     std::int64_t idle_timeout_ms) {
    std::vector<std::pair<std::int64_t, std::int64_t>> out;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (!events[i].line) {
            continue;
        }
        const std::int64_t allowance = Allowance(pace, events[i].characters, idle_timeout_ms);
        const std::int64_t limit = LineLimit(events[i].characters, idle_timeout_ms);
        const std::size_t next = NextLine(events, i);
        std::int64_t credit = 0;
        std::int64_t from = events[i].ts;
        // Words looked up meanwhile: the reader was there up to each of them.
        for (std::size_t k = i + 1; k < next; ++k) {
            credit += std::clamp<std::int64_t>(events[k].ts - from, 0, limit);
            from = events[k].ts;
        }
        credit += next == events.size() ? allowance : std::clamp<std::int64_t>(events[next].ts - from, 0, allowance);
        out.emplace_back(events[i].ts, credit);
    }
    return out;
}

std::vector<std::int64_t> CreditLines(const std::vector<Line>& lines, std::vector<std::int64_t> lookups,
                                      std::int64_t idle_timeout_ms, std::optional<std::int64_t> only) {
    const std::int64_t idle = std::clamp<std::int64_t>(idle_timeout_ms, 1000, MaxIdleTimeoutMs);
    std::sort(lookups.begin(), lookups.end());
    lookups.erase(std::unique(lookups.begin(), lookups.end()), lookups.end());
    std::vector<Event> all;
    std::map<std::int64_t, std::vector<std::size_t>> sessions;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        all.push_back({lines[i].ts, lines[i].characters, true});
        if (!only || lines[i].session == *only) {
            sessions[lines[i].session].push_back(i);
        }
    }
    const Pace game_pace = PaceOf(all, idle);
    std::vector<std::int64_t> out(lines.size(), -1);
    for (const auto& [session, places] : sessions) {
        std::vector<Event> events;
        for (const std::size_t place : places) {
            events.push_back(all[place]);
        }
        const std::int64_t last = events.back().ts + LineLimit(events.back().characters, idle);
        for (auto it = std::upper_bound(lookups.begin(), lookups.end(), events.front().ts); it != lookups.end() && *it <= last; ++it) {
            events.push_back({*it, 0, false});
        }
        std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.ts < b.ts; });
        const auto credited = Credit(events, PaceOf(events, idle, game_pace), idle);
        for (std::size_t i = 0; i < places.size(); ++i) {
            out[places[i]] = credited[i].second;
        }
    }
    return out;
}

} // namespace ReadingTime
