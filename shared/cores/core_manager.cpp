// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <algorithm>
#include <cstdlib>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>
#include <nlohmann/json.hpp>
#include "core_manager.h"
#include "game_id.h"

namespace Cores {

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

#ifdef _WIN32
constexpr std::string_view CoreSuffix = ".dll";
#else
constexpr std::string_view CoreSuffix = ".so";
#endif

fs::path PathOf(const std::string& utf8) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return fs::u8path(utf8);
#endif
}

std::string Utf8Of(const fs::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

bool EndsWith(std::string_view text, std::string_view end) {
    return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// A core's id has no dot, so a copy left beside a core under another name
// (reader_core_ppsspp.stripped.dll, reader_core_eden.old.so) is not taken for a core of its own.
bool IsCoreFile(const std::string& name) {
    const std::string id = CoreIdOfFile(name);
    return !id.empty() && id.find('.') == std::string::npos && EndsWith(name, CoreSuffix);
}

std::string Clean(const std::string& path) {
    return Utf8Of(PathOf(path).lexically_normal());
}

std::string TextOf(const Json& root, const char* key) {
    const auto found = root.find(key);
    return found != root.end() && found->is_string() ? found->get<std::string>() : std::string();
}

template <typename Number>
Number NumberOf(const Json& root, const char* key, Number fallback) {
    const auto found = root.find(key);
    return found != root.end() && found->is_number() ? found->get<Number>() : fallback;
}

std::vector<std::string> SortedEntries(const fs::path& folder, bool want_folders) {
    std::vector<std::string> names;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        std::error_code kind;
        if (it->is_directory(kind) == want_folders && (want_folders || it->is_regular_file(kind))) {
            names.push_back(Utf8Of(it->path().filename()));
        }
    }
    std::sort(names.begin(), names.end());
    return names;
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
        if (name.size() > suffix.size() && EndsWith(name, suffix)) {
            return name.substr(0, name.size() - suffix.size());
        }
    }
    return {};
}

std::vector<std::string> CoreFolders(const std::string& given, const std::string& program, const std::string& app) {
    std::vector<std::string> folders;
    const auto add = [&folders](const std::string& folder) {
        if (std::find(folders.begin(), folders.end(), folder) == folders.end()) {
            folders.push_back(folder);
        }
    };
    if (!given.empty()) {
        add(given);
    }
    add(program + "/cores");
    add(app + "/cores");
    add(app);
    return folders;
}

std::vector<InstalledCore> FindInstalledCores(const std::vector<std::string>& folders, const std::string& user_data) {
    std::vector<InstalledCore> out;
    std::set<std::string> seen;
    const auto add = [&](const fs::path& file, bool own) {
        const std::string id = CoreIdOfFile(Utf8Of(file.filename()));
        if (id.empty() || !seen.insert(id).second) {
            return;
        }
        out.push_back({id, Utf8Of(file), own});
    };
    for (const std::string& folder : folders) {
        const fs::path dir = PathOf(folder);
        std::error_code error;
        if (!fs::is_directory(dir, error)) {
            continue;
        }
        // A core in the user-data folder is marked, so that removing cores never touches the
        // program's own.
        const bool own = Clean(folder) == Clean(user_data);
        for (const std::string& sub : SortedEntries(dir, true)) {
            if (sub.empty() || sub.front() == '.') {
                continue;
            }
            for (const char* lib : {"", "lib"}) {
                const fs::path file = dir / PathOf(sub) / PathOf(std::string(lib) + "reader_core_" + sub + std::string(CoreSuffix));
                if (fs::is_regular_file(file, error)) {
                    add(file, own);
                    break;
                }
            }
        }
        for (const std::string& name : SortedEntries(dir, false)) {
            if (IsCoreFile(name)) {
                add(dir / PathOf(name), own);
            }
        }
    }
    return out;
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

// ---- The script interface version ----

int ScriptApiOf(std::string_view script) {
    std::size_t at = 0;
    while (at < script.size()) {
        std::size_t end = script.find('\n', at);
        if (end == std::string_view::npos) {
            end = script.size();
        }
        std::string_view line = script.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t' || line.front() == '\r')) {
            line.remove_prefix(1);
        }
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) {
            line.remove_suffix(1);
        }
        if (line.empty() || (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF)) {
            continue; // a blank line, or the byte order mark of an empty first line
        }
        if (line.rfind("--", 0) != 0) {
            break; // the header is the comment lines at the top
        }
        constexpr std::string_view Tag = "-- reader: script_api";
        if (line.rfind(Tag, 0) == 0) {
            const std::string_view rest = line.substr(Tag.size());
            int value = 0;
            bool digits = false;
            for (const char c : rest) {
                if (c >= '0' && c <= '9') {
                    value = value * 10 + (c - '0');
                    digits = true;
                } else if (digits || (c != ' ' && c != '\t')) {
                    break;
                }
            }
            return digits && value > 0 ? value : DefaultScriptApi;
        }
    }
    return DefaultScriptApi;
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

