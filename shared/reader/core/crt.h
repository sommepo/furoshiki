// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <string>
#include <vector>

/**
 * The CRT filter: the game shown as a screen of its time would show it, by one shader that every
 * core carries (crt_shader.glsl).
 *
 * This file is the same for every core and knows nothing of an emulator or a toolkit. It has
 *  - the table of what can be set (Params), which the settings pages are built from;
 *  - the values, which a settings page writes and a renderer reads, from any thread;
 *  - what each kind of screen is made of, and what a renderer hands the shader (Pack);
 *  - the shader's text for each graphics API.
 * The values are kept as one line of text ("screen=2;strength=0.6;...").
 */
namespace Reader::Crt {

enum class Kind {
    Toggle,
    Slider,
    Choice, ///< `choices`: "value=Name" entries separated by '|'
};

/// The kinds of screen (the value of "screen").
enum Screen {
    ScreenOff,
    ScreenLines,
    ScreenTelevision,
    ScreenTrinitron,
    ScreenArcade,
    ScreenStudio,
    ScreenPc,
    ScreenMono,
    ScreenLcd,
    ScreenCount
};

/// The places of the values in Values, in the table's order.
enum Index {
    kScreen,
    kStrength,
    kFrame,
    kCurvature,
    kSharpness,
    kLight,
    kWarmth,
    kSignal,
    kHdr,
    kHdrWhite,
    kHdrPeak,
    kCount
};
using Values = std::array<float, kCount>;

struct Param {
    const char* key;   ///< In the kept text; never renamed
    const char* name;  ///< As the settings page shows it
    Kind kind;
    float low;
    float high;
    float step;
    float initial;
    const char* choices;
    /// Shown only after Adjust is opened.
    bool adjust = false;
    /// The case around the screen, drawn by the computer's window: no Android app has it.
    bool frame = false;
    /// The display's own (HDR): shown only where the display has HDR switched on.
    bool display = false;
    /// On no page: the program fills it in from what the display says.
    bool hidden = false;
};

[[nodiscard]] const std::vector<Param>& Params();
/// Whether a row has an effect with that kind of screen; the pages leave the others out.
[[nodiscard]] bool Applies(int index, int screen);

[[nodiscard]] float Get(const char* key);
void Set(const char* key, float value);
/// Puts every value back to its first one, but the screen, the frame and HDR.
void Reset();

/// Every value now.
[[nodiscard]] Values Now();
/// The table's first values, and those values with what `text` says.
[[nodiscard]] Values Initial();
[[nodiscard]] Values Read(const std::string& text);

[[nodiscard]] std::string Serialize();
[[nodiscard]] std::string Serialize(const Values& values);
/// Takes the kept text; a key it does not name keeps its value, one it does not know is skipped.
/// Text of the older settings (with "enabled" and no "screen") is converted (crt_old.h).
void Deserialize(const std::string& text);

/// What a core is sent: the values, and the older settings that come nearest to them, for a core
/// that was built before there were kinds of screen. Deserialize leaves the older ones aside.
[[nodiscard]] std::string ForCore();
/// The older settings' text as the settings of today (crt_old.h).
[[nodiscard]] std::string FromOld(const std::string& old_text);

[[nodiscard]] bool Enabled();
/// Counts up with every change, for whoever keeps something made from the values.
[[nodiscard]] unsigned Revision();

/// How many lines the console's own picture has. Told once by the core.
void SetNativeLines(int lines);

/// How much of the picture's place the screen takes when a frame stands around it.
inline constexpr float FramedSize = 0.88f;
/// Whether the core that draws the game knows the kinds of screen (READER_CORE_CRT_SCREENS). One
/// that does not bends the picture as the older settings say and leaves no room for a frame.
/// Told by the program, whose ToScreen and FromScreen follow it.
void SetOldCore(bool old);
[[nodiscard]] bool OldCore();

/// Where the picture is, for one drawing of it.
struct Picture {
    /// The source texture's coordinate of the picture's top left corner as it lies on the
    /// screen, and how far the coordinate moves along the picture's whole width (`right`)
    /// and whole height (`down`). A turned or mirrored source is said with these.
    float origin[2] = {0.f, 0.f};
    float right[2] = {1.f, 0.f};
    float down[2] = {0.f, 1.f};
    /// The source's pixels under the picture, across and down as it lies on the screen.
    float source_width = 640.f;
    float source_height = 480.f;
    /// The picture's size on the screen, in the screen's pixels.
    float output_width = 640.f;
    float output_height = 480.f;
};

inline constexpr int UniformVectors = 8;
inline constexpr int UniformFloats = UniformVectors * 4;
/// Fills the eight vectors the shader reads with CRT_U(0) to CRT_U(7): 128 bytes, which is
/// what every graphics API hands a shader without a buffer of its own.
void Pack(const Picture& picture, float out[UniformFloats]);

/// What is drawn with the filter, where it is not a game of a core.
struct Use {
    int native_lines = 0; ///< The console's lines, or 0 for what SetNativeLines said
    /// One of the program's own pages: finer lines and less bend, so that small text stays clear.
    bool menu = false;
};
void Pack(const Values& values, const Picture& picture, const Use& use, float out[UniformFloats]);

/// The shader's text: the function `vec3 ReaderCrt(vec2 p)` (crt_shader.glsl). What must be
/// defined before it is said at its top.
[[nodiscard]] const char* ShaderBody();
/// Put before ShaderBody() in HLSL: the names GLSL has for what HLSL calls otherwise.
[[nodiscard]] const char* HlslDefines();

/// The glass's blurred copies of the picture, for a renderer that makes them before it draws
/// the picture: the light then spreads as far as a tube's glass spreads it. Each step draws
/// one texture with the text of GlowBody() (after ShaderBody(), its function
/// `vec3 ReaderCrtGlow(vec2 f)`, crt_glow.glsl). Textures 0 to GlowCopies - 1 are what the
/// picture's shader reads as CRT_GLOW_TEX0 to CRT_GLOW_TEX4 (with CRT_GLOW defined); the rest
/// are the steps' own. Linear light goes into them: 16-bit floating point where the API has
/// it, 10 bits a colour at least.
inline constexpr int GlowCopies = 5;
inline constexpr int GlowTextures = 13;
struct GlowStep {
    int target = 0;  ///< The texture drawn, 0 to GlowTextures - 1, the whole of it
    int input = -1;  ///< Where CRT_TEX reads: another texture, or -1 for the game's picture
    int width = 0;   ///< The target's size, the same at every step that draws it
    int height = 0;
    float vector[4] = {}; ///< CRT_GLOW_V
};
/// The steps, in order, for a picture of that size on the screen (Picture's output size).
[[nodiscard]] std::vector<GlowStep> GlowPlan(float output_width, float output_height);
[[nodiscard]] const char* GlowBody();

/// HDR: the lit phosphor brighter than paper white, as a tube's was. Wanted while the filter is on
/// and its HDR row is. A renderer that can draw into an HDR surface (and finds the display in HDR)
/// defines CRT_HDR and CRT_HDR_V with PackHdr's four numbers, and draws into a 16-bit floating
/// point surface (Signal::Linear, scRGB) or a 10-bit one (Signal::Pq, HDR10).
[[nodiscard]] bool HdrWanted();
enum class Signal { Linear = 1, Pq = 2 };
inline constexpr int HdrFloats = 4;
/// `peak_nits` is what the display says it reaches, or 0 when it says nothing: the kept value is
/// used then.
void PackHdr(Signal signal, float peak_nits, float out[HdrFloats]);

/// Where on the screen a place of the picture is seen once the glass has bent it; both in
/// the picture's own measure, 0 to 1 from its top left corner. The place itself while the
/// filter is off or the screen is flat. For whatever is laid over the game's text.
void ToScreen(float& x, float& y);
/// The other way: what of the picture a place on the screen shows.
void FromScreen(float& x, float& y);
/// The same for values that are not the game's (a preview, the program's pages).
void ToScreen(const Values& values, bool menu, float& x, float& y);
void FromScreen(const Values& values, bool menu, float& x, float& y);
/// How far that screen bends along each side, as the shader takes it.
void Curve(const Values& values, bool menu, float out[2]);

} // namespace Reader::Crt
