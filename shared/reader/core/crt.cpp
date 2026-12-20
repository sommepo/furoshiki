// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "reader/core/crt.h"
#include "reader/core/crt_old.h"

namespace Reader::Crt {

namespace {

// ---- What can be set (in the settings pages' order, and in that of Index) ----
//
// A key is never renamed, nor used again for something else: saved settings are stored under
// them. The filter is off until a screen is chosen.
const std::vector<Param> kParams = {
    {"screen", "Screen", Kind::Choice, 0, 8, 1, 0,
     "0=Off|1=Scan lines|2=Television|3=Trinitron|4=Arcade|5=Studio monitor|6=PC monitor|7=Monochrome|8=Handheld LCD"},
    {"strength", "Strength", Kind::Slider, 0, 1, 0.05f, 0.60f, nullptr},
    {"frame", "Frame", Kind::Choice, 0, 3, 1, 0, "0=None|1=Charcoal|2=Black|3=Beige", false, true},
    {"curvature", "Curvature", Kind::Slider, 0, 1, 0.05f, 0.50f, nullptr, true},
    {"sharpness", "Sharpness", Kind::Slider, 0, 1, 0.05f, 0.60f, nullptr, true},
    {"light", "Glow", Kind::Slider, 0, 1, 0.05f, 0.50f, nullptr, true},
    {"warmth", "Warmth", Kind::Slider, -1, 1, 0.05f, 0.20f, nullptr, true},
    {"signal", "Signal", Kind::Choice, 0, 2, 1, 0, "0=RGB|1=Composite|2=Aerial", true},
    {"hdr", "HDR", Kind::Toggle, 0, 1, 1, 0, nullptr, false, false, true},
    {"hdr_white", "", Kind::Slider, 80, 480, 1, 200, nullptr, false, false, true, true},
    {"hdr_peak", "", Kind::Slider, 400, 10000, 1, 1000, nullptr, false, false, true, true},
};

// ---- What each screen is made of ----

struct Make {
    int pattern;       ///< The phosphor: 0 none, 1 stripes, 2 slots, 3 dots, 4 an LCD's cells
    float triads;      ///< Groups of three colours along a 4:3 screen's width
    float beam;        ///< How narrow a dark line is
    bool television;   ///< Draws about 240 lines whatever the console makes; a monitor draws them all
    float bend_x, bend_y;
    float corner;
    float colour;
    float vignette;
    float far;         ///< Light that spreads far through the glass
    float near;        ///< Light around everything bright
    bool one_colour;
    bool wires;        ///< The two wires that steady a Trinitron's grille
};

constexpr Make kMakes[ScreenCount] = {
    {},
    {0, 0, 0.20f, true, 0, 0, 0, 1.00f, 0, 0, 0.25f, false, false},
    {2, 430, 0.20f, true, 0.062f, 0.082f, 0.55f, 1.12f, 0.42f, 0.80f, 1.00f, false, false},
    {1, 600, 0.20f, true, 0, 0.075f, 0.18f, 1.10f, 0.22f, 0.50f, 0.80f, false, true},
    {2, 340, 0.18f, true, 0.050f, 0.066f, 0.35f, 1.22f, 0.32f, 0.80f, 1.10f, false, false},
    {1, 800, 0.20f, false, 0.012f, 0.016f, 0.12f, 1.03f, 0.08f, 0.25f, 0.50f, false, false},
    {3, 900, 0.28f, false, 0.028f, 0.036f, 0.20f, 1.04f, 0.14f, 0.30f, 0.55f, false, false},
    {0, 0, 0.22f, false, 0.055f, 0.072f, 0.45f, 1.00f, 0.40f, 1.10f, 1.40f, true, false},
    {4, 0, 0.20f, false, 0, 0, 0, 0.94f, 0, 0, 0, false, false},
};
/// The bend at full Curvature, counted from a common tube's.
constexpr float kMostBend = 1.6f;
/// The share of the bend and of the strength the program's own pages take.
constexpr float kMenuBend = 0.4f, kMenuStrength = 0.55f;

std::array<std::atomic<float>, kCount> g_values;
std::atomic<unsigned> g_revision{1};
std::atomic<int> g_native_lines{480};
std::atomic<bool> g_old_core{false};
std::atomic<bool> g_ready{false};

void EnsureReady() {
    if (g_ready.load(std::memory_order_acquire)) {
        return;
    }
    static std::atomic_flag once = ATOMIC_FLAG_INIT;
    if (!once.test_and_set()) {
        for (int i = 0; i < kCount; i++) {
            g_values[i].store(kParams[i].initial, std::memory_order_relaxed);
        }
        g_ready.store(true, std::memory_order_release);
    } else {
        while (!g_ready.load(std::memory_order_acquire)) {
        }
    }
}

int IndexOf(const char* key) {
    for (int i = 0; i < kCount; i++) {
        if (std::strcmp(kParams[i].key, key) == 0) {
            return i;
        }
    }
    return -1;
}

float Fit(const Param& param, float value) {
    if (!(value == value)) {
        return param.initial;
    }
    value = std::clamp(value, param.low, param.high);
    return param.kind == Kind::Slider ? value : std::round(value);
}

Screen ScreenOf(const Values& values) {
    const int screen = static_cast<int>(std::lround(values[kScreen]));
    return screen > ScreenOff && screen < ScreenCount ? static_cast<Screen>(screen) : ScreenOff;
}

// Calls `each(key, value)` for every "key=value" of the text.
template <typename F>
void EachPair(const std::string& text, F&& each) {
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find(';', at);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::size_t equals = text.find('=', at);
        if (equals != std::string::npos && equals < end) {
            const std::string key = text.substr(at, equals - at);
            const std::string value = text.substr(equals + 1, end - equals - 1);
            char* stop = nullptr;
            // Parse decimal numbers using '.' regardless of system locale.
            double number = 0;
            {
                double sign = 1, whole = 0, part = 0, scale = 1;
                const char* p = value.c_str();
                if (*p == '-') {
                    sign = -1;
                    p++;
                }
                bool any = false;
                for (; *p >= '0' && *p <= '9'; p++, any = true) {
                    whole = whole * 10 + (*p - '0');
                }
                if (*p == '.') {
                    for (p++; *p >= '0' && *p <= '9'; p++, any = true) {
                        scale /= 10;
                        part += (*p - '0') * scale;
                    }
                }
                stop = any && *p == 0 ? const_cast<char*>(p) : nullptr;
                number = sign * (whole + part);
            }
            if (stop != nullptr) {
                each(key.c_str(), static_cast<float>(number));
            }
        }
        at = end + 1;
    }
}

/// Whether the text names that key.
bool Names(const std::string& text, const char* key) {
    bool found = false;
    EachPair(text, [&](const char* name, float) { found = found || std::strcmp(name, key) == 0; });
    return found;
}

void Append(std::string& text, const char* key, float value) {
    // Three decimal places with '.' regardless of system locale.
    const long thousandths = std::lround(value * 1000.f);
    const long size = std::labs(thousandths);
    char pair[64];
    std::snprintf(pair, sizeof(pair), "%s%s=%s%ld.%03ld", text.empty() ? "" : ";", key, thousandths < 0 ? "-" : "",
                  size / 1000, size % 1000);
    text += pair;
}

float Smooth(float low, float high, float x) {
    const float t = std::clamp((x - low) / (high - low), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

/// A place of the screen to the place of the picture it shows, as crt_shader.glsl does it:
/// `curve` along each side, the screen `size` of the picture's place.
void Bend(const float curve[2], float size, float& x, float& y) {
    const float cx = (x * 2.f - 1.f) / size;
    const float cy = (y * 2.f - 1.f) / size;
    x = cx * (1.f + curve[0] * cy * cy) * 0.5f + 0.5f;
    y = cy * (1.f + curve[1] * cx * cx) * 0.5f + 0.5f;
}

/// The way back, for which Bend has no formula: it is nearly straight, so stepping towards the
/// place gets there in a few steps.
void Unbend(const float curve[2], float size, float& x, float& y) {
    float sx = (x - 0.5f) * size + 0.5f;
    float sy = (y - 0.5f) * size + 0.5f;
    for (int i = 0; i < 6; i++) {
        float bx = sx;
        float by = sy;
        Bend(curve, size, bx, by);
        sx += (x - bx) * size;
        sy += (y - by) * size;
    }
    x = sx;
    y = sy;
}

/// Whether the screen leaves room for a frame. No Android app draws one.
bool Framed(const Values& values) {
#ifdef __ANDROID__
    (void)values;
    return false;
#else
    return values[kFrame] > 0.5f && Applies(kFrame, ScreenOf(values));
#endif
}

/// The game's bend as the core that draws it makes it. False: the picture is flat and whole.
bool GameBend(float curve[2], float& size) {
    const Values values = Now();
    if (ScreenOf(values) == ScreenOff) {
        return false;
    }
    Curve(values, false, curve);
    size = 1.f;
    if (g_old_core.load(std::memory_order_relaxed)) {
        // The older bend had one shape: what ForCore sends as "warp".
        const float warp = std::min(curve[1] / Old::BendY, 1.f);
        curve[0] = Old::BendX * warp;
        curve[1] = Old::BendY * warp;
    } else if (Framed(values)) {
        size = FramedSize;
    }
    return curve[0] > 0.f || curve[1] > 0.f || size < 1.f;
}

const char kShaderBody[] =
#include "reader/core/crt_shader.inc"
    ;

const char kGlowBody[] =
#include "reader/core/crt_glow.inc"
    ;

} // namespace

const std::vector<Param>& Params() {
    return kParams;
}

bool Applies(int index, int screen) {
    if (index == kScreen) {
        return true;
    }
    if (screen <= ScreenOff || screen >= ScreenCount) {
        return false;
    }
    switch (index) {
    case kFrame:
    case kCurvature:
        return screen != ScreenLines && screen != ScreenLcd;
    case kLight:
    case kSignal:
        return screen != ScreenLcd;
    default:
        return true;
    }
}

Values Now() {
    EnsureReady();
    Values values;
    for (int i = 0; i < kCount; i++) {
        values[i] = g_values[i].load(std::memory_order_relaxed);
    }
    return values;
}

Values Initial() {
    Values values;
    for (int i = 0; i < kCount; i++) {
        values[i] = kParams[i].initial;
    }
    return values;
}

Values Read(const std::string& text) {
    if (!Names(text, "screen") && Names(text, "enabled")) {
        return Read(FromOld(text));
    }
    Values values = Initial();
    EachPair(text, [&values](const char* key, float value) {
        if (const int index = IndexOf(key); index >= 0) {
            values[index] = Fit(kParams[index], value);
        }
    });
    return values;
}

float Get(const char* key) {
    const int index = IndexOf(key);
    EnsureReady();
    return index < 0 ? 0.f : g_values[index].load(std::memory_order_relaxed);
}

void Set(const char* key, float value) {
    const int index = IndexOf(key);
    if (index < 0) {
        return;
    }
    EnsureReady();
    const float fitted = Fit(kParams[index], value);
    if (g_values[index].exchange(fitted, std::memory_order_relaxed) != fitted) {
        g_revision.fetch_add(1, std::memory_order_relaxed);
    }
}

void Reset() {
    for (int i = 0; i < kCount; i++) {
        if (i != kScreen && !kParams[i].frame && !kParams[i].display) {
            Set(kParams[i].key, kParams[i].initial);
        }
    }
}

std::string Serialize(const Values& values) {
    std::string text;
    for (int i = 0; i < kCount; i++) {
        Append(text, kParams[i].key, values[i]);
    }
    return text;
}

std::string Serialize() {
    return Serialize(Now());
}

void Deserialize(const std::string& text) {
    if (!Names(text, "screen") && Names(text, "enabled")) {
        Deserialize(FromOld(text));
        return;
    }
    EachPair(text, [](const char* key, float value) { Set(key, value); });
}

std::string FromOld(const std::string& old_text) {
    Old::Picture old;
    for (int i = 0; i < Old::Count; i++) {
        old[i] = Old::Rows[i].initial;
    }
    EachPair(old_text, [&old](const char* key, float value) {
        for (int i = 0; i < Old::Count; i++) {
            if (std::strcmp(Old::Rows[i].key, key) == 0 && value == value) {
                old[i] = value;
            }
        }
    });
    const Screen screen = Old::Nearest(old);
    const Make& make = kMakes[screen];
    Values values = Initial();
    const bool on = old[Old::Enabled] >= 0.5f;
    values[kScreen] = on ? static_cast<float>(screen) : 0.f;
    values[kStrength] = Old::Step(screen == ScreenLines ? old[Old::Scanlines]
                                                       : (old[Old::Scanlines] + old[Old::MaskStrength]) * 0.5f, 0, 1);
    values[kFrame] = on && Applies(kFrame, screen) ? Fit(kParams[kFrame], old[Old::Frame]) : 0.f;
    if (make.bend_y > 0.f) {
        values[kCurvature] = Old::Step(old[Old::Warp] * Old::BendY / (make.bend_y * kMostBend), 0, 1);
    }
    values[kSharpness] = Old::Step(old[Old::Sharpness], 0, 1);
    values[kLight] = Old::Step(make.far > 0.f ? (old[Old::Glow] / make.near + old[Old::Halation] / make.far) * 0.5f
                                              : old[Old::Glow] / make.near, 0, 1);
    values[kWarmth] = Old::Step(old[Old::Warmth], -1, 1);
    // Only a picture with both snow and a drifting bar was an aerial's.
    values[kSignal] = old[Old::Grain] >= 0.3f && old[Old::Flicker] >= 0.3f ? 2.f : 0.f;
    values[kHdr] = old[Old::Hdr] >= 0.5f ? 1.f : 0.f;
    return Serialize(values);
}

std::string ForCore() {
    const Values values = Now();
    const Screen screen = ScreenOf(values);
    const Make& make = kMakes[screen];
    std::string text = Serialize(values);
    float curve[2];
    Curve(values, false, curve);
    const float strong = values[kStrength], light = values[kLight];
    const bool lcd = screen == ScreenLcd;
    const bool aerial = screen != ScreenLcd && values[kSignal] > 1.5f;
    const float round = std::min(1.f, values[kCurvature] * 2.f);
    // "sharpness", "warmth", "frame" and "hdr" are in the text already, with the same meaning.
    Append(text, "enabled", screen == ScreenOff ? 0.f : 1.f);
    Append(text, "scanlines", std::min(1.f, lcd ? strong * 0.4f : strong * 1.15f));
    Append(text, "beam", 0.55f);
    Append(text, "lines", make.television ? 240.f : 0.f);
    Append(text, "mask", static_cast<float>(lcd ? 1 : make.pattern));
    Append(text, "mask_strength", make.pattern == 0 ? 0.f : strong * (lcd ? 0.4f : 0.85f));
    Append(text, "mask_size", 0.f);
    Append(text, "warp", std::min(curve[1] / Old::BendY, 1.f));
    Append(text, "corners", make.corner * round);
    Append(text, "vignette", make.vignette);
    Append(text, "glass", 0.f);
    Append(text, "glow", std::min(1.f, make.near * light));
    Append(text, "halation", std::min(1.f, make.far * light));
    Append(text, "bloom", 0.6f);
    Append(text, "brightness", 1.f + 0.1f * strong);
    Append(text, "colour", make.one_colour ? 0.f : screen == ScreenOff ? 1.f : make.colour);
    Append(text, "contrast", 1.f);
    Append(text, "convergence", aerial ? 0.4f : 0.f);
    Append(text, "grain", aerial ? 0.3f : 0.f);
    Append(text, "flicker", aerial ? 0.3f : 0.f);
    return text;
}

bool Enabled() {
    EnsureReady();
    return g_values[kScreen].load(std::memory_order_relaxed) >= 0.5f;
}

unsigned Revision() {
    return g_revision.load(std::memory_order_relaxed);
}

void SetNativeLines(int lines) {
    if (lines >= 100 && lines <= 2160 && g_native_lines.exchange(lines) != lines) {
        g_revision.fetch_add(1, std::memory_order_relaxed);
    }
}

void SetOldCore(bool old) {
    if (g_old_core.exchange(old) != old) {
        g_revision.fetch_add(1, std::memory_order_relaxed);
    }
}

bool OldCore() {
    return g_old_core.load(std::memory_order_relaxed);
}

void Curve(const Values& values, bool menu, float out[2]) {
    const Make& make = kMakes[ScreenOf(values)];
    const float by = values[kCurvature] * kMostBend * (menu ? kMenuBend : 1.f);
    out[0] = make.bend_x * by;
    out[1] = make.bend_y * by;
}

void Pack(const Picture& picture, float out[UniformFloats]) {
    Pack(Now(), picture, {}, out);
}

void Pack(const Values& values, const Picture& picture, const Use& use, float out[UniformFloats]) {
    const float source_w = std::max(picture.source_width, 1.f);
    const float source_h = std::max(picture.source_height, 1.f);
    const float framed = !use.menu && Framed(values) ? 1.f : 0.f;
    const float size = framed > 0.5f ? FramedSize : 1.f;
    const float output_w = std::max(picture.output_width, 1.f);
    const float output_h = std::max(picture.output_height, 1.f);
    const float tall = output_h * size;
    const Make& make = kMakes[ScreenOf(values)];
    const bool lcd = make.pattern == 4;

    // The lines: a television shows about 240 of them whatever the console makes; a monitor all
    // of them, or half where the display has fewer than three pixels for each (fewer cannot show
    // a line and its gap). A source with fewer rows than the console makes at most is drawn as
    // it is.
    const float native = use.native_lines > 0 ? static_cast<float>(use.native_lines)
                                              : static_cast<float>(g_native_lines.load(std::memory_order_relaxed));
    float lines = std::max(100.f, std::min(native, source_h));
    if (use.menu) {
        lines = std::round(output_h / 3.f);
        while (lines > 420.f) {
            lines = std::round(lines / 1.5f);
        }
    } else if (lcd) {
        while (tall / lines < 2.6f && lines > 200.f) {
            lines *= 0.5f;
        }
    } else if (make.television) {
        while (lines > 300.f) {
            lines *= 0.5f;
        }
        if (lines < 190.f) {
            lines = 240.f;
        }
    } else {
        while (tall / lines < 3.f && lines > 300.f) {
            lines *= 0.5f;
        }
    }
    lines = std::floor(lines);
    // Lines too close for the display fade out rather than beat against its pixels.
    const float fade = Smooth(2.0f, 3.2f, tall / lines);
    // A source finer than a row a line keeps its own detail under the lines.
    const float own = Smooth(1.2f, 2.0f, source_h / lines);
    // The beam's spot is measured in the console's own pixels along a line.
    const float across = std::min(source_w, std::max(lines, native) * output_w / output_h);

    // The phosphor's groups are as many as that screen had, each at least three of the display's
    // pixels wide, and whole pixels, so that the pattern never beats against them.
    float pitch = make.triads > 0.f ? std::max(3.f, std::round(tall * (4.f / 3.f) / make.triads)) : 3.f;
    if (make.pattern == 3 && pitch > 3.f) {
        pitch += std::fmod(pitch, 2.f);
    }
    if (use.menu) {
        pitch = std::min(pitch, output_h > 1300.f ? 4.f : 3.f);
    }

    // Only what moves needs the time, which is kept small for the shader's arithmetic.
    static const auto start = std::chrono::steady_clock::now();
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const float time = static_cast<float>(std::fmod(seconds, 600.0));

    float curve[2];
    Curve(values, use.menu, curve);
    const float strong = values[kStrength] * (use.menu ? kMenuStrength : 1.f);
    const float curvature = values[kCurvature], light = values[kLight];
    const float flags = (make.one_colour ? 1.f : 0.f) + (make.wires && !use.menu ? 2.f : 0.f) + framed * 4.f;
    // Two numbers share a place (crt_shader.glsl says why): whole lines with the source's own
    // detail behind the point.
    const float packed[UniformFloats] = {
        picture.origin[0], picture.origin[1], picture.right[0],  picture.right[1],
        picture.down[0],   picture.down[1],   source_w,          source_h,
        output_w,          output_h,          lines + std::min(own, 1.f) * 0.99f, across,
        time,              static_cast<float>(make.pattern), strong,
        std::max(0.12f, make.beam + (0.5f - values[kStrength]) * 0.14f),
        use.menu ? 1.f : values[kSharpness], pitch, curve[0],    curve[1],
        make.corner * std::min(1.f, curvature * 2.f),
        make.vignette * std::min(1.f, curvature * 1.2f + 0.2f) * (use.menu ? 0.5f : 1.f),
        make.near * light * (use.menu ? 0.5f : 1.f), make.far * light * (use.menu ? 0.7f : 1.f),
        values[kWarmth],   make.colour,       use.menu || lcd ? 0.f : values[kSignal], flags,
        1.f + 0.10f * strong, fade,           size,              0.f,
    };
    std::memcpy(out, packed, sizeof(packed));
}

const char* ShaderBody() {
    return kShaderBody;
}

std::vector<GlowStep> GlowPlan(float output_width, float output_height) {
    // The copies' sizes come from the picture's shape on the screen, not from the game's
    // pixels: the light reaches as far across the picture at any resolution, and is round.
    // 240, 120 and 60 rows: a little, a dozen and three dozen of a 480-line console's lines.
    const float aspect = std::clamp(output_width / std::max(output_height, 1.f), 0.25f, 4.f);
    int widths[3];
    int heights[3];
    for (int level = 0; level < 3; level++) {
        heights[level] = 240 >> level;
        widths[level] = std::max(8, static_cast<int>(std::lround(heights[level] * aspect)));
    }
    // Textures: 0 to 4 the copies (whole near, whole far, bright near, far, farthest), 5 to 9
    // the same before they are blurred, 10 to 12 a blur's half way at each size.
    constexpr float kSigma[3] = {2.f, 3.f, 4.f};
    std::vector<GlowStep> steps;
    const auto add = [&](int target, int input, int level, float kind) {
        GlowStep step;
        step.target = target;
        step.input = input;
        step.width = widths[level];
        step.height = heights[level];
        step.vector[0] = kind;
        step.vector[1] = kSigma[level];
        step.vector[2] = 1.f / static_cast<float>(step.width);
        step.vector[3] = 1.f / static_cast<float>(step.height);
        steps.push_back(step);
    };
    const auto blur = [&](int target, int input, int level) {
        add(10 + level, input, level, 3.f);
        add(target, 10 + level, level, 4.f);
    };
    add(5, -1, 0, 0.f); // the whole picture
    blur(0, 5, 0);
    add(6, 5, 1, 2.f);
    blur(1, 6, 1);
    add(7, -1, 0, 1.f); // its bright part
    blur(2, 7, 0);
    add(8, 7, 1, 2.f);
    blur(3, 8, 1);
    add(9, 8, 2, 2.f);
    blur(4, 9, 2);
    return steps;
}

const char* GlowBody() {
    return kGlowBody;
}

bool HdrWanted() {
    const Values values = Now();
    return ScreenOf(values) != ScreenOff && values[kHdr] > 0.5f;
}

void PackHdr(Signal signal, float peak_nits, float out[HdrFloats]) {
    const Values values = Now();
    const float peak = peak_nits > 0.f ? peak_nits : values[kHdrPeak];
    const float white = std::min(values[kHdrWhite], peak * 0.6f);
    out[0] = static_cast<float>(signal);
    out[1] = white;
    out[2] = std::max(peak, white);
    out[3] = 0.f;
}

const char* HlslDefines() {
    return "#define vec2 float2\n"
           "#define vec3 float3\n"
           "#define vec4 float4\n"
           "#define mix lerp\n"
           "#define fract frac\n";
}

void FromScreen(float& x, float& y) {
    float curve[2], size;
    if (GameBend(curve, size)) {
        Bend(curve, size, x, y);
    }
}

void ToScreen(float& x, float& y) {
    float curve[2], size;
    if (GameBend(curve, size)) {
        Unbend(curve, size, x, y);
    }
}

void FromScreen(const Values& values, bool menu, float& x, float& y) {
    float curve[2];
    Curve(values, menu, curve);
    Bend(curve, !menu && Framed(values) ? FramedSize : 1.f, x, y);
}

void ToScreen(const Values& values, bool menu, float& x, float& y) {
    float curve[2];
    Curve(values, menu, curve);
    Unbend(curve, !menu && Framed(values) ? FramedSize : 1.f, x, y);
}

} // namespace Reader::Crt
