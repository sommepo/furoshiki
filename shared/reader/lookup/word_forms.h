// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace ReaderLookup {

/// What to look for in plain text to find a dictionary word however it was inflected or spelled,
/// the most exact first: 食べる gives 食べる, 食べ, 食, then its reading たべる, たべ. A text that
/// has one of them may still have another word.
[[nodiscard]] std::vector<std::u16string> WordForms(std::u16string_view expression, std::u16string_view reading);

} // namespace ReaderLookup
