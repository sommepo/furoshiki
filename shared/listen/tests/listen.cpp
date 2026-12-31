// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_all.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

#include "listen/phrases.h"
#include "text/unicode.h"

using namespace Listen;

namespace {

constexpr int Rate = 44100;
constexpr int Channels = 2;

/// Something like a voice, `hertz` high: the harmonics of a buzz through two resonances, with a
/// syllable every eighth of a second. The right channel is quieter than the left.
void Say(std::vector<std::int16_t>& out, double seconds, double hertz) {
    const auto frames = static_cast<int>(seconds * Rate);
    for (int f = 0; f < frames; ++f) {
        const double t = static_cast<double>(f) / Rate;
        double sum = 0;
        for (int h = 1; h * hertz < 4000; ++h) {
            const double at = h * hertz;
            const double gain = 1 / (1 + std::pow((at - 600) / 250, 2)) + 0.6 / (1 + std::pow((at - 1700) / 300, 2));
            sum += gain * std::sin(2 * std::numbers::pi * at * t);
        }
        const double syllable = 0.65 + 0.35 * std::sin(2 * std::numbers::pi * 8 * t);
        const auto left = static_cast<std::int16_t>(2500 * sum * syllable);
        out.push_back(left);
        out.push_back(static_cast<std::int16_t>(left / 2));
    }
}

void Quiet(std::vector<std::int16_t>& out, double seconds) {
    out.resize(out.size() + static_cast<std::size_t>(seconds * Rate) * Channels);
}

/// Music under the whole clip: a chord that swells, `loud` at its loudest.
void Under(std::vector<std::int16_t>& clip, double loud) {
    for (std::size_t f = 0; f < clip.size() / Channels; ++f) {
        const double t = static_cast<double>(f) / Rate;
        double sum = 0;
        for (const double hertz : {220.0, 277.2, 329.6, 880.0}) {
            sum += std::sin(2 * std::numbers::pi * hertz * t) / 4;
        }
        const double value = loud * sum * (0.8 + 0.2 * std::sin(2 * std::numbers::pi * 0.5 * t));
        for (int c = 0; c < Channels; ++c) {
            auto& sample = clip[f * Channels + static_cast<std::size_t>(c)];
            sample = static_cast<std::int16_t>(std::clamp(sample + value, -32768.0, 32767.0));
        }
    }
}

std::vector<std::u16string> Texts(std::u16string_view text, const std::vector<Piece>& pieces) {
    std::vector<std::u16string> out;
    for (const Piece& piece : pieces) {
        out.emplace_back(text.substr(static_cast<std::size_t>(piece.first), static_cast<std::size_t>(piece.last - piece.first + 1)));
    }
    return out;
}

std::vector<std::u16string> Texts(std::u16string_view text, const std::vector<Phrase>& phrases) {
    std::vector<std::u16string> out;
    for (const Phrase& phrase : phrases) {
        out.emplace_back(text.substr(static_cast<std::size_t>(phrase.first), static_cast<std::size_t>(phrase.last - phrase.first + 1)));
    }
    return out;
}

double Seconds(std::int64_t frames) {
    return static_cast<double>(frames) / Rate;
}

} // namespace


TEST_CASE("Pieces of a line", "[listen]") {
    const std::u16string_view one = u"「だから、も、もし……今が夏なら？」";
    CHECK(Texts(one, PiecesOf(one)) == std::vector<std::u16string>{u"「だから、", u"も、", u"もし……", u"今が夏なら？」"});
    const std::u16string_view dots = u"……っ！　あれは――\n何だ";
    CHECK(Texts(dots, PiecesOf(dots)) == std::vector<std::u16string>{u"……っ！　", u"あれは――\n", u"何だ"});
    const std::u16string_view quoted = u"彼は「行くぞ」と言った。";
    CHECK(Texts(quoted, PiecesOf(quoted)) == std::vector<std::u16string>{u"彼は", u"「行くぞ」", u"と言った。"});
    CHECK(PiecesOf(u"…………").empty());
    CHECK(PiecesOf(u"").empty());
    const std::vector<Piece> kana = PiecesOf(u"きょう、がっこうへ。");
    REQUIRE(kana.size() == 2);
    CHECK(kana[0].morae == Catch::Approx(2));
    CHECK(kana[0].stop == Stop::Comma);
    CHECK(kana[1].morae == Catch::Approx(5));
    CHECK(kana[1].stop == Stop::Full);
}

