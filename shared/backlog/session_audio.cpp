// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "backlog/session_audio.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include "sound/speech_detector.h"
#include "text/unicode.h"

namespace SessionAudio {

namespace {

/// The chance from which a window is speech, and from which one beside speech belongs to it.
constexpr float IsSpeech = 0.5F, MayBeSpeech = 0.25F;
/// How long a part takes to come in and to go out.
constexpr int FadeMs = 10;
/// The least speech, in seconds and for each mora: of a line judged by itself, and of a line whose
/// speaker has a voice; and how many lines are enough to tell whether there is one.
constexpr double LeastSpeech = 0.2, LeastOfWords = 0.03, LeastOfVoice = 0.09;
constexpr std::size_t EnoughLines = 4;
/// Seconds for each mora of the fastest speech, and what the clip's edges add.
constexpr double Fastest = 0.07, Edges = 0.3;

/// The rows after one another; a space comes between them only where both sides are Latin text.
std::string OnOneLine(std::string_view text) {
    const auto latin = [](char c) { return static_cast<unsigned char>(c) > ' ' && static_cast<unsigned char>(c) < 0x80; };
    std::string out;
    bool row_ended = false;
    for (const char c : text) {
        if (c == '\r' || c == '\n') {
            row_ended = true;
            continue;
        }
        if (row_ended && !out.empty() && latin(out.back()) && latin(c)) {
            out += ' ';
        }
        row_ended = false;
        out += c;
    }
    return out;
}

std::string Stamp(std::int64_t frames, int rate) {
    const std::int64_t hundredths = (frames * 100 + rate / 2) / rate;
    char out[32];
    std::snprintf(out, sizeof out, "[%02lld:%02lld.%02lld]", static_cast<long long>(hundredths / 6000),
                  static_cast<long long>(hundredths / 100 % 60), static_cast<long long>(hundredths % 100));
    return out;
}

} // namespace

double Morae(std::string_view text) {
    static constexpr std::u32string_view small = U"ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ";
    double morae = 0;
    for (std::size_t at = 0; at < text.size();) {
        const char32_t c = Text::Next(text, at);
        if (small.find(c) != std::u32string_view::npos) {
            continue;
        }
        if ((c >= 0x3041 && c <= 0x3096) || (c >= 0x30A1 && c <= 0x30FA) || c == 0x30FC || (c >= 0xFF66 && c <= 0xFF9D)) {
            morae += 1;
        } else if ((c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || c == 0x3005 || (c >= 0x20000 && c <= 0x3134F)) {
            morae += 1.9;
        } else if ((c >= '0' && c <= '9') || (c >= 0xFF10 && c <= 0xFF19)) {
            morae += 2;
        } else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xFF21 && c <= 0xFF3A) || (c >= 0xFF41 && c <= 0xFF5A)) {
            morae += 0.5;
        }
    }
    return morae;
}

double Speech(const std::vector<float>& chances) {
    return static_cast<double>(std::count_if(chances.begin(), chances.end(), [](float chance) { return chance >= IsSpeech; })) *
           SpeechDetector::WindowSeconds;
}

bool IsSaid(std::string_view speaker, std::string_view text) {
    if (!speaker.empty()) {
        return true;
    }
    std::size_t at = 0;
    static constexpr std::u32string_view opening = U"「『（(“\"";
    return !text.empty() && opening.find(Text::Next(text, at)) != std::u32string_view::npos;
}

