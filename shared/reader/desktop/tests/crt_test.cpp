// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "reader/core/crt.h"
#include "reader/core/crt_frame.h"

namespace Crt = Reader::Crt;
using Catch::Approx;

namespace {
// The values are the program's own: every test begins from the beginning.
void Fresh() {
    Crt::Deserialize(Crt::Serialize(Crt::Initial()));
    Crt::SetNativeLines(480);
    Crt::SetOldCore(false);
}

Crt::Picture Shown(float source_w, float source_h, float output_w, float output_h) {
    Crt::Picture picture;
    picture.source_width = source_w;
    picture.source_height = source_h;
    picture.output_width = output_w;
    picture.output_height = output_h;
    return picture;
}

float LinesOf(const Crt::Picture& picture) {
    float u[Crt::UniformFloats];
    Crt::Pack(picture, u);
    return std::floor(u[10]);
}
} // namespace

TEST_CASE("CRT: the table has one row a key, each within its own range", "[crt]") {
    REQUIRE(Crt::Params().size() == Crt::kCount);
    std::set<std::string> keys;
    for (const Crt::Param& param : Crt::Params()) {
        REQUIRE(keys.insert(param.key).second);
        REQUIRE(param.low < param.high);
        REQUIRE(param.step > 0);
        REQUIRE(param.initial >= param.low);
        REQUIRE(param.initial <= param.high);
        if (param.kind == Crt::Kind::Choice) {
            REQUIRE(param.choices != nullptr);
            // One name for every value from the lowest to the highest.
            const std::string choices = std::string("|") + param.choices;
            for (int value = 0; value <= static_cast<int>(param.high); ++value) {
                REQUIRE(choices.find("|" + std::to_string(value) + "=") != std::string::npos);
            }
        }
    }
    REQUIRE(std::strcmp(Crt::Params()[Crt::kScreen].key, "screen") == 0);
    REQUIRE(std::strcmp(Crt::Params()[Crt::kHdrPeak].key, "hdr_peak") == 0);
    REQUIRE(Crt::Params()[Crt::kScreen].high == Crt::ScreenCount - 1);
}

TEST_CASE("CRT: off until a screen is chosen, and a value stays within its range", "[crt]") {
    Fresh();
    REQUIRE_FALSE(Crt::Enabled());
    Crt::Set("screen", Crt::ScreenTelevision);
    REQUIRE(Crt::Enabled());
    Crt::Set("curvature", 7);
    REQUIRE(Crt::Get("curvature") == Approx(1.0f));
    Crt::Set("warmth", -3);
    REQUIRE(Crt::Get("warmth") == Approx(-1.0f));
    const unsigned before = Crt::Revision();
    Crt::Set("no such thing", 1);
    Crt::Set("curvature", 1); // as it is
    REQUIRE(Crt::Revision() == before);
    Crt::Set("curvature", 0.5f);
    REQUIRE(Crt::Revision() != before);
}

TEST_CASE("CRT: the kept text gives the values back", "[crt]") {
    Fresh();
    Crt::Set("screen", Crt::ScreenArcade);
    Crt::Set("warmth", -0.35f);
    Crt::Set("signal", 1);
    const std::string kept = Crt::Serialize();
    REQUIRE(kept.find("warmth=-0.350") != std::string::npos);
    Fresh();
    Crt::Deserialize(kept);
    REQUIRE(Crt::Enabled());
    REQUIRE(Crt::Get("warmth") == Approx(-0.35f));
    REQUIRE(Crt::Serialize() == kept);
    REQUIRE(Crt::Serialize(Crt::Read(kept)) == kept);
}

