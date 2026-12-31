// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "library/scan_rules.h"

#include <algorithm>
#include <utility>
#include "text/unicode.h"

namespace Library {

namespace {

using Types = std::vector<std::string>;

const std::vector<std::pair<std::string, Types>>& Table() {
    static const std::vector<std::pair<std::string, Types>> table{
        {"ps1", {"bin", "img", "iso", "mdf", "cue", "chd", "m3u", "pbp"}},
        {"ps2", {"bin", "img", "iso", "mdf", "chd", "cso", "m3u"}},
        {"psp", {"iso", "cso", "pbp", "chd"}},
        {"dc", {"gdi", "cdi", "cue", "chd", "m3u"}},
        {"3ds", {"3ds", "cci", "cxi", "zcci", "cia", "app"}},
        {"nds", {"nds"}},
        {"psvita", {"vpk", "zip"}},
        {"system4", {"ain"}},
        {"bgi", {"exe"}},
        {"lucifen", {"exe"}},
        {"kirikiri", {"exe"}},
        {"nscripter", {"exe"}},
        {"catsystem2", {"exe"}},
        {"siglus", {"exe"}},
        {"pc98", {"hdi", "nhd", "thd", "hdn", "d88", "88d", "d98", "98d", "fdi", "xdf", "hdm", "nfd", "dcp", "dcu", "tfd", "2hd",
                  "fdd", "m3u"}},
    };
    return table;
}

} // namespace

const std::vector<std::string>& ConsolesWithoutCore() {
    static const std::vector<std::string> consoles = [] {
        std::vector<std::string> keys;
        for (const auto& [key, types] : Table()) {
            keys.push_back(key);
        }
        return keys;
    }();
    return consoles;
}

const std::vector<std::string>& GameTypes(std::string_view console) {
    static const Types none;
    for (const auto& [key, types] : Table()) {
        if (key == console) {
            return types;
        }
    }
    return none;
}

bool OnMissingDrive(std::string_view path, const std::vector<std::string>& folders,
                    const std::function<bool(const std::string&)>& exists) {
    return std::any_of(folders.begin(), folders.end(), [&](const std::string& given) {
        std::string folder = given;
        while (!folder.empty() && folder.back() == '/') {
            folder.pop_back();
        }
        if (folder.empty() || path.size() <= folder.size() || path.substr(0, folder.size()) != folder || path[folder.size()] != '/') {
            return false;
        }
        const std::size_t slash = folder.rfind('/');
        if (slash == std::string::npos) {
            return !exists(folder + '/'); // a whole drive ("E:")
        }
        // "E:/" is the drive itself, where "E:" is the folder the program last used on it.
        const std::string above = folder.substr(0, slash + (slash > 0 && folder[slash - 1] == ':' ? 1 : 0));
        return !exists(folder) && !above.empty() && !exists(above);
    });
}

std::string FileType(std::string_view path) {
    const std::string_view name = path.substr(path.rfind('/') + 1);
    const std::size_t dot = name.rfind('.');
    return dot == std::string_view::npos ? std::string() : Text::Lower(name.substr(dot + 1));
}

std::vector<std::string> SheetsFor(std::string_view path, const std::vector<std::string>& types) {
    if (FileType(path) != "bin" || std::find(types.begin(), types.end(), "cue") == types.end()) {
        return {};
    }
    const std::string base(path.substr(0, path.size() - 3));
    return {base + "cue", base + "CUE"};
}

} // namespace Library
