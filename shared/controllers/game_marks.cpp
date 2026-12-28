// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include "controllers/game_marks.h"

namespace Controllers {

namespace {

constexpr std::array<std::string_view, 12> Places{"south", "east", "west", "north", "l1", "r1", "l2", "r2", "l3", "r3", "select", "start"};

/// The marks in the order of Places.
using Marks = std::array<std::string_view, 12>;

struct Row {
    std::string_view console;
    Marks desktop;
    Marks android;
};

constexpr Marks DualShock{"×", "○", "□", "△", "L1", "R1", "L2", "R2", "L3", "R3", "Select", "Start"};
constexpr Marks Handheld{"×", "○", "□", "△", "L", "R", "", "", "", "", "Select", "Start"};
constexpr Marks MegaDrive{"B", "C", "A", "Y", "X", "Z", "", "", "", "", "Mode", "Start"};

constexpr Row Rows[] = {
    {"ps1", DualShock, DualShock},
    {"ps2", DualShock, DualShock},
    {"ps3", DualShock, DualShock},
    {"psp", Handheld, Handheld},
    {"psvita", Handheld, Handheld},
    {"switch", {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "", "", "−", "+"}, {"B", "A", "Y", "X", "L", "R", "ZL", "ZR", "", "", "−", "+"}},
    {"3ds", {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "", "", "Select", "Start"}, {"B", "A", "Y", "X", "L", "R", "ZL", "ZR", "", "", "Select", "Start"}},
    {"nds", {"A", "B", "X", "Y", "L", "R", "", "", "", "", "Select", "Start"}, {"B", "A", "Y", "X", "L", "R", "", "", "", "", "Select", "Start"}},
    {"gba", {"A", "B", "", "", "L", "R", "", "", "", "", "Select", "Start"}, {"B", "A", "", "", "L", "R", "", "", "", "", "Select", "Start"}},
    {"nes", {"A", "B", "", "", "", "", "", "", "", "", "Select", "Start"}, {"B", "A", "", "", "", "", "", "", "", "", "Select", "Start"}},
    {"pce", {"I", "II", "", "", "", "", "", "", "", "", "Select", "Run"}, {"II", "I", "", "", "", "", "", "", "", "", "Select", "Run"}},
    {"md", MegaDrive, MegaDrive},
    // The triggers are on the shoulder buttons on the desktop, on the triggers on Android.
    {"dc", {"A", "B", "X", "Y", "L", "R", "", "", "", "", "", "Start"}, {"A", "B", "X", "Y", "", "", "L", "R", "", "", "", "Start"}},
    {"saturn", {"A", "B", "X", "Y", "L", "R", "", "", "", "", "", "Start"}, {"A", "B", "X", "Y", "Z", "C", "L", "R", "", "", "", "Start"}},
};

} // namespace

std::string_view ConsoleMark(std::string_view console, std::string_view place, App app) {
    const auto* const row = std::find_if(std::begin(Rows), std::end(Rows), [&](const Row& one) { return one.console == console; });
    const auto at = std::find(Places.begin(), Places.end(), place);
    if (row == std::end(Rows) || at == Places.end()) {
        return {};
    }
    return (app == App::Desktop ? row->desktop : row->android)[static_cast<std::size_t>(at - Places.begin())];
}

std::string MarkInGame(std::string_view console, std::string_view place, App app, const Moved& moved, std::string_view own) {
    const auto source = [&](std::string_view button) {
        const auto found = std::find_if(moved.begin(), moved.end(), [&](const auto& one) { return one.first == button; });
        return found == moved.end() ? button : std::string_view(found->second);
    };
    // Its own button first, else the first one that was put on it.
    std::string_view mark = source(place) == place ? ConsoleMark(console, place, app) : std::string_view{};
    for (const std::string_view button : Places) {
        if (!mark.empty()) {
            break;
        }
        if (source(button) == place) {
            mark = ConsoleMark(console, button, app);
        }
    }
    return std::string(mark.empty() ? own : mark);
}

std::string_view ExampleConsole(bool playstation_letters) {
    return playstation_letters ? "3ds" : "ps2";
}

} // namespace Controllers