TEST_CASE("CRT: text from elsewhere does no harm", "[crt]") {
    Fresh();
    Crt::Deserialize("strength=0.3;;nonsense;light=abc;=3;unknown=1;curvature=0.2;sharpness=1e9;warmth=,5");
    REQUIRE(Crt::Get("strength") == Approx(0.3f));
    REQUIRE(Crt::Get("curvature") == Approx(0.2f));
    REQUIRE(Crt::Get("light") == Approx(0.5f));     // not a number: as it was
    REQUIRE(Crt::Get("sharpness") == Approx(0.6f)); // not written as the kept text writes one
    REQUIRE(Crt::Get("warmth") == Approx(0.2f));
    Crt::Deserialize("");
    REQUIRE(Crt::Get("strength") == Approx(0.3f));
    Crt::Deserialize("screen=99");
    REQUIRE(Crt::Get("screen") == Crt::ScreenLcd);
}

TEST_CASE("CRT: the older settings become the nearest screen", "[crt]") {
    const auto from = [](const char* old) { return Crt::Read(Crt::FromOld(old)); };
    // A fresh switch-on of the older settings was their first preset, "Old tube, strong".
    Crt::Values now = from("enabled=1");
    CHECK(now[Crt::kScreen] == Crt::ScreenTelevision);
    CHECK(now[Crt::kStrength] == Approx(0.8f));
    CHECK(now[Crt::kCurvature] == Approx(0.5f));
    CHECK(now[Crt::kFrame] == 1);
    CHECK(now[Crt::kWarmth] == Approx(0.5f));
    // "Warm anime, soft": a softer television.
    const Crt::Values soft = from("enabled=1;lines=0;scanlines=0.55;beam=0.60;sharpness=0.70;mask=2;mask_strength=0.35;warp=0.35;"
                                  "corners=0.25;vignette=0.30;glass=0;glow=0.35;halation=0.30;bloom=0.50;brightness=1.05;warmth=0.35;"
                                  "colour=1.05;contrast=1.00;convergence=0.15;grain=0.10;flicker=0;frame=0");
    CHECK(soft[Crt::kScreen] == Crt::ScreenTelevision);
    CHECK(soft[Crt::kStrength] < now[Crt::kStrength]);
    CHECK(soft[Crt::kCurvature] < now[Crt::kCurvature]);
    CHECK(soft[Crt::kFrame] == 0);
    CHECK(soft[Crt::kSignal] == 0);
    // The others keep their kind.
    const char* trinitron = "lines=0;scanlines=0.65;beam=0.60;sharpness=0.85;mask=1;mask_strength=0.45;warp=0.15;corners=0.10;"
                            "vignette=0.20;glass=0;glow=0.25;halation=0.20;bloom=0.50;brightness=1.05;warmth=0.10;colour=1.05;"
                            "contrast=1.00;convergence=0.05;grain=0.05;flicker=0";
    CHECK(from((std::string("enabled=1;") + trinitron).c_str())[Crt::kScreen] == Crt::ScreenTrinitron);
    CHECK(from("enabled=1;lines=0;scanlines=0.80;beam=0.50;sharpness=0.60;mask=2;mask_strength=0.55;warp=0.45;corners=0.30;vignette=0.30;"
               "glass=0;glow=0.40;halation=0.35;brightness=1.10;warmth=0.20;colour=1.20;convergence=0.15;grain=0.10;flicker=0")[Crt::kScreen] ==
          Crt::ScreenArcade);
    CHECK(from("enabled=1;lines=0;scanlines=0.85;beam=0.45;sharpness=1.00;mask=1;mask_strength=0.30;warp=0;corners=0;vignette=0;glass=0;"
               "glow=0.15;halation=0.10;bloom=0.40;warmth=0;colour=1.00;convergence=0;grain=0;flicker=0")[Crt::kScreen] == Crt::ScreenStudio);
    const Crt::Values lines = from("enabled=1;lines=0;scanlines=0.60;sharpness=0.90;mask=0;mask_strength=0;warp=0;corners=0;vignette=0;"
                                   "glass=0;glow=0.10;halation=0;warmth=0;colour=1.00;convergence=0;grain=0;flicker=0;frame=2");
    CHECK(lines[Crt::kScreen] == Crt::ScreenLines);
    CHECK(lines[Crt::kStrength] == Approx(0.6f));
    CHECK(lines[Crt::kFrame] == 0); // scan lines stand in no case
    // "Old television" had snow and a drifting bar: an aerial's.
    CHECK(from("enabled=1;lines=0;scanlines=0.45;beam=0.75;sharpness=0.35;mask=3;mask_strength=0.40;warp=0.60;corners=0.45;vignette=0.45;"
               "glass=0.40;glow=0.50;halation=0.50;warmth=0.45;colour=1.05;convergence=0.40;grain=0.30;flicker=0.30")[Crt::kSignal] == 2);
    // Off stays off, with the rest there for when it is switched on.
    now = from("enabled=0;scanlines=0.40;mask_strength=0.20;warp=0.10");
    CHECK(now[Crt::kScreen] == 0);
    CHECK(now[Crt::kStrength] == Approx(0.3f));
    // Deserialize takes the older text too: what a program from before sends a core of today.
    Fresh();
    Crt::Deserialize(std::string("enabled=1;") + trinitron);
    CHECK(Crt::Get("screen") == Crt::ScreenTrinitron);
}

