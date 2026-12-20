// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Games that another program plays in its own window (a console's emulator, a program of the
// system's). The core says which files are its games, and starts and ends them with a script of the
// system's: `external/start SYSTEM FILE` beside the core (FUROSHIKI_EXTERNAL_START names another).
// The script runs for as long as the game does; on SIGTERM it ends the game, and what is
// left of its processes a while after is killed. SYSTEM is the name of the folder the game is in
// under a folder named "roms", else the console's own. `external/ignore.txt` beside the core
// lists files (names, or whole paths) and game IDs that are not its games, one to a line.
// One module for each console, chosen by READER_EXTERNAL_CONSOLE (an entry of Consoles below).

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "reader_core.h"

extern char** environ;

namespace {

namespace fs = std::filesystem;

enum class Kind { Wii, GameCube, Ps3, Xbox, Program };

struct Console {
    const char* key;
    const char* name;
    const char* system; ///< As the program shows it
    const char* short_name;
    const char* folder; ///< The system's name where the game's folder does not say one
    const char* id_pattern;
    Kind kind;
    float width, height;
    std::array<const char*, 8> types;
};

constexpr Console Consoles[] = {
    {"wii", "Dolphin", "Nintendo Wii", "WII", "wii", "[A-Z0-9]{6}", Kind::Wii, 854, 480, {"rvz", "iso", "wbfs"}},
    {"gc", "Dolphin", "Nintendo GameCube", "GC", "gamecube", "[A-Z0-9]{6}", Kind::GameCube, 640, 480, {"rvz", "iso", "gcm", "m3u"}},
    {"ps3", "RPCS3", "PlayStation 3", "PS3", "ps3", "[A-Z]{4}[0-9]{5}", Kind::Ps3, 1280, 720, {"sfo", "iso"}},
    {"xbox", "xemu", "Xbox", "XBOX", "xbox", "XBOX-[0-9A-F]{8}", Kind::Xbox, 640, 480, {"iso"}},
    {"app", "Programs", "Programs", "APP", "ports", "PORT-[0-9A-F]{8}", Kind::Program, 1280, 720,
     {"sh", "steam", "moonlight", "flatpak", "sdlpop", "odc", "pygame"}},
};
constexpr const Console& This = Consoles[READER_EXTERNAL_CONSOLE];

const reader_core_host* host = nullptr;
std::string data_folder;

void Log(uint32_t level, const std::string& message) {
    if (host != nullptr && host->log != nullptr) {
        host->log(host->user, level, message.c_str());
    }
}

/// The folder this module is in.
fs::path CoreFolder() {
    Dl_info info{};
    static const int here = 0;
    if (dladdr(&here, &info) != 0 && info.dli_fname != nullptr) {
        std::error_code error;
        const fs::path file = fs::absolute(info.dli_fname, error);
        return file.parent_path();
    }
    return {};
}

// ---- Which game a file is ----

std::string Read(std::ifstream& in, uint64_t at, size_t size) {
    std::string bytes(size, '\0');
    in.clear();
    in.seekg(static_cast<std::streamoff>(at));
    in.read(bytes.data(), static_cast<std::streamsize>(size));
    bytes.resize(static_cast<size_t>(std::max<std::streamsize>(0, in.gcount())));
    return bytes;
}

uint32_t Little(const std::string& bytes, size_t at) {
    uint32_t value = 0;
    for (size_t i = 0; i < 4; ++i) {
        value |= at + i < bytes.size() ? static_cast<uint32_t>(static_cast<uint8_t>(bytes[at + i])) << (8 * i) : 0;
    }
    return value;
}

uint32_t Big(const std::string& bytes, size_t at) {
    return __builtin_bswap32(Little(bytes, at));
}

/// A file's own name without what a dump's name says in brackets.
std::string NameOf(const fs::path& file) {
    std::string title = file.stem().string();
    for (const char* open : {" (", " ["}) {
        if (const size_t at = title.find(open); at != std::string::npos && at > 0) {
            title.resize(at);
        }
    }
    return title;
}

/// A text as a number that stays the same from one run to the next (FNV-1a).
std::string NumberOf(const std::string& text) {
    uint32_t value = 2166136261u;
    for (const char c : text) {
        value = (value ^ static_cast<uint8_t>(c)) * 16777619u;
    }
    char out[9];
    std::snprintf(out, sizeof(out), "%08X", value);
    return out;
}

std::string LowerType(const fs::path& file) {
    std::string type = file.extension().string();
    std::transform(type.begin(), type.end(), type.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return type;
}

/// The discs an .m3u names, each as a whole path.
std::vector<fs::path> Discs(const fs::path& list) {
    std::vector<fs::path> discs;
    std::ifstream in(list);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (!line.empty() && line.front() != '#') {
            discs.push_back((list.parent_path() / line).lexically_normal());
        }
    }
    return discs;
}

/// Whether a list beside the file (or in the folder above it) names it: the list is the game then.
bool InAList(const fs::path& file) {
    for (const fs::path& folder : {file.parent_path(), file.parent_path().parent_path()}) {
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(folder, error)) {
            if (LowerType(entry.path()) == ".m3u") {
                const auto discs = Discs(entry.path());
                if (std::find(discs.begin(), discs.end(), file.lexically_normal()) != discs.end()) {
                    return true;
                }
            }
        }
    }
    return false;
}

