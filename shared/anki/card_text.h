// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Definitions, furigana and lines as the HTML that goes on a card. The same results as the
// desktop's Glossary and JapaneseText (reader/desktop), without Qt.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Anki {

[[nodiscard]] std::string EscapeHtml(std::string_view text);

/// A dictionary's glossary (plain strings or Yomitan's structured content) as one HTML fragment,
/// a list when it has several definitions. Pictures are left out.
[[nodiscard]] std::string GlossaryHtml(const std::string& glossary_json);
/// The glossary as plain text, definitions separated by "; ".
[[nodiscard]] std::string GlossaryPlain(const std::string& glossary_json);

/// A piece of a word or a line, with the reading over it if it has one.
struct Furigana {
    std::string text;
    std::optional<std::string> reading;
};
/// `reading` given out over the kanji of `expression`: 食べる, たべる gives 食[た], べる.
[[nodiscard]] std::vector<Furigana> DistributeFurigana(const std::string& expression, const std::string& reading);

/// The kind of dictionary a title is for: "grammar", "name", "kanji", or nothing for words.
[[nodiscard]] std::string KindOfTitle(std::string_view title);

} // namespace Anki
