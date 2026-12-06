// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Shared settings for the Vita apps (PS1 Reader and Adrenaline Reader), stored in
// ux0:data/readers/settings.txt as "name = value" lines ("#" starts a comment). Missing files
// or keys fall back to defaults.
//
//   # Rear touchpad pointer sensitivity: screen widths moved per full swipe across the pad.
//   pointer_speed = 2.0
//   # Display the captured line in a bottom overlay bar (Adrenaline Reader).
//   # Disabled by default to avoid obstructing the screen; words can be looked up directly
//   # in the game's own text.
//   show_line = off

#include <string>

namespace VitaReader {

struct Settings {
    float pointer_speed = 2.0f;
    bool show_line = false;

    /// Parses settings from `text` on top of the defaults. Unknown keys or invalid values
    /// are ignored and reported in `notes` if non-null.
    static Settings Parse(const std::string& text, std::string* notes = nullptr);
    /// Loads settings from `path`, returning the defaults if the file does not exist.
    static Settings Load(const std::string& path, std::string* notes = nullptr);
};

inline constexpr const char* SettingsPath = "ux0:data/readers/settings.txt";

} // namespace VitaReader