std::string CheckScript(std::string_view script, const CoreManifest& core) {
    return ScriptApiProblem(ScriptApiOf(script), core);
}

// ---- The identified-games cache ----

bool IdentifiedCache::LoadText(std::string_view text) {
    cores.clear();
    const Json root = Json::parse(text.begin(), text.end(), nullptr, false);
    if (!root.is_object()) {
        return false;
    }
    for (const auto& [core, value] : root.items()) {
        if (!value.is_object()) {
            continue;
        }
        Kept kept;
        kept.core_stamp = TextOf(value, "core");
        if (const auto files = value.find("files"); files != value.end() && files->is_object()) {
            for (const auto& [path, entry] : files->items()) {
                if (entry.is_object()) {
                    kept.files[path] = {TextOf(entry, "stamp"), TextOf(entry, "id"), TextOf(entry, "title")};
                }
            }
        }
        cores[core] = std::move(kept);
    }
    return true;
}

bool IdentifiedCache::Load(const std::string& path) {
    std::ifstream in(PathOf(path), std::ios::binary);
    if (!in) {
        cores.clear();
        return false;
    }
    std::stringstream text;
    text << in.rdbuf();
    return LoadText(text.str());
}

std::string IdentifiedCache::Text() const {
    Json root = Json::object();
    for (const auto& [core, kept] : cores) {
        Json files = Json::object();
        for (const auto& [path, entry] : kept.files) {
            files[path] = {{"stamp", entry.stamp}, {"id", entry.id}, {"title", entry.title}};
        }
        root[core] = {{"core", kept.core_stamp}, {"files", std::move(files)}};
    }
    return root.dump(-1, ' ', false, Json::error_handler_t::replace);
}

bool IdentifiedCache::Save(const std::string& path) const {
    // Written beside and moved over, so a program stopped halfway leaves the old file whole.
    const fs::path target = PathOf(path);
    fs::path temporary = target;
    temporary += ".new";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out << Text();
        if (!out.flush()) {
            return false;
        }
    }
    std::error_code error;
    fs::rename(temporary, target, error);
    return !error;
}

std::map<std::string, Identified> IdentifiedCache::FilesOf(const std::string& core, const std::string& core_stamp) const {
    const auto found = cores.find(core);
    if (found == cores.end() || (!core_stamp.empty() && found->second.core_stamp != core_stamp)) {
        return {};
    }
    return found->second.files;
}

std::optional<Identified> IdentifiedCache::Find(const std::string& core, const std::string& canonical,
                                                const std::string& stamp) const {
    const auto found = cores.find(core);
    if (found == cores.end()) {
        return std::nullopt;
    }
    const auto file = found->second.files.find(canonical);
    if (file == found->second.files.end() || (!stamp.empty() && file->second.stamp != stamp)) {
        return std::nullopt;
    }
    return file->second;
}

void IdentifiedCache::Set(const std::string& core, const std::string& core_stamp, std::map<std::string, Identified> files) {
    cores[core] = {core_stamp, std::move(files)};
}

std::string FileStamp(const std::string& path) {
    std::error_code error;
    const fs::path file = PathOf(path);
    const auto size = fs::file_size(file, error);
    if (error) {
        return {};
    }
    const auto written = fs::last_write_time(file, error);
    if (error) {
        return {};
    }
    // Milliseconds since 1970, as Qt's QFileInfo::lastModified gives them, so that a cache
    // written by an older program is still read as the same file.
#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L
    const auto system = std::chrono::time_point_cast<std::chrono::milliseconds>(
        std::chrono::clock_cast<std::chrono::system_clock>(written));
#else
    const auto system = std::chrono::time_point_cast<std::chrono::milliseconds>(fs::file_time_type::clock::to_sys(written));
#endif
    return std::to_string(size) + ":" + std::to_string(system.time_since_epoch().count());
}

// ---- Choosing a game's core ----

std::vector<std::size_t> Candidates(const std::vector<const CoreManifest*>& cores, std::string_view app,
                                    const std::string& path) {
    std::string suffix = Utf8Of(PathOf(path).extension());
    if (!suffix.empty() && suffix.front() == '.') {
        suffix.erase(0, 1);
    }
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < cores.size(); ++i) {
        const CoreManifest& core = *cores[i];
        if (app.empty() ? core.TakesType(suffix) : core.Plays(app)) {
            out.push_back(i);
        }
    }
    return out;
}

