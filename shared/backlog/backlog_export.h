// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Writes a game's backlog as a file that other programs open: plain text to read, or a table
// (CSV) for a spreadsheet. All text is UTF-8. The app reads the lines and says each one's day and
// time in the user's own time zone.

#include <string>
#include <string_view>
#include <vector>

namespace BacklogExport {

struct Line {
    std::string day;  ///< "2026-05-04"
    std::string time; ///< "21:04:10"
    std::string speaker;
    std::string text;
    int characters{}; ///< As counted for the statistics
    bool counted{};
    bool starred{};
};

/// The title, then for each day its date and its lines ("21:04 Speaker: words"), oldest first as
/// given. A line break inside a line becomes a space, so that each line stays on one.
[[nodiscard]] std::string Text(std::string_view title, const std::vector<Line>& lines);

/// A table with a heading row, as RFC 4180 has it (CRLF, quotes doubled). It begins with a byte
/// order mark: without one Excel reads Japanese in the system's own encoding.
[[nodiscard]] std::string Csv(const std::vector<Line>& lines);

/// `name` as a file's name on every system: what Windows does not take becomes a space, runs of
/// spaces become one, and it ends within `limit` bytes at a whole character. Empty when nothing is left.
[[nodiscard]] std::string FileName(std::string_view name, std::size_t limit = 80);

} // namespace BacklogExport
