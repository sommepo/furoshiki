// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <nlohmann/json.hpp>
#include "core_info.h"

namespace Cores {

using Json = nlohmann::json;

namespace {

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string TextOf(const Json& root, const char* key) {
    const auto found = root.find(key);
    return found != root.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/// A number, or `fallback` for none or one that does not fit.
template <typename Number>
Number NumberOf(const Json& root, const char* key, Number fallback) {
    const auto found = root.find(key);
    if (found == root.end() || !found->is_number()) {
        return fallback;
    }
    const double value = found->get<double>();
    if constexpr (std::numeric_limits<Number>::is_integer) {
        if (value != std::floor(value) || value < static_cast<double>(std::numeric_limits<Number>::min()) ||
            value > static_cast<double>(std::numeric_limits<Number>::max())) {
            return fallback;
        }
    }
    return static_cast<Number>(value);
}

bool Alphanumeric(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

} // namespace

std::string CoreIdOfFile(const std::string& file_name) {
    std::string name = file_name;
    if (name.rfind("lib", 0) == 0) {
        name.erase(0, 3);
    }
    const std::string prefix = "reader_core_";
    if (name.rfind(prefix, 0) != 0) {
        return {};
    }
    name.erase(0, prefix.size());
    for (const std::string_view suffix : {std::string_view(".dll"), std::string_view(".so"), std::string_view(".dylib")}) {
        if (name.size() > suffix.size() && name.ends_with(suffix)) {
            return name.substr(0, name.size() - suffix.size());
        }
    }
    return {};
}

std::string CoreFileName(std::string_view id) {
#if defined(_WIN32)
    return "reader_core_" + std::string(id) + ".dll";
#elif defined(READER_ANDROID)
    return "libreader_core_" + std::string(id) + ".so";
#else
    return "reader_core_" + std::string(id) + ".so";
#endif
}

bool UsableId(std::string_view id) {
    return !id.empty() && id.size() <= 64 && Alphanumeric(id.front()) &&
           std::all_of(id.begin(), id.end(), [](char c) { return Alphanumeric(c) || c == '_' || c == '-'; });
}

bool CoreManifest::Plays(std::string_view given) const {
    return !given.empty() && (given == app || given == "reader-home-" + key);
}

bool CoreManifest::TakesType(std::string_view suffix) const {
    return std::find(types.begin(), types.end(), Lower(std::string(suffix))) != types.end();
}

bool ParseCoreJson(std::string_view text, CoreManifest& manifest, std::string& error) {
    const Json root = Json::parse(text.begin(), text.end(), nullptr, false);
    if (!root.is_object()) {
        error = "its core.json is not JSON";
        return false;
    }
    const int format = NumberOf(root, "format", 0);
    if (format < 1 || format > CoreJsonFormat) {
        error = "its core.json is of format " + std::to_string(format) + "; this program reads " +
                std::to_string(CoreJsonFormat);
        return false;
    }
    manifest = {};
    manifest.id = TextOf(root, "id");
    manifest.key = TextOf(root, "key");
    manifest.name = TextOf(root, "name");
    manifest.version = TextOf(root, "version");
    manifest.system = TextOf(root, "system");
    manifest.short_name = TextOf(root, "short");
    manifest.app = TextOf(root, "app");
    manifest.app_name = TextOf(root, "app_name");
    manifest.game_id = TextOf(root, "game_id");
    manifest.script_index_url = TextOf(root, "script_index_url");
    manifest.api_version = NumberOf(root, "api_version", 0);
    manifest.script_api = std::max(1, NumberOf(root, "script_api", DefaultScriptApi));
    manifest.features = static_cast<uint32_t>(NumberOf<double>(root, "features", 0));
    if (const auto identifies = root.find("identifies"); identifies != root.end() && identifies->is_boolean()) {
        manifest.identifies = identifies->get<bool>();
    }
    manifest.ports = static_cast<uint32_t>(std::max(1, NumberOf(root, "ports", 1)));
    manifest.pointer_screens = static_cast<uint32_t>(std::max(0, NumberOf(root, "pointer_screens", 0)));
    manifest.state_slots = NumberOf<int32_t>(root, "state_slots", 0);
    if (const auto types = root.find("types"); types != root.end() && types->is_array()) {
        for (const Json& type : *types) {
            manifest.types.push_back(type.is_string() ? Lower(type.get<std::string>()) : std::string());
        }
    }
    if (const auto settings = root.find("settings"); settings != root.end() && settings->is_array()) {
        for (const Json& given : *settings) {
            if (!given.is_object()) {
                continue;
            }
            CoreSetting setting;
            setting.key = TextOf(given, "key");
            if (setting.key.empty()) {
                continue;
            }
            setting.label = TextOf(given, "label");
            setting.kind = NumberOf(given, "kind", 0);
            setting.default_value = TextOf(given, "default");
            setting.low = NumberOf<double>(given, "low", 0);
            setting.high = NumberOf<double>(given, "high", 0);
            setting.step = NumberOf<double>(given, "step", 0);
            setting.flags = static_cast<uint32_t>(NumberOf<double>(given, "flags", 0));
            const auto choices = given.find("choices");
            const auto labels = given.find("choice_labels");
            const std::size_t labelled = labels != given.end() && labels->is_array() ? labels->size() : 0;
            if (choices != given.end() && choices->is_array()) {
                for (std::size_t c = 0; c < choices->size(); ++c) {
                    const Json& choice = (*choices)[c];
                    setting.choices.push_back(choice.is_string() ? choice.get<std::string>() : std::string());
                    const Json* label = c < labelled ? &(*labels)[c] : nullptr;
                    setting.choice_labels.push_back(label != nullptr && label->is_string() ? label->get<std::string>()
                                                                                           : std::string());
                }
            }
            manifest.settings.push_back(std::move(setting));
        }
    }
    if (manifest.key.empty() || manifest.app.empty()) {
        error = "its core.json does not say its console's key and app";
        return false;
    }
    return true;
}

std::string ScriptApiProblem(int script_api, const CoreManifest& core) {
    const std::string system = core.system.empty() ? core.key : core.system;
    if (script_api > core.script_api) {
        return "This game script needs a newer " + system + " core. Update the core in Settings › Cores.";
    }
    if (script_api < core.script_api) {
        return "This game script was written for an older " + system +
               " core. Update the game script in Settings › Game scripts.";
    }
    return {};
}

bool ParsePackedCore(std::string_view text, PackedCore& core, std::string& error) {
    core = {};
    if (!ParseCoreJson(text, core.manifest, error)) {
        return false;
    }
    const Json root = Json::parse(text.begin(), text.end(), nullptr, false);
    core.revision = NumberOf(root, "revision", 0);
    core.upstream_version = TextOf(root, "upstream_version");
    core.min_program = TextOf(root, "min_program");
    core.licence = TextOf(root, "licence");
    core.source_commit = TextOf(root, "source_commit");
    core.source_url = TextOf(root, "source_url");
    core.local = TextOf(root, "source") == "local";
    if (const auto pad = root.find("android_pad"); pad != root.end() && pad->is_array()) {
        for (const Json& bit : *pad) {
            core.android_pad.push_back(bit.is_number_integer() ? static_cast<int>(bit.get<std::int64_t>()) : -1);
        }
        if (core.android_pad.size() != 16 ||
            std::any_of(core.android_pad.begin(), core.android_pad.end(), [](int bit) { return bit < 0 || bit > 63; })) {
            error = "its core.json has an android_pad that is not 16 button bits";
            return false;
        }
    }
    return true;
}

} // namespace Cores