std::optional<std::size_t> ChooseCore(const std::vector<const CoreManifest*>& cores, std::string_view app,
                                      const GameFile& file, std::string_view stored, const IdentifiedCache& cache,
                                      const AskCore& ask, ChoiceRules rules) {
    const std::vector<std::size_t> candidates = Candidates(cores, app, file.path);
    if (candidates.empty()) {
        return std::nullopt;
    }
    if (candidates.size() == 1) {
        return candidates.front();
    }
    // 1. The core stored with the game's library entry.
    if (!stored.empty()) {
        for (const std::size_t i : candidates) {
            if (cores[i]->id == stored) {
                return i;
            }
        }
    }
    // 2. The console the file's own header names, with no core loaded.
    if (rules.read_file) {
        if (Identify::Game game; Identify::IdentifyFile(file.path, game) == Identify::Result::Found) {
            for (const std::size_t i : candidates) {
                if (cores[i]->key == game.console) {
                    return i;
                }
            }
        }
    }
    // 3. The core that said it is its game when the games were looked for.
    const std::string& canonical = file.canonical.empty() ? file.path : file.canonical;
    for (const std::size_t i : candidates) {
        const auto known = cache.Find(cores[i]->id, canonical, rules.check_stamp ? file.stamp : std::string());
        if (known && !known->id.empty() && (!rules.check_stamp || !file.stamp.empty())) {
            return i;
        }
    }
    // 4. Each core that can tell, loaded and asked.
    if (ask) {
        for (const std::size_t i : candidates) {
            if (cores[i]->identifies && ask(i)) {
                return i;
            }
        }
    }
    // 5. The first.
    return candidates.front();
}

// ---- Game folders found without being added ----

GamePlaces ThisComputer() {
    GamePlaces places;
#ifdef _WIN32
    if (const wchar_t* profile = _wgetenv(L"USERPROFILE"); profile != nullptr && *profile != 0) {
        places.home = fs::path{profile};
    }
    const DWORD drives = GetLogicalDrives();
    for (int letter = 0; letter < 26; ++letter) {
        if ((drives & (1u << letter)) == 0) {
            continue;
        }
        const std::wstring root{static_cast<wchar_t>(L'A' + letter), L':', L'\\'};
        const UINT type = GetDriveTypeW(root.c_str());
        if (type == DRIVE_FIXED || type == DRIVE_REMOVABLE) {
            places.drives.emplace_back(root);
        }
    }
#else
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != 0) {
        places.home = fs::path{home};
    }
    std::string user;
    if (const char* name = std::getenv("USER"); name != nullptr) {
        user = name;
    }
    if (!user.empty()) {
        places.media.emplace_back(fs::path{"/run/media"} / user);
        places.media.emplace_back(fs::path{"/media"} / user);
    }
    places.media.emplace_back("/run/media"); // SteamOS mounts cards here by their label
    places.fixed.emplace_back("/userdata/roms");
#endif
    return places;
}

std::vector<fs::path> GameFolderCandidates(const GamePlaces& places) {
    std::vector<fs::path> out;
    const auto front_ends = [&out](const fs::path& base, bool home) {
        out.push_back(base / "Games");
        out.push_back(base / "Emulation" / "roms"); // EmuDeck
        out.push_back(base / "retrodeck" / "roms"); // RetroDECK
        if (home) {
            out.push_back(base / "ROMs"); // ES-DE
        }
    };
    if (!places.home.empty()) {
        front_ends(places.home, true);
    }
    for (const fs::path& drive : places.drives) {
        front_ends(drive, false);
    }
    for (const fs::path& media : places.media) {
        std::error_code error;
        std::vector<fs::path> mounts;
        for (const auto& entry : fs::directory_iterator{media, error}) {
            std::error_code is_error;
            if (entry.is_directory(is_error)) {
                mounts.push_back(entry.path());
            }
        }
        std::sort(mounts.begin(), mounts.end());
        for (const fs::path& mount : mounts) {
            front_ends(mount, false);
        }
    }
    for (const fs::path& folder : places.fixed) {
        out.push_back(folder);
    }
    return out;
}

std::vector<fs::path> FoundGameFolders(const GamePlaces& places) {
    std::vector<fs::path> out;
    std::set<fs::path> seen;
    for (const fs::path& candidate : GameFolderCandidates(places)) {
        std::error_code error;
        if (!fs::is_directory(candidate, error)) {
            continue;
        }
        const fs::path canonical = fs::canonical(candidate, error);
        if (error || !seen.insert(canonical).second) {
            continue;
        }
        out.push_back(candidate);
    }
    return out;
}

} // namespace Cores