/// A GameCube or Wii disc's header: in an .rvz it is kept plainly at 0x58, in a .wbfs at 0x200.
bool IdentifyDisc(const fs::path& file, std::string& id) {
    std::ifstream in(file, std::ios::binary);
    const std::string type = LowerType(file);
    const std::string start = Read(in, 0, 4);
    const uint64_t at = start == "RVZ\x01" || start == "WIA\x01" ? 0x58 : start == "WBFS" ? 0x200 : 0;
    const std::string header = Read(in, at, 0x80);
    const uint32_t wanted = This.kind == Kind::Wii ? 0x5D1C9EA3u : 0xC2339F3Du;
    if (header.size() < 0x80 || Big(header, This.kind == Kind::Wii ? 0x18 : 0x1C) != wanted) {
        return false;
    }
    id = header.substr(0, 6);
    return std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isdigit(c) || (c >= 'A' && c <= 'Z'); });
}

/// A PARAM.SFO's value.
std::string Parameter(const std::string& sfo, const std::string& key) {
    if (sfo.size() < 20 || sfo.compare(0, 4, std::string("\0PSF", 4)) != 0) {
        return {};
    }
    const uint32_t keys = Little(sfo, 8), values = Little(sfo, 12), count = std::min(Little(sfo, 16), 256u);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t entry = 20 + i * 16;
        const uint32_t name = Little(sfo, entry) & 0xFFFF;
        const uint64_t name_at = static_cast<uint64_t>(keys) + name, value_at = static_cast<uint64_t>(values) + Little(sfo, entry + 12);
        if (name_at < sfo.size() && value_at < sfo.size() && key == sfo.c_str() + name_at) {
            return std::string(sfo.c_str() + value_at, strnlen(sfo.c_str() + value_at, sfo.size() - value_at));
        }
    }
    return {};
}

/// The game folder (X.ps3) a PS3_GAME/PARAM.SFO is in, or nothing.
fs::path Ps3Folder(const fs::path& sfo) {
    const fs::path inside = sfo.parent_path();
    return sfo.filename() == "PARAM.SFO" && inside.filename() == "PS3_GAME" ? inside.parent_path() : fs::path();
}

