// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "text/told_readings.h"

#include <algorithm>
#include "text/unicode.h"

namespace ToldReadings {
namespace {

std::u32string Codes(std::string_view text) {
    std::u32string out;
    for (std::size_t at = 0; at < text.size();) {
        out.push_back(Text::Next(text, at));
    }
    return out;
}

/// The reading in hiragana, to compare it; empty when it is not all kana.
std::u32string Plain(std::string_view reading) {
    std::u32string out = Codes(reading);
    for (char32_t& code : out) {
        if (code >= 0x30A1 && code <= 0x30F6) {
            code -= 0x60;
        } else if (!(code >= 0x3041 && code <= 0x3096) && code != 0x30FC) {
            return {};
        }
    }
    return out;
}

} // namespace

void Book::Put(const std::string& written, const std::string& reading) {
    const std::u32string plain = Plain(reading);
    if (written.empty() || plain.empty() || plain == Plain(written)) {
        return;
    }
    Told& told = words[written];
    if (told.times == 0) {
        told.reading = reading;
    } else if (Plain(told.reading) != plain) {
        told.several = true;
    }
    ++told.times;
}

void Book::Add(std::string_view text, const std::vector<Span>& spans) {
    const std::u32string codes = Codes(text);
    const auto written = [&codes](int start, int end) {
        std::string out;
        for (int i = start; i < end; ++i) {
            Text::Append(out, codes[static_cast<std::size_t>(i)]);
        }
        return out;
    };
    std::vector<Span> sorted = spans;
    std::sort(sorted.begin(), sorted.end(), [](const Span& a, const Span& b) { return a.start < b.start; });
    std::erase_if(sorted, [&codes](const Span& span) {
        return span.start < 0 || span.length <= 0 || span.start + span.length > static_cast<int>(codes.size());
    });
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        Put(written(sorted[i].start, sorted[i].start + sorted[i].length), sorted[i].reading);
        std::string joined = sorted[i].reading;
        int end = sorted[i].start + sorted[i].length;
        const bool goes_on = i > 0 && sorted[i - 1].start + sorted[i - 1].length == sorted[i].start;
        std::size_t next = i + 1;
        for (; !goes_on && next < sorted.size() && sorted[next].start == end; ++next) {
            joined += sorted[next].reading;
            end += sorted[next].length;
        }
        if (next > i + 1) {
            Put(written(sorted[i].start, end), joined);
        }
    }
}

std::optional<std::string> Book::Of(std::string_view word, const std::vector<std::string>& known) const {
    const auto found = words.find(word);
    if (found == words.end() || found->second.several) {
        return std::nullopt;
    }
    const std::u32string plain = Plain(found->second.reading);
    const bool agrees = known.empty() || std::any_of(known.begin(), known.end(), [&](const std::string& one) { return Plain(one) == plain; });
    return agrees || found->second.times > 1 ? std::optional(found->second.reading) : std::nullopt;
}

} // namespace ToldReadings
