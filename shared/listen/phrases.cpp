// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "listen/phrases.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>

#include "reader/lookup/tokenizer.h"

namespace Listen {

namespace {

constexpr double Pi = 3.14159265358979323846;

/// Shorter quiet is part of speaking: the closure of a っ or of a stop.
constexpr int ShortestPauseMs = 120;
/// Quiet up to this long may still be a syllable that the background covers.
constexpr int ShortestClearPauseMs = 340;
/// Shorter sound between pauses is a click.
constexpr int ShortestSpeechMs = 60;
/// Decibels that speech gets over what plays under it, or its pauses are not to be seen.
constexpr double LeastContrast = 11;
/// Speech is at most this many decibels under the clip's loudest.
constexpr double SpeechRange = 26;
/// Decibels over the background that still belong to a word whose louder part was found, and how far
/// from that part they may be: a vowel that dies away takes longer than one begins.
constexpr double EdgeOver = 4;
constexpr int LongestOnsetMs = 120;
constexpr int LongestDecayMs = 200;
/// Quieter than this is silence, whatever the clip.
constexpr double Silence = 26;
/// Morae a second of speaking that a line may take as a whole, for its phrases to be told. Actors speak 5 to
/// 10; more than that is a clip that lacks a part of the line.
constexpr double SlowestRate = 3.5;
constexpr double FastestRate = 10.5;
/// Faster than this, what is heard is not the text being said.
constexpr double UnheardOfRate = 22.0;
/// A pause this long may be the line's end, if the text can have been said by then at this rate.
constexpr double LongPauseSeconds = 1.8;
constexpr double QuickRate = 9.5;
/// What is kept after the last word.
constexpr int TailMs = 280;
/// And where nothing but the background follows: a last word under music may be quieter than it.
constexpr int LastTailMs = 1000;
/// How far a phrase may be from the line's own speed, both ways.
constexpr double OddestSpeed = 2.0;
/// What passing over a stop without a pause costs, by Stop. A comma is often read through.
constexpr std::array<double, 4> ReadThrough{0.0, 0.5, 1.0, 1.6};
/// How much dearer the best reading without a boundary has to be for that boundary to count.
constexpr double Certain = 1.0;

[[nodiscard]] bool Among(char16_t c, std::u16string_view set) {
    return set.find(c) != set.npos;
}

constexpr std::u16string_view FullStops = u"。．！？!?";
constexpr std::u16string_view DotStops = u"…‥―—─";
constexpr std::u16string_view Commas = u"、，";
constexpr std::u16string_view Spaces = u" \u3000\n\r\t";
constexpr std::u16string_view Closing = u"」』）”)】］》〉";
constexpr std::u16string_view Opening = u"「『（“(【［《〈";

[[nodiscard]] bool IsStop(char16_t c) {
    return Among(c, FullStops) || Among(c, DotStops) || Among(c, Commas) || Among(c, Spaces) || Among(c, Closing);
}

[[nodiscard]] Stop StopOf(char16_t c) {
    return Among(c, FullStops) ? Stop::Full : Among(c, DotStops) ? Stop::Dots : Among(c, Commas) ? Stop::Comma : Stop::Weak;
}

[[nodiscard]] bool IsKanji(char16_t c) {
    return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || c == u'々' || c == u'〇';
}

/// How long one unit of text is to say where no reading is known.
[[nodiscard]] double MoraeOf(char16_t c) {
    if (Among(c, u"ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ")) {
        return 0;
    }
    if ((c >= 0x3041 && c <= 0x3096) || (c >= 0x30A1 && c <= 0x30FC)) {
        return 1;
    }
    if (IsKanji(c)) {
        return 1.9;
    }
    // Digits and Latin letters, in both widths: イチ, エー.
    const bool letter = (c >= u'0' && c <= u'9') || (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z') ||
                        (c >= u'０' && c <= u'９') || (c >= u'Ａ' && c <= u'Ｚ') || (c >= u'ａ' && c <= u'ｚ');
    return letter ? 2 : 0;
}

[[nodiscard]] double MoraeOf(std::u16string_view text) {
    double morae = 0;
    for (const char16_t c : text) {
        morae += MoraeOf(c);
    }
    return morae;
}

/// The morae of each unit of `text`. A word written with kanji has its reading's, shared out evenly.
[[nodiscard]] std::vector<double> MoraeAlong(std::u16string_view text) {
    std::vector<double> along(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        along[i] = MoraeOf(text[i]);
    }
    const ReaderLookup::Tokenizer* tokenizer = ReaderLookup::Tokenizer::BuiltIn();
    if (tokenizer == nullptr) {
        return along;
    }
    for (const ReaderLookup::Token& token : tokenizer->Read(text)) {
        if (token.reading.empty() || token.length <= 0 || std::none_of(token.shown.begin(), token.shown.end(), IsKanji)) {
            continue;
        }
        // The reading is the dictionary form's; what the inflection takes off its end is kana.
        const double ending = static_cast<double>(token.base.size()) - static_cast<double>(token.shown.size());
        const double morae = std::max(MoraeOf(token.reading) - ending, 1.0);
        const auto first = static_cast<std::size_t>(std::max(token.first, 0));
        const std::size_t end = std::min(first + static_cast<std::size_t>(token.length), text.size());
        for (std::size_t i = first; i < end; ++i) {
            along[i] = morae / static_cast<double>(token.length);
        }
    }
    return along;
}

/// The end of a phrase in both: so many pieces of the text, so many stretches of speech.
struct Meeting {
    std::size_t pieces{};
    std::size_t voiced{};
    bool operator==(const Meeting&) const = default;
};

struct Reading {
    double cost{std::numeric_limits<double>::infinity()};
    std::vector<Meeting> meetings;
};

[[nodiscard]] double Seconds(int windows) {
    return windows * WindowMs / 1000.0;
}

/// How long the stretches from `from` up to `to` take to say. The quiet of a syllable or two between them is
/// part of it: under rain or music a soft one is not heard.
[[nodiscard]] double TimeSaid(const std::vector<Voiced>& voiced, std::size_t from, std::size_t to) {
    double said = 0;
    for (std::size_t i = from; i < to; ++i) {
        said += Seconds(voiced[i].to - voiced[i].from);
        if (i + 1 < to && voiced[i + 1].from - voiced[i].to <= ShortestClearPauseMs / WindowMs) {
            said += Seconds(voiced[i + 1].from - voiced[i].to);
        }
    }
    return said;
}

/// The likeliest way to read the pieces over the stretches of speech, each at least one, in order.
/// `without`: a meeting that it may not use.
[[nodiscard]] Reading BestReading(const std::vector<Piece>& pieces, const std::vector<Voiced>& voiced, double mora_seconds,
                                  std::optional<Meeting> without = std::nullopt) {
    const std::size_t n = pieces.size();
    const std::size_t k = voiced.size();
    const double none = std::numeric_limits<double>::infinity();
    std::vector<std::vector<double>> best(n + 1, std::vector<double>(k + 1, none));
    std::vector<std::vector<Meeting>> before(n + 1, std::vector<Meeting>(k + 1));
    best[0][0] = 0;
    for (std::size_t i = 1; i <= n; ++i) {
        for (std::size_t j = 1; j <= k; ++j) {
            if (without && *without == Meeting{i, j}) {
                continue;
            }
            // The phrase that ends here begins after `a` pieces and `b` stretches.
            double morae = 0;
            double read_through = 0;
            for (std::size_t a = i; a-- > 0;) {
                morae += pieces[a].morae;
                read_through += a + 1 < i ? ReadThrough[static_cast<std::size_t>(pieces[a].stop)] : 0;
                double pauses = 0;
                for (std::size_t b = j; b-- > 0;) {
                    const double said = TimeSaid(voiced, b, j);
                    if (b + 1 < j) {
                        // A pause that no punctuation accounts for: short ones happen.
                        const double pause = Seconds(voiced[b + 1].from - voiced[b].to) / 0.25;
                        pauses += std::min(pause * pause * 0.8, 6.0);
                    }
                    if (best[a][b] == none) {
                        continue;
                    }
                    // How far the time is from what so many morae take at the line's own speed. A
                    // short phrase varies more.
                    const double off = std::log(said / (morae * mora_seconds));
                    const double cost = best[a][b] + off * off / (2 * (0.09 + 0.5 / morae)) + read_through + pauses;
                    if (cost < best[i][j]) {
                        best[i][j] = cost;
                        before[i][j] = {a, b};
                    }
                }
            }
        }
    }
    Reading reading;
    reading.cost = best[n][k];
    if (reading.cost != none) {
        for (Meeting at{n, k}; at.pieces > 0; at = before[at.pieces][at.voiced]) {
            reading.meetings.push_back(at);
        }
        std::reverse(reading.meetings.begin(), reading.meetings.end());
    }
    return reading;
}

} // namespace

std::vector<Piece> PiecesOf(std::u16string_view text) {
    const std::vector<double> along = MoraeAlong(text);
    const auto size = static_cast<int>(text.size());
    std::vector<Piece> raw;
    Piece piece;
    const auto end_at = [&](int next, Stop stop) {
        piece.last = next - 1;
        piece.stop = stop;
        raw.push_back(piece);
        piece = Piece{};
        piece.first = next;
    };
    for (int i = 0; i < size;) {
        const char16_t c = text[static_cast<std::size_t>(i)];
        if (IsStop(c)) {
            Stop stop = Stop::Weak;
            for (; i < size && IsStop(text[static_cast<std::size_t>(i)]); ++i) {
                stop = std::max(stop, StopOf(text[static_cast<std::size_t>(i)]));
            }
            end_at(i, stop);
            continue;
        }
        if (Among(c, Opening) && piece.morae > 0) {
            end_at(i, Stop::Weak);
        }
        piece.morae += along[static_cast<std::size_t>(i)];
        ++i;
    }
    if (piece.first < size) {
        end_at(size, Stop::Weak);
    }
    std::vector<Piece> pieces;
    std::optional<int> opening; // where dots before the first word began
    for (Piece& one : raw) {
        if (one.morae < 1) {
            if (pieces.empty()) {
                opening = opening.value_or(one.first);
            } else {
                pieces.back().last = one.last;
                pieces.back().stop = std::max(pieces.back().stop, one.stop);
            }
            continue;
        }
        if (opening) {
            one.first = *opening;
            opening.reset();
        }
        pieces.push_back(one);
    }
    return pieces;
}

std::vector<float> Loudness(const std::int16_t* samples, std::int64_t frames, int channels, int rate) {
    const std::int64_t window = static_cast<std::int64_t>(rate) * WindowMs / 1000;
    if (samples == nullptr || channels <= 0 || window <= 0 || frames < window) {
        return {};
    }
    const double high = 1.0 / (1.0 + 2.0 * Pi * 200.0 / rate);
    const double low_step = 2.0 * Pi * 3400.0 / rate;
    const double low = low_step / (1.0 + low_step);
    double before = 0;
    double passed_high = 0;
    double passed_low = 0;
    std::vector<float> loudness(static_cast<std::size_t>(frames / window));
    for (std::size_t w = 0; w < loudness.size(); ++w) {
        double sum = 0;
        for (std::int64_t f = 0; f < window; ++f) {
            const std::int64_t at = (static_cast<std::int64_t>(w) * window + f) * channels;
            double mono = 0;
            for (int c = 0; c < channels; ++c) {
                mono += samples[at + c];
            }
            mono /= channels;
            passed_high = high * (passed_high + mono - before);
            before = mono;
            passed_low += low * (passed_high - passed_low);
            sum += passed_low * passed_low;
        }
        loudness[w] = static_cast<float>(std::sqrt(sum / static_cast<double>(window)));
    }
    return loudness;
}

std::vector<Voiced> Speech(const std::vector<float>& loudness) {
    if (loudness.size() < 10) {
        return {};
    }
    std::vector<double> level(loudness.size());
    std::transform(loudness.begin(), loudness.end(), level.begin(), [](float one) { return 20 * std::log10(one + 1.0); });
    const auto at_share = [](std::vector<double> of, std::size_t percent) {
        const auto at = of.begin() + static_cast<std::ptrdiff_t>((of.size() - 1) * percent / 100);
        std::nth_element(of.begin(), at, of.end());
        return *at;
    };
    // What plays under the voice swells and sinks (rain, wind, music): its level is the upper part of
    // the clip's quieter third, not the quietest moment.
    const double loud = at_share(level, 95);
    const double quiet = at_share(level, 10);
    std::vector<double> under;
    std::copy_if(level.begin(), level.end(), std::back_inserter(under),
                 [third = quiet + (loud - quiet) / 3](double one) { return one <= third; });
    const double background = under.empty() ? loud : at_share(std::move(under), 75);
    if (loud - background < LeastContrast) {
        return {};
    }
    const double gate = std::max({(background + loud) / 2, loud - SpeechRange, Silence});
    std::vector<Voiced> voiced;
    const auto size = static_cast<int>(level.size());
    for (int w = 0; w < size;) {
        if (level[static_cast<std::size_t>(w)] <= gate) {
            ++w;
            continue;
        }
        const int from = w;
        while (w < size && level[static_cast<std::size_t>(w)] > gate) {
            ++w;
        }
        if (!voiced.empty() && (from - voiced.back().to) * WindowMs < ShortestPauseMs) {
            voiced.back().to = w;
        } else {
            voiced.push_back({from, w});
        }
    }
    std::erase_if(voiced, [](const Voiced& one) { return (one.to - one.from) * WindowMs < ShortestSpeechMs; });
    // The quieter beginnings and ends of the words, up to a third into the pause beside them.
    const double edge = std::min(std::max(background + EdgeOver, Silence), gate);
    const std::vector<Voiced> cores = voiced;
    for (std::size_t i = 0; i < voiced.size(); ++i) {
        const int before = i == 0 ? cores[i].from : (cores[i].from - cores[i - 1].to) / 3;
        const int after = i + 1 == voiced.size() ? size - cores[i].to : (cores[i + 1].from - cores[i].to) / 3;
        const int first = cores[i].from - std::min(before, LongestOnsetMs / WindowMs);
        const int last = cores[i].to + std::min(after, LongestDecayMs / WindowMs);
        while (voiced[i].from > first && level[static_cast<std::size_t>(voiced[i].from) - 1] > edge) {
            --voiced[i].from;
        }
        while (voiced[i].to < last && level[static_cast<std::size_t>(voiced[i].to)] > edge) {
            ++voiced[i].to;
        }
    }
    return voiced;
}

std::int64_t LengthOfVoice(std::u16string_view text, const std::vector<std::int16_t>& samples, int channels, int rate) {
    if (channels <= 0) {
        return 0;
    }
    const std::int64_t frames = static_cast<std::int64_t>(samples.size()) / channels;
    const std::vector<float> loudness = Loudness(samples.data(), frames, channels, rate);
    const std::vector<Voiced> voiced = Speech(loudness);
    if (voiced.empty()) {
        return frames;
    }
    double morae = 0;
    for (const double one : MoraeAlong(text)) {
        morae += one;
    }
    double said = 0;
    for (std::size_t i = 0; i < voiced.size(); ++i) {
        said += Seconds(voiced[i].to - voiced[i].from);
        const bool pause = i + 1 < voiced.size() && Seconds(voiced[i + 1].from - voiced[i].to) >= LongPauseSeconds;
        if (pause && morae <= said * QuickRate) {
            return std::min(static_cast<std::int64_t>(rate) * (voiced[i].to * WindowMs + TailMs) / 1000, frames);
        }
    }
    const bool cut_off = voiced.back().to >= static_cast<int>(loudness.size()) - 5;
    // Only where the rest is silent: under loud music most of a voice is not told from it.
    const auto silent = std::count_if(loudness.begin(), loudness.end(), [](float one) { return 20 * std::log10(one + 1.0) < Silence; });
    if (!cut_off && morae > said * UnheardOfRate && silent * 3 >= static_cast<std::ptrdiff_t>(loudness.size())) {
        return 0;
    }
    return std::min(static_cast<std::int64_t>(rate) * (voiced.back().to * WindowMs + LastTailMs) / 1000, frames);
}

std::vector<Phrase> PhrasesOf(std::u16string_view text, const std::vector<float>& loudness, int rate, std::int64_t length) {
    const std::vector<Piece> pieces = PiecesOf(text);
    if (pieces.size() < 2) {
        return {};
    }
    const std::int64_t window = static_cast<std::int64_t>(rate) * WindowMs / 1000;
    std::vector<Voiced> voiced = Speech(loudness);
    std::erase_if(voiced, [&](const Voiced& one) { return one.from * window >= length; });
    if (voiced.size() < 2 || voiced.back().to >= static_cast<int>(loudness.size()) - 5) {
        return {}; // no pause, or cut off while somebody speaks
    }
    double morae = 0;
    for (const Piece& piece : pieces) {
        morae += piece.morae;
    }
    const double said = TimeSaid(voiced, 0, voiced.size());
    if (morae < said * SlowestRate || morae > said * FastestRate) {
        return {};
    }
    const double mora_seconds = said / morae;
    const Reading best = BestReading(pieces, voiced, mora_seconds);
    if (best.meetings.empty()) {
        return {};
    }
    // Only the ends of phrases that no other reading does nearly as well without.
    std::vector<Meeting> ends;
    for (std::size_t i = 0; i + 1 < best.meetings.size(); ++i) {
        if (BestReading(pieces, voiced, mora_seconds, best.meetings[i]).cost - best.cost >= Certain) {
            ends.push_back(best.meetings[i]);
        }
    }
    if (ends.empty()) {
        return {};
    }
    ends.push_back(best.meetings.back());

    std::vector<Phrase> phrases;
    Meeting from;
    for (const Meeting& to : ends) {
        double phrase_morae = 0;
        for (std::size_t i = from.pieces; i < to.pieces; ++i) {
            phrase_morae += pieces[i].morae;
        }
        const double speed = TimeSaid(voiced, from.voiced, to.voiced) / (phrase_morae * mora_seconds);
        if (speed > OddestSpeed || speed < 1 / OddestSpeed) {
            return {};
        }
        Phrase phrase;
        phrase.first = pieces[from.pieces].first;
        phrase.last = pieces[to.pieces - 1].last;
        while (phrase.first < phrase.last && Among(text[static_cast<std::size_t>(phrase.first)], Spaces)) {
            ++phrase.first;
        }
        // Punctuation alone at the head of the next row is no part of what is marked.
        int end = phrase.last;
        for (int i = phrase.last; i > phrase.first && IsStop(text[static_cast<std::size_t>(i)]); --i) {
            if (text[static_cast<std::size_t>(i)] == u'\n') {
                end = i;
            }
        }
        phrase.last = end;
        while (phrase.last > phrase.first && Among(text[static_cast<std::size_t>(phrase.last)], Spaces)) {
            --phrase.last;
        }
        phrase.from = voiced[from.voiced].from * window;
        phrase.to = std::min(voiced[to.voiced - 1].to * window, length);
        phrases.push_back(phrase);
        from = to;
    }
    return phrases;
}

std::vector<Phrase> PhrasesOf(std::u16string_view text, const std::vector<std::int16_t>& samples, int channels, int rate,
                              std::int64_t length) {
    if (channels <= 0) {
        return {};
    }
    return PhrasesOf(text, Loudness(samples.data(), static_cast<std::int64_t>(samples.size()) / channels, channels, rate), rate, length);
}

std::size_t PhraseAt(const std::vector<Phrase>& phrases, std::int64_t frame) {
    std::size_t at = 0;
    while (at + 1 < phrases.size() && phrases[at + 1].from <= frame) {
        ++at;
    }
    return at;
}

} // namespace Listen
