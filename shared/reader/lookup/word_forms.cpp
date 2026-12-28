// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/lookup/word_forms.h"

#include <algorithm>
#include "text/unicode.h"

namespace ReaderLookup {

namespace {

bool IsHiragana(char16_t unit) {
    return unit >= 0x3041 && unit <= 0x309F;
}

bool IsSign(char32_t point) {
    return point == 0x2205 || (point >= 0x2600 && point <= 0x27BF) || point == 0x2B50 || (point >= 0x3280 && point <= 0x32BF) ||
           point == 0xFE0F || (point >= 0x1F000 && point <= 0x1FBFF);
}

/// Without signs, and without what is in brackets. A bracket that is not closed is text.
std::string WithoutMarks(std::u32string_view spelling) {
    std::string out;
    for (std::size_t at = 0; at < spelling.size(); ++at) {
        if (spelling[at] == U'(' || spelling[at] == U'（') {
            const std::size_t end = spelling.find_first_of(U")）", at);
            if (end != spelling.npos) {
                at = end;
                continue;
            }
        }
        if (!IsSign(spelling[at])) {
            Text::Append(out, spelling[at]);
        }
    }
    return Text::Trimmed(out);
}

bool IsKana(char16_t unit) {
    return IsHiragana(unit) || (unit >= 0x30A0 && unit <= 0x30FF);
}

} // namespace

std::vector<std::u16string> WordForms(std::u16string_view expression, std::u16string_view reading) {
    std::vector<std::u16string> forms;
    const auto add = [&forms](std::u16string_view form) {
        if (!form.empty() && std::find(forms.begin(), forms.end(), form) == forms.end()) {
            forms.emplace_back(form);
        }
    };
    const bool inflects = !expression.empty() && IsHiragana(expression.back());
    for (std::u16string_view word : {expression, reading}) {
        add(word);
        // An inflected word changes its last kana. With kanji the kana after them can all go; a
        // word of kana loses one and stays two long, as less would be found anywhere.
        if (!inflects) {
            continue;
        }
        const bool kana = std::all_of(word.begin(), word.end(), IsKana);
        int dropped = 0;
        while (word.size() > (kana ? 2U : 1U) && IsHiragana(word.back()) && (!kana || dropped == 0)) {
            word.remove_suffix(1);
            ++dropped;
            add(word);
        }
    }
    return forms;
}

std::vector<std::string> ListedSpellings(std::string_view definition) {
    std::u32string points;
    for (std::size_t at = 0; at < definition.size();) {
        points += Text::Next(definition, at);
    }
    std::vector<std::string> out;
    const std::u32string_view all = points;
    for (std::size_t from = 0; from <= all.size();) {
        const std::size_t end = std::min(all.find_first_of(U"|;、,", from), all.size());
        std::string spelling = WithoutMarks(all.substr(from, end - from));
        if (!spelling.empty() && std::find(out.begin(), out.end(), spelling) == out.end()) {
            out.push_back(std::move(spelling));
        }
        from = end + 1;
    }
    return out;
}

} // namespace ReaderLookup
