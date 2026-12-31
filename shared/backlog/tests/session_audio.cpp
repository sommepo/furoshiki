// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "backlog/session_audio.h"
#include "sound/speech_detector.h"

#include <cmath>
#include <cstdlib>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using SessionAudio::Line;

namespace {

constexpr int Rate = 48000;

/// `seconds` of a 440 Hz tone in stereo: loud for `on` seconds, then at `under` for `off`, and so on.
std::vector<std::int16_t> Tone(double seconds, double on, double off, double under) {
    std::vector<std::int16_t> out;
    for (int i = 0; i < static_cast<int>(seconds * Rate); ++i) {
        const double t = static_cast<double>(i) / Rate;
        const double level = off <= 0 || std::fmod(t, on + off) < on ? 9000 : under;
        const auto sample = static_cast<std::int16_t>(level * std::sin(2 * 3.14159265358979 * 440 * t));
        out.push_back(sample);
        out.push_back(sample);
    }
    return out;
}

/// One chance for each window of `seconds`.
void Say(std::vector<float>& chances, double seconds, float chance) {
    chances.insert(chances.end(), static_cast<std::size_t>(seconds / SpeechDetector::WindowSeconds + 0.5), chance);
}

} // namespace

TEST_CASE("SessionAudio: how long a line takes to say", "[backlog]") {
    CHECK(SessionAudio::Morae("ありがとう") == 5);
    CHECK(SessionAudio::Morae("きょう") == 2);
    CHECK(SessionAudio::Morae("ちょっと、コーヒー") == 7);
    CHECK(SessionAudio::Morae("学校だ") == Catch::Approx(4.8));
    CHECK(SessionAudio::Morae("「……！？」") == 0);
    CHECK(SessionAudio::Morae("") == 0);
}

TEST_CASE("SessionAudio: which lines have a voice", "[backlog]") {
    CHECK(SessionAudio::IsSaid("あゆみ", "そう"));
    CHECK(SessionAudio::IsSaid("", "「そう」"));
    CHECK_FALSE(SessionAudio::IsSaid("", "雨が降っていた。"));
    CHECK_FALSE(SessionAudio::IsSaid("", ""));
    using Voiced = std::vector<bool>;
    using Clips = std::vector<SessionAudio::Clip>;
    struct Heard {
        double seconds, speech;
    };
    const Heard voice{3, 1.8}, faint{3, 0.13}, none{3, 0}, cut{0.8, 0.5};
    const auto clip = [](const Heard& heard, bool said, const char* speaker, double morae = 20) {
        return SessionAudio::Clip{heard.seconds, heard.speech, morae, said, speaker};
    };
    // Most of her lines are speech, so the faint one is hers too, but not the one cut off or a silent one;
    // the hero has none, though the end of her line is heard in one of his; the narrator neither.
    Clips clips;
    for (const Heard& heard : {voice, voice, faint, voice, cut, none}) {
        clips.push_back(clip(heard, true, "渚"));
    }
    for (const Heard& heard : {none, none, voice, none, faint}) {
        clips.push_back(clip(heard, true, "朋也"));
        clips.push_back(clip(heard, false, ""));
    }
    Voiced expected(clips.size());
    expected[0] = expected[1] = expected[2] = expected[3] = true;
    CHECK(SessionAudio::WithVoice(clips) == expected);
    // Two lines are not enough to tell by: each is judged by itself, and narration is none.
    CHECK(SessionAudio::WithVoice({clip(voice, true, "杏"), clip(faint, true, "杏"), clip(voice, false, "")}) == Voiced{true, false, false});
    // A game with a narrator.
    CHECK(SessionAudio::WithVoice(Clips(5, clip(voice, false, ""))) == Voiced(5, true));
    // Words with no name to them may be of several people, some without a voice.
    CHECK(SessionAudio::WithVoice({clip(none, true, ""), clip(voice, true, ""), clip(none, true, ""), clip(faint, true, ""), clip(none, true, "")}) ==
          Voiced{false, true, false, false, false});
    // A line without words has no voice, and a long line needs more speech than a word.
    CHECK(SessionAudio::WithVoice({clip(voice, true, "杏", 0), clip({3, 0.3}, true, "杏", 20), clip({3, 0.3}, true, "杏", 5)}) == Voiced{false, false, true});
    CHECK(SessionAudio::WithVoice({}).empty());
}