TEST_CASE("CRT: what a core is sent serves the cores of before as well", "[crt]") {
    Fresh();
    Crt::Set("screen", Crt::ScreenMono);
    Crt::Set("light", 0.35f);
    const std::string kept = Crt::Serialize();
    const std::string sent = Crt::ForCore();
    for (const char* old : {";enabled=1.000", ";colour=0.000", ";lines=0.000", ";glow=", ";warp="}) {
        CHECK(sent.find(old) != std::string::npos);
    }
    // Every key once: the two kinds of core read the same text.
    std::set<std::string> keys;
    for (std::size_t at = 0; at < sent.size();) {
        const std::size_t end = std::min(sent.find(';', at), sent.size());
        CHECK(keys.insert(sent.substr(at, sent.find('=', at) - at)).second);
        at = end + 1;
    }
    Fresh();
    Crt::Deserialize(sent);
    CHECK(Crt::Serialize() == kept); // the older ones are left aside
    Crt::Set("screen", 0);
    CHECK(Crt::ForCore().find(";enabled=0.000") != std::string::npos);
}

TEST_CASE("CRT: what the shader is handed", "[crt]") {
    Fresh();
    Crt::Set("screen", Crt::ScreenStudio);
    float u[Crt::UniformFloats];
    Crt::Pack(Shown(640, 480, 1920, 1440), u);
    REQUIRE(u[2] == Approx(1.0f)); // the picture is the whole source, upright
    REQUIRE(u[5] == Approx(1.0f));
    REQUIRE(u[6] == Approx(640.0f));
    REQUIRE(u[9] == Approx(1440.0f));
    // A monitor draws all 480 lines at three pixels each; the source has a row a line.
    REQUIRE(std::floor(u[10]) == Approx(480.0f));
    REQUIRE(u[10] - std::floor(u[10]) == Approx(0.0f).margin(0.001));
    REQUIRE(u[11] == Approx(640.0f));
    REQUIRE(u[13] == Approx(1.0f)); // stripes
    for (const float value : u) {
        REQUIRE(std::isfinite(value));
    }

    SECTION("a display too coarse for the console's lines gets half of them") {
        Crt::Pack(Shown(640, 480, 1440, 1080), u);
        REQUIRE(std::floor(u[10]) == Approx(240.0f));
        // Two source rows a line now: the source keeps its own detail under the lines.
        REQUIRE(u[10] - std::floor(u[10]) == Approx(0.99f).margin(0.001));
    }
    SECTION("a television draws about 240 lines whatever the console makes") {
        Crt::Set("screen", Crt::ScreenTelevision);
        REQUIRE(LinesOf(Shown(640, 480, 1920, 1440)) == Approx(240.0f));
        Crt::SetNativeLines(720);
        REQUIRE(LinesOf(Shown(1280, 720, 2560, 1440)) == Approx(240.0f));
        Crt::SetNativeLines(272);
        REQUIRE(LinesOf(Shown(480, 272, 1920, 1088)) == Approx(272.0f));
        Crt::SetNativeLines(480);
        REQUIRE(LinesOf(Shown(320, 224, 1440, 1080)) == Approx(224.0f)); // its own rows
    }
    SECTION("a handheld's display has the console's own pixels") {
        Crt::Set("screen", Crt::ScreenLcd);
        Crt::SetNativeLines(272);
        REQUIRE(LinesOf(Shown(1920, 1088, 1920, 1080)) == Approx(272.0f)); // however finely it is drawn
        Crt::SetNativeLines(720);
        REQUIRE(LinesOf(Shown(1280, 720, 1920, 1080)) == Approx(360.0f));
    }
    SECTION("lines the display cannot show fade out") {
        Crt::Set("screen", Crt::ScreenTelevision);
        Crt::Pack(Shown(640, 480, 640, 480), u);
        REQUIRE(u[29] == Approx(0.0f)); // two pixels a line
        Crt::Pack(Shown(640, 480, 1440, 1080), u);
        REQUIRE(u[29] == Approx(1.0f));
    }
    SECTION("a finer source is measured in the console's pixels, not its own") {
        Crt::Pack(Shown(2560, 1920, 1920, 1440), u);
        REQUIRE(u[11] == Approx(640.0f));
    }
    SECTION("the phosphor is whole pixels, as many groups as the screen had") {
        Crt::Set("screen", Crt::ScreenTelevision);
        Crt::Pack(Shown(640, 480, 1440, 1080), u);
        REQUIRE(u[17] == Approx(3.0f));
        Crt::Pack(Shown(640, 480, 2880, 2160), u);
        REQUIRE(u[17] == Approx(7.0f));
    }
    SECTION("the program's pages get finer lines and less of everything") {
        Crt::Set("screen", Crt::ScreenTelevision);
        Crt::Set("signal", 2);
        float menu[Crt::UniformFloats];
        Crt::Pack(Crt::Now(), Shown(1920, 1080, 1920, 1080), {0, true}, menu);
        Crt::Pack(Shown(1920, 1080, 1920, 1080), u);
        REQUIRE(std::floor(menu[10]) == Approx(360.0f));
        REQUIRE(menu[14] < u[14]);
        REQUIRE(menu[19] < u[19]);
        REQUIRE(menu[26] == 0); // no snow over text
    }
    SECTION("a frame gets its room, where the screen stands in one") {
        Crt::Set("frame", 2);
        Crt::Pack(Shown(640, 480, 1440, 1080), u);
        REQUIRE(u[30] == Approx(Crt::FramedSize));
        REQUIRE(u[27] >= 4);
        Crt::Set("screen", Crt::ScreenLines);
        Crt::Pack(Shown(640, 480, 1440, 1080), u);
        REQUIRE(u[30] == Approx(1.0f));
    }
}

