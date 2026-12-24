// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The console the shared tests run on in Furoshiki's build. An emulator's app knows its console
// when it is compiled; Furoshiki takes it from the core of the game that runs, and no core runs
// in these tests. Until one sets it, any name of 4 to 32 letters and figures is a game's ID,
// which the tests of what is a game script and what is not cannot work with. So the test run
// starts with a made-up console whose IDs have the form of console.h's Test IDs (TEST-99001).
// It has no page for a game, like a console without a shop.

#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include "reader/core/console.h"

namespace {

class TestConsole : public Catch::EventListenerBase {
public:
    using Catch::EventListenerBase::EventListenerBase;

    void testRunStarting(const Catch::TestRunInfo&) override {
        Reader::ConsoleTraits::GameIdPattern = "[A-Z]{4}-[0-9]{5}";
        Reader::ConsoleTraits::GameIdUpper = true;
        Reader::ConsoleTraits::GamePage = "";
    }
};

} // namespace

CATCH_REGISTER_LISTENER(TestConsole)
