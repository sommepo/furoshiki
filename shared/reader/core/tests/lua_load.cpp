// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Compiled Lua in a game script: it is not checked as it is loaded and could corrupt memory, so
// only source text is taken (lua_api.cpp, engine.cpp).

#include <string>
#include <catch2/catch_test_macros.hpp>
#include "reader/core/engine.h"

TEST_CASE("A game script cannot load compiled Lua", "[engine]") {
    Reader::Engine& engine = Reader::Engine::Instance();
    engine.StartDetached([](auto, std::size_t) { return std::string(); }, "TEST");
    const auto value = [&engine](const std::string& code) {
        std::string out;
        return engine.Execute(code, out) ? out : "error: " + out;
    };
    // The tests' own compiled chunk is one: the refusal is not for want of it.
    REQUIRE(value("string.byte(string.dump(function() return 42 end), 1)") == "27");
    REQUIRE(value("load('return 42')()") == "42");

    const std::string chunk = "string.dump(function() return 42 end)";
    CHECK(value("load(" + chunk + ") == nil") == "true");
    CHECK(value("load(" + chunk + ", 'x', 'b') == nil") == "true");
    CHECK(value("load(" + chunk + ", 'x', 'bt', {}) == nil") == "true");
    CHECK(value("(function() local part = " + chunk + " return load(function() local now = part part = nil return now end) end)() == nil") ==
          "true");
    CHECK(value("dofile == nil and loadfile == nil and require == nil and debug == nil") == "true");

    // Compiled Lua as the script's file.
    CHECK_FALSE(engine.LoadProfile("compiled.lua", std::string("\x1bLuaT")));
}
