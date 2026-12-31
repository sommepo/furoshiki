// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The voices of the lines just read as one condensed recording, with the lines' text timed to it:
// which clips hold the voice of their line, which parts of a clip are speech, when each one begins,
// and the timed text (LRC) that music players show as lyrics. The app decodes the clips, joins them
// as said here and encodes the result.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace SessionAudio {

/// About how many beats (morae) the text takes to say: one for a kana, none for a small one that
/// belongs to the kana before it, about two for a kanji, nothing for what is not said.
[[nodiscard]] double Morae(std::string_view text);

/// For how many seconds somebody speaks, by the chances that SpeechDetector gives.
[[nodiscard]] double Speech(const std::vector<float>& chances);

/// Whether a line is somebody's words, by its speaker or its opening quotation mark, and not narration.
[[nodiscard]] bool IsSaid(std::string_view speaker, std::string_view text);

struct Clip {
    double seconds{}; ///< How long the clip is
    double speech{};  ///< How much of it is speech
    double morae{};
    bool said{};
    std::string speaker;
};
/**
 * Which of the clips hold the voice of their line. One that the next line cut off is too short for
 * its words.
 *
 * The end of the voice before can be heard in a clip, and the detector can take a cry or a song for
 * nothing. A character either has a voice or has none, and so has the narration, so all the lines of
 * one are judged together where there are enough: with a voice, a line with little speech is taken
 * too; without, none is. Too few lines of narration are none. Words in quotation marks with no name
 * to them are judged one by one.
 */
[[nodiscard]] std::vector<bool> WithVoice(const std::vector<Clip>& clips);

/// The part of a clip from `first` up to, not with, `last`, in frames.
struct Part {
    std::int64_t first{};
    std::int64_t last{};
    bool operator==(const Part&) const = default;
};
/// A pause inside a line is kept up to this long; of a longer one, the voice's edges are kept.
constexpr int LongestPauseMs = 500, BeforeVoiceMs = 150, AfterVoiceMs = 250;
/**
 * The parts of a clip in which something is said, with a little around each: what comes before the
 * first word and after the last, and the middle of a long pause, are left out. `chances` are what
 * SpeechDetector gives for the clip. A clip without speech is one part.
 */
[[nodiscard]] std::vector<Part> Spoken(const std::vector<float>& chances, std::int64_t frames, int rate);
/// These parts one after another, mixed to mono; each begins and ends softly, so that no join clicks.
[[nodiscard]] std::vector<std::int16_t> Joined(const std::int16_t* samples, int channels, int rate, const std::vector<Part>& parts);

/// The pause between two lines.
constexpr int PauseMs = 600;

struct Line {
    std::string speaker;
    std::string text;
    std::int64_t frames{}; ///< How much of its clip is in the recording
};
/// Where each line begins in the recording: the lines one after another, with the pause between.
[[nodiscard]] std::vector<std::int64_t> Starts(const std::vector<Line>& lines, int rate);

/// The timed text: "[mm:ss.cc]Speaker: words" for each line, on one line of its own. After the
/// hour the minutes go on (75:10.00), as players read them.
[[nodiscard]] std::string Lyrics(std::string_view title, const std::vector<Line>& lines,
                                 const std::vector<std::int64_t>& starts, int rate);

} // namespace SessionAudio