TEST_CASE("The voice of a line ends where its text was said", "[listen]") {
    const std::u16string_view text = u"あのね、きのうのことなんだけど、わすれて。"; // 18 morae
    std::vector<std::int16_t> clip;
    Quiet(clip, 0.2);
    Say(clip, 0.45, 220);
    Quiet(clip, 2.5); // a pause for effect: there is more to say
    Say(clip, 1.9, 220);
    const std::int64_t said = static_cast<std::int64_t>(clip.size()) / Channels;
    Quiet(clip, 1.5);
    CHECK(std::abs(Seconds(LengthOfVoice(text, clip, Channels, Rate) - said) - 1.0) < 0.03);
    Quiet(clip, 1.0);
    Say(clip, 0.6, 220); // something else, long after
    Quiet(clip, 0.5);
    CHECK(std::abs(Seconds(LengthOfVoice(text, clip, Channels, Rate) - said) - 0.28) < 0.03);

    // A click where nobody speaks; one that is still sounding could be a voice that begins.
    std::vector<std::int16_t> click;
    Quiet(click, 0.2);
    Say(click, 0.2, 220);
    CHECK(LengthOfVoice(text, click, Channels, Rate) == static_cast<std::int64_t>(click.size()) / Channels);
    Quiet(click, 3);
    CHECK(LengthOfVoice(text, click, Channels, Rate) == 0);
    // The same under music may be the loudest part of a voice.
    std::vector<std::int16_t> covered = click;
    Under(covered, 900);
    CHECK(LengthOfVoice(text, covered, Channels, Rate) > 0);
    // A shout has little text.
    CHECK(LengthOfVoice(u"……っ！", click, Channels, Rate) > 0);
    CHECK(LengthOfVoice(text, {}, Channels, Rate) == 0);
}

TEST_CASE("Phrases: pauses belong to the punctuation", "[listen]") {
    // Eight morae a second.
    const std::u16string_view text = u"あのね、きのうのことなんだけど、わすれて。";
    std::vector<std::int16_t> clip;
    Quiet(clip, 0.2);
    Say(clip, 0.45, 220);
    Quiet(clip, 0.35);
    Say(clip, 1.4, 220);
    Quiet(clip, 0.4);
    Say(clip, 0.5, 220);
    Quiet(clip, 0.28);

    SECTION("in a quiet place") {}
    SECTION("with music under it") { Under(clip, 700); }

    const std::vector<Phrase> phrases = PhrasesOf(text, clip, Channels, Rate);
    REQUIRE(Texts(text, phrases) == std::vector<std::u16string>{u"あのね、", u"きのうのことなんだけど、", u"わすれて。"});
    const double from[]{0.2, 1.0, 2.8};
    const double to[]{0.65, 2.4, 3.3};
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(std::abs(Seconds(phrases[i].from) - from[i]) < 0.03);
        CHECK(std::abs(Seconds(phrases[i].to) - to[i]) < 0.1); // a last syllable fades into the music
    }
    CHECK(PhraseAt(phrases, 0) == 0);
    CHECK(PhraseAt(phrases, phrases[1].from - 1) == 0);
    CHECK(PhraseAt(phrases, phrases[1].from) == 1);
    CHECK(PhraseAt(phrases, Rate * 100) == 2);
}

TEST_CASE("Phrases: dots at the head of the next row are not marked", "[listen]") {
    const std::u16string_view text = u"そう、もうすぐよ！\n……しちじをすぎたあたり";
    std::vector<std::int16_t> clip;
    Quiet(clip, 0.2);
    Say(clip, 1.0, 220);
    Quiet(clip, 0.8);
    Say(clip, 1.4, 220);
    Quiet(clip, 0.3);
    const std::vector<Phrase> phrases = PhrasesOf(text, clip, Channels, Rate);
    REQUIRE(phrases.size() == 2);
    CHECK(phrases[0].first == 0);
    CHECK(phrases[0].last == 8); // the exclamation mark
    CHECK(phrases[1].first == 12);
}

