// SPDX-FileCopyrightText: PCSX2 Reader fork contributors
// SPDX-License-Identifier: GPL-3.0+

// PCSX2's own settings as settings of the program's (2026-11-30, the maintainer: "add back in all
// emulator settings (relating to technical stuff like graphics, emulation, not controller settings
// etc) for all consoles on all platforms"). The rows of PCSX2's Emulation, Graphics (Display,
// Rendering, Hardware Fixes, Upscaling Fixes, Texture Replacement, Post-Processing) and Advanced
// pages, each a key of PCSX2.ini. Shared by PCSX2's core (pcsx2_core.cpp) and ARMSX2's
// (../../../armsx2/.../reader/core_library/armsx2_core.cpp), whose PCSX2 has the same keys.
//
// Left out: controllers and hotkeys, memory cards, folders, the OSD (Furoshiki shows its own),
// capture and dumping, the network and the hard disk, the audio output (the program plays the
// sound), the TV shaders (the CRT picture is the program's), and what the cores keep themselves
// (renderer, resolution, aspect, vsync, blending, texture filter, fast boot, widescreen patches,
// the volume). PCSX2's sound settings belong to its output, which the cores replace with the
// program's, so there are none here.
//
// A setting the program says nothing of is taken out of the core's layer, so PCSX2's own default
// applies. The desktop program hands every setting a core lists, its default included, so there
// every row is written: each default here is PCSX2's own (checked against Pcsx2Config.cpp), and a
// game's entry of PCSX2's game database still goes over it. Android hands only the values set in
// a layer.

#pragma once

#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "common/SettingsInterface.h"
#include "reader_core.h"