TEST_CASE("CRT: the glass bends a place and brings it back", "[crt]") {
    Fresh();
    float x = 0.9f;
    float y = 0.85f;
    Crt::ToScreen(x, y); // off: nothing bends
    REQUIRE(x == Approx(0.9f));
    REQUIRE(y == Approx(0.85f));

    Crt::Set("screen", Crt::ScreenTelevision);
    for (const bool framed : {false, true}) {
        for (const bool old : {false, true}) {
            Crt::Set("curvature", 1);
            Crt::Set("frame", framed ? 1.f : 0.f);
            Crt::SetOldCore(old);
            x = 0.9f;
            y = 0.85f;
            Crt::ToScreen(x, y);
            // What is near a corner is seen nearer the middle.
            REQUIRE(x < 0.9f);
            REQUIRE(y < 0.85f);
            Crt::FromScreen(x, y);
            REQUIRE(x == Approx(0.9f).margin(0.0005));
            REQUIRE(y == Approx(0.85f).margin(0.0005));
            float middle_x = 0.5f;
            float middle_y = 0.5f;
            Crt::ToScreen(middle_x, middle_y);
            REQUIRE(middle_x == Approx(0.5f));
            REQUIRE(middle_y == Approx(0.5f));
            // A flat screen leaves everything in its place, unless a frame takes room.
            Crt::Set("curvature", 0);
            x = 0.9f;
            Crt::ToScreen(x, y);
            REQUIRE(x == Approx(framed && !old ? 0.5f + 0.4f * Crt::FramedSize : 0.9f));
        }
    }
    // A Trinitron is flat from left to right at any height.
    float curve[2];
    Crt::Set("screen", Crt::ScreenTrinitron);
    Crt::Set("curvature", 1);
    Crt::Curve(Crt::Now(), false, curve);
    REQUIRE(curve[0] == 0);
    REQUIRE(curve[1] > 0);
    Fresh();
}

