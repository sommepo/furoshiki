// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The cases of this folder for the C++ tests without Qt.

#include <fstream>
#include <stdexcept>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

/// shared/testdata/<name>.json. Missing or not JSON, it ends the test.
inline nlohmann::json SharedCases(const std::string& name) {
    const std::string here = __FILE__;
    std::ifstream in(here.substr(0, here.find_last_of("/\\") + 1) + name + ".json", std::ios::binary);
    REQUIRE(in);
    return nlohmann::json::parse(in);
}

/// A list of cases, which must not be empty.
inline nlohmann::json CasesOf(const nlohmann::json& file, const char* list) {
    INFO(list);
    REQUIRE_FALSE(file.at(list).empty());
    return file.at(list);
}
