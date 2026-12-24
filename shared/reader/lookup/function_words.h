// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace ReaderLookup {

/// True for a word that is grammar and not vocabulary: a particle, an ending, a pointing word
/// (これ, そんな), an interjection, する and the like. So is any word of one kana, and one with
/// no Japanese letter in it. Dictionaries do not say this in a common form, so it is a list.
[[nodiscard]] bool IsFunctionWord(std::u16string_view expression, std::u16string_view reading);

/// Whether a word looked up often belongs on the list of words to make cards of. `is_name`: it
/// was looked up as a name. `rank`: its place in the frequency dictionaries, 1 the most common;
/// one within `common_rank` is left out (0: none is, and neither is a word without a rank).
[[nodiscard]] bool IsWorthListing(std::u16string_view expression, std::u16string_view reading, bool is_name,
                                  std::optional<std::int64_t> rank, std::int64_t common_rank);

} // namespace ReaderLookup