namespace Ps2Settings {

struct Row {
    const char* key;
    const char* label;
    const char* section;
    const char* name;
    char type;                 ///< 'b' a switch, 'i' a choice kept as a number, 'n' a number
    const char* default_value; ///< as the page has it
    const char* const* values; ///< for 'i': pairs, the value as the page has it and PCSX2's number
    double low = 0, high = 0, step = 1; ///< for 'n'
};

inline const char* const EeCycleRate[] = {"50%", "-3", "60%", "-2", "75%", "-1", "100%", "0",
                                          "130%", "1", "180%", "2", "300%", "3", nullptr};
inline const char* const EeCycleSkip[] = {"Off", "0", "Mild", "1", "Moderate", "2", "Maximum", "3", nullptr};
inline const char* const Interlace[] = {"Automatic", "0", "Off", "1", "Weave (top first)", "2",
                                        "Weave (bottom first)", "3", "Bob (top first)", "4",
                                        "Bob (bottom first)", "5", "Blend (top first)", "6",
                                        "Blend (bottom first)", "7", "Adaptive (top first)", "8",
                                        "Adaptive (bottom first)", "9", nullptr};
inline const char* const Bilinear[] = {"Nearest", "0", "Smooth bilinear", "1", "Sharp bilinear", "2", nullptr};
inline const char* const TriFilter[] = {"Automatic", "-1", "Off", "0", "Trilinear (PS2)", "1",
                                        "Trilinear (forced)", "2", nullptr};
inline const char* const Anisotropic[] = {"Off", "0", "2x", "2", "4x", "4", "8x", "8", "16x", "16", nullptr};
inline const char* const Dithering[] = {"Off", "0", "Scaled", "1", "Unscaled", "2", "Force 32-bit", "3", nullptr};
inline const char* const Preloading[] = {"None", "0", "Partial", "1", "Full", "2", nullptr};
inline const char* const Download[] = {"Accurate", "0", "Accurate, full", "1", "No readbacks", "2",
                                       "Unsynchronized", "3", "Off", "4", nullptr};
inline const char* const Cas[] = {"Off", "0", "Sharpen only", "1", "Sharpen and resize", "2", nullptr};
inline const char* const Fxaa[] = {"Off", "0", "FXAA", "1", nullptr};
inline const char* const HalfPixel[] = {"Off", "0", "Normal (vertex)", "1", "Special (texture)", "2",
                                        "Special (texture, aggressive)", "3", "Align to native", "4",
                                        "Align to native, with texture offset", "5", nullptr};
inline const char* const RoundSprite[] = {"Off", "0", "Half", "1", "Full", "2", nullptr};
inline const char* const AutoFlush[] = {"Off", "0", "Sprites only", "1", "All primitives", "2", nullptr};
inline const char* const BilinearHack[] = {"Automatic", "0", "Force bilinear", "1", "Force nearest", "2", nullptr};
inline const char* const InsideRt[] = {"Off", "0", "Inside target", "1", "Merge targets", "2", nullptr};
inline const char* const NativeScaling[] = {"Off", "0", "Normal", "1", "Aggressive", "2",
                                            "Normal (upscaled)", "3", "Aggressive (upscaled)", "4", nullptr};
inline const char* const TargetClut[] = {"Off", "0", "On", "1", "Inside target", "2", nullptr};
inline const char* const Limit24[] = {"Off", "0", "Prioritise upper", "1", "Prioritise lower", "2", nullptr};
inline const char* const CpuClut[] = {"Off", "0", "Normal", "1", "Aggressive", "2", nullptr};
inline const char* const SpriteLevel[] = {"Sprites only", "0", "Sprites and triangles", "1",
                                          "Blended sprites and triangles", "2", nullptr};

inline const Row Rows[] = {
    // Emulation
    {"ps2.ee_cycle_rate", "CPU clock", "EmuCore/Speedhacks", "EECycleRate", 'i', "100%", EeCycleRate},
    {"ps2.ee_cycle_skip", "EE cycle skipping", "EmuCore/Speedhacks", "EECycleSkip", 'i', "Off", EeCycleSkip},
    {"ps2.mtvu", "Multi-threaded VU1", "EmuCore/Speedhacks", "vuThread", 'b', "0", nullptr},
    {"ps2.instant_vu1", "Instant VU1", "EmuCore/Speedhacks", "vu1Instant", 'b', "1", nullptr},
    {"ps2.intc_spin", "INTC spin detection", "EmuCore/Speedhacks", "IntcStat", 'b', "1", nullptr},
    {"ps2.wait_loop", "Wait loop detection", "EmuCore/Speedhacks", "WaitLoop", 'b', "1", nullptr},
    {"ps2.vu_flag", "VU flag optimisation", "EmuCore/Speedhacks", "vuFlagHack", 'b', "1", nullptr},
    {"ps2.fast_cdvd", "Fast disc loading", "EmuCore/Speedhacks", "fastCDVD", 'b', "0", nullptr},
    {"ps2.precache", "Load the disc into memory", "EmuCore", "CdvdPrecache", 'b', "0", nullptr},
    {"ps2.ee_cache", "EE cache", "EmuCore/CPU/Recompiler", "EnableEECache", 'b', "0", nullptr},
    {"ps2.fastmem", "Fast memory access", "EmuCore/CPU/Recompiler", "EnableFastmem", 'b', "1", nullptr},
    {"ps2.extra_memory", "128 MB RAM", "EmuCore/CPU", "ExtraMemory", 'b', "0", nullptr},
    {"ps2.game_fixes", "Game fixes", "EmuCore", "EnableGameFixes", 'b', "1", nullptr},
    {"ps2.no_interlacing", "No-interlacing patches", "EmuCore", "EnableNoInterlacingPatches", 'b', "0", nullptr},
    {"ps2.host_refresh", "Sync to the screen's refresh rate", "EmuCore/GS", "SyncToHostRefreshRate", 'b', "0",
     nullptr},
    // Display
    {"ps2.deinterlace", "Deinterlacing", "EmuCore/GS", "deinterlace_mode", 'i', "Automatic", Interlace},
    {"ps2.bilinear_present", "Screen filter", "EmuCore/GS", "linear_present_mode", 'i', "Smooth bilinear",
     Bilinear},
    {"ps2.antiblur", "Anti-blur", "EmuCore/GS", "pcrtc_antiblur", 'b', "1", nullptr},
    {"ps2.screen_offsets", "Screen offsets", "EmuCore/GS", "pcrtc_offsets", 'b', "0", nullptr},
    {"ps2.overscan", "Show overscan", "EmuCore/GS", "pcrtc_overscan", 'b', "0", nullptr},
    {"ps2.integer_scaling", "Integer scaling", "EmuCore/GS", "IntegerScaling", 'b', "0", nullptr},
    {"ps2.skip_duplicates", "Skip duplicate frames", "EmuCore/GS", "SkipDuplicateFrames", 'b', "1",
     nullptr},
    // Rendering
    {"ps2.mipmapping", "Mipmapping", "EmuCore/GS", "hw_mipmap", 'b', "1", nullptr},
    {"ps2.trilinear", "Trilinear filtering", "EmuCore/GS", "TriFilter", 'i', "Automatic", TriFilter},
    {"ps2.anisotropic", "Anisotropic filtering", "EmuCore/GS", "MaxAnisotropy", 'i', "Off", Anisotropic},
    {"ps2.dithering", "Dithering", "EmuCore/GS", "dithering_ps2", 'i', "Unscaled", Dithering},
    {"ps2.preloading", "Texture preloading", "EmuCore/GS", "texture_preloading", 'i', "Full", Preloading},
    {"ps2.download", "Hardware download mode", "EmuCore/GS", "HWDownloadMode", 'i', "Accurate", Download},
    {"ps2.palette_on_gpu", "GPU palette conversion", "EmuCore/GS", "paltex", 'b', "0", nullptr},
    {"ps2.sw_threads", "Software renderer threads", "EmuCore/GS", "extrathreads", 'n', "2", nullptr, 0, 16, 1},
    {"ps2.sw_auto_flush", "Software renderer auto flush", "EmuCore/GS", "autoflush_sw", 'b', "1", nullptr},
    {"ps2.sw_mipmapping", "Software renderer mipmapping", "EmuCore/GS", "mipmap", 'b', "1", nullptr},
    // Hardware fixes: PCSX2 takes them only with "Manual hardware fixes" on.
    {"ps2.manual_fixes", "Manual hardware fixes", "EmuCore/GS", "UserHacks", 'b', "0", nullptr},
    {"ps2.cpu_sprite_level", "CPU sprite render level", "EmuCore/GS", "UserHacks_CPUSpriteRenderLevel", 'i',
     "Sprites only", SpriteLevel},
    {"ps2.cpu_sprite_size", "CPU sprite render size", "EmuCore/GS", "UserHacks_CPUSpriteRenderBW", 'n', "0", nullptr,
     0, 10, 1},
    {"ps2.cpu_clut", "Software CLUT render", "EmuCore/GS", "UserHacks_CPUCLUTRender", 'i', "Off", CpuClut},
    {"ps2.gpu_target_clut", "GPU target CLUT", "EmuCore/GS", "UserHacks_GPUTargetCLUTMode", 'i', "Off", TargetClut},
    {"ps2.skip_draw_start", "Skip draw from", "EmuCore/GS", "UserHacks_SkipDraw_Start", 'n', "0", nullptr, 0, 5000,
     1},
    {"ps2.skip_draw_end", "Skip draw to", "EmuCore/GS", "UserHacks_SkipDraw_End", 'n', "0", nullptr, 0, 5000, 1},
    {"ps2.auto_flush", "Auto flush", "EmuCore/GS", "UserHacks_AutoFlushLevel", 'i', "Off", AutoFlush},
    {"ps2.cpu_fb_conversion", "CPU framebuffer conversion", "EmuCore/GS", "UserHacks_CPU_FB_Conversion", 'b', "0",
     nullptr},
    {"ps2.no_depth", "Disable depth conversion", "EmuCore/GS", "UserHacks_DisableDepthSupport", 'b', "0", nullptr},
    {"ps2.no_safe_features", "Disable safe features", "EmuCore/GS", "UserHacks_Disable_Safe_Features", 'b', "0",
     nullptr},
    {"ps2.no_render_fixes", "Disable render fixes", "EmuCore/GS", "UserHacks_DisableRenderFixes", 'b', "0", nullptr},
    {"ps2.preload_frame", "Preload frame data", "EmuCore/GS", "preload_frame_with_gs_data", 'b', "0", nullptr},
    {"ps2.no_partial_invalidation", "Disable partial source invalidation", "EmuCore/GS",
     "UserHacks_DisablePartialInvalidation", 'b', "0", nullptr},
    {"ps2.texture_inside_rt", "Texture inside render target", "EmuCore/GS", "UserHacks_TextureInsideRt", 'i', "Off",
     InsideRt},
    {"ps2.read_tc_on_close", "Read targets when closing", "EmuCore/GS", "UserHacks_ReadTCOnClose", 'b', "0", nullptr},
    {"ps2.estimate_region", "Estimate texture region", "EmuCore/GS", "UserHacks_EstimateTextureRegion", 'b', "0",
     nullptr},
    {"ps2.limit_24bit", "Limit 24-bit depth", "EmuCore/GS", "UserHacks_Limit24BitDepth", 'i', "Off", Limit24},
    // Upscaling fixes
    {"ps2.half_pixel", "Half-pixel offset", "EmuCore/GS", "UserHacks_HalfPixelOffset", 'i', "Off", HalfPixel},
    {"ps2.native_scaling", "Native scaling", "EmuCore/GS", "UserHacks_native_scaling", 'i', "Off", NativeScaling},
    {"ps2.round_sprite", "Round sprite", "EmuCore/GS", "UserHacks_round_sprite_offset", 'i', "Off", RoundSprite},
    {"ps2.bilinear_upscale", "Bilinear upscale", "EmuCore/GS", "UserHacks_BilinearHack", 'i', "Automatic",
     BilinearHack},
    {"ps2.texture_offset_x", "Texture offset X", "EmuCore/GS", "UserHacks_TCOffsetX", 'n', "0", nullptr, 0, 10000, 1},
    {"ps2.texture_offset_y", "Texture offset Y", "EmuCore/GS", "UserHacks_TCOffsetY", 'n', "0", nullptr, 0, 10000, 1},
    {"ps2.align_sprite", "Align sprite", "EmuCore/GS", "UserHacks_align_sprite_X", 'b', "0", nullptr},
    {"ps2.merge_sprite", "Merge sprite", "EmuCore/GS", "UserHacks_merge_pp_sprite", 'b', "0", nullptr},
    {"ps2.force_even_sprite", "Force even sprite position", "EmuCore/GS", "UserHacks_ForceEvenSpritePosition", 'b',
     "0", nullptr},
    {"ps2.native_palette", "Unscaled palette texture draws", "EmuCore/GS", "UserHacks_NativePaletteDraw", 'b', "0",
     nullptr},
    // Texture replacement
    {"ps2.load_textures", "Replacement textures", "EmuCore/GS", "LoadTextureReplacements", 'b', "0", nullptr},
    {"ps2.precache_textures", "Preload replacement textures", "EmuCore/GS", "PrecacheTextureReplacements", 'b', "0",
     nullptr},
    // Post-processing
    {"ps2.fxaa", "Anti-aliasing", "EmuCore/GS", "fxaa", 'i', "Off", Fxaa},
    {"ps2.cas", "Contrast adaptive sharpening", "EmuCore/GS", "CASMode", 'i', "Off", Cas},
    {"ps2.cas_sharpness", "Sharpness", "EmuCore/GS", "CASSharpness", 'n', "50", nullptr, 0, 100, 5},
    {"ps2.shade_boost", "Shade boost", "EmuCore/GS", "ShadeBoost", 'b', "0", nullptr},
    {"ps2.shade_brightness", "Brightness", "EmuCore/GS", "ShadeBoost_Brightness", 'n', "50", nullptr, 1, 100, 1},
    {"ps2.shade_contrast", "Contrast", "EmuCore/GS", "ShadeBoost_Contrast", 'n', "50", nullptr, 1, 100, 1},
    {"ps2.shade_saturation", "Saturation", "EmuCore/GS", "ShadeBoost_Saturation", 'n', "50", nullptr, 1, 100, 1},
    {"ps2.shade_gamma", "Gamma", "EmuCore/GS", "ShadeBoost_Gamma", 'n', "50", nullptr, 1, 100, 1},
};

/// The core's own settings with a row for each of Rows before its last two (the CRT picture and
/// the speed, which the pages do not show), made once.
inline const std::vector<reader_core_setting>& Table(const reader_core_setting* own, size_t count) {
    static std::vector<reader_core_setting> table;
    static std::vector<std::vector<const char*>> choices;
    if (!table.empty()) {
        return table;
    }
    const size_t tail = count >= 2 ? 2 : 0;
    table.assign(own, own + count - tail);
    choices.resize(std::size(Rows));
    for (size_t i = 0; i < std::size(Rows); ++i) {
        const Row& row = Rows[i];
        reader_core_setting setting{};
        setting.key = row.key;
        setting.label = row.label;
        setting.default_value = row.default_value;
        if (row.type == 'b') {
            setting.kind = READER_CORE_SETTING_SWITCH;
        } else if (row.type == 'n') {
            setting.kind = READER_CORE_SETTING_NUMBER;
            setting.low = row.low;
            setting.high = row.high;
            setting.step = row.step;
        } else {
            setting.kind = READER_CORE_SETTING_CHOICE;
            for (const char* const* at = row.values; at[0] != nullptr && at[1] != nullptr; at += 2) {
                choices[i].push_back(at[0]);
            }
            setting.choices = choices[i].data();
            setting.choice_count = static_cast<uint32_t>(choices[i].size());
        }
        table.push_back(setting);
    }
    table.insert(table.end(), own + count - tail, own + count);
    return table;
}

/// The choices' names for Table's rows: the core's own (one list per row of `own`, null for none),
/// none for Rows, whose choices are names already. Made once.
inline const std::vector<const char* const*>& Labels(const char* const* const* own, size_t count) {
    static std::vector<const char* const*> labels;
    if (!labels.empty()) {
        return labels;
    }
    const size_t tail = count >= 2 ? 2 : 0;
    labels.assign(own, own + count - tail);
    labels.resize(labels.size() + std::size(Rows), nullptr);
    labels.insert(labels.end(), own + count - tail, own + count);
    return labels;
}

/// The program's values into PCSX2's settings: `value(key)` is the program's value or nothing.
template <typename Lookup>
void Put(SettingsInterface& si, const Lookup& value) {
    for (const Row& row : Rows) {
        const std::optional<std::string> given = value(row.key);
        if (!given.has_value()) {
            si.DeleteValue(row.section, row.name);
        } else if (row.type == 'b') {
            si.SetBoolValue(row.section, row.name, *given == "1");
        } else if (row.type == 'n') {
            si.SetIntValue(row.section, row.name, std::atoi(given->c_str()));
        } else {
            const char* number = nullptr;
            for (const char* const* at = row.values; at[0] != nullptr && at[1] != nullptr; at += 2) {
                if (*given == at[0]) {
                    number = at[1];
                }
            }
            if (number != nullptr) {
                si.SetIntValue(row.section, row.name, std::atoi(number));
            } else {
                si.DeleteValue(row.section, row.name);
            }
        }
    }
}

} // namespace Ps2Settings
