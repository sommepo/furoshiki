// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "stats/reading_time.h"

TEST_CASE("ReadingTime: the reader's pace is taken from the gaps between lines", "[stats]") {
    std::vector<ReadingTime::Event> events;
    std::int64_t now = 0;
    for (int i = 0; i < 30; ++i) {
        const int characters = 10 + (i * 7) % 31;
        events.push_back({now, characters, true});
        // Every fifth line was followed by a long pause, which is not reading.
        now += 1500 + 100 * characters + (i % 5 == 4 ? 4 * 60'000 : 0);
    }
    const ReadingTime::Pace pace = ReadingTime::PaceOf(events, 30'000);
    REQUIRE(pace.samples == 24);
    REQUIRE(pace.ms_per_character == Catch::Approx(100).margin(1));
    REQUIRE(pace.fixed_ms == Catch::Approx(1500).margin(20));
    REQUIRE(pace.slow_factor == Catch::Approx(1.5));
    // A line of 20 characters is read in 3.5 s at that pace, 5.25 s at the slow one.
    REQUIRE(ReadingTime::Allowance(pace, 20, 30'000) == 5250);
    // Never above the line's limit, never under four seconds.
    REQUIRE(ReadingTime::Allowance(pace, 2000, 30'000) == 5 * 60'000);
    ReadingTime::Pace slow;
    slow.ms_per_character = 3000;
    REQUIRE(ReadingTime::Allowance(slow, 40, 30'000) == 75'000);
    REQUIRE(ReadingTime::Allowance(pace, 0, 30'000) == 4000);
    // Too few gaps: the fallback.
    ReadingTime::Pace fallback;
    fallback.ms_per_character = 321;
    REQUIRE(ReadingTime::PaceOf({events.begin(), events.begin() + 4}, 30'000, fallback).ms_per_character == 321);

    // Each line counts its gap up to its allowance; a word looked up in a long gap counts up to
    // it, and the slow pace from it.
    const std::vector<ReadingTime::Event> few{{0, 20, true}, {60'000, 0, false}, {200'000, 20, true}, {203'000, 20, true}};
    const auto credit = ReadingTime::Credit(few, pace, 30'000);
    REQUIRE(credit.size() == 3);
    REQUIRE(credit[0].second == 39'000 + 5250);
    REQUIRE(credit[1].second == 3000);
    REQUIRE(credit[2].second == 5250); // the last line: the slow pace
}

TEST_CASE("ReadingTime: a long line has a longer limit than the idle timeout", "[stats]") {
    using ReadingTime::LineLimit;
    REQUIRE(LineLimit(0, 30'000) == 30'000);
    REQUIRE(LineLimit(15, 30'000) == 30'000);
    REQUIRE(LineLimit(60, 30'000) == 111'000);
    // It follows the setting, and no line gets more than five minutes.
    REQUIRE(LineLimit(60, 10'000) == 37'000);
    REQUIRE(LineLimit(500, 30'000) == 5 * 60'000);
    REQUIRE(LineLimit(60, 5 * 60'000) == 5 * 60'000);

    // Pages of about 150 characters at 6,000 an hour, 90 seconds each: all of it is reading time.
    std::vector<ReadingTime::Line> lines;
    std::int64_t now = 0;
    for (int i = 0; i < 20; ++i) {
        const int characters = 120 + (i * 13) % 60;
        lines.push_back({now, characters, 1});
        now += 600 * characters;
    }
    const auto credits = ReadingTime::CreditLines(lines, {}, 30'000);
    std::int64_t credited = 0;
    for (std::size_t i = 0; i + 1 < credits.size(); ++i) {
        credited += credits[i];
    }
    REQUIRE(credited == lines.back().ts);
}

TEST_CASE("ReadingTime: a game's lines credited by session", "[stats]") {
    // Session 1 gives the pace; session 2 has too few lines for its own and a long pause.
    std::vector<ReadingTime::Line> lines;
    std::int64_t now = 0;
    for (int i = 0; i < 20; ++i, now += 3500) {
        lines.push_back({now, 10 + (i % 2) * 20, 1});
    }
    const std::size_t second = lines.size();
    now += 60'000'000;
    lines.push_back({now, 20, 2});
    lines.push_back({now + 240'000, 20, 2});
    const auto all = ReadingTime::CreditLines(lines, {}, 30'000);
    REQUIRE(all.size() == lines.size());
    REQUIRE(all[0] == 3500);
    REQUIRE(all[second] < 30'000); // the pause is not reading
    // One session alone comes out the same, and the others are left out.
    const auto one = ReadingTime::CreditLines(lines, {}, 30'000, 2);
    REQUIRE(one[0] == -1);
    REQUIRE(one[second] == all[second]);
    // A word looked up in the pause: the reader was there up to it.
    const auto looked = ReadingTime::CreditLines(lines, {now + 20'000, now + 20'000}, 30'000, 2);
    REQUIRE(looked[second] == 20'000 + all[second]);
    REQUIRE(ReadingTime::CreditLines({}, {1}, 30'000).empty());
}
