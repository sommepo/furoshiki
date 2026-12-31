// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A font with only the characters that a page needs, for a page that carries its font with it: a
// Japanese font is several megabytes, the characters of one page a tenth of it.

#include <set>
#include <string>
#include <string_view>

namespace Text {

/**
 * `font` (a TrueType file) with the outlines of `characters` only, those that vertical text uses
 * instead of them included. The others stay in it as empty glyphs under their old numbers, so every
 * other table remains right. Empty when the file is of another kind or damaged.
 */
[[nodiscard]] std::string FontSubset(std::string_view font, const std::set<char32_t>& characters);

} // namespace Text
