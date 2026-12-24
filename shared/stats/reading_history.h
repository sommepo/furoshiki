// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <vector>

/**
 * How recorded reading is listed where it can be deleted, on the desktop and on Android. One
 * record is what one session read on one day, or what other devices read of a game on a day.
 */
namespace ReadingHistory {

/// How long deleted reading is kept for *Restore deleted statistics*.
constexpr std::int64_t KeepDeletedMs = std::int64_t{30} * 24 * 60 * 60 * 1000;

/// Faster than anyone reads: text that was skipped or sent by mistake, most likely.
bool IsTooFast(std::int64_t characters, std::int64_t active_ms);

struct Record {
    std::string key;   ///< What the list is by: the day in a game's list, the game in a day's
    bool other{};      ///< Read on another device: shown, and never deleted from here
};

struct Row {
    enum Kind {
        Group = 0,   ///< A day or a game with its sessions under it
        Session = 1, ///< One session
        Other = 2,   ///< Another device's reading
    };
    Kind kind{Session};
    bool under{};             ///< Under the Group row before it
    std::vector<int> records; ///< Places in the list given
};

/**
 * The rows of `records`, in the order their keys first come. With `always_grouped` (a day's list,
 * by game) every game has a row of its own; without it a day with one session is a single row.
 */
std::vector<Row> Rows(const std::vector<Record>& records, bool always_grouped);

/**
 * The columns of the graph of recorded reading: the months (`2026-12`) from that of `first_day` to
 * that of `last_day`, twelve at least, or the days (`2026-12-23`) of `month` where it is given.
 * Empty for a day or month that is none.
 */
std::vector<std::string> GraphColumns(const std::string& first_day, const std::string& last_day, const std::string& month);

/// The top of a graph's axis for its highest value: a round number in three equal steps.
std::int64_t GraphTop(std::int64_t most);

/// How many of a column's `rows` dots are lit: one at least where anything was read.
int GraphDots(std::int64_t value, std::int64_t top, int rows);

} // namespace ReadingHistory
