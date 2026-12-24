// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The one deinflector, for every app: the desktop calls it through reader/desktop/deinflector.*,
// Android through NativeLogic, the PS Vita's lookup directly. It works on UTF-16, as QString and
// Kotlin's String do. Its cases are in shared/testdata/deinflector.json.

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ReaderLookup {

/// Word classes as dictionaries tag them in a term's "rules" field.
namespace WordClass {
inline constexpr int V1 = 1;     ///< ichidan verb
inline constexpr int V5 = 2;     ///< godan verb
inline constexpr int VS = 4;     ///< suru verb
inline constexpr int VK = 8;     ///< kuru verb
inline constexpr int VZ = 16;    ///< zuru verb
inline constexpr int ADJ_I = 32; ///< i-adjective
/// Not a dictionary class: the te-form, so that 食べている can pass through 食べて.
inline constexpr int TE = 64;
/// Not a dictionary class: a verb's negative, which alone has ないで (高い has 高くなくて).
inline constexpr int VERB_NAI = 128;
inline constexpr int ANY_VERB = V1 | V5 | VS | VK | VZ;

/// Parses a term's space-separated rules ("v1 vt", "v5", "adj-i", "vs"...).
[[nodiscard]] int Parse(const std::string& rules);
} // namespace WordClass

/// A possible dictionary form of some text, with the inflections that were undone to reach it.
struct Deinflection {
    std::u16string term;
    /// Word classes the dictionary entry must have (WordClass bits); 0 accepts any entry.
    int conditions{};
    /// Inflection names, outermost first: 食べさせられた gives [past, passive, causative].
    std::vector<std::u16string> reasons;
};

/// A piece of an inflected word as it stands in the text, for the popup's breakdown.
struct InflectionPart {
    std::u16string text;
    /// What the piece says, innermost first; empty for the word's own stem. More than one where
    /// two inflections share their kana: ねえ is the negative, said roughly.
    std::vector<std::u16string> names;
};

/**
 * Undoes Japanese inflection by suffix rewriting: every rule replaces an inflected ending with
 * the ending of the form it was built from, and rules chain until nothing applies. The results
 * are candidates only; a candidate counts once a dictionary has that term with a matching word
 * class.
 */
class Deinflector {
public:
    Deinflector();

    /// All candidates for `source`, the unchanged text first. `following` is the text after it: the
    /// で of 知らないです and 安くないでしょう is not the te-form's.
    [[nodiscard]] std::vector<Deinflection> Deinflect(const std::u16string& source,
                                                      const std::u16string& following = {}) const;

    /**
     * `source` cut into its stem and what each of `reasons` (as Deinflect gave them for `term`)
     * added, in reading order: 食べ, させられ, なかっ, た. Empty when `reasons` do not lead from
     * `source` to `term`.
     */
    [[nodiscard]] std::vector<InflectionPart> Parts(const std::u16string& source, const std::u16string& term,
                                                    const std::vector<std::u16string>& reasons) const;

    /// Parts of a looked-up word, which may stand in the text in its spelling or in its reading, or in
    /// another way of writing either: ヤンデル, 讀んだ, すっっごかった.
    [[nodiscard]] std::vector<InflectionPart> PartsOf(const std::u16string& source, const std::u16string& expression,
                                                      const std::u16string& reading,
                                                      const std::vector<std::u16string>& reasons) const;

private:
    struct Rule {
        std::u16string reason;
        std::u16string suffix_in;
        std::u16string suffix_out;
        int class_in;
        int class_out;
        /// The ending counts only right after a kanji: 高え, but not こえ.
        bool after_kanji{false};
    };

    /// Whether `rule` can be undone on `form`, which was reached with `conditions` after `depth` steps.
    [[nodiscard]] static bool Fits(const Rule& rule, const std::u16string& form, int conditions, std::size_t depth);
    /// The rules that lead from `form` to `term` by `reasons` from `depth` on, into `path`.
    bool Walk(const std::u16string& form, int conditions, const std::u16string& term,
              const std::vector<std::u16string>& reasons, std::vector<const Rule*>& path) const;
    void Apply(const std::vector<int>& candidates, const Deinflection& current, bool cuts_desu,
               std::vector<Deinflection>& results, std::unordered_set<std::u16string>& seen) const;

    std::vector<Rule> rules;
    /// Rules by the last character of their inflected suffix; rules with no suffix apply to all.
    std::unordered_map<char16_t, std::vector<int>> by_last_char;
    std::vector<int> unconditional;
};

/// UTF-8 and UTF-16, both ways (the dictionary keeps UTF-8).
[[nodiscard]] std::u16string Utf16(const std::string& utf8);
[[nodiscard]] std::string Utf8(const std::u16string& utf16);

} // namespace ReaderLookup
