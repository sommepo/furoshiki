// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "text/pitch.h"

#include <charconv>
#include <string>
#include "text/unicode.h"

namespace Text {

int MoraCount(std::string_view reading) {
    static constexpr std::u16string_view small = u"ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ";
    int morae = 0;
    for (const char16_t c : ToUtf16(reading)) {
        morae += morae == 0 || small.find(c) == small.npos;
    }
    return morae;
}

int PitchPosition(std::string_view written, std::string_view reading) {
    const std::size_t space = written.find(' ');
    std::string_view accent = written.substr(0, space);
    if (space != written.npos) {
        std::string said;
        for (const char c : written.substr(space + 1)) { // a vowel that need not be long is in brackets
            if (c != '(' && c != ')' && c != ' ') {
                said += c;
            }
        }
        if (!said.empty() && MoraCount(said) != MoraCount(reading)) {
            return -1;
        }
    }
    int number = -1;
    const char* const end = accent.data() + accent.size();
    if (const auto [at, error] = std::from_chars(accent.data(), end, number); error == std::errc() && at == end) {
        return number >= 0 ? number : -1;
    }
    if (accent.ends_with('-')) {
        accent.remove_suffix(1);
    }
    if (accent.empty() || accent.find_first_not_of("HL") != accent.npos) {
        return -1;
    }
    const std::size_t fall = accent.find("HL");
    return fall == accent.npos ? 0 : static_cast<int>(fall) + 1;
}

} // namespace Text