bool IdentifyFile(const fs::path& file, std::string& id, std::string& title) {
    title = NameOf(file);
    const std::string type = LowerType(file);
    std::error_code error;
    switch (This.kind) {
    case Kind::Wii:
    case Kind::GameCube: {
        if (type == ".m3u") {
            const auto discs = Discs(file);
            return !discs.empty() && fs::is_regular_file(discs.front(), error) && IdentifyDisc(discs.front(), id);
        }
        return IdentifyDisc(file, id) && !InAList(file);
    }
    case Kind::Ps3: {
        std::ifstream in(file, std::ios::binary);
        if (type == ".iso") {
            const std::string header = Read(in, 0x800, 0x20);
            if (header.compare(0, 12, "PlayStation3") != 0) {
                return false;
            }
            id = header.substr(0x10);
        } else {
            const fs::path folder = Ps3Folder(file);
            if (folder.empty()) {
                return false;
            }
            const std::string sfo = Read(in, 0, 1 << 16);
            id = Parameter(sfo, "TITLE_ID");
            const std::string said = Parameter(sfo, "TITLE");
            title = said.empty() ? NameOf(folder) : said;
            std::replace(title.begin(), title.end(), '\n', ' ');
        }
        id.erase(std::remove_if(id.begin(), id.end(), [](unsigned char c) { return !std::isalnum(c); }), id.end());
        id.resize(std::min<size_t>(id.size(), 9));
        return id.size() == 9;
    }
    case Kind::Xbox: {
        // The disc's file system, at its start or after the video partition; its default.xbe has
        // the title's number and name.
        std::ifstream in(file, std::ios::binary);
        for (const uint64_t base : {uint64_t{0}, uint64_t{0x18300000}, uint64_t{0xFD90000}, uint64_t{0x2080000}}) {
            const std::string volume = Read(in, base + 0x10000, 0x20);
            if (volume.compare(0, 20, "MICROSOFT*XBOX*MEDIA") != 0) {
                continue;
            }
            const uint64_t root = base + static_cast<uint64_t>(Little(volume, 0x14)) * 2048;
            const std::string entries = Read(in, root, std::min(Little(volume, 0x18), 1u << 20));
            std::vector<size_t> next{0};
            for (int steps = 0; !next.empty() && steps < 4096; ++steps) {
                const size_t at = next.back();
                next.pop_back();
                if (at + 14 > entries.size()) {
                    continue;
                }
                const uint32_t sides = Little(entries, at);
                for (const size_t side : {static_cast<size_t>(sides & 0xFFFF) * 4, static_cast<size_t>(sides >> 16) * 4}) {
                    if (side != 0 && side != 0xFFFF * 4) {
                        next.push_back(side);
                    }
                }
                std::string name = entries.substr(at + 14, static_cast<uint8_t>(entries[at + 13]));
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (name != "default.xbe") {
                    continue;
                }
                const uint64_t xbe = base + static_cast<uint64_t>(Little(entries, at + 4)) * 2048;
                const std::string head = Read(in, xbe, 0x120);
                if (head.compare(0, 4, "XBEH") != 0) {
                    return false;
                }
                const std::string certificate = Read(in, xbe + Little(head, 0x118) - Little(head, 0x104), 0x5C);
                char text[9];
                std::snprintf(text, sizeof(text), "%08X", Little(certificate, 8));
                id = std::string("XBOX-") + text;
                return certificate.size() == 0x5C;
            }
            return false;
        }
        return false;
    }
    case Kind::Program: {
        // Only what stands in a folder of games: a script elsewhere is no game.
        const std::string path = file.string();
        const size_t roms = path.find("/roms/");
        if (roms == std::string::npos) {
            return false;
        }
        id = "PORT-" + NumberOf(path.substr(roms));
        return true;
    }
    }
    return false;
}

bool Ignored(const fs::path& file, const std::string& id) {
    std::ifstream in(CoreFolder() / "external" / "ignore.txt");
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && (line == file.string() || line == file.filename().string() || line == id)) {
            return true;
        }
    }
    return false;
}