TEST_CASE("CRT: the shader's text is there for both languages", "[crt]") {
    const std::string body = Crt::ShaderBody();
    REQUIRE(body.find("vec3 ReaderCrt(vec2 p)") != std::string::npos);
    REQUIRE(body.find("CRT_U(7)") != std::string::npos);
    REQUIRE(body.find("CRT_U(8)") == std::string::npos); // eight vectors, no more
    REQUIRE(std::string(Crt::HlslDefines()).find("float3") != std::string::npos);
}

TEST_CASE("CRT: the glass's copies are made in order, at sizes of the picture's shape", "[crt]") {
    const std::string body = Crt::ShaderBody();
    REQUIRE(body.find("CRT_GLOW_TEX4(gq)") != std::string::npos);
    REQUIRE(body.find("CRT_GLOW_TEX5") == std::string::npos); // GlowCopies of them
    // No macro with arguments is tested in #ifdef (AMD's OpenGL on Windows cannot).
    REQUIRE(body.find("#ifdef CRT_GLOW_TEX") == std::string::npos);
    REQUIRE(std::string(Crt::GlowBody()).find("vec3 ReaderCrtGlow(vec2 f)") != std::string::npos);

    for (const auto& [w, h] : {std::pair{1440.f, 1080.f}, std::pair{1920.f, 1080.f}, std::pair{300.f, 900.f}}) {
        const auto plan = Crt::GlowPlan(w, h);
        bool made[Crt::GlowTextures] = {};
        int size[Crt::GlowTextures][2] = {};
        for (const auto& step : plan) {
            REQUIRE(step.target >= 0);
            REQUIRE(step.target < Crt::GlowTextures);
            REQUIRE(step.input != step.target);
            if (step.input >= 0) {
                REQUIRE(made[step.input]); // read only once drawn
            }
            if (size[step.target][0] != 0) { // one size a texture
                REQUIRE(size[step.target][0] == step.width);
                REQUIRE(size[step.target][1] == step.height);
            }
            size[step.target][0] = step.width;
            size[step.target][1] = step.height;
            made[step.target] = true;
            REQUIRE(step.vector[2] == Approx(1.f / step.width));
            REQUIRE(step.vector[3] == Approx(1.f / step.height));
            // Round on the screen: the copy has the picture's shape.
            REQUIRE(static_cast<float>(step.width) / step.height == Approx(std::max(w / h, 8.f / step.height)).epsilon(0.05));
        }
        for (int n = 0; n < Crt::GlowCopies; ++n) {
            REQUIRE(made[n]);
        }
        // The same reach across the picture however large the game's pixels are: by rows.
        REQUIRE(size[0][1] == 240);
        REQUIRE(size[4][1] == 60);
    }
}

