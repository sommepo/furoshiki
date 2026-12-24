// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// UTF-8, UTF-16 and lower case for the plain C++ modules under shared/. Text is UTF-8 between
// modules. UTF-16 is for rules that count or compare as QString and java.lang.String do.

#include <string>
#include <string_view>

namespace Text {

/// Adds a code point to UTF-8 text.
void Append(std::string& out, char32_t code_point);

/// The code point at `at`, which moves past it. A byte that is not UTF-8 is read as U+FFFD.
[[nodiscard]] char32_t Next(std::string_view text, std::size_t& at);

[[nodiscard]] std::u16string ToUtf16(std::string_view utf8);
[[nodiscard]] std::string ToUtf8(std::u16string_view utf16);

/// Lower case, by Unicode's mappings of one character to one, in no language's own rules: as
/// QString::toLower and Kotlin's lowercase() give for everything but U+0130 (a dotted capital I).
[[nodiscard]] char32_t Lower(char32_t code_point);
[[nodiscard]] std::string Lower(std::string_view utf8);

/// Without white space at either end (Unicode's, the ideographic space among them).
[[nodiscard]] std::string Trimmed(std::string_view utf8);

} // namespace Text
