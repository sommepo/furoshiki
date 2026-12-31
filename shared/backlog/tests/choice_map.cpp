// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The map of a game's choices: which visits are one choice, the rows, the lanes, what leads back.

#include <catch2/catch_test_macros.hpp>
#include "backlog/choice_map.h"

using namespace ChoiceMap;

namespace {

/// A story told as visits: each is asked under a line of its own name.
struct Story {
    std::vector<Visit> visits;
    std::int64_t line{};

    std::int64_t Ask(const std::string& name, int given, Came came = Came::On, std::int64_t origin = -1,
                     std::vector<std::string> answers = {"yes", "no"}) {
        Visit v;
        v.id = ++line * 10;
        v.source = "s" + name;
        v.answers = std::move(answers);
        v.before = name;
        v.before_line = v.id - 1;
        v.given = given;
        v.came = came;
        v.origin = origin >= 0 ? origin : visits.empty() ? 0 : visits.back().id;
        visits.push_back(v);
        return v.id;
    }
};

std::string Rows(const Map& map) {
    std::string out;
    for (const Stop& stop : map.stops) {
        out += stop.before + std::to_string(stop.lane) + " ";
    }
    return out;
}

/// "0y>1@0": the line from stop 0's first answer to stop 1 in lane 0; * where the player went.
std::string Lines(const Map& map) {
    std::string out;
    for (const Line& line : map.lines) {
        out += std::to_string(line.from) + (line.answer < 0 ? "?" : line.answer == 0 ? "y" : line.answer == 1 ? "n" : "+") + ">" +
               std::to_string(line.to) + "@" + std::to_string(line.lane) + (line.now ? "* " : " ");
    }
    return out;
}

} // namespace

TEST_CASE("ChoiceMap: a choice's answers", "[choices]") {
    CHECK(Answers("はい\nいいえ") == std::vector<std::string>{"はい", "いいえ"});
    CHECK(Answers("　はい \r\n\nいいえ\n") == std::vector<std::string>{"はい", "", "いいえ"}); // a place kept
    CHECK(Answers("").empty());
    CHECK(Grew({"は"}, {"はい", "いいえ"}));
    CHECK_FALSE(Grew({"はい", "いいえ"}, {"はい"}));
    CHECK_FALSE(Grew({"いく"}, {"いかない"}));
}

TEST_CASE("ChoiceMap: the answer that the next line repeats", "[choices]") {
    const std::vector<std::string> answers{"行く", "行かない", "……"};
    CHECK(AnswerFromNext(answers, "「行かない」") == 1);
    CHECK(AnswerFromNext(answers, "　行く") == 0);
    CHECK(AnswerFromNext(answers, "行くよ") == -1); // near is not certain
    CHECK(AnswerFromNext({"はい", "はい"}, "はい") == -1);
    CHECK(AnswerFromNext(answers, "") == -1);
}

TEST_CASE("ChoiceMap: the answer that stays when the others go", "[choices]") {
    const std::vector<std::string> answers{"行く", "行かない", "……"};
    CHECK(AnswerLeft(answers, {"行かない"}) == 1);
    CHECK(AnswerLeft(answers, {"行く"}) == 0);
    CHECK(AnswerLeft(answers, {"行く", "……"}) == -1); // two are left: still a choice
    CHECK(AnswerLeft(answers, {"行かな"}) == -1);
    CHECK(AnswerLeft({"はい", "はい"}, {"はい"}) == -1);
    CHECK(AnswerLeft({"はい"}, {"はい"}) == -1);
}

TEST_CASE("ChoiceMap: one way through is one straight line", "[choices]") {
    Story s;
    s.Ask("a", 0);
    s.Ask("b", 1);
    s.Ask("c", -1);
    const Map map = Draw(s.visits);
    CHECK(Rows(map) == "a0 b0 c0 ");
    CHECK(Lines(map) == "0y>1@0* 1n>2@0* ");
    CHECK(map.lanes == 1);
    CHECK(map.stops[2].here);
    CHECK(map.stops[0].answers[0].given);
    CHECK_FALSE(map.stops[0].answers[1].given);
    CHECK_FALSE(map.stops[2].answers[0].given);
    CHECK(Draw({}).stops.empty());
}

TEST_CASE("ChoiceMap: another answer is a branch, and two ways that meet are joined", "[choices]") {
    Story s;
    const auto a = s.Ask("a", 0);
    s.Ask("b", 0);
    s.Ask("d", 0);
    SECTION("gone back to") {
        s.Ask("a", 1, Came::Back, a);
    }
    SECTION("the story begun again") {
        s.Ask("a", 1, Came::Started);
    }
    SECTION("a state of the player's own") {
        s.Ask("a", 1, Came::Loaded, 0);
    }
    s.Ask("c", 0);
    s.Ask("d", 1);
    const Map map = Draw(s.visits);
    CHECK(Rows(map) == "a0 b0 c1 d0 ");
    CHECK(Lines(map) == "0y>1@0 0n>2@1* 1y>3@0 2y>3@1* ");
    CHECK(map.lanes == 2);
    CHECK(map.stops[0].answers[0].given);
    CHECK_FALSE(map.stops[0].answers[0].now);
    CHECK(map.stops[0].answers[1].now);
    CHECK(map.stops[3].here);
    CHECK(map.stops[3].answers[0].lane != map.stops[3].answers[1].lane); // both given, neither leads on yet
}

TEST_CASE("ChoiceMap: a way that ended leaves the first lane to the one that goes on", "[choices]") {
    Story s;
    const auto a = s.Ask("a", 0);
    s.Ask("end", 0);
    s.Ask("a", 1, Came::Back, a);
    s.Ask("b", 0);
    s.Ask("c", 0);
    const Map map = Draw(s.visits);
    CHECK(Rows(map) == "a0 end0 b0 c0 ");
    CHECK(Lines(map) == "0y>1@0 0n>2@1* 2y>3@0* ");
}

