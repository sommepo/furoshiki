// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "stats/reading_history.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ReadingHistory {

bool IsTooFast(std::int64_t characters, std::int64_t active_ms) {
    constexpr std::int64_t PerHour = 60'000;
    return characters > 0 && characters * 3'600'000 > PerHour * std::max<std::int64_t>(active_ms, 0);
}

std::vector<Row> Rows(const std::vector<Record>& records, bool always_grouped) {
    std::vector<Row> rows;
    std::vector<std::string> done;
    for (const Record& first : records) {
        if (std::find(done.begin(), done.end(), first.key) != done.end()) {
            continue;
        }
        done.push_back(first.key);
        std::vector<int> own;
        std::vector<int> others;
        for (int at = 0; at < static_cast<int>(records.size()); ++at) {
            if (records[at].key == first.key) {
                (records[at].other ? others : own).push_back(at);
            }
        }
        const bool grouped = !own.empty() && (always_grouped || own.size() > 1);
        if (grouped) {
            rows.push_back({Row::Group, false, own});
        }
        for (const int at : own) {
            rows.push_back({Row::Session, grouped, {at}});
        }
        for (const int at : others) {
            rows.push_back({Row::Other, false, {at}});
        }
    }
    return rows;
}

namespace {

/// The months since year 0 of `yyyy-MM` or `yyyy-MM-dd`; -1 for anything else.
int MonthOf(const std::string& text) {
    int year = 0;
    int month = 0;
    if (text.size() < 7 || std::sscanf(text.c_str(), "%4d-%2d", &year, &month) != 2 || year < 1 || month < 1 || month > 12) {
        return -1;
    }
    return year * 12 + month - 1;
}

std::string MonthText(int months) {
    char text[16];
    std::snprintf(text, sizeof text, "%04d-%02d", months / 12 % 10'000, months % 12 + 1);
    return text;
}

int DaysIn(int months) {
    constexpr int Days[]{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int year = months / 12;
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return Days[months % 12] + (leap && months % 12 == 1 ? 1 : 0);
}

} // namespace

std::vector<std::string> GraphColumns(const std::string& first_day, const std::string& last_day, const std::string& month) {
    std::vector<std::string> columns;
    if (!month.empty()) {
        const int at = MonthOf(month);
        for (int day = 1; at >= 0 && day <= DaysIn(at); ++day) {
            char text[8];
            std::snprintf(text, sizeof text, "-%02d", day);
            columns.push_back(MonthText(at) + text);
        }
        return columns;
    }
    const int last = MonthOf(last_day);
    const int first = MonthOf(first_day);
    if (last < 0) {
        return columns;
    }
    // A device whose clock was wrong once: no more than fifty years of columns.
    for (int at = std::max(last - 599, first < 0 ? last - 11 : std::min(first, last - 11)); at <= last; ++at) {
        columns.push_back(MonthText(at));
    }
    return columns;
}

std::int64_t GraphTop(std::int64_t most) {
    if (most <= 300) {
        return 300;
    }
    const double third = static_cast<double>(most) / 3.0;
    const double unit = std::pow(10.0, std::floor(std::log10(third)));
    for (const double step : {1.0, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 8.0}) {
        if (third <= step * unit) {
            return static_cast<std::int64_t>(std::llround(step * unit)) * 3;
        }
    }
    return static_cast<std::int64_t>(std::llround(10.0 * unit)) * 3;
}

int GraphDots(std::int64_t value, std::int64_t top, int rows) {
    if (value <= 0 || top <= 0 || rows <= 0) {
        return 0;
    }
    return std::clamp(static_cast<int>(std::lround(static_cast<double>(value) / static_cast<double>(top) * rows)), 1, rows);
}

} // namespace ReadingHistory
