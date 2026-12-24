// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The Steam Controller's cases that Android's tests run too (shared/testdata/steam_pad.json).

#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include "reader/desktop/steam_bridge.h"
#include "testdata/test_data.h"

using namespace ReaderApp::SteamBridge;

namespace {

const char* const ButtonNames[] = {"A", "B", "X", "Y", "BACK", "GUIDE", "START", "LEFT_STICK", "RIGHT_STICK",
                                   "LEFT_SHOULDER", "RIGHT_SHOULDER", "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT",
                                   "DPAD_RIGHT", "GRIP1", "GRIP2", "GRIP3", "GRIP4", "DOTS"};
const char* const AxisNames[] = {"LEFT_X", "LEFT_Y", "RIGHT_X", "RIGHT_Y", "LEFT_TRIGGER", "RIGHT_TRIGGER"};

struct Heard final : Sink {
    std::vector<std::string> said;
    int x{}, y{}, turned{};
    void Way(const std::string& what, bool down) {
        said.push_back(what + (down ? " down" : " up"));
    }
    void PadButton(Button button, bool down) override {
        Way(ButtonNames[button], down);
    }
    void ReaderButton(int button, bool down) override {
        Way(ButtonNames[ButtonCount + button - 1], down);
    }
    void PadAxis(Axis axis, int value) override {
        said.push_back(std::string(AxisNames[axis]) + " " + std::to_string(value));
    }
    void PadTouch(bool touching) override {
        said.push_back(touching ? "touch" : "touch ends");
    }
    void MouseMove(int dx, int dy) override {
        x += dx;
        y += dy;
    }
    void MouseClick(MouseButton button, bool down) override {
        Way(button == MouseButton::Left ? "click left" : "click right", down);
    }
    void MouseWheel(int amount) override {
        turned += amount;
    }
};

std::vector<std::uint8_t> ReportOf(const nlohmann::json& step) {
    std::vector<std::uint8_t> data(46, 0);
    data[0] = StateReport;
    const auto buttons = step.value("buttons", std::uint32_t{});
    for (int i = 0; i < 4; ++i) {
        data[2 + i] = static_cast<std::uint8_t>(buttons >> (8 * i));
    }
    const std::pair<const char*, std::size_t> places[] = {{"lt", 6},  {"rt", 8},     {"lx", 10},
                                                          {"ly", 12}, {"rx", 14},    {"ry", 16},
                                                          {"leftY", 20}, {"padX", 24}, {"padY", 26}};
    for (const auto& [key, at] : places) {
        const int value = step.value(key, 0);
        data[at] = static_cast<std::uint8_t>(value & 0xFF);
        data[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    }
    return data;
}

} // namespace

TEST_CASE("Steam Controller: every shared case", "[steam]") {
    for (const auto& given : CasesOf(SharedCases("steam_pad"), "cases")) {
        Tuning tuning;
        const auto feel = given.value("tuning", nlohmann::json::object());
        tuning.swipe_pixels = feel.value("swipe", tuning.swipe_pixels);
        tuning.acceleration = feel.value("acceleration", tuning.acceleration);
        tuning.smoothing = feel.value("smoothing", tuning.smoothing);
        tuning.trackball = feel.value("trackball", tuning.trackball);
        tuning.friction = feel.value("friction", tuning.friction);
        tuning.haptics = feel.value("haptics", tuning.haptics);
        tuning.tick_micros = feel.value("tick", tuning.tick_micros);
        tuning.click_micros = feel.value("click", tuning.click_micros);
        Pad pad{tuning};
        int number = 0;
        for (const auto& step : given.at("steps")) {
            Heard heard;
            for (int i = 0; i < step.value("repeat", 1); ++i) {
                if (step.value("gone", false)) {
                    pad.Release(heard);
                } else {
                    const auto report = ReportOf(step);
                    REQUIRE(pad.Report(report.data(), report.size(), heard));
                }
                Pulse pulse{};
                while (pad.TakePulse(pulse)) {
                    heard.said.push_back((pulse.side == 0 ? "tick right " : "tick left ") + std::to_string(pulse.micros));
                }
            }
            if (heard.x != 0 || heard.y != 0) {
                heard.said.push_back("move " + std::to_string(heard.x) + " " + std::to_string(heard.y));
            }
            if (heard.turned != 0) {
                heard.said.push_back("wheel " + std::to_string(heard.turned));
            }
            INFO(given.at("what").get<std::string>() << ", step " << number++);
            CHECK(heard.said == step.at("says").get<std::vector<std::string>>());
        }
    }
}
