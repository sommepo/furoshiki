// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The backlog as text and as a table: the cases of shared/testdata/backlog_export.json.

#include "backlog/backlog_export.h"
#include "testdata/test_data.h"

using nlohmann::json;

TEST_CASE("BacklogExport: text, a table and file names", "[backlog]") {
    const json cases = SharedCases("backlog_export");
    for (const json& c : cases.at("export")) {
        std::vector<BacklogExport::Line> lines;
        for (const json& l : c.at("lines")) {
            lines.push_back({l.at("day"), l.at("time"), l.at("speaker"), l.at("text"), l.at("characters"), l.at("counted"), l.at("starred")});
        }
        CHECK(BacklogExport::Text(c.at("title").get<std::string>(), lines) == c.at("text").get<std::string>());
        CHECK(BacklogExport::Csv(lines) == c.at("csv").get<std::string>());
    }
    for (const json& c : cases.at("file_names")) {
        CHECK(BacklogExport::FileName(c.at("name").get<std::string>(), c.at("limit").get<std::size_t>()) == c.at("out").get<std::string>());
    }
}
