// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/lookup/earlier_lines.h"

#include <algorithm>
#include "reader/lookup/word_forms.h"
#include "reader/lookup/word_split.h"

namespace ReaderLookup {

namespace {

bool IsSpace(char16_t unit) {
    return unit == u' ' || unit == u'\n' || unit == u'\r' || unit == u'\t' || unit == u'\u3000';
}

bool IsBreak(char16_t unit) {
    return unit == u'\n' || unit == u'\r';
}

bool IsLatin(char16_t unit) {
    return (unit >= u'0' && unit <= u'9') || (unit >= u'A' && unit <= u'Z') || (unit >= u'a' && unit <= u'z') ||
           (unit >= 0x00C0 && unit <= 0x024F);
}

bool IsTrail(char16_t unit) {
    return unit >= 0xDC00 && unit <= 0xDFFF;
}

/// Where a sentence may be cut without a word being cut: after these.
bool Ends(char16_t unit) {
    return std::u16string_view(u"。！？!?…」』、").find(unit) != std::u16string_view::npos;
}

/// A line's words alone: the same words wrapped otherwise are the same line.
std::u16string Bare(std::u16string_view text) {
    std::u16string out;
    out.reserve(text.size());
    std::copy_if(text.begin(), text.end(), std::back_inserter(out), [](char16_t unit) { return !IsSpace(unit); });
    return out;
}

/// `text` without its line breaks.
std::u16string OneRow(std::u16string_view text) {
    std::u16string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (!IsBreak(text[at])) {
            out += text[at];
        } else if (!out.empty() && IsLatin(out.back()) && at + 1 < text.size() && IsLatin(text[at + 1])) {
            out += u' ';
        }
    }
    return out;
}

} // namespace

EarlierLines::EarlierLines(std::u16string_view expression_, std::u16string_view reading, std::u16string_view shown)
    : expression(expression_) {
    // A form that contains a shorter one finds nothing more than that one does.
    std::vector<std::u16string> forms = WordForms(expression_, reading);
    std::stable_sort(forms.begin(), forms.end(), [](const auto& a, const auto& b) { return a.size() < b.size(); });
    for (const std::u16string& form : forms) {
        if (std::none_of(stems.begin(), stems.end(), [&form](const std::u16string& stem) { return form.find(stem) != form.npos; })) {
            stems.push_back(form);
        }
    }
    if (std::u16string words = Bare(shown); !words.empty()) {
        seen.insert(std::move(words));
    }
}

bool EarlierLines::Worth(std::u16string_view text) const {
    return !Full() && !stems.empty() && !seen.contains(Bare(text));
}

bool EarlierLines::Begins(std::u16string_view text, const std::vector<Token>& tokens) const {
    if (tokens.empty()) {
        return true;
    }
    const std::vector<int> places = PlacesToLookUp(tokens, static_cast<int>(text.size()), 0);
    return std::any_of(places.begin(), places.end(), [&](int place) {
        const std::u16string_view rest = text.substr(static_cast<std::size_t>(place));
        return std::any_of(stems.begin(), stems.end(), [rest](const std::u16string& stem) { return rest.starts_with(stem); });
    });
}

std::optional<LinePlace> EarlierLines::Take(std::u16string_view text, const std::vector<LinePlace>& words) {
    if (!Worth(text)) {
        return std::nullopt;
    }
    const auto found = std::find_if(words.begin(), words.end(), [this](const LinePlace& word) { return word.expression == expression; });
    if (found == words.end()) {
        return std::nullopt;
    }
    seen.insert(Bare(text));
    ++taken;
    return *found;
}

LineExcerpt Excerpt(std::u16string_view text, int first, int last, std::size_t most) {
    const int size = static_cast<int>(text.size());
    const auto from = static_cast<std::size_t>(std::clamp(first, 0, size));
    const auto to = static_cast<std::size_t>(std::clamp(last + 1, static_cast<int>(from), size));
    LineExcerpt out{OneRow(text.substr(0, from)), OneRow(text.substr(from, to - from)), OneRow(text.substr(to))};
    const std::size_t whole = out.before.size() + out.word.size() + out.after.size();
    if (whole <= most) {
        return out;
    }
    // Half of the room before the word and half after it; what one side leaves, the other has.
    const std::size_t room = most > out.word.size() ? most - out.word.size() : 0;
    const std::size_t left = std::min(out.before.size(), std::max(room / 2, room - std::min(room, out.after.size())));
    const std::size_t right = std::min(out.after.size(), room - left);
    if (left < out.before.size()) {
        std::size_t start = out.before.size() - left;
        // At the beginning of a sentence where one begins soon after.
        for (std::size_t at = start; at < out.before.size() && at < start + left / 2; ++at) {
            if (Ends(out.before[at]) && at + 1 < out.before.size() && !Ends(out.before[at + 1])) {
                start = at + 1;
                break;
            }
        }
        if (start < out.before.size() && IsTrail(out.before[start])) {
            ++start;
        }
        out.before = u"…" + out.before.substr(start);
    }
    if (right < out.after.size()) {
        std::size_t end = right;
        if (IsTrail(out.after[end]) && end > 0) {
            --end;
        }
        out.after = out.after.substr(0, end) + u"…";
    }
    return out;
}

} // namespace ReaderLookup
