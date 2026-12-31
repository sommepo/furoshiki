// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Which part of a line is being said when, in a clip of its voice. An actor pauses about where the
// text has punctuation, so the pauses of the clip are matched to the punctuation, with the length
// of what stands between in kana as the measure. There is no speech model here: where pauses and
// punctuation do not agree, the answer is that nothing is known.

#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

namespace Listen {

/// What ends a piece of text, by how surely an actor pauses there.
enum class Stop {
    Weak,  ///< a line break, a space, a bracket, or the end of the line
    Comma, ///< 、
    Dots,  ///< … ―
    Full,  ///< 。！？
};

/// A piece of a line up to its punctuation, by its first and last UTF-16 unit, spaces included.
struct Piece {
    int first{};
    int last{};
    double morae{}; ///< how long it is to say, in kana
    Stop stop{Stop::Weak};
};

/// `text` divided at 、。…―！？, line breaks, spaces and brackets. A piece in which nothing is said (a
/// line's opening dots) is part of its neighbour. Together they cover the whole text.
[[nodiscard]] std::vector<Piece> PiecesOf(std::u16string_view text);

/// A stretch of a clip in which somebody speaks, in windows of Loudness.
struct Voiced {
    int from{};
    int to{}; ///< the window after its last
};

/// How long one window of Loudness is.
constexpr int WindowMs = 10;

/// How loud the clip is where a voice is (200 to 3400 Hz), one figure for each 10 ms.
[[nodiscard]] std::vector<float> Loudness(const std::int16_t* samples, std::int64_t frames, int channels, int rate);

/// The stretches of speech between the pauses. None where the clip never gets quiet, as under music.
[[nodiscard]] std::vector<Voiced> Speech(const std::vector<float>& loudness);

/**
 * How much of a recording that begins with the line, in frames, is the line being said. A long pause
 * ends it once there was speech enough for the text: what comes after is the scene's. 0 when what is
 * heard is far too short to be the text (a click, a door) and the rest is silent: nobody says it. The
 * whole recording where speech cannot be told from what plays under it.
 */
[[nodiscard]] std::int64_t LengthOfVoice(std::u16string_view text, const std::vector<std::int16_t>& samples, int channels, int rate);

/// A phrase of the line and when it is said, in frames of the clip.
struct Phrase {
    int first{}; ///< its first and last UTF-16 unit, without spaces at its ends
    int last{};
    std::int64_t from{};
    std::int64_t to{};
};

/**
 * The phrases of `text` as they are said in the clip, in order: each between two pauses that belong
 * to its punctuation. Two pieces said without a pause between them, or with one that could as well
 * belong to other punctuation, are one phrase. Empty when there are no two phrases that can be told
 * apart: under music, when the speech is too long or too short for the text, when it is cut off at
 * the clip's end, or when the line is one phrase. What is heard after `length` (LengthOfVoice) is not
 * the line's, but tells the voice from the background: the recording is given whole.
 */
[[nodiscard]] std::vector<Phrase> PhrasesOf(std::u16string_view text, const std::vector<float>& loudness, int rate,
                                            std::int64_t length = std::numeric_limits<std::int64_t>::max());
[[nodiscard]] std::vector<Phrase> PhrasesOf(std::u16string_view text, const std::vector<std::int16_t>& samples, int channels, int rate,
                                            std::int64_t length = std::numeric_limits<std::int64_t>::max());

/// The phrase said at `frame`, or the one before it during a pause; 0 before the first.
[[nodiscard]] std::size_t PhraseAt(const std::vector<Phrase>& phrases, std::int64_t frame);

} // namespace Listen
