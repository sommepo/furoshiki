// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstddef>
#include <cstdio>
#include "core_json.h"

namespace Home {

namespace {

std::string Text(const char* text) {
    std::string out = "\"";
    for (const char* at = text != nullptr ? text : ""; *at != '\0'; ++at) {
        const auto c = static_cast<unsigned char>(*at);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += *at;
        } else if (c < 0x20) {
            char escaped[8];
            std::snprintf(escaped, sizeof(escaped), "\\u%04x", c);
            out += escaped;
        } else {
            out += *at;
        }
    }
    return out + "\"";
}

std::string Number(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.6g", value);
    return text;
}

template <typename Struct>
bool Reaches(const Struct& value, std::size_t end_of_field) {
    return value.struct_size >= end_of_field;
}
#define CORE_JSON_END_OF(type, field) (offsetof(type, field) + sizeof(type::field))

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
    for (const char* suffix : {".dll", ".so", ".dylib"}) {
        const std::string end = suffix;
        if (name.size() > end.size() && name.compare(name.size() - end.size(), end.size(), end) == 0) {
            return name.substr(0, name.size() - end.size());
        }
    }
    return {};
}

std::string CoreJson(const Core& core, const std::string& id) {
    const reader_core_info& info = *core.info;
    const reader_core_api& api = *core.api;
    const bool extended = Reaches(info, CORE_JSON_END_OF(reader_core_info, setting_flags));
    std::string json = "{\"format\":" + std::to_string(CoreJsonFormat) + ",\"id\":" + Text(id.c_str()) +
                       ",\"key\":" + Text(info.key) + ",\"name\":" + Text(info.name) +
                       ",\"version\":" + Text(info.version) + ",\"system\":" + Text(info.system) +
                       ",\"short\":" + Text(info.short_name) + ",\"app\":" + Text(info.app_key) +
                       ",\"app_name\":" + Text(info.app_name) +
                       ",\"api_version\":" + std::to_string(info.api_version) +
                       ",\"features\":" + std::to_string(Features(info)) +
                       ",\"identifies\":" + (READER_CORE_HAS_FIELD(api, identify) ? "true" : "false") +
                       ",\"game_id\":" + Text(info.game_id_pattern) +
                       ",\"script_index_url\":" + Text(info.script_index_url);
    if (extended) {
        json += ",\"ports\":" + std::to_string(info.port_count > 0 ? info.port_count : 1) +
                ",\"pointer_screens\":" + std::to_string(info.pointer_screens) +
                ",\"state_slots\":" + std::to_string(info.state_slots);
    }
    json += ",\"types\":[";
    for (uint32_t i = 0; info.file_types != nullptr && i < info.file_type_count; ++i) {
        json += (i != 0 ? "," : "") + Text(info.file_types[i]);
    }
    json += "],\"settings\":[";
    const bool labelled = Reaches(info, CORE_JSON_END_OF(reader_core_info, setting_choice_labels)) &&
                          info.setting_choice_labels != nullptr;
    for (uint32_t i = 0; info.settings != nullptr && i < info.setting_count; ++i) {
        const reader_core_setting& setting = info.settings[i];
        json += (i != 0 ? ",{" : "{");
        json += "\"key\":" + Text(setting.key) + ",\"label\":" + Text(setting.label) +
                ",\"kind\":" + std::to_string(setting.kind) + ",\"default\":" + Text(setting.default_value) +
                ",\"low\":" + Number(setting.low) + ",\"high\":" + Number(setting.high) +
                ",\"step\":" + Number(setting.step) + ",\"choices\":[";
        for (uint32_t choice = 0; setting.choices != nullptr && choice < setting.choice_count; ++choice) {
            json += (choice != 0 ? "," : "") + Text(setting.choices[choice]);
        }
        json += "]";
        const char* const* names = labelled ? info.setting_choice_labels[i] : nullptr;
        if (names != nullptr) {
            // A null name: the page shows the choice itself.
            json += ",\"choice_labels\":[";
            for (uint32_t choice = 0; choice < setting.choice_count; ++choice) {
                json += (choice != 0 ? "," : "") + Text(names[choice] != nullptr ? names[choice] : "");
            }
            json += "]";
        }
        if (extended && info.setting_flags != nullptr && info.setting_flags[i] != 0) {
            json += ",\"flags\":" + std::to_string(info.setting_flags[i]);
        }
        json += "}";
    }
    json += "]}";
    return json;
}

} // namespace Home