int32_t Identify(const char* path, char* id, size_t id_size, char* title, size_t title_size) {
    if (path == nullptr || id == nullptr || id_size == 0) {
        return -1;
    }
    try {
        std::string game_id, name;
        if (!IdentifyFile(path, game_id, name) || Ignored(path, game_id)) {
            return -1;
        }
        std::snprintf(id, id_size, "%s", game_id.c_str());
        if (title != nullptr && title_size > 0) {
            std::snprintf(title, title_size, "%s", name.c_str());
        }
        return 0;
    } catch (...) {
        return -1; // a file that cannot be read is no game
    }
}

// ---- The game: the script's process and its own ----

constexpr auto EndWait = std::chrono::seconds(12);
std::thread watcher;
std::mutex process_mutex;
pid_t process = 0;
std::atomic<bool> game_over{true};

/// The system's name: the folder under "roms" the game is in.
std::string SystemOf(const fs::path& file) {
    const std::string path = file.string();
    if (const size_t roms = path.find("/roms/"); roms != std::string::npos) {
        const size_t from = roms + 6, to = path.find('/', from);
        if (to != std::string::npos) {
            return path.substr(from, to - from);
        }
    }
    return This.folder;
}

std::string StartScript() {
    if (const char* named = std::getenv("FUROSHIKI_EXTERNAL_START"); named != nullptr && *named != 0) {
        return named;
    }
    return (CoreFolder() / "external" / "start").string();
}

void Watch(pid_t pid) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    {
        std::scoped_lock lock{process_mutex};
        kill(-pid, SIGKILL); // what is left of it
        process = 0;
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) != 0) {
        Log(READER_CORE_LOG_WARNING, std::string(This.name) + " ended with " + std::to_string(WEXITSTATUS(status)));
    }
    game_over = true;
    if (host->game_stopped != nullptr) {
        host->game_stopped(host->user);
    }
}