TEST_CASE("Phrases: rain that swells is not speech", "[listen]") {
    // The voice, then six seconds of rain alone, louder and quieter as it goes.
    const std::u16string_view text = u"あのね、きのうのことなんだけど、わすれて。";
    std::vector<std::int16_t> clip;
    Quiet(clip, 0.3);
    Say(clip, 0.4, 220);
    Quiet(clip, 0.7);
    Say(clip, 1.4, 220);
    Quiet(clip, 0.8);
    Say(clip, 0.5, 220);
    Quiet(clip, 6);
    std::uint32_t seed = 1;
    for (std::size_t f = 0; f < clip.size() / Channels; ++f) {
        seed = seed * 1664525 + 1013904223;
        const double t = static_cast<double>(f) / Rate;
        const double noise = (static_cast<double>(seed >> 16) / 32768.0 - 1) * 700 * (1 + 0.6 * std::sin(2 * std::numbers::pi * 0.17 * t));
        for (int c = 0; c < Channels; ++c) {
            auto& sample = clip[f * Channels + static_cast<std::size_t>(c)];
            sample = static_cast<std::int16_t>(std::clamp(sample + noise, -32768.0, 32767.0));
        }
    }
    const std::int64_t length = LengthOfVoice(text, clip, Channels, Rate);
    CHECK(static_cast<double>(length) / Rate == Catch::Approx(5.1).margin(0.2));
    const std::vector<Phrase> phrases = PhrasesOf(text, clip, Channels, Rate, length);
    REQUIRE(phrases.size() == 3);
    CHECK(static_cast<double>(phrases[1].from) / Rate == Catch::Approx(1.4).margin(0.08));
    CHECK(static_cast<double>(phrases[2].from) / Rate == Catch::Approx(3.6).margin(0.08));
    CHECK(static_cast<double>(phrases[2].to) / Rate == Catch::Approx(4.1).margin(0.1));
}

TEST_CASE("Phrases: a comma read through joins its neighbours", "[listen]") {
    // Said without a stop at the first comma: 1.9 s, a pause, 0.5 s.
    const std::u16string_view text = u"あのね、きのうのことなんだけど、わすれて。";
    std::vector<std::int16_t> clip;
    Quiet(clip, 0.2);
    Say(clip, 1.9, 220);
    Quiet(clip, 0.4);
    Say(clip, 0.5, 220);
    Quiet(clip, 0.28);
    CHECK(Texts(text, PhrasesOf(text, clip, Channels, Rate)) ==
          std::vector<std::u16string>{u"あのね、きのうのことなんだけど、", u"わすれて。"});
}

TEST_CASE("Phrases: a pause inside a phrase is not its end", "[listen]") {
    const std::u16string_view text = u"きのうの　ことなんだけど。わすれて。";
    std::vector<std::int16_t> clip;
    Quiet(clip, 0.2);
    Say(clip, 1.0, 220);
    Quiet(clip, 0.15);
    Say(clip, 0.45, 220);
    Quiet(clip, 0.6);
    Say(clip, 0.5, 220);
    Quiet(clip, 0.28);
    CHECK(Texts(text, PhrasesOf(text, clip, Channels, Rate)) == std::vector<std::u16string>{u"きのうの　ことなんだけど。", u"わすれて。"});
}

