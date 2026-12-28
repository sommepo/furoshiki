// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>
#include "controllers/game_marks.h"

using namespace Controllers;

TEST_CASE("Marks over a game: the console's button at the same place", "[controllers]") {
    for (const App app : {App::Desktop, App::Android}) {
        REQUIRE(MarkInGame("ps2", "south", app, {}, "A") == "×");
        REQUIRE(MarkInGame("ps2", "north", app, {}, "Y") == "△");
        REQUIRE(MarkInGame("ps2", "l2", app, {}, "LT") == "L2");
        REQUIRE(MarkInGame("psp", "l1", app, {}, "LB") == "L");
        REQUIRE(MarkInGame("switch", "start", app, {}, "Menu") == "+");
        REQUIRE(MarkInGame("dc", "south", app, {}, "×") == "A");
    }
}

TEST_CASE("Marks over a game: a Nintendo console's letters are as each program hands them over", "[controllers]") {
    for (const char* const console : {"switch", "3ds", "nds"}) {
        REQUIRE(MarkInGame(console, "south", App::Desktop, {}, "×") == "A");
        REQUIRE(MarkInGame(console, "north", App::Desktop, {}, "△") == "Y");
        REQUIRE(MarkInGame(console, "south", App::Android, {}, "×") == "B");
        REQUIRE(MarkInGame(console, "north", App::Android, {}, "△") == "X");
    }
    // The Dreamcast's two triggers.
    REQUIRE(MarkInGame("dc", "l1", App::Desktop, {}, "LB") == "L");
    REQUIRE(MarkInGame("dc", "l1", App::Android, {}, "LB") == "LB");
    REQUIRE(MarkInGame("dc", "l2", App::Android, {}, "LT") == "L");
}

TEST_CASE("Marks over a game: the controller's own where the console has no such button", "[controllers]") {
    REQUIRE(MarkInGame("nds", "l3", App::Desktop, {}, "L3") == "L3");
    REQUIRE(MarkInGame("psp", "r2", App::Android, {}, "RT") == "RT");
    REQUIRE(MarkInGame("system4", "south", App::Desktop, {}, "A") == "A");
    REQUIRE(MarkInGame("", "south", App::Desktop, {}, "A") == "A");
}

TEST_CASE("Marks over a game: a button put elsewhere takes its mark with it", "[controllers]") {
    const Moved swapped{{"south", "east"}, {"east", "south"}};
    REQUIRE(MarkInGame("ps2", "south", App::Desktop, swapped, "A") == "○");
    REQUIRE(MarkInGame("ps2", "east", App::Desktop, swapped, "B") == "×");
    REQUIRE(MarkInGame("ps2", "west", App::Desktop, swapped, "X") == "□");
    // L put on L3, which a PSP does not have.
    REQUIRE(MarkInGame("psp", "l3", App::Desktop, {{"l1", "l3"}}, "L3") == "L");
    REQUIRE(MarkInGame("psp", "l1", App::Desktop, {{"l1", "l3"}}, "LB") == "LB");
    REQUIRE(MarkInGame("ps2", "north", App::Desktop, {{"north", "none"}}, "Y") == "Y");
}

TEST_CASE("Marks over a game: the example's letters are not the controller's", "[controllers]") {
    REQUIRE(ConsoleMark(ExampleConsole(false), "north", App::Desktop) == "△");
    REQUIRE(ConsoleMark(ExampleConsole(true), "north", App::Desktop) == "Y");
    REQUIRE(ConsoleMark(ExampleConsole(true), "north", App::Android) == "X");
}