void Stop() {
    {
        std::scoped_lock lock{process_mutex};
        if (process > 0) {
            kill(process, SIGTERM);
        }
    }
    for (const auto until = std::chrono::steady_clock::now() + EndWait; !game_over && std::chrono::steady_clock::now() < until;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    {
        std::scoped_lock lock{process_mutex};
        if (process > 0) {
            Log(READER_CORE_LOG_WARNING, std::string(This.name) + " did not end when asked");
            kill(-process, SIGKILL);
        }
    }
    if (watcher.joinable()) {
        watcher.join();
    }
}

int32_t LoadGame(const char* path) {
    if (host == nullptr || path == nullptr) {
        return 1;
    }
    Stop();
    std::string id, title;
    const fs::path file(path);
    if (!IdentifyFile(file, id, title)) {
        Log(READER_CORE_LOG_ERROR, std::string("no game of this console: ") + path);
        return 1;
    }
    const std::string script = StartScript();
    if (access(script.c_str(), X_OK) != 0) {
        Log(READER_CORE_LOG_ERROR, "nothing to start the game with: " + script);
        return 1;
    }
    const fs::path folder = This.kind == Kind::Ps3 ? Ps3Folder(file) : fs::path();
    const std::string system = SystemOf(file), started = folder.empty() ? file.string() : folder.string();
    const std::string log = data_folder + "/external.log";
    std::vector<std::string> words{script, system, started};
    std::vector<char*> arguments;
    for (std::string& word : words) {
        arguments.push_back(word.data());
    }
    arguments.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, 1, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_adddup2(&actions, 1, 2);
    // A session of its own, with no signal blocked: its processes can be ended together.
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&attributes, &none);
    posix_spawnattr_setsigdefault(&attributes, &all);
    posix_spawnattr_setflags(&attributes, static_cast<short>(POSIX_SPAWN_SETSID | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF));
    pid_t pid = 0;
    const int failed = posix_spawn(&pid, script.c_str(), &actions, &attributes, arguments.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    if (failed != 0) {
        Log(READER_CORE_LOG_ERROR, "the game did not start: " + std::string(std::strerror(failed)));
        return 1;
    }
    Log(READER_CORE_LOG_INFO, std::string(This.name) + ": " + system + ", " + started);
    {
        std::scoped_lock lock{process_mutex};
        process = pid;
    }
    game_over = false;
    watcher = std::thread([pid, id, title] {
        if (host->game_loading != nullptr) {
            host->game_loading(host->user);
        }
        if (host->game_loaded != nullptr) {
            host->game_loaded(host->user, id.c_str(), title.c_str());
        }
        Watch(pid);
    });
    return 0;
}

// ---- The console as the program knows it ----

const reader_core_button Buttons[] = {{"A", 0},     {"B", 1},      {"X", 2},   {"Y", 3},    {"Start", 4},
                                      {"Select", 5}, {"Up", 6},    {"Down", 7}, {"Left", 8}, {"Right", 9}};

reader_core_info MakeInfo() {
    reader_core_info info{};
    info.struct_size = sizeof(info);
    info.api_version = READER_CORE_API_VERSION;
    info.key = This.key;
    info.name = This.name;
    info.version = "system";
    info.system = This.system;
    info.short_name = This.short_name;
    info.app_key = This.key;
    info.app_name = This.name;
    info.media_prefix = "furoshiki_";
    info.game_id_pattern = This.id_pattern;
    info.game_id_upper = 1;
    info.game_page = "";
    info.script_index_url = "";
    info.script_system = This.key;
    info.button_up = 6;
    info.button_down = 7;
    info.button_left = 8;
    info.button_right = 9;
    info.screen_width = This.width;
    info.screen_height = This.height;
    info.file_types = This.types.data();
    info.file_type_count = static_cast<uint32_t>(
        std::count_if(This.types.begin(), This.types.end(), [](const char* type) { return type != nullptr; }));
    info.buttons = Buttons;
    info.button_count = static_cast<uint32_t>(std::size(Buttons));
    info.cpu.family = "none";
    info.cpu.hook_alignment = 1;
    info.cpu.highest_address = 0xFFFFFFFFULL;
    info.features = READER_CORE_HAS_OWN_WINDOW;
    info.port_count = 4;
    return info;
}

const reader_core_info info = MakeInfo();

int32_t Init(const reader_core_host* given, const reader_core_paths* paths) {
    if (given == nullptr || paths == nullptr) {
        return 1;
    }
    host = given;
    data_folder = paths->data != nullptr ? paths->data : "/tmp";
    return 0;
}

reader_core_api MakeTable() {
    reader_core_api table{};
    table.struct_size = sizeof(table);
    table.api_version = READER_CORE_API_VERSION;
    table.info = [] { return &info; };
    table.init = &Init;
    table.shutdown = &Stop;
    table.set_window = [](const reader_core_window*) -> int32_t { return 0; };
    table.apply_settings = [](const reader_core_setting_value*, uint32_t) {};
    table.load_game = &LoadGame;
    table.pause = [](int32_t) {};
    table.stop = &Stop;
    table.save_state = [](int32_t) -> int32_t { return 1; };
    table.load_state = [](int32_t) -> int32_t { return 1; };
    table.read_memory = [](uint64_t, void*, size_t) -> size_t { return 0; };
    table.write_memory = [](uint64_t, const void*, size_t) -> int32_t { return -1; };
    table.memory_regions = [](reader_core_region*, uint32_t) -> uint32_t { return 0; };
    table.hooks_changed = [] {};
    table.press_button = [](int32_t, int32_t) {};
    table.grab = [](uint32_t, reader_core_grab_fn, void*) -> int32_t { return -1; };
    table.identify = &Identify;
    return table;
}

const reader_core_api api = MakeTable();

} // namespace

extern "C" READER_CORE_EXPORT const reader_core_api* READER_CORE_CALL reader_core_get(uint32_t api_version) {
    return api_version == READER_CORE_API_VERSION ? &api : nullptr;
}