TEST_CASE("CRT: HDR is the display's, and stays within the display", "[crt]") {
    Fresh();
    Crt::Set("screen", Crt::ScreenArcade);
    Crt::Set("hdr", 1);
    Crt::Set("hdr_white", 300);
    REQUIRE(Crt::HdrWanted());
    Crt::Reset();
    REQUIRE(Crt::HdrWanted());

    float hdr[Crt::HdrFloats];
    Crt::PackHdr(Crt::Signal::Linear, 0.f, hdr); // the display says nothing
    REQUIRE(hdr[0] == 1.f);
    REQUIRE(hdr[1] == Approx(300.f));
    REQUIRE(hdr[2] == Approx(1000.f));
    Crt::PackHdr(Crt::Signal::Linear, 1600.f, hdr); // a brighter one is used to its peak
    REQUIRE(hdr[2] == Approx(1600.f));
    Crt::PackHdr(Crt::Signal::Pq, 400.f, hdr); // a dimmer one: its own peak, white below it
    REQUIRE(hdr[0] == 2.f);
    REQUIRE(hdr[2] == Approx(400.f));
    REQUIRE(hdr[1] < hdr[2]);

    Crt::Set("hdr", 0);
    REQUIRE_FALSE(Crt::HdrWanted());
    Crt::Set("hdr", 1);
    Crt::Set("screen", 0);
    REQUIRE_FALSE(Crt::HdrWanted()); // only with the filter on
    Fresh();
}

TEST_CASE("CRT: the frame leaves the glass clear and lets the picture's light onto the recess", "[crt]") {
    Fresh();
    Crt::Set("screen", Crt::ScreenTelevision);
    CHECK_FALSE(Crt::Frame::Wanted());
    Crt::Set("frame", 1.f); // charcoal
    REQUIRE(Crt::Frame::Wanted());
    // A 4:3 picture in the middle of a 16:9 screen, as a PS2 game on a handheld.
    const int W = 640, H = 360;
    const float left = 80, top = 0, pw = 480, ph = 360;
    const auto at = [&](const std::vector<std::uint32_t>& p, int x, int y) { return p[static_cast<std::size_t>(y * W + x)]; };
    Crt::SetOldCore(true);
    const auto straight = Crt::Frame::Draw(W, H, left, top, pw, ph, false);
    const auto before = Crt::Frame::Draw(W, H, left, top, pw, ph, true);
    Crt::SetOldCore(false);
    for (const float colour : {1.f, 2.f, 3.f}) {
        Crt::Set("frame", colour);
        const auto pre = Crt::Frame::Draw(W, H, left, top, pw, ph, true);
        REQUIRE(pre.size() == static_cast<std::size_t>(W * H));
        CHECK((at(pre, W / 2, H / 2) >> 24) == 0); // nothing over the middle of the glass
        CHECK((at(pre, 5, H / 2) >> 24) == 255);   // the case, solid
        CHECK((at(pre, W - 5, H / 2) >> 24) == 255);
        // The picture's own edge, just under the opening's, does not show through.
        CHECK((at(pre, W / 2 + 210, H / 2) >> 24) == 255);
        // The screen leaves room: the recess stands above it and below it too.
        CHECK((at(pre, W / 2, 2) >> 24) > 150);
        CHECK((at(pre, W / 2, H - 3) >> 24) > 150);
        // A premultiplied colour is never above its alpha.
        for (const std::uint32_t c : pre) {
            const std::uint32_t a = c >> 24;
            REQUIRE(((c >> 16) & 0xff) <= a);
            REQUIRE(((c >> 8) & 0xff) <= a);
            REQUIRE((c & 0xff) <= a);
        }
        // Just beyond that edge the recess is partly clear, for the picture's light on it, and the
        // lighter the plastic the more of it.
        const auto recess = at(pre, W / 2 + 217, H / 2) >> 24;
        CHECK(recess < 240);
        CHECK(recess > 60);
    }
    // With a core of before: the opening is the whole picture, straight and premultiplied the same
    // where the case is solid.
    CHECK((at(before, W / 2, 2) >> 24) < 255);
    CHECK(at(straight, 5, H / 2) == at(before, 5, H / 2));
    Crt::Set("screen", Crt::ScreenLcd); // a handheld's display has no such case
    CHECK_FALSE(Crt::Frame::Wanted());
    CHECK(Crt::Frame::Draw(W, H, left, top, pw, ph, false).empty());
    Fresh();
}
