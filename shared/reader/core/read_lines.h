// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <string_view>
#include <vector>
#include "reader/core/types.h"

namespace Reader {

/**
 * The lines of a game that the player has read before, by their source ids: what SkipRead stops
 * by. Filled from the reading history on a worker, then only read. Kept as sorted 64-bit sums of
 * the ids, 8 bytes a line, so that a long novel costs a phone less than a megabyte.
 *
 * A game script without ids of its own gives a line the sum of its words. A very short line
 * (「……」, 「はい」) then has one id wherever it stands, so it counts as read only where it came
 * after the same line before.
 */
class ReadLines {
public:
    /// A line with fewer letters than this is told apart by the line before it.
    static constexpr int ShortLetters = 8;

    /// A line that was read, by its id alone (the line before it is not known).
    void Add(std::string_view id) {
        ids.push_back(Sum(id));
    }
    /// A line that was read right after another of the same game.
    void Add(std::string_view id, std::string_view before, std::string_view text) {
        ids.push_back(Sum(id));
        if (IsShort(text)) {
            placed.push_back(ids.back());
            after.push_back(Sum(id, before));
        }
    }
    /// Call once after the last Add.
    void Finish() {
        for (std::vector<u64>* sums : {&ids, &placed, &after}) {
            std::sort(sums->begin(), sums->end());
            sums->erase(std::unique(sums->begin(), sums->end()), sums->end());
            sums->shrink_to_fit();
        }
    }

    [[nodiscard]] bool Contains(std::string_view id, std::string_view before, std::string_view text) const {
        const u64 sum = Sum(id);
        if (!Has(ids, sum)) {
            return false;
        }
        return !IsShort(text) || !Has(placed, sum) || Has(after, Sum(id, before));
    }
    [[nodiscard]] std::size_t Size() const {
        return ids.size();
    }

    /// Fewer than ShortLetters letters: marks, brackets and blanks are not counted.
    [[nodiscard]] static bool IsShort(std::string_view utf8) {
        int letters = 0;
        for (std::size_t i = 0; i < utf8.size() && letters < ShortLetters;) {
            const u8 lead = static_cast<u8>(utf8[i]);
            const std::size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
            char32_t cp = length == 1 ? lead : lead & (0xFF >> (length + 1));
            for (std::size_t k = 1; k < length && i + k < utf8.size(); ++k) {
                cp = (cp << 6) | (static_cast<u8>(utf8[i + k]) & 0x3F);
            }
            i += length;
            const bool latin = (cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
                               (cp >= 0xFF10 && cp <= 0xFF19) || (cp >= 0xFF21 && cp <= 0xFF3A) ||
                               (cp >= 0xFF41 && cp <= 0xFF5A);
            const bool japanese = (cp >= 0x3041 && cp <= 0x3096) || (cp >= 0x30A1 && cp <= 0x30FA) ||
                                  (cp >= 0x3005 && cp <= 0x3007) || (cp >= 0x3400 && cp <= 0x9FFF) ||
                                  (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF66 && cp <= 0xFF9D) || cp >= 0x20000;
            letters += latin || japanese ? 1 : 0;
        }
        return letters < ShortLetters;
    }

private:
    /// FNV-1a over the id and, after a zero, the id of the line before.
    [[nodiscard]] static u64 Sum(std::string_view id) {
        return More(0xcbf29ce484222325ULL, id);
    }
    [[nodiscard]] static u64 Sum(std::string_view id, std::string_view before) {
        return More(More(More(0xcbf29ce484222325ULL, id), std::string_view("\0", 1)), before);
    }
    [[nodiscard]] static u64 More(u64 sum, std::string_view bytes) {
        for (const char byte : bytes) {
            sum = (sum ^ static_cast<u8>(byte)) * 0x100000001b3ULL;
        }
        return sum;
    }
    [[nodiscard]] static bool Has(const std::vector<u64>& sums, u64 sum) {
        return std::binary_search(sums.begin(), sums.end(), sum);
    }

    std::vector<u64> ids;
    std::vector<u64> placed; ///< The short ones whose line before is known at least once
    std::vector<u64> after;  ///< Each of those with the line before it
};

} // namespace Reader
