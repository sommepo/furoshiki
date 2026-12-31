// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>
#include "text/pitch.h"

using Text::PitchPosition;

TEST_CASE("Pitch: the number a dictionary's text stands for", "[text][pitch]") {
    // High and low by mora, with or without the particle after them.
    CHECK(PitchPosition("HL", "え") == 1);
    CHECK(PitchPosition("LHHL", "あたま") == 3);
    CHECK(PitchPosition("LHLL", "こころ") == 2);
    CHECK(PitchPosition("LHH", "せん") == 0);
    CHECK(PitchPosition("LHHH-", "がくせい") == 0);
    CHECK(PitchPosition("0", "がくせい") == 0);
    CHECK(PitchPosition("12", "がくせい") == 12);
}

TEST_CASE("Pitch: the word as it is said may follow", "[text][pitch]") {
    CHECK(PitchPosition("3 センセー", "せんせい") == 3);
    CHECK(PitchPosition("3 センセ(ー)", "せんせい") == 3);
    CHECK(PitchPosition("LHHLL キョーカショ", "きょうかしょ") == 3);
    CHECK(PitchPosition("LHHL ニッポン", "にほん") == -1); // its fourth mora is not one of the reading's
}

TEST_CASE("Pitch: what one number cannot say is left out", "[text][pitch]") {
    for (const char* written : {"HL.LHHH", "LHHH-.LHHH- センザイイチグー", "", "-", " ", "X", "hl", "-1", "2x", "3.5"}) {
        INFO(written);
        CHECK(PitchPosition(written, "せんざいいちぐう") == -1);
    }
}

TEST_CASE("Pitch: a small kana is part of the mora before it", "[text][pitch]") {
    CHECK(Text::MoraCount("としょかん") == 4);
    CHECK(Text::MoraCount("きょうと") == 3);
    CHECK(Text::MoraCount("がっこう") == 4);
    CHECK(Text::MoraCount("") == 0);
}