TEST_CASE("ChoiceMap: both answers lead to the same choice", "[choices]") {
    Story s;
    const auto a = s.Ask("a", 0);
    s.Ask("b", 0);
    s.Ask("a", 1, Came::Back, a);
    s.Ask("b", 0);
    const Map map = Draw(s.visits);
    CHECK(Rows(map) == "a0 b0 ");
    CHECK(Lines(map) == "0y>1@0 0n>1@1* ");
}

TEST_CASE("ChoiceMap: a choice that comes again and again is one stop", "[choices]") {
    Story s;
    const std::vector<std::string> three{"desk", "door", "window"};
    s.Ask("look", 0, Came::On, -1, three);
    s.Ask("look", 2, Came::On, -1, three);
    s.Ask("look", 1, Came::On, -1, three);
    s.Ask("hall", 0);
    s.Ask("look", 1, Came::On, -1, three);
    s.Ask("hall", 1);
    s.Ask("end", 0);
    const Map map = Draw(s.visits);
    CHECK(Rows(map) == "look0 hall0 end0 ");
    CHECK(Lines(map) == "0n>1@0* 1n>2@0* ");
    CHECK(map.stops[0].answers[0].returns == 0);
    CHECK(map.stops[0].answers[2].returns == 0);
    CHECK(map.stops[0].answers[1].returns == -1);
    CHECK(map.stops[1].answers[0].returns == 0);
}

TEST_CASE("ChoiceMap: a list still coming up is one choice", "[choices]") {
    Story s;
    s.Ask("a", 0);
    for (const std::vector<std::string>& part : {std::vector<std::string>{"g"}, {"go"}, {"go", "st"}, {"go", "stay"}}) {
        s.Ask("b", -1, Came::On, -1, part);
        s.visits.back().before_line = 7;
        s.visits.back().source = part.back();
    }
    s.visits.back().given = 1;
    s.Ask("c", 0);
    const auto back = s.Ask("b", 0, Came::Loaded, 0, {"go", "stay"});
    s.visits.back().source = "stay";
    const Map map = Draw(s.visits);
    CHECK(Rows(map) == "a0 b0 c0 ");
    CHECK(Lines(map) == "0y>1@0 1n>2@0 ");
    CHECK(map.stops[1].answers.size() == 2);
    CHECK(map.stops[1].visit == back);
    CHECK(map.stops[1].here);
}

TEST_CASE("ChoiceMap: asked again before it was answered", "[choices]") {
    Story s;
    s.Ask("a", 0);
    s.Ask("b", -1);
    s.Ask("b", 1, Came::Loaded, 0); // the game was closed there and opened again
    s.Ask("c", 0);
    const Map map = Draw(s.visits);
    CHECK(Rows(map) == "a0 b0 c0 ");
    CHECK(Lines(map) == "0y>1@0* 1n>2@0* ");
}

TEST_CASE("ChoiceMap: what is not known is left open", "[choices]") {
    Story s;
    s.Ask("a", -1);
    s.Ask("b", 9); // no such answer
    const auto c = s.Ask("c", 0);
    s.visits.back().state = "old";
    SECTION("a state of an unknown place starts a line of its own") {
        s.Ask("z", 0, Came::Loaded, 0);
        const Map map = Draw(s.visits);
        CHECK(Rows(map) == "a0 b0 c0 z0 ");
        CHECK(Lines(map) == "0?>1@0 1?>2@0 ");
    }
    SECTION("the game started again goes on from the last one") {
        s.Ask("d", 0, Came::Started);
        CHECK(Lines(Draw(s.visits)) == "0?>1@0* 1?>2@0* 2y>3@0* ");
    }
    SECTION("nothing read before it: the choice with the same answers") {
        s.Ask("", 1, Came::Loaded, 0);
        s.visits.back().source = "sc";
        const Map map = Draw(s.visits);
        CHECK(Rows(map) == "a0 b0 c0 ");
        CHECK(map.stops[2].answers[1].given);
        CHECK(map.stops[2].state == "old");
        CHECK(map.stops[2].state_visit == c);
    }
}

TEST_CASE("ChoiceMap: first met without the line before it", "[choices]") {
    Story s;
    const auto first = s.Ask("", 0, Came::Loaded, 0, {"go", "stay"});
    s.visits.back().source = "q";
    s.Ask("Where to?", 1, Came::Loaded, 0, {"go", "stay"});
    s.visits.back().source = "q";
    s.Ask("Which way?", 0, Came::On, -1, {"go", "stay"});
    s.visits.back().source = "q";
    const Map map = Draw(s.visits);
    CHECK(first != 0);
    REQUIRE(map.stops.size() == 2);
    CHECK(map.stops[0].before == "Where to?");
    CHECK(map.stops[0].answers[0].given);
    CHECK(map.stops[0].answers[1].given);
    CHECK(map.stops[1].before == "Which way?");
}

TEST_CASE("ChoiceMap: many visits of many choices", "[choices]") {
    Story s;
    std::vector<std::int64_t> ids;
    for (int i = 0; i < 400; ++i) {
        ids.push_back(s.Ask("n" + std::to_string(i % 250), i % 2, i % 37 == 36 ? Came::Loaded : Came::On));
    }
    const Map map = Draw(s.visits);
    CHECK(map.stops.size() == 250);
    for (const Line& line : map.lines) {
        CHECK(line.from < line.to);
        CHECK(line.lane < map.lanes);
    }
}
