// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What a game script says of itself: the lines "-- reader: KEY VALUE" among the comments it begins
// with. Read here for the engine (engine.h) and for the core manager (shared/cores/core_manager.h),
// which must agree on the interface version a script was written for. Nothing but the standard
// library, as the core manager is built without the engine.

#include <string_view>

namespace Reader::Header {

[[nodiscard]] inline std::string_view StripBlanks(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

/// The value of the first line "-- reader: KEY VALUE", or empty. Only the comments at the top are
/// looked at; blank lines among them and a byte order mark before them do not end them.
[[nodiscard]] inline std::string_view Value(std::string_view source, std::string_view key) {
    if (source.starts_with("\xEF\xBB\xBF")) {
        source.remove_prefix(3);
    }
    while (!source.empty()) {
        const std::size_t end = source.find('\n');
        std::string_view line = StripBlanks(source.substr(0, end));
        source = end == std::string_view::npos ? std::string_view{} : source.substr(end + 1);
        if (line.empty()) {
            continue;
        }
        if (!line.starts_with("--")) {
            break;
        }
        line = StripBlanks(line.substr(2));
        if (!line.starts_with("reader:")) {
            continue;
        }
        line = StripBlanks(line.substr(7));
        if (line.starts_with(key) &&
            (line.size() == key.size() || line[key.size()] == ' ' || line[key.size()] == '\t')) {
            return StripBlanks(line.substr(key.size()));
        }
    }
    return {};
}

/// The interface version a script was written for: its line "-- reader: script_api N", else 1.
[[nodiscard]] inline int ScriptApi(std::string_view source) {
    int out = 0;
    for (const char c : Value(source, "script_api")) {
        if (c < '0' || c > '9' || out > 100000) {
            return 1;
        }
        out = out * 10 + (c - '0');
    }
    return out > 0 ? out : 1;
}

} // namespace Reader::Header