TEST_CASE("SessionAudio: only what is said is kept of a clip", "[backlog]") {
    using SessionAudio::Part;
    const auto near = [](std::int64_t frame, double seconds) { return std::abs(static_cast<double>(frame) / Rate - seconds) < 0.045; };
    std::vector<float> chances;
    Say(chances, 0.5, 0.01F);
    Say(chances, 1, 0.9F);
    Say(chances, 2, 0.1F);
    Say(chances, 0.5, 0.9F);
    Say(chances, 0.3, 0.1F); // the short pauses of speech stay
    Say(chances, 0.2, 0.9F);
    Say(chances, 0.1, 0.3F); // a word's quiet end
    Say(chances, 1.5, 0.01F);
    Say(chances, 0.2, 0.3F); // never quite speech
    Say(chances, 0.5, 0.01F);
    CHECK(SessionAudio::Speech(chances) == Catch::Approx(1.7).margin(0.07));
    const std::vector<std::int16_t> clip = Tone(6.8, 1, 0, 0);
    const auto frames = static_cast<std::int64_t>(clip.size() / 2);
    const std::vector<Part> parts = SessionAudio::Spoken(chances, frames, Rate);
    REQUIRE(parts.size() == 2);
    CHECK(near(parts[0].first, 0.5 - 0.15));
    CHECK(near(parts[0].last, 1.5 + 0.25));
    CHECK(near(parts[1].first, 3.5 - 0.15));
    CHECK(near(parts[1].last, 4.6 + 0.25));

    const std::vector<std::int16_t> joined = SessionAudio::Joined(clip.data(), 2, Rate, parts);
    CHECK(static_cast<std::int64_t>(joined.size()) == parts[0].last - parts[0].first + parts[1].last - parts[1].first);
    CHECK(joined.front() == 0);
    CHECK(joined.back() == 0);
    // In the middle of a part the sound is as it was.
    CHECK(joined[Rate / 2] == clip[static_cast<std::size_t>(parts[0].first + Rate / 2) * 2]);

    // Speech to the clip's very edges does not reach past them.
    CHECK(SessionAudio::Spoken(std::vector<float>(40, 0.9F), Rate, Rate) == std::vector<Part>{{0, Rate}});
    // No speech: it is left as it is. Nothing at all: no part.
    CHECK(SessionAudio::Spoken(std::vector<float>(31), Rate, Rate) == std::vector<Part>{{0, Rate}});
    CHECK(SessionAudio::Spoken({}, 0, Rate).empty());
    CHECK(SessionAudio::Joined(nullptr, 2, Rate, {}).empty());
}

TEST_CASE("SessionAudio: each line's time is the start of its clip", "[backlog]") {
    const std::vector<Line> lines{{"あゆみ", "そう、\nもうすぐよ！", Rate * 2}, {"", "停電で真っ暗になった。", Rate * 61 + 480}, {"哲志", "うわあ", Rate}};
    const std::vector<std::int64_t> starts = SessionAudio::Starts(lines, Rate);
    const std::int64_t pause = Rate * SessionAudio::PauseMs / 1000;
    REQUIRE(starts == std::vector<std::int64_t>{0, Rate * 2 + pause, Rate * 63 + 480 + 2 * pause});
    CHECK(SessionAudio::Lyrics("Corpse\nParty", lines, starts, Rate) == "[ti:Corpse Party]\n"
                                                                        "[00:00.00]あゆみ: そう、もうすぐよ！\n"
                                                                        "[00:02.60]停電で真っ暗になった。\n"
                                                                        "[01:04.21]哲志: うわあ\n");
    CHECK(SessionAudio::Lyrics("", {{"", "あ", 1}}, {std::int64_t{Rate} * 4510}, Rate) == "[75:10.00]あ\n");
    CHECK(SessionAudio::Starts({}, Rate).empty());
}
