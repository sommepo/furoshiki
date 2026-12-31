// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The choices that a game gave, drawn as a map from top to bottom: one stop for each choice, a line
// from each answer that was given to the choice it led to, side by side where two ways went apart.
// The app hands over every time a choice was asked, in order; this says which of them are the same
// choice, in which row each stands and in which lane each line runs.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ChoiceMap {

/// How the game came to a choice.
enum class Came {
    On = 0,      ///< Read on from the choice `origin`
    Started = 1, ///< The first since the game was started; `origin` is the last one of the time before
    Loaded = 2,  ///< The first after a state was loaded: what it followed is not known
    Back = 3,    ///< The state kept at the choice `origin` was loaded: that choice, asked again
};

/// One time that a choice was asked.
struct Visit {
    std::int64_t id{};                ///< Its line's number in the backlog
    std::string source;               ///< The text's own identity in the game
    std::vector<std::string> answers; ///< Answers()
    std::string speaker;              ///< Of the line before it
    std::string before;               ///< The line it was asked under; empty where none was read
    std::int64_t before_line{};       ///< That line's number: the same for two choices with nothing read between
    int given{-1};                    ///< Which answer was given; -1 where that is not known
    Came came{Came::On};
    std::int64_t origin{};            ///< See Came; 0: none
    std::string state;                ///< The state kept at it, if there is one
};

struct Answer {
    std::string text;
    bool given{};    ///< At any time
    bool now{};      ///< On the way to where the player is
    int lane{-1};    ///< The lane of its line; -1 while it was not given
    int returns{-1}; ///< The stop above (or this one) that it led back to; -1: none
};

struct Stop {
    std::int64_t visit{};       ///< The last time it was asked
    std::string speaker, before;
    std::vector<Answer> answers;
    int lane{};
    bool here{};                ///< The choice that was asked last
    std::string state;          ///< The newest state kept at it
    std::int64_t state_visit{}; ///< The visit that state is of
};

/// A line down from a stop to one further down. `answer` is -1 where the answer is not known.
struct Line {
    int from{}, answer{}, to{};
    int lane{}; ///< The lane it runs in between the two
    bool now{}; ///< On the way to where the player is
};

struct Map {
    std::vector<Stop> stops; ///< From top to bottom
    std::vector<Line> lines;
    int lanes{};             ///< How many lanes there are at the widest place
};

/// The answers in a choice's text, one on each line. Each keeps its place, as the game's cursor counts them.
[[nodiscard]] std::vector<std::string> Answers(std::string_view text);

/// Whether `before` is the same list of answers while it was still coming up: none is missing from
/// `after`, and each is the beginning of what it became.
[[nodiscard]] bool Grew(const std::vector<std::string>& before, const std::vector<std::string>& after);

/// The answer that the line after a choice repeats word for word, or -1. Only for a game that does not
/// say which answer was marked: nothing else about the next line is certain.
[[nodiscard]] int AnswerFromNext(const std::vector<std::string>& answers, std::string_view next);

/// The answer that a choice shown right after `answers` leaves alone on the screen, or -1: a game that
/// takes the other answers away has shown which one was given, not asked something new.
[[nodiscard]] int AnswerLeft(const std::vector<std::string>& answers, const std::vector<std::string>& now);

/// The map of `visits`, oldest first.
[[nodiscard]] Map Draw(const std::vector<Visit>& visits);

} // namespace ChoiceMap