std::vector<bool> WithVoice(const std::vector<Clip>& clips) {
    const auto whole = [](const Clip& clip) { return clip.morae >= 1 && clip.seconds >= clip.morae * Fastest + Edges; };
    const auto speaks = [](const Clip& clip) { return clip.speech >= std::max(LeastSpeech, clip.morae * LeastOfWords); };
    // The narration is a voice of its own. Words with no name to them may be anybody's.
    const auto whose = [](const Clip& clip) { return clip.said ? "=" + clip.speaker : std::string(); };
    struct Lines {
        std::size_t all{}, spoken{};
    };
    std::map<std::string, Lines> of;
    for (const Clip& clip : clips) {
        if (whole(clip)) {
            Lines& lines = of[whose(clip)];
            ++lines.all;
            lines.spoken += speaks(clip) ? 1 : 0;
        }
    }
    std::vector<bool> voiced;
    for (const Clip& clip : clips) {
        bool voice = whole(clip);
        if (voice) {
            const Lines& lines = of[whose(clip)];
            const bool nameless = clip.said && clip.speaker.empty();
            if (lines.all >= EnoughLines && !nameless) {
                voice = lines.spoken * 2 >= lines.all && clip.speech >= LeastOfVoice;
            } else {
                voice = clip.said && speaks(clip);
            }
        }
        voiced.push_back(voice);
    }
    return voiced;
}

std::vector<Part> Spoken(const std::vector<float>& chances, std::int64_t frames, int rate) {
    if (frames <= 0 || rate <= 0) {
        return {};
    }
    const auto of = [rate](int ms) { return static_cast<std::int64_t>(rate) * ms / 1000; };
    const auto start = [rate](std::size_t window) {
        return static_cast<std::int64_t>(static_cast<double>(window) * SpeechDetector::WindowSeconds * rate + 0.5);
    };
    std::vector<Part> parts;
    for (std::size_t at = 0; at < chances.size();) {
        std::size_t end = at;
        bool speech = false;
        for (; end < chances.size() && chances[end] >= MayBeSpeech; ++end) {
            speech = speech || chances[end] >= IsSpeech;
        }
        if (speech) {
            const Part part{start(at), std::min(start(end), frames)};
            if (!parts.empty() && part.first - parts.back().last <= of(LongestPauseMs)) {
                parts.back().last = part.last;
            } else {
                parts.push_back(part);
            }
        }
        at = std::max(end, at + 1);
    }
    if (parts.empty()) {
        return {{0, frames}};
    }
    // A long pause is longer than both edges together, so no two parts overlap.
    static_assert(BeforeVoiceMs + AfterVoiceMs < LongestPauseMs);
    for (Part& part : parts) {
        part.first = std::max<std::int64_t>(part.first - of(BeforeVoiceMs), 0);
        part.last = std::min(part.last + of(AfterVoiceMs), frames);
    }
    return parts;
}

std::vector<std::int16_t> Joined(const std::int16_t* samples, int channels, int rate, const std::vector<Part>& parts) {
    std::vector<std::int16_t> out;
    for (const Part& part : parts) {
        const std::int64_t length = part.last - part.first;
        const std::int64_t fade = std::min<std::int64_t>(static_cast<std::int64_t>(rate) * FadeMs / 1000, length / 2);
        for (std::int64_t i = 0; i < length; ++i) {
            const std::int16_t* const frame = samples + (part.first + i) * channels;
            std::int64_t mono = 0;
            for (int c = 0; c < channels; ++c) {
                mono += frame[c];
            }
            mono /= channels;
            const std::int64_t edge = std::min(i, length - 1 - i);
            out.push_back(static_cast<std::int16_t>(edge < fade ? mono * edge / fade : mono));
        }
    }
    return out;
}

std::vector<std::int64_t> Starts(const std::vector<Line>& lines, int rate) {
    std::vector<std::int64_t> starts;
    std::int64_t at = 0;
    for (const Line& line : lines) {
        starts.push_back(at);
        at += line.frames + static_cast<std::int64_t>(rate) * PauseMs / 1000;
    }
    return starts;
}

std::string Lyrics(std::string_view title, const std::vector<Line>& lines, const std::vector<std::int64_t>& starts, int rate) {
    std::string out;
    if (!title.empty()) {
        out += "[ti:" + OnOneLine(title) + "]\n";
    }
    for (std::size_t i = 0; i < lines.size() && i < starts.size(); ++i) {
        out += Stamp(starts[i], rate);
        if (!lines[i].speaker.empty()) {
            out += OnOneLine(lines[i].speaker) + ": ";
        }
        out += OnOneLine(lines[i].text) + '\n';
    }
    return out;
}

} // namespace SessionAudio
