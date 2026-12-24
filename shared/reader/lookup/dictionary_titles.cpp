// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/lookup/dictionary_titles.h"

namespace ReaderLookup {

namespace {

bool Digit(char c) {
    return c >= '0' && c <= '9';
}

struct Dated {
    std::string_view name;
    std::string date; ///< Its eight figures, or empty
};

/// Takes 2026-11-23 or 20261123 off the end of a name.
Dated Split(std::string_view name) {
    for (const bool hyphens : {true, false}) {
        const std::size_t length = hyphens ? 10 : 8;
        if (name.size() <= length) {
            continue;
        }
        const std::string_view end = name.substr(name.size() - length);
        std::string date;
        bool fits = true;
        for (std::size_t i = 0; i < length; ++i) {
            if (hyphens && (i == 4 || i == 7)) {
                fits = fits && end[i] == '-';
            } else {
                fits = fits && Digit(end[i]);
                date += end[i];
            }
        }
        if (!fits) {
            continue;
        }
        const std::string year = date.substr(0, 2), month = date.substr(4, 2), day = date.substr(6, 2);
        std::string_view rest = name.substr(0, name.size() - length);
        if ((year != "19" && year != "20") || month < "01" || month > "12" || day < "01" || day > "31" || Digit(rest.back())) {
            continue;
        }
        while (!rest.empty() && rest.back() == '-') {
            rest.remove_suffix(1);
        }
        if (!rest.empty()) {
            return {rest, date};
        }
    }
    return {name, {}};
}

} // namespace

std::string WithoutDate(std::string_view name) {
    return std::string(Split(name).name);
}

int NamedDictionary(std::string_view wanted, const std::vector<std::string>& names) {
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (names[i] == wanted) {
            return static_cast<int>(i);
        }
    }
    const std::string_view name = Split(wanted).name;
    int found = -1;
    std::string latest;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const Dated one = Split(names[i]);
        if (one.name == name && (found < 0 || one.date > latest)) {
            found = static_cast<int>(i);
            latest = one.date;
        }
    }
    return found;
}

} // namespace ReaderLookup
