// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The readings a game printed above its own words, remembered for when a word comes back without
// one. Games print the reading of a name or a rare word when it first comes up. UTF-8.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ToldReadings {

/// A reading above part of a line, as the line is stored: places count code points.
struct Span {
    int start{};
    int length{};
    std::string reading;
};

class Book {
public:
    /// The readings of one line. Readings side by side (one for each kanji) also count as one.
    void Add(std::string_view text, const std::vector<Span>& spans);
    /**
     * The reading the game gave `written`, or nothing. Only where it always gave the same one, all in
     * kana. A game may also print a reading for effect that holds for one line: one that the
     * dictionaries do not have for this spelling (`known`, theirs) counts from its second time.
     */
    [[nodiscard]] std::optional<std::string> Of(std::string_view written, const std::vector<std::string>& known) const;
    [[nodiscard]] bool Empty() const { return words.empty(); }

private:
    struct Told {
        std::string reading;
        int times{};
        bool several{};
    };
    void Put(const std::string& written, const std::string& reading);
    std::map<std::string, Told, std::less<>> words;
};

} // namespace ToldReadings
