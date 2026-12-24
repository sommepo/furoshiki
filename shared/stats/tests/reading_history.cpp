// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>
#include "stats/reading_history.h"

using namespace ReadingHistory;

TEST_CASE("Reading history: a day's sessions stand under it, one alone does not", "[stats][history]") {
    const std::vector<Record> records{{"2026-12-23", false}, {"2026-12-23", false}, {"2026-12-22", false}, {"2026-12-22", true}, {"2026-12-20", true}};
    const auto rows = Rows(records, false);
    REQUIRE(rows.size() == 6);
    REQUIRE(rows[0].kind == Row::Group);
    REQUIRE(rows[0].records == std::vector<int>{0, 1});
    REQUIRE(rows[1].under);
    REQUIRE(rows[2].records == std::vector<int>{1});
    REQUIRE(rows[3].kind == Row::Session);
    REQUIRE_FALSE(rows[3].under);
    REQUIRE(rows[4].kind == Row::Other);
    REQUIRE(rows[5].kind == Row::Other);
}

TEST_CASE("Reading history: a day's games always have a row of their own", "[stats][history]") {
    const auto rows = Rows({{"A", false}, {"B", true}}, true);
    REQUIRE(rows.size() == 3);
    REQUIRE(rows[0].kind == Row::Group);
    REQUIRE(rows[1].under);
    REQUIRE(rows[2].kind == Row::Other);
}

TEST_CASE("Reading history: a speed nobody reads at", "[stats][history]") {
    REQUIRE_FALSE(IsTooFast(12'000, 3'600'000));
    REQUIRE_FALSE(IsTooFast(60'000, 3'600'000));
    REQUIRE(IsTooFast(60'001, 3'600'000));
    REQUIRE(IsTooFast(10, 0));
    REQUIRE_FALSE(IsTooFast(0, 0));
}

TEST_CASE("Reading history: the graph's columns are months, or the days of one", "[stats][history]") {
    auto months = GraphColumns("2026-12-20", "2026-12-23", "");
    REQUIRE(months.size() == 12);
    REQUIRE(months.front() == "2026-01");
    REQUIRE(months.back() == "2026-12");
    months = GraphColumns("2025-10-01", "2026-12-23", "");
    REQUIRE(months.size() == 15);
    REQUIRE(months.front() == "2025-10");
    REQUIRE(months[3] == "2026-01");
    REQUIRE(GraphColumns("", "2026-02-01", "").front() == "2025-03");
    REQUIRE(GraphColumns("0001-01-01", "2026-12-23", "").size() == 600);
    REQUIRE(GraphColumns("", "", "").empty());

    REQUIRE(GraphColumns("", "", "2026-02").size() == 28);
    REQUIRE(GraphColumns("", "", "2028-02").back() == "2028-02-29");
    REQUIRE(GraphColumns("", "", "2026-12").front() == "2026-12-01");
    REQUIRE(GraphColumns("", "", "2026-13").empty());
}

TEST_CASE("Reading history: the graph's axis is round, and little reading still shows", "[stats][history]") {
    REQUIRE(GraphTop(0) == 300);
    REQUIRE(GraphTop(743) == 750);
    REQUIRE(GraphTop(3'000) == 3'000);
    REQUIRE(GraphTop(3'001) == 4'500);
    REQUIRE(GraphTop(184'220) == 240'000);
    REQUIRE(GraphTop(2'999'999) == 3'000'000);
    REQUIRE(GraphDots(0, 300, 20) == 0);
    REQUIRE(GraphDots(1, 300'000, 20) == 1);
    REQUIRE(GraphDots(150, 300, 20) == 10);
    REQUIRE(GraphDots(900, 300, 20) == 20);
}
