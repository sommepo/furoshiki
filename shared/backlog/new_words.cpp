// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "backlog/new_words.h"

#include <algorithm>
#include <utility>

namespace NewWords {

namespace {

/// Whether the word at `at` of line `line` stands after the cursor (above 0), at it, or before it.
int Against(std::int64_t line, int at, Cursor cursor) {
    if (line != cursor.line) {
        return line > cursor.line ? 1 : -1;
    }
    return at > cursor.at ? 1 : at < cursor.at ? -1 : 0;
}

} // namespace

std::optional<Place> Step(const std::vector<Line>& lines, Cursor from, int by) {
    std::optional<Place> before;
    for (std::size_t l = 0; l < lines.size() && by != 0; ++l) {
        for (std::size_t w = 0; w < lines[l].words.size(); ++w) {
            const int where = Against(lines[l].id, lines[l].words[w].first, from);
            if (by > 0 && where > 0) {
                return Place{l, w};
            }
            if (by < 0 && where < 0) {
                before = Place{l, w};
            }
        }
    }
    return before;
}

std::optional<Place> At(const std::vector<Line>& lines, Cursor at) {
    for (std::size_t l = 0; l < lines.size(); ++l) {
        if (lines[l].id != at.line) {
            continue;
        }
        for (std::size_t w = 0; w < lines[l].words.size(); ++w) {
            if (at.at >= lines[l].words[w].first && at.at <= lines[l].words[w].last) {
                return Place{l, w};
            }
        }
    }
    return std::nullopt;
}

std::optional<Place> Remove(std::vector<Line>& lines, const std::string& key, Cursor from) {
    for (Line& line : lines) {
        std::erase_if(line.words, [&key](const Word& word) { return word.key == key; });
    }
    std::erase_if(lines, [](const Line& line) { return line.words.empty(); });
    const std::optional<Place> next = Step(lines, from, 1);
    return next ? next : Step(lines, from, -1);
}

std::vector<std::size_t> PicturesToDrop(const std::vector<std::optional<bool>>& has_new_word, std::size_t any,
                                        std::size_t most) {
    std::vector<std::size_t> drop;
    const std::size_t count = has_new_word.size();
    if (count <= any) {
        return drop;
    }
    const std::size_t older = count - any;
    std::vector<std::size_t> stay;
    for (std::size_t i = 0; i < older; ++i) {
        (has_new_word[i].value_or(true) ? stay : drop).push_back(i);
    }
    const std::size_t room = most > any ? most - any : 0;
    if (stay.size() > room) {
        drop.insert(drop.end(), stay.begin(), stay.begin() + static_cast<std::ptrdiff_t>(stay.size() - room));
        std::sort(drop.begin(), drop.end());
    }
    return drop;
}

} // namespace NewWords
