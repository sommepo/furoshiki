// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/lookup/word_forms.h"

#include <algorithm>

namespace ReaderLookup {

namespace {

bool IsHiragana(char16_t unit) {
    return unit >= 0x3041 && unit <= 0x309F;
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

} // namespace ReaderLookup
