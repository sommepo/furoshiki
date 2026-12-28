// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// What is sent to a user's list on Jiten: the cases of shared/testdata/jiten_account.json.

#include "jiten/jiten_account.h"
#include "testdata/test_data.h"

using nlohmann::json;

TEST_CASE("JitenAccount: keys, statuses and characters", "[jiten]") {
    const json cases = SharedCases("jiten_account");
    for (const json& c : cases.at("keys")) {
        CHECK(JitenAccount::Key(c[0].get<std::string>()) == c[1].get<std::string>());
    }
    for (const json& c : cases.at("statuses")) {
        const auto status = JitenAccount::StatusIn(c[0].dump());
        CHECK((status ? json(static_cast<int>(*status)) : json()) == c[1]);
    }
    for (const json& c : cases.at("bodies")) {
        const std::string body = JitenAccount::StatusBody(static_cast<JitenAccount::Status>(c[0].get<int>()),
                                                          static_cast<JitenAccount::Status>(c[1].get<int>()), "2026-01-31");
        CHECK((body.empty() ? json() : json::parse(body)) == c[2]);
    }
    for (const json& c : cases.at("characters")) {
        const auto send = JitenAccount::ToSend(c[0].dump(), c[1].get<std::int64_t>());
        CHECK((send ? json{{"entry", send->entry}, {"count", send->count}} : json()) == c[2]);
    }
    CHECK(JitenAccount::StatusIn("not json") == std::nullopt);
    CHECK(JitenAccount::ToSend("", 5) == std::nullopt);
    CHECK(JitenAccount::EntryPath(283, 7) == "/api/user/media-list/entries/283/7");
    CHECK(JitenAccount::SetStatusPath(283) == "/api/user/deck-preferences/283/status");
}