TEST_CASE("Phrases: nothing where they cannot be told apart", "[listen]") {
    const std::u16string_view text = u"あのね、きのうのことなんだけど、わすれて。";
    std::vector<std::int16_t> clip;
    Quiet(clip, 0.2);
    Say(clip, 0.45, 220);
    Quiet(clip, 0.35);
    Say(clip, 1.4, 220);
    Quiet(clip, 0.4);
    Say(clip, 0.5, 220);
    SECTION("cut off while somebody speaks") {
        CHECK(PhrasesOf(text, clip, Channels, Rate).empty());
    }
    Quiet(clip, 0.28);
    SECTION("music as loud as the voice") {
        Under(clip, 9000);
        CHECK(PhrasesOf(text, clip, Channels, Rate).empty());
    }
    SECTION("far too short for the text") {
        CHECK(PhrasesOf(u"あのね、きのうのことなんだけど、ぜんぶまちがいだったから、もうわすれてくれないかな、おねがいだから。", clip, Channels, Rate).empty());
    }
    SECTION("one phrase") {
        CHECK(PhrasesOf(u"わすれてください", clip, Channels, Rate).empty());
    }
    SECTION("a pause in the middle of the only words between two commas") {
        // Two halves of equal length and a text that divides nowhere near the middle.
        std::vector<std::int16_t> halves;
        Quiet(halves, 0.2);
        Say(halves, 1.2, 220);
        Quiet(halves, 0.4);
        Say(halves, 1.2, 220);
        Quiet(halves, 0.28);
        CHECK(PhrasesOf(u"え、きのうのことならぜんぶわすれてください", halves, Channels, Rate).empty());
    }
    CHECK(PhrasesOf(text, {}, Channels, Rate).empty());
    CHECK(PhrasesOf(text, std::vector<std::int16_t>(Rate * 4), Channels, Rate).empty());
}

// Real clips, measured by hand: LISTEN_CLIPS names a list of lines "FILE<tab>TEXT" (line breaks as
// \n), each file raw stereo at 44100 Hz. Says what was found in each.
TEST_CASE("Phrases of real clips", "[.clips]") {
    const char* list = std::getenv("LISTEN_CLIPS");
    REQUIRE(list != nullptr);
    std::ifstream lines(list);
    for (std::string line; std::getline(lines, line);) {
        const std::size_t tab = line.find('\t');
        std::string text = line.substr(tab + 1);
        for (std::size_t at = 0; (at = text.find("\\n", at)) != text.npos;) {
            text.replace(at, 2, "\n");
        }
        std::ifstream raw(line.substr(0, tab), std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(raw), {}};
        std::vector<std::int16_t> clip(bytes.size() / 2);
        std::copy_n(bytes.data(), clip.size() * 2, reinterpret_cast<char*>(clip.data()));
        const std::u16string wide = Text::ToUtf16(text);
        const double whole = Seconds(static_cast<std::int64_t>(clip.size()) / Channels);
        const auto began = std::chrono::steady_clock::now();
        const std::int64_t length = LengthOfVoice(wide, clip, Channels, Rate);
        const std::vector<Phrase> phrases = PhrasesOf(wide, clip, Channels, Rate, length);
        const std::vector<Voiced> voiced = Speech(Loudness(clip.data(), static_cast<std::int64_t>(clip.size()) / Channels, Channels, Rate));
        clip.resize(static_cast<std::size_t>(length) * Channels);
        if (clip.empty()) {
            std::cout << "CLIP\t" << line.substr(0, tab) << "\t0\t0\t" << whole << '\n';
            continue;
        }
        const auto matched = std::chrono::steady_clock::now();
        const auto ms = [](auto from, auto to) { return std::chrono::duration<double, std::milli>(to - from).count(); };
        std::cout << "CLIP\t" << line.substr(0, tab) << '\t' << Seconds(static_cast<std::int64_t>(clip.size()) / Channels) << '\t'
                  << ms(began, matched) << '\t' << whole << '\n';
        for (const Piece& piece : PiecesOf(wide)) {
            std::cout << "PIECE\t" << piece.first << '\t' << piece.last << '\t' << piece.morae << '\t' << static_cast<int>(piece.stop) << '\n';
        }
        for (const Voiced& one : voiced) {
            std::cout << "VOICED\t" << one.from * WindowMs / 1000.0 << '\t' << one.to * WindowMs / 1000.0 << '\n';
        }
        for (const Phrase& phrase : phrases) {
            std::cout << "PHRASE\t" << phrase.first << '\t' << phrase.last << '\t' << Seconds(phrase.from) << '\t' << Seconds(phrase.to) << '\n';
        }
    }
}
