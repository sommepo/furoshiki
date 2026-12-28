// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What a core says of itself, read without loading it: its file's name and its core.json.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Cores {

/// core.json's format this code reads; a file of a newer format is skipped.
inline constexpr int CoreJsonFormat = 1;

/// The script interface this program offers by default: the version a core.json without
/// "script_api" offers, and the one a script without "-- reader: script_api N" is written for.
inline constexpr int DefaultScriptApi = 1;

/// The id in a core's file name: "pcsx2" for reader_core_pcsx2.dll, libreader_core_pcsx2.so or
/// reader_core_pcsx2.so; empty for a file that is no core.
[[nodiscard]] std::string CoreIdOfFile(const std::string& file_name);

/// The file core `id` has in its folder on this system: "reader_core_<id>.dll" or ".so", on Android
/// "libreader_core_<id>.so".
[[nodiscard]] std::string CoreFileName(std::string_view id);

/// Whether `id` can name a folder: ASCII letters, digits, "_" and "-", the first a letter or digit.
[[nodiscard]] bool UsableId(std::string_view id);

/// One setting a core lists in its core.json.
struct CoreSetting {
    std::string key, label, default_value;
    int kind{};
    double low{}, high{}, step{};
    std::vector<std::string> choices, choice_labels;
    uint32_t flags{};
};

/// What a core's core.json says.
struct CoreManifest {
    std::string id, key, name, version, system, short_name, app, app_name, game_id, script_index_url;
    int api_version{};
    int script_api{DefaultScriptApi}; ///< The script interface version the core offers
    uint32_t features{};
    bool identifies{}; ///< It can tell a game's ID from its file (reader_core_api.identify)
    uint32_t ports{1};
    uint32_t pointer_screens{};
    int32_t state_slots{};
    std::vector<std::string> types; ///< The files its games are, lower case without the dot
    std::vector<CoreSetting> settings;

    /// Whether `app` names this core's console: its app key, or the program's own file of the
    /// console ("reader-home-<key>").
    [[nodiscard]] bool Plays(std::string_view app) const;
    [[nodiscard]] bool TakesType(std::string_view suffix) const;
};

/// Reads core.json's text. False, with `error`, when it is not one or is of a newer format.
[[nodiscard]] bool ParseCoreJson(std::string_view text, CoreManifest& manifest, std::string& error);

/// Empty when a script for `script_api` can run on `core`; else what to tell the user.
[[nodiscard]] std::string ScriptApiProblem(int script_api, const CoreManifest& core);

/// What the core.json of a downloaded core says: the core's own description, and what
/// home/tools/core-zip.py adds when it packs one.
struct PackedCore {
    CoreManifest manifest;
    int revision{};               ///< 0: not said (a core packed before there were revisions)
    std::string upstream_version; ///< The emulator's own version, "2.3"
    std::string min_program;      ///< The oldest Furoshiki that runs it
    std::string licence;          ///< "GPL-3.0"
    std::string source_commit;    ///< The commit it was built from
    std::string source_url;       ///< Where its source is
    bool local{};                 ///< Installed from a file, not from the list
    std::vector<int> android_pad; ///< The button bits of Android's 16 pad buttons, where the core says them
};

/// Reads core.json's text with those fields. False, with `error`, when it is no core.json.
[[nodiscard]] bool ParsePackedCore(std::string_view text, PackedCore& core, std::string& error);

} // namespace Cores
