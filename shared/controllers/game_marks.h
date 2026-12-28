// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Which marks the controller's buttons have over a game: the console's, as the game shows them, or
// those printed on the controller in the hand. Only the marks change; what a button does stays with
// its place. The popup, the reading hints and Lookup mode over a game ask here. Menus, Settings and
// the controller map always have the controller's own marks and do not ask. Plain C++.
//
// A place is an input's id in controllers.json: "south" is the lower of the four face buttons.

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Controllers {

/// The two programs hand some consoles a controller differently, so the same place presses another
/// button of the console. The desktop goes by the names in a core's description (the bottom button
/// is a Nintendo console's A), Android by libretro's places (the bottom button is its B).
enum class App { Desktop, Android };

/// The console's buttons that are on another button of the controller than their own: the button's
/// place, then the input that presses it ("none": nothing does). The keys "pad_button_<place>".
using Moved = std::vector<std::pair<std::string, std::string>>;

/// Where the choice is kept, and its two values. Without a value the marks are the controller's.
inline constexpr std::string_view MarksKey = "reader_pad_marks";
inline constexpr std::string_view MarksConsole = "console";
inline constexpr std::string_view MarksController = "controller";

/// What is printed on the console's button at `place`: "△", "ZL", "Start". Empty where the console
/// has no such button, and for what is no console (a PC game).
[[nodiscard]] std::string_view ConsoleMark(std::string_view console, std::string_view place, App app);

/// The mark over a game of `console` for the controller's button at `place`: that of the console's
/// button which it presses. `own`, the controller's mark, where it presses none that has a mark.
[[nodiscard]] std::string MarkInGame(std::string_view console, std::string_view place, App app, const Moved& moved,
                                     std::string_view own);

/// The console the setup shows as its example: one whose letters are not this controller's.
[[nodiscard]] std::string_view ExampleConsole(bool playstation_letters);

} // namespace Controllers
