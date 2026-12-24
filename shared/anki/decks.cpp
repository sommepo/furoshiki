// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "anki/decks.h"

#include <algorithm>
#include "text/unicode.h"

namespace Anki {

namespace {

/// Whether `deck` is `other` or inside it. Anki's deck names are the same whatever their case.
bool Within(std::string_view deck, std::string_view other) {
    const std::string inner = Text::Lower(deck), outer = Text::Lower(other);
    return !outer.empty() && (inner == outer || inner.starts_with(outer + "::"));
}

} // namespace

std::vector<std::string> OtherDecks(std::string_view usual, const std::vector<std::string>& set) {
    std::vector<std::string> out;
    for (const std::string& deck : set) {
        if (Text::Trimmed(deck).empty() || Within(deck, usual) ||
            std::ranges::any_of(out, [&](const std::string& other) { return Within(deck, other); })) {
            continue;
        }
        std::erase_if(out, [&](const std::string& other) { return Within(other, deck); });
        out.push_back(deck);
    }
    return out;
}

} // namespace Anki
