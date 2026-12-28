// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include "controllers/pad_model.h"

using namespace Controllers;

namespace {

std::string FileOf(const std::string& name) {
    std::ifstream in(std::string(READER_CONTROLLERS_DIR) + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

TEST_CASE("Controller models: each pad has each of its buttons and draws", "[controllers]") {
    const std::string file = FileOf("pads.bin");
    const auto pads = nlohmann::json::parse(FileOf("controllers.json")).at("pads");
    REQUIRE(pads.size() >= 8);
    for (const auto& [id, pad] : pads.items()) {
        if (pad.contains("same_as")) {
            REQUIRE(pads.contains(pad.at("same_as").get<std::string>()));
            continue;
        }
        INFO(id);
        const PadModel model = ReadPadModel(file.data(), file.size(), id);
        REQUIRE(model.PartOf("body") >= 0);
        for (const auto& key : pad.at("keys")) {
            INFO(key.at("id").get<std::string>());
            REQUIRE(model.PartOf(key.at("id").get<std::string>()) >= 0);
        }
        // Held for a button in front and for one on top: the chosen part's colour is seen, and nothing is cut off.
        for (const std::string chosen : {"south", model.PartOf("l2") >= 0 ? "l2" : "l1"}) {
            INFO(chosen);
            constexpr int W = 300, H = 195;
            std::vector<PadPartLook> looks(model.parts.size(), PadTones(0x002b36, 0x073642, 0x93a1a1));
            auto& own = looks[static_cast<std::size_t>(model.PartOf(chosen))];
            own.light = own.dark = 0xFF0000;
            PadPose pose;
            for (int step = 0; step < 40; ++step) {
                pose.Follow(model, chosen, 0.25);
                std::vector<std::uint32_t> out(static_cast<std::size_t>(W * H), 1);
                DrawPad(model, pose, looks, W, H, out.data());
                if (step > 10) {
                    REQUIRE(std::count(out.begin(), out.end(), 0xFFFF0000u) > 20);
                }
                bool cut = false;
                for (int x = 0; x < W; ++x) {
                    cut = cut || out[static_cast<std::size_t>(x)] != 0 || out[static_cast<std::size_t>((H - 1) * W + x)] != 0;
                }
                for (int y = 0; y < H; ++y) {
                    cut = cut || out[static_cast<std::size_t>(y * W)] != 0 || out[static_cast<std::size_t>(y * W + W - 1)] != 0;
                }
                REQUIRE_FALSE(cut);
            }
        }
    }
}

TEST_CASE("Controller models: a file cut short gives no model", "[controllers]") {
    const std::string file = FileOf("pads.bin");
    REQUIRE(ReadPadModel(file.data(), file.size(), "no such pad").parts.empty());
    REQUIRE(ReadPadModel(nullptr, 0, "3ds").parts.empty());
    for (std::size_t size = 0; size < file.size(); size += size < 600 ? 7 : 40009) {
        const std::string part = file.substr(0, size); // a buffer of its own, so that a read past it is caught
        const PadModel model = ReadPadModel(part.data(), part.size(), "3ds");
        REQUIRE((model.parts.empty() || model.points.size() == model.normals.size()));
    }
}
