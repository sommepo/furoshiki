// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The look of the spine drawn for a game without a picture of its own, by console: colours, bands
// and plain type only, with no console maker's logo, word mark or rating mark. Both apps draw from
// this table (home/src/shelf_page.inc, MadeSpine; Android's Spines.kt). The rows of Android's plain
// shelf have the same colours in front.css.

#include <cstdint>
#include <string_view>

namespace Library {

struct SpineStyle {
    std::string_view platform; ///< The art platform's key ("ps2", "psv", "drc")
    double shape;              ///< Width to height, as the real case's spine
    std::uint32_t body, ink;   ///< The spine, and the title on it. Colours are 0xAARRGGBB
    std::uint32_t band, band_ink; ///< The band at its head with the console's name
    double band_share;         ///< How much of the height the band takes (0: none)
    const char* name;          ///< Said in the band, or at the head where there is none
    std::uint32_t rule;        ///< A divider under the head band (alpha 0: none)
    std::uint32_t foot;        ///< A band at its foot for the serial (alpha 0: none)
    std::uint32_t foot_ink;
    bool serial;               ///< The game's ID at the foot
};

inline constexpr SpineStyle SpineStyles[] = {
    {"swi", 0.066, 0xFFC81E32, 0xFFFFFFFF, 0xFFA81426, 0xFFFFFFFF, 0.13, "SWI", 0x32FFFFFF, 0x00000000, 0xCCFFFFFF, false},
    {"ps2", 0.075, 0xFFECEFF4, 0xFF0F172A, 0xFF0F172A, 0xFFF8FAFC, 0.16, "PS2", 0xFF2563EB, 0xFF1E293B, 0xFF93C5FD, true},
    {"ps1", 0.055, 0xFF1C1D22, 0xFFF4F4F5, 0xFF0B0B0E, 0xFFE4E4E7, 0.16, "PS1", 0xFF9CA3AF, 0xFF1C1D22, 0xFFA1A1AA, true},
    {"psp", 0.082, 0xFFE8E5DC, 0xFF171717, 0xFF141418, 0xFFF3F4F6, 0.13, "PSP", 0xFFD4A017, 0xFF1E3A5F, 0xFFE2E8F0, true},
    {"psv", 0.080, 0xFF1D4ED8, 0xFFFFFFFF, 0xFF172554, 0xFF93C5FD, 0.13, "VITA", 0xFF38BDF8, 0xFF172554, 0xFF93C5FD, true},
    {"drc", 0.062, 0xFFEBE7DE, 0xFF1F2937, 0xFFEA580C, 0xFFFFFFFF, 0.15, "DC", 0x00000000, 0xFFEBE7DE, 0xFF6B7280, true},
    {"n3d", 0.070, 0xFFE2E6EE, 0xFF1E293B, 0xFFF1F5F9, 0xFF0F172A, 0.12, "3DS", 0xFFDC2626, 0xFFE2E6EE, 0xFF475569, true},
    {"nds", 0.085, 0xFFE2E6EE, 0xFF1E293B, 0xFFCBD5E1, 0xFF0F172A, 0.13, "DS", 0xFF64748B, 0xFFE2E6EE, 0xFF475569, true},
    {"pc", 0.100, 0xFF1E2948, 0xFFECE5D3, 0xFF101A3A, 0xFFECE5D3, 0.10, "PC", 0xFFD9472B, 0x00000000, 0xFF8A93B5, false},
    {"sat", 0.075, 0xFF1B1C22, 0xFFF4F4F5, 0xFF8C909C, 0xFF121318, 0.14, "SAT", 0xFF2F6FB8, 0xFF1B1C22, 0xFFA1A1AA, true},
    {"p98", 0.100, 0xFFE6E3DA, 0xFF242830, 0xFF4A5566, 0xFFF4F4F5, 0.12, "PC-98", 0xFF7A9AB8, 0x00000000, 0xFF5C6370, false},
    {"ps3", 0.075, 0xFF141416, 0xFFFFFFFF, 0xFF050506, 0xFFFFFFFF, 0.12, "PS3", 0xFFD9472B, 0x00000000, 0xFFFFFFFF, false},
    {"wii", 0.075, 0xFFF1F4F6, 0xFF2B3640, 0xFFE4E9ED, 0xFF5C6B78, 0.13, "WII", 0xFF34BED8, 0x00000000, 0xFF5C6B78, false},
    {"gc", 0.075, 0xFF1B1A22, 0xFFF4F4F5, 0xFF5A4B9A, 0xFFFFFFFF, 0.15, "GC", 0x00000000, 0x00000000, 0xFFA1A1AA, false},
    {"xbox", 0.075, 0xFF3F7A2A, 0xFFFFFFFF, 0xFF2C5A1C, 0xFFFFFFFF, 0.13, "XBOX", 0xFFA8D86E, 0x00000000, 0xFFD8F0C0, false},
    {"gba", 0.085, 0xFF2B2F6E, 0xFFFFFFFF, 0xFF1B1E4C, 0xFFD7DBFF, 0.14, "GBA", 0xFF8F96E8, 0x00000000, 0xFFB6BBF0, false},
    {"md", 0.100, 0xFF17171B, 0xFFF4F4F5, 0xFF0A0A0C, 0xFFF4F4F5, 0.14, "MD", 0xFFC81E32, 0x00000000, 0xFFA1A1AA, false},
    {"nes", 0.100, 0xFFA8343C, 0xFFFFF5E6, 0xFF7C222A, 0xFFFFF5E6, 0.13, "FC", 0xFFE0C27A, 0x00000000, 0xFFF0D6C8, false},
    {"pce", 0.060, 0xFFECE6D8, 0xFF2A2622, 0xFFD9472B, 0xFFFFFFFF, 0.14, "PCE", 0x00000000, 0x00000000, 0xFF6B645A, false},
    {"app", 0.080, 0xFF262B36, 0xFFECEDF2, 0xFF181C25, 0xFFECEDF2, 0.10, "APP", 0x00000000, 0x00000000, 0xFF8A93B5, false},
};

/// The style of an art platform's spines, or null for one that has none.
[[nodiscard]] constexpr const SpineStyle* SpineStyleOf(std::string_view platform) {
    for (const SpineStyle& style : SpineStyles) {
        if (style.platform == platform) {
            return &style;
        }
    }
    return nullptr;
}

/// The art platform of a console the program plays, by its key ("psvita" is "psv"). Empty for a PC
/// engine and for a key that is not known.
[[nodiscard]] constexpr std::string_view SpinePlatformOf(std::string_view console) {
    constexpr std::string_view keys[][2] = {
        {"switch", "swi"}, {"ps1", "ps1"}, {"ps2", "ps2"}, {"psp", "psp"}, {"psvita", "psv"}, {"dc", "drc"},
        {"3ds", "n3d"}, {"nds", "nds"}, {"saturn", "sat"}, {"pc98", "p98"},
    };
    for (const auto& [key, platform] : keys) {
        if (key == console) {
            return platform;
        }
    }
    return {};
}

} // namespace Library
