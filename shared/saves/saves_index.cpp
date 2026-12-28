// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "saves_index.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <map>
#include <system_error>

namespace fs = std::filesystem;

namespace Saves {
namespace {

int64_t MillisOf(const fs::file_time_type& time) {
    // file_clock's epoch is not 1970 everywhere. The two epochs are whole seconds apart, so the
    // distance is rounded to seconds: the clocks are read one after the other, and the moment
    // between would otherwise give one file's time as two different milliseconds.
    const auto now_file = fs::file_time_type::clock::now().time_since_epoch();
    const auto now_system = std::chrono::system_clock::now().time_since_epoch();
    const auto apart = std::chrono::round<std::chrono::seconds>(now_system - now_file);
    return std::chrono::floor<std::chrono::milliseconds>(time.time_since_epoch() + apart).count();
}

bool EndsWith(std::string_view text, std::string_view end) {
    return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}

bool AllDigits(std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

/// A slot's number in a state's file name: digits, and few enough to be a number.
bool IsSlot(std::string_view text) {
    return AllDigits(text) && text.size() <= 6;
}

bool AllHex(std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

std::string Upper(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string NameOf(const fs::path& path) {
    const auto u8 = path.filename().u8string();
    return std::string(u8.begin(), u8.end());
}

/// Adds a file's or a folder's size, file count and newest time to a save.
void Measure(const fs::path& path, GameSave& save) {
    std::error_code error;
    auto add = [&save](const fs::directory_entry& entry) {
        std::error_code e;
        if (!entry.is_regular_file(e)) {
            return;
        }
        save.files++;
        save.bytes += static_cast<int64_t>(entry.file_size(e));
        const auto when = entry.last_write_time(e);
        if (!e) {
            save.saved_ms = std::max(save.saved_ms, MillisOf(when));
        }
    };
    if (fs::is_directory(path, error)) {
        for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, error), end;
             !error && it != end; it.increment(error)) {
            add(*it);
        }
    } else if (fs::is_regular_file(path, error)) {
        add(fs::directory_entry(path, error));
    }
}

/// Each folder and file right in `folder`, but the ones a core or the system keeps for itself.
std::vector<fs::path> Children(const fs::path& folder, bool folders_only) {
    std::vector<fs::path> out;
    std::error_code error;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error)) {
        const std::string name = NameOf(it->path());
        if (name.empty() || name[0] == '.') {
            continue;
        }
        std::error_code e;
        const bool directory = it->is_directory(e);
        if (folders_only && !directory) {
            continue;
        }
        out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

void Add(std::map<std::string, GameSave>& by_game, const std::string& game, const std::string& kind, const fs::path& path) {
    if (game.empty()) {
        return;
    }
    GameSave& save = by_game[game];
    save.game = game;
    save.kind = kind;
    save.paths.push_back(path);
    Measure(path, save);
}

}  // namespace

std::string FileName(std::string_view path) {
    const auto slash = path.find_last_of("/\\");
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

bool ReadStateName(std::string_view name, std::string& game, int& slot) {
    State state;
    if (!ReadStateName(name, state)) {
        return false;
    }
    game = state.game;
    slot = state.slot;
    return true;
}

bool ReadStateName(std::string_view name, State& state) {
    state.id.clear();
    state.edition.clear();
    // PCSX2 and ARMSX2: "SLPM-66302 (7800DC84).01.p2s" (the program's resume is slot 99).
    if (EndsWith(name, ".p2s")) {
        const std::string_view stem = name.substr(0, name.size() - 4);
        const auto dot = stem.rfind('.');
        const auto bracket = stem.rfind(" (");
        if (dot == std::string_view::npos || bracket == std::string_view::npos || bracket > dot) {
            return false;
        }
        const std::string_view number = stem.substr(dot + 1);
        if (!IsSlot(number)) {
            return false; // "resume" and the like: PCSX2's own, not a slot of the program's
        }
        state.game = std::string(stem.substr(0, bracket));
        // The disc's checksum between the brackets.
        const std::string_view inside = stem.substr(bracket + 2, dot - bracket - 2);
        if (!inside.empty() && inside.back() == ')' && AllHex(inside.substr(0, inside.size() - 1))) {
            state.edition = Upper(std::string(inside.substr(0, inside.size() - 1)));
        }
        state.slot = std::stoi(std::string(number));
        return !state.game.empty();
    }
    // The cores made from a libretro build: "<the game's file name>.id-<ID>.<slot>.state", and
    // before the ID was added "<the game's file name>.<slot>.state".
    if (EndsWith(name, ".state")) {
        std::string_view stem = name.substr(0, name.size() - 6);
        const auto dot = stem.rfind('.');
        if (dot == std::string_view::npos || !IsSlot(stem.substr(dot + 1))) {
            return false;
        }
        state.slot = std::stoi(std::string(stem.substr(dot + 1)));
        stem = stem.substr(0, dot);
        if (const auto mark = stem.rfind(".id-"); mark != std::string_view::npos && mark > 0) {
            const std::string_view id = stem.substr(mark + 4);
            if (!id.empty() && id.find('.') == std::string_view::npos) {
                state.id = std::string(id);
                stem = stem.substr(0, mark);
            }
        }
        state.game = std::string(stem);
        return !state.game.empty();
    }
    // Station (DuckStation): "<serial>_<slot>.sav".
    if (EndsWith(name, ".sav")) {
        const std::string_view stem = name.substr(0, name.size() - 4);
        const auto under = stem.rfind('_');
        if (under == std::string_view::npos || !IsSlot(stem.substr(under + 1))) {
            return false;
        }
        state.game = std::string(stem.substr(0, under));
        state.slot = std::stoi(std::string(stem.substr(under + 1)));
        return !state.game.empty() && state.game != "console";
    }
    return false;
}

std::string StateName(std::string_view game_file, std::string_view id, int slot) {
    std::string name(game_file);
    std::string safe;
    for (const char c : id) {
        const bool kept = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        safe += kept || c == '.' || c == '_' || c == '-' ? c : '_';
    }
    if (!safe.empty()) {
        name += ".id-" + safe;
    }
    return name + "." + std::to_string(slot) + ".state";
}

int AdoptOldStates(const fs::path& states, std::string_view game_file, std::string_view id) {
    if (game_file.empty() || id.empty()) {
        return 0;
    }
    int renamed = 0;
    for (const State& state : ListStates(states)) {
        if (!state.id.empty() || state.game != game_file || NameOf(state.file) != StateName(game_file, {}, state.slot)) {
            continue;
        }
        const std::string name = StateName(game_file, id, state.slot);
        const fs::path to = state.file.parent_path() / fs::path(std::u8string(name.begin(), name.end()));
        std::error_code error;
        if (fs::exists(to, error)) {
            continue;
        }
        fs::rename(state.file, to, error);
        renamed += error ? 0 : 1;
    }
    return renamed;
}

std::vector<State> ListStates(const fs::path& states) {
    std::vector<State> out;
    std::error_code error;
    for (fs::directory_iterator it(states, fs::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error)) {
        std::error_code e;
        if (!it->is_regular_file(e)) {
            continue;
        }
        State state;
        if (!ReadStateName(NameOf(it->path()), state)) {
            continue;
        }
        state.file = it->path();
        state.bytes = static_cast<int64_t>(it->file_size(e));
        const auto when = it->last_write_time(e);
        state.saved_ms = e ? 0 : MillisOf(when);
        out.push_back(std::move(state));
    }
    std::sort(out.begin(), out.end(), [](const State& a, const State& b) {
        return a.saved_ms != b.saved_ms ? a.saved_ms > b.saved_ms : a.file < b.file;
    });
    return out;
}

std::vector<GameSave> ListSaves(std::string_view console, const fs::path& saves) {
    std::map<std::string, GameSave> by_game;
    if (console == "psp") {
        // PSP/SAVEDATA: a folder a save, named by the game's ID and the save's own name
        // ("ULJM05887DATA00", "ULJS00219SYSTEM").
        for (const fs::path& folder : Children(saves, true)) {
            const std::string name = NameOf(folder);
            Add(by_game, Upper(name.substr(0, std::min<size_t>(9, name.size()))), "Save data", folder);
        }
    } else if (console == "3ds") {
        // The SD card's title folder: title/<high>/<low>/data, the game's title ID in two halves.
        fs::path title = saves;
        std::error_code error;
        if (NameOf(title) != "title" && fs::is_directory(title / "title", error)) {
            title /= "title";
        }
        for (const fs::path& high : Children(title, true)) {
            for (const fs::path& low : Children(high, true)) {
                if (AllHex(NameOf(high)) && AllHex(NameOf(low))) {
                    Add(by_game, Upper(NameOf(high) + NameOf(low)), "Save data", low);
                }
            }
        }
    } else if (console == "switch") {
        // Eden's NAND: user/save/<0>/<user>/<title ID>; each title's folder is its save.
        fs::path save = saves;
        std::error_code error;
        if (fs::is_directory(save / "user" / "save", error)) {
            save = save / "user" / "save";
        }
        for (const fs::path& zero : Children(save, true)) {
            for (const fs::path& user : Children(zero, true)) {
                for (const fs::path& title : Children(user, true)) {
                    const std::string name = NameOf(title);
                    if (name.size() == 16 && AllHex(name)) {
                        Add(by_game, Upper(name), "Save data", title);
                    }
                }
            }
        }
    } else if (console == "system4" || console == "pc") {
        for (const fs::path& folder : Children(saves, true)) {
            Add(by_game, NameOf(folder), "Save folder", folder);
        }
    } else if (console == "lucifen") {
        for (const fs::path& folder : Children(saves / "Lucifen", true)) {
            Add(by_game, NameOf(folder), "Save folder", folder);
        }
    } else if (console == "catsystem2") {
        for (const fs::path& folder : Children(saves / "CatSystem2", true)) {
            if (NameOf(folder).starts_with("CS2_")) { // the engine's fonts are beside the games' folders
                Add(by_game, NameOf(folder), "Save folder", folder);
            }
        }
    } else if (console == "siglus") {
        for (const fs::path& folder : Children(saves / "Siglus", true)) {
            Add(by_game, NameOf(folder), "Save folder", folder);
        }
    } else if (console == "nscripter") {
        for (const fs::path& folder : Children(saves / "NScripter", true)) {
            Add(by_game, NameOf(folder), "Save folder", folder);
        }
    } else if (console == "bgi") {
        fs::path games = saves;
        std::error_code error;
        if (fs::is_directory(games / "OpenBGI" / "games", error)) {
            games = games / "OpenBGI" / "games";
        }
        for (const fs::path& folder : Children(games, true)) {
            Add(by_game, NameOf(folder), "Save folder", folder);
        }
    } else {
        // A folder a game, named by its serial or product number: the PlayStations' memory cards,
        // the Dreamcast's memory units, the Vita's savedata; a DS game's save is a file beside its
        // name.
        const std::string kind = console == "ps1" || console == "ps2" ? "Memory card"
                                 : console == "dc"                    ? "Memory unit"
                                                                      : "Save data";
        for (const fs::path& child : Children(saves, false)) {
            std::error_code error;
            if (fs::is_directory(child, error)) {
                Add(by_game, NameOf(child), kind, child);
            } else {
                std::string name = NameOf(child);
                const auto dot = name.rfind('.');
                if (dot != std::string::npos && dot > 0) {
                    name = name.substr(0, dot);
                }
                Add(by_game, name, kind, child);
            }
        }
    }
    std::vector<GameSave> out;
    for (auto& [game, save] : by_game) {
        if (save.files > 0) {
            out.push_back(std::move(save));
        }
    }
    std::sort(out.begin(), out.end(), [](const GameSave& a, const GameSave& b) {
        return a.saved_ms != b.saved_ms ? a.saved_ms > b.saved_ms : a.game < b.game;
    });
    return out;
}

namespace {

std::string Quoted(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                static const char* hex = "0123456789abcdef";
                out += "\\u00";
                out += hex[(c >> 4) & 0xF];
                out += hex[c & 0xF];
            } else {
                out += c;
            }
        }
    }
    return out + "\"";
}

std::string PathText(const fs::path& path) {
    const auto u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

}  // namespace

std::string StatesJson(const std::vector<State>& states) {
    std::string out = "[";
    for (size_t i = 0; i < states.size(); ++i) {
        const State& s = states[i];
        out += (i ? "," : "") + std::string("{\"file\":") + Quoted(PathText(s.file)) + ",\"game\":" + Quoted(s.game) +
               ",\"id\":" + Quoted(s.id) + ",\"edition\":" + Quoted(s.edition) + ",\"slot\":" + std::to_string(s.slot) + ",\"bytes\":" + std::to_string(s.bytes) +
               ",\"saved_ms\":" + std::to_string(s.saved_ms) + "}";
    }
    return out + "]";
}

std::string SavesJson(const std::vector<GameSave>& saves) {
    std::string out = "[";
    for (size_t i = 0; i < saves.size(); ++i) {
        const GameSave& s = saves[i];
        std::string paths = "[";
        for (size_t p = 0; p < s.paths.size(); ++p) {
            paths += (p ? "," : "") + Quoted(PathText(s.paths[p]));
        }
        paths += "]";
        out += (i ? "," : "") + std::string("{\"game\":") + Quoted(s.game) + ",\"kind\":" + Quoted(s.kind) +
               ",\"paths\":" + paths + ",\"files\":" + std::to_string(s.files) + ",\"bytes\":" + std::to_string(s.bytes) +
               ",\"saved_ms\":" + std::to_string(s.saved_ms) + "}";
    }
    return out + "]";
}

int NewerFiles(const fs::path& from, const fs::path& to,
               const std::function<std::optional<std::string>(const std::string&)>& place) {
    int newer = 0;
    std::error_code error;
    for (fs::recursive_directory_iterator it(from, fs::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error)) {
        std::error_code failed;
        if (!it->is_regular_file(failed)) {
            continue;
        }
        fs::path relative = it->path().lexically_relative(from);
        if (place) {
            const std::u8string name = relative.generic_u8string();
            const std::optional<std::string> placed = place(std::string(name.begin(), name.end()));
            if (!placed) {
                continue;
            }
            relative = fs::path(std::u8string(placed->begin(), placed->end()));
        }
        const fs::path other = to / relative;
        if (!fs::is_regular_file(other, failed)) {
            continue;
        }
        const auto here = fs::last_write_time(it->path(), failed);
        if (failed) {
            continue;
        }
        const auto there = fs::last_write_time(other, failed);
        // Two seconds: how coarse a file's time is on a FAT card.
        if (!failed && here > there + std::chrono::seconds(2)) {
            ++newer;
        }
    }
    return newer;
}

int64_t NewestSave(const std::vector<SaveSpot>& spots) {
    int64_t newest = 0;
    const auto add = [&newest](const fs::path& path) {
        GameSave measured;
        Measure(path, measured);
        newest = std::max(newest, measured.saved_ms);
    };
    for (const SaveSpot& spot : spots) {
        if (spot.kind != SaveSpot::Prefix) {
            add(spot.path);
            continue;
        }
        std::error_code error;
        for (fs::directory_iterator it(spot.path, fs::directory_options::skip_permission_denied, error), end;
             !error && it != end; it.increment(error)) {
            const std::string name = NameOf(it->path());
            if (name.size() >= spot.label.size() && name.compare(0, spot.label.size(), spot.label) == 0) {
                add(it->path());
            }
        }
    }
    return newest;
}

SaveSpot DsSave(const fs::path& saves, std::string_view game_path) {
#ifdef _WIN32
    const std::size_t slash = game_path.find_last_of("/\\");
#else
    const std::size_t slash = game_path.find_last_of('/');
#endif
    // The core keeps the name in 256 bytes and then takes the ending off (src/libretro/libretro.cpp).
    std::string name(slash == std::string_view::npos ? game_path : game_path.substr(slash + 1));
    name.resize(std::min<std::size_t>(name.size(), 255));
    if (const std::size_t dot = name.rfind('.'); dot != std::string::npos) {
        name.resize(dot);
    }
    name += ".sav";
    return {SaveSpot::File, "", saves / fs::path(std::u8string(name.begin(), name.end()))};
}

Resume DecideResume(const ResumeFacts& facts) {
    if (!facts.state) {
        return Resume::None;
    }
    // Notes of versions before 0.8 can hold the time one millisecond off (MillisOf). Two seconds:
    // how coarse a file's time is on a FAT card.
    const bool same_saves = facts.note_measured ? std::abs(facts.note_saves_ms - facts.saves_ms) <= 1
                                                : facts.saves_ms <= facts.note_saved_ms + 2000;
    if (!facts.note || facts.note_path != facts.game_path || !same_saves) {
        return Resume::Manual;
    }
    return Resume::Offer;
}

}  // namespace Saves
