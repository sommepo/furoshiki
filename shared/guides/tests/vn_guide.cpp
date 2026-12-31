// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <fstream>
#include <iterator>
#include "guides/vn_guide.h"
#include "testdata/test_data.h"

using namespace VnGuide;

TEST_CASE("VnGuide: a game's guide and its addresses", "[guides]") {
    const std::string list = R"({"guides":{"v1377":"yuno","v13666":"凍京necro"}})";
    CHECK(SlugOf(list, "v1377") == "yuno");
    CHECK(SlugOf(list, "v1").empty());
    CHECK(SlugOf(list, "").empty());
    CHECK(SlugOf("not json", "v1377").empty());
    CHECK(GuidePath("yuno") == "yuno/guide.json");
    CHECK(RoutePath("yuno", "new_world") == "yuno/route_new_world.json");
    CHECK(GuidePath("凍n") == "%E5%87%8Dn/guide.json");
    for (const char* bad : {"", "..", "../x", "a/b", "a\\b"}) {
        CHECK(GuidePath(bad).empty());
        CHECK(RoutePath("yuno", bad).empty());
    }
    // The list in the program.
    std::ifstream file(READER_SHARED_DIR "/guides/vn_guides.json", std::ios::binary);
    const std::string built{std::istreambuf_iterator<char>(file), {}};
    CHECK(SlugOf(built, "v1377") == "yuno");
}

TEST_CASE("VnGuide: the guide's file", "[guides]") {
    const auto guide = ReadGuide(R"({"title":"T","guide_target":{"label":"The 1996 release"},"routes":[
        {"id":"a","title":"A","reviewed":true},{"id":"b","title":"B","reviewed":true,"prerequisites":["a","c"]}]})");
    REQUIRE(guide);
    CHECK(guide->title == "T");
    CHECK(guide->edition == "The 1996 release");
    REQUIRE(guide->routes.size() == 2);
    CHECK(guide->routes[0].after.empty());
    CHECK(guide->routes[1].after == "A、c");
    CHECK(ReadGuide(R"({"title":"T","guide_target":null,"routes":[{"id":"a","title":"A","reviewed":true}]})"));
    for (const char* none : {"", "[]", "{}", R"({"routes":[]})", R"({"routes":[5]})", R"({"routes":[{"id":"a","title":"A"}]})",
                             R"({"routes":[{"id":"a","reviewed":true},{"id":"b","reviewed":false}]})", R"({"routes":[{"id":"../a","reviewed":true}]})"}) {
        CHECK_FALSE(ReadGuide(none));
    }
}

TEST_CASE("VnGuide: the steps and the place kept", "[guides]") {
    const auto steps = ReadRoute(R"([{"simpleJp":"見る","enGuide":"--- Coast ---\nLook\n"},{"simpleJp":""},7,
        {"simpleJp":"セーブ1"},{"simpleJp":"見る","badEndPath":"BAD 1"},{"simpleJp":"終わり"}])");
    REQUIRE(steps.size() == 4);
    CHECK(steps[0].note == "Coast · Look");
    CHECK(steps[2].note == "→ BAD 1");
    CHECK(ReadRoute("{}").empty());

    const Guide guide{"T", "", {{"a", "A", ""}, {"b", "B", ""}}};
    CHECK(RouteIn("", guide) == "a");
    std::string place = WithRoute("", "b");
    CHECK(RouteIn(place, guide) == "b");
    CHECK(RouteIn(WithRoute("", "gone"), guide) == "a");
    CHECK(DoneIn(place, "b", steps) == 0);

    place = WithDone(place, "b", steps, 2);
    CHECK(DoneIn(place, "b", steps) == 2);
    CHECK(DoneIn(place, "a", steps) == 0); // each route has its own place
    // A step came in before it: the nearest step with the same words.
    auto more = steps;
    more.insert(more.begin() + 1, Step{"新しい", ""});
    CHECK(DoneIn(place, "b", more) == 3);
    // The step itself has gone: the number stands.
    CHECK(DoneIn(place, "b", {steps[1], steps[3]}) == 2);

    place = WithDone(place, "b", steps, 99);
    CHECK(DoneIn(place, "b", steps) == 4);
    CHECK(DoneIn(WithDone(place, "b", steps, -1), "b", steps) == 0);
    CHECK(DoneIn("[1]", "b", steps) == 0);
    CHECK(DoneIn(R"({"routes":{"b":{"done":"x"}}})", "b", steps) == 0);
}
