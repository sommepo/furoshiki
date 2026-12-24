// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "logs/log_rules.h"
#include "testdata/test_data.h"

using Texts = std::set<std::string>;

TEST_CASE("Logs: secrets in settings, and a log without them", "[logs]") {
    const auto cases = SharedCases("log_rules");
    for (const auto& c : CasesOf(cases, "secrets")) {
        INFO(c.at("text"));
        REQUIRE(Logs::SecretsIn(c.at("text").get<std::string>()) == c.at("found").get<Texts>());
    }
    for (const auto& c : CasesOf(cases, "redacted")) {
        REQUIRE(Logs::Redact(c.at("text").get<std::string>(), c.at("secrets").get<Texts>()) == c.at("out").get<std::string>());
    }
}

TEST_CASE("Logs: the last lines, and lines that keep coming", "[logs]") {
    const auto cases = SharedCases("log_rules");
    for (const auto& c : CasesOf(cases, "last_lines")) {
        REQUIRE(Logs::LastLines(c.at("text").get<std::string>(), c.at("count").get<int>()) == c.at("out").get<std::string>());
    }
    for (const auto& c : CasesOf(cases, "folded")) {
        REQUIRE(Logs::Folded(c.at("text").get<std::string>(), c.at("keep").get<int>()) == c.at("out").get<std::string>());
    }
}
