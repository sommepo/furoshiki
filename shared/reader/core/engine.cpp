// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the PPSSPP and Eden Reader forks)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>
#include <format>
#include <utility>
#include "reader/core/audio_tap.h"
#include "reader/core/engine.h"
#include "reader/core/lua_api.h"
#include "reader/core/script_header.h"
#include "reader/core/text_codec.h"

// The reader has a Lua of its own, built as C++ (see reader/CMakeLists.txt), so no extern "C".
#include <lauxlib.h>
#include <lua.h>

namespace Reader {

namespace {

/// A handler that keeps failing is switched off so it cannot flood the log every frame.
constexpr u32 MaxConsecutiveFailures = 5;

/// Upper bound for a single guest memory read requested by a profile.
constexpr std::size_t MaxReadSize = 16 * 1024 * 1024;

} // Anonymous namespace

std::string TextEvent::ToJson() const {
    std::string out;
    out.reserve(160 + text.size() + speaker.size());
    out += std::format("{{\"seq\":{},\"frame\":{},\"audio\":{},\"channel\":\"", sequence, frame,
                       audio_position);
    AppendJsonString(out, channel);
    out += "\",\"speaker\":\"";
    AppendJsonString(out, speaker);
    out += "\",\"text\":\"";
    AppendJsonString(out, text);
    out += "\",\"ruby\":[";
    for (std::size_t i = 0; i < ruby.size(); ++i) {
        if (i != 0) {
            out.push_back(',');
        }
        out += std::format("[{},{},\"", ruby[i].start, ruby[i].length);
        AppendJsonString(out, ruby[i].reading);
        out += "\"]";
    }
    out += "],\"id\":\"";
    AppendJsonString(out, source_id);
    out += "\",\"meta\":";
    out += meta_json.empty() ? "{}" : meta_json;
    if (!window.empty()) {
        out += ",\"window\":\"";
        AppendJsonString(out, window);
        out.push_back('"');
    }
    out.push_back('}');
    return out;
}

namespace {

/// Screen coordinates with at most two decimals, and none when they are whole.
void AppendCoordinate(std::string& out, float value) {
    const double rounded = std::round(static_cast<double>(value) * 100.0) / 100.0;
    out += std::format("{}", rounded == 0.0 ? 0.0 : rounded);
}

void AppendRect(std::string& out, const ScreenRect& rect) {
    out.push_back('[');
    AppendCoordinate(out, rect.x);
    out.push_back(',');
    AppendCoordinate(out, rect.y);
    out.push_back(',');
    AppendCoordinate(out, rect.width);
    out.push_back(',');
    AppendCoordinate(out, rect.height);
    out.push_back(']');
}

/// Layouts come from game memory by way of a script: keep nonsense away from frontends.
bool IsSane(const ScreenRect& rect) {
    const auto in_range = [](float v) { return std::isfinite(v) && v > -16384.0f && v < 16384.0f; };
    return in_range(rect.x) && in_range(rect.y) && in_range(rect.width) && in_range(rect.height) &&
           rect.width >= 0.0f && rect.height >= 0.0f;
}

bool IsSaneSpace(float value) {
    return std::isfinite(value) && value >= 1.0f && value <= 16384.0f;
}

} // Anonymous namespace

std::string TextLayout::ToJson() const {
    std::string out = "{\"window\":\"";
    AppendJsonString(out, window);
    out += std::format("\",\"seq\":{}", sequence);
    if (closed) {
        out += ",\"closed\":true}";
        return out;
    }
    if (screen == 1) {
        out += ",\"screen\":1";
    }
    out += ",\"space\":[";
    AppendCoordinate(out, space_width);
    out.push_back(',');
    AppendCoordinate(out, space_height);
    out.push_back(']');
    if (box) {
        out += ",\"box\":";
        AppendRect(out, *box);
    }
    out += ",\"glyphs\":[";
    for (std::size_t i = 0; i < glyphs.size(); ++i) {
        if (i != 0) {
            out.push_back(',');
        }
        if (glyphs[i]) {
            AppendRect(out, *glyphs[i]);
        } else {
            out += "null";
        }
    }
    out += "]}";
    return out;
}

Engine& Engine::Instance() {
    static Engine instance;
    return instance;
}

Engine::Engine() = default;

Engine::~Engine() {
    if (lua) {
        LuaApi::CloseState(lua);
        lua = nullptr;
    }
}

void Engine::SetEventCallback(EventCallback callback) {
    std::scoped_lock lock{frontend_mutex};
    event_callback = std::move(callback);
}

void Engine::SetLayoutCallback(LayoutCallback callback) {
    std::scoped_lock lock{frontend_mutex};
    layout_callback = std::move(callback);
}

void Engine::SetLogCallback(LogCallback callback) {
    std::scoped_lock lock{frontend_mutex};
    log_callback = std::move(callback);
}

void Engine::SetDataProvider(DataProvider provider) {
    std::scoped_lock lock{frontend_mutex};
    data_provider = std::move(provider);
}

void Engine::Post(std::function<void()> fn) {
    std::scoped_lock lock{frontend_mutex};
    posted.push_back(std::move(fn));
}

void Engine::SetHookPredicate(HookPredicate predicate) {
    std::scoped_lock lock{frontend_mutex};
    hook_predicate = std::move(predicate);
}

namespace {
using Header::StripBlanks;

std::vector<std::string> Words(std::string_view text) {
    std::vector<std::string> words;
    while (!(text = StripBlanks(text)).empty()) {
        const std::size_t end = text.find_first_of(" \t");
        words.emplace_back(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end);
    }
    return words;
}

std::string Lower(std::string_view text) {
    std::string out{text};
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}
} // namespace

std::string ScriptHeader(std::string_view source, std::string_view key) {
    return std::string{Header::Value(source, key)};
}

bool IsEngineScriptName(std::string_view name) {
    return name.size() > 11 && name.starts_with("engine-") && name.ends_with(".lua");
}

bool ScriptChoice::WantsHooks() const {
    return Engine::ProfileWantsHooks(source) || (!game_name.empty() && Engine::ProfileWantsHooks(game_source));
}

int ScriptApiOf(std::string_view source) {
    return Header::ScriptApi(source);
}

std::optional<ScriptChoice> ChooseScript(const std::string& game_id, const std::vector<std::string>& modules,
                                         const std::vector<ScriptPlace>& places, int script_api,
                                         std::optional<ScriptPassedOver>* passed_over) {
    if (game_id.empty()) {
        return std::nullopt;
    }
    // Whether a script was written for the running core's interface; the first one that was
    // not is noted for the app to say.
    const auto fits_api = [&](const std::string& name, const std::string& source) {
        const int wants = ScriptApiOf(source);
        if (wants == script_api) {
            return true;
        }
        if (passed_over != nullptr && !passed_over->has_value()) {
            *passed_over = ScriptPassedOver{name, wants};
        }
        return false;
    };
    const auto read = [&](const std::string& name) -> std::optional<std::string> {
        for (const ScriptPlace& place : places) {
            if (place.read) {
                if (auto source = place.read(name)) {
                    return source;
                }
            }
        }
        return std::nullopt;
    };
    const std::string own_name = game_id + ".lua";
    if (auto own = read(own_name); own && fits_api(own_name, *own)) {
        const std::string uses = ScriptHeader(*own, "uses");
        if (uses.empty()) {
            return ScriptChoice{own_name, std::move(*own), {}, {}, {}};
        }
        const std::string engine_name = "engine-" + uses + ".lua";
        bool engine_fits = true;
        if (IsEngineScriptName(engine_name) && uses.find_first_of("/\\.") == std::string::npos) {
            if (auto engine = read(engine_name)) {
                if (fits_api(engine_name, *engine)) {
                    return ScriptChoice{engine_name, std::move(*engine), uses, own_name, std::move(*own)};
                }
                engine_fits = false; // the game's file cannot read without it: both are passed over
            }
        }
        if (engine_fits) {
            // The engine script it asks for is missing: the game's file alone, which says so
            // itself when it cannot read without it.
            return ScriptChoice{own_name, std::move(*own), {}, {}, {}};
        }
    }
    std::unordered_set<std::string> have;
    for (const std::string& module : modules) {
        have.insert(Lower(module));
    }
    for (const ScriptPlace& place : places) {
        if (!place.names || !place.read) {
            continue;
        }
        std::vector<std::string> names = place.names();
        std::sort(names.begin(), names.end());
        for (const std::string& name : names) {
            if (!IsEngineScriptName(name)) {
                continue;
            }
            auto source = place.read(name);
            if (!source) {
                continue;
            }
            const std::string engine = ScriptHeader(*source, "engine");
            if (engine.empty()) {
                continue;
            }
            const std::vector<std::string> games = Words(ScriptHeader(*source, "games"));
            bool fits = std::find(games.begin(), games.end(), game_id) != games.end();
            if (!fits) {
                const std::vector<std::string> wanted = Words(ScriptHeader(*source, "modules"));
                fits = !wanted.empty() && std::all_of(wanted.begin(), wanted.end(), [&](const std::string& module) {
                    return have.contains(Lower(module));
                });
            }
            if (fits && fits_api(name, *source)) {
                return ScriptChoice{name, std::move(*source), engine, {}, {}};
            }
        }
    }
    return std::nullopt;
}

bool Engine::ProfileWantsHooks(std::string_view source) {
    return Header::Value(source, "no") != "hooks"; // "-- reader: no hooks"
}

bool Engine::WantsHooks(const std::string& game_id_) const {
    HookPredicate predicate;
    {
        std::scoped_lock lock{frontend_mutex};
        predicate = hook_predicate;
    }
    return predicate && predicate(game_id_);
}

void Engine::OnGameLoading(Host& host_) {
    std::scoped_lock lock{mutex};
    EndTraceLocked();
    UnloadProfileLocked();
    host = &host_;
    modules.clear();
    loading_game = true;
    game_id.clear();
    frame = 0;
    next_sequence = 1;
    last_error.clear();
    quiet = false;
    read_lines.reset();
    choices_emitted = 0;
    texts_emitted = 0;
    states_loaded = 0;
    choice_open = false;
}

void Engine::OnModuleLoaded(const std::string& name, u64 base, u64 size,
                            const std::string& build_id) {
    std::scoped_lock lock{mutex};
    // Later ones belong to system applets. Tests, which run detached, name theirs when they like.
    if (!loading_game && !detached_memory) {
        return;
    }
    std::erase_if(modules, [&](const Module& module) { return module.name == name; });
    modules.push_back(Module{name, base, size, build_id});
}

void Engine::OnGameLoaded(const std::string& game_id_) {
    std::scoped_lock lock{mutex};
    loading_game = false;
    game_id = game_id_;
    for (const Module& module : modules) {
        Log(LogLevel::Info, std::format("module {} at {:X}, {:X} bytes, build {}", module.name,
                                        module.base, module.size, module.build_id));
    }
}

std::string Engine::GameId() const {
    std::scoped_lock lock{mutex};
    return game_id;
}

void Engine::OnShutdown() {
    {
        std::scoped_lock lock{mutex};
        // Before the profile goes: the layouts closed with it are not the script's doing.
        EndTraceLocked();
        UnloadProfileLocked();
        host = nullptr;
        modules.clear();
        loading_game = false;
        game_id.clear();
        picture = 0;
    }
    std::scoped_lock lock{frontend_mutex};
    posted.clear();
}

void Engine::OnStateLoaded() {
    std::scoped_lock lock{mutex};
    CloseAllLayouts();
    windows.clear();
    // The choice that was open was not answered, and the cursor's last place was in another game.
    states_loaded.fetch_add(1, std::memory_order_relaxed);
    choice_open = false;
    cursor_told = false;
    latest_sequence = 0;
    if (!lua) {
        return;
    }
    if (trace && !state_callbacks.empty()) {
        trace->StateLoaded(frame);
    }
    for (std::size_t i = 0; i < state_callbacks.size(); ++i) {
        lua_rawgeti(lua, LUA_REGISTRYINDEX, state_callbacks[i]);
        CallTop(0, "on_state_loaded");
    }
}

void Engine::OnFrame() {
    std::vector<std::function<void()>> work;
    {
        std::scoped_lock lock{frontend_mutex};
        work.swap(posted);
    }
    std::scoped_lock lock{mutex};
    ++frame;
    for (auto& fn : work) {
        fn();
    }

    if (!lua || frame_callbacks.empty()) {
        return;
    }
    if (trace) {
        trace->Frame(frame);
    }
    // By index: a callback may register further callbacks.
    for (std::size_t i = 0; i < frame_callbacks.size(); ++i) {
        if (frame_callbacks[i].failures >= MaxConsecutiveFailures) {
            continue;
        }
        lua_rawgeti(lua, LUA_REGISTRYINDEX, frame_callbacks[i].lua_ref);
        lua_pushinteger(lua, static_cast<lua_Integer>(frame.load()));
        const bool ok = CallTop(1, "on_frame");
        FrameCallback& callback = frame_callbacks[i];
        if (ok) {
            callback.failures = 0;
        } else if (++callback.failures >= MaxConsecutiveFailures) {
            Log(LogLevel::Error,
                std::format("on_frame callback disabled after {} consecutive errors",
                            MaxConsecutiveFailures));
        }
    }
}

bool Engine::HasProfile() const {
    std::scoped_lock lock{mutex};
    return lua != nullptr;
}

std::string Engine::LastError() const {
    std::scoped_lock lock{mutex};
    return last_error;
}

std::size_t Engine::HookCount() const {
    std::scoped_lock lock{mutex};
    return hooks.size();
}

std::vector<Module> Engine::Modules() const {
    std::scoped_lock lock{mutex};
    return modules;
}

std::optional<Module> Engine::FindModule(const std::string& name) const {
    std::scoped_lock lock{mutex};
    for (const Module& module : modules) {
        if (module.name == name) {
            return module;
        }
    }
    return std::nullopt;
}

bool Engine::LoadProfile(const std::string& chunk_name, const std::string& source) {
    std::scoped_lock lock{mutex};
    return LoadProfileLocked(chunk_name, source);
}

bool Engine::LoadProfile(const ScriptChoice& choice) {
    std::scoped_lock lock{mutex};
    return LoadProfileLocked(choice.name, choice.source, choice.game_name, choice.game_source);
}

std::vector<std::string> Engine::ModuleNames() const {
    std::scoped_lock lock{mutex};
    std::vector<std::string> names;
    names.reserve(modules.size());
    for (const Module& module : modules) {
        names.push_back(module.name);
    }
    return names;
}

namespace {
/// The error on top of the Lua stack as text, without asking Lua to make it text: turning a
/// number into a string allocates, and an allocation outside a protected call that fails (a
/// profile at its memory cap) ends the process.
std::string ErrorText(lua_State* lua) {
    if (lua_type(lua, -1) == LUA_TSTRING) {
        std::size_t size = 0;
        const char* text = lua_tolstring(lua, -1, &size);
        return std::string(text, size);
    }
    if (lua_isinteger(lua, -1)) {
        return std::format("error {}", static_cast<long long>(lua_tointeger(lua, -1)));
    }
    if (lua_type(lua, -1) == LUA_TNUMBER) {
        return std::format("error {}", static_cast<double>(lua_tonumber(lua, -1)));
    }
    return std::format("a Lua error that is not text ({})", lua_typename(lua, lua_type(lua, -1)));
}
} // namespace

bool Engine::LoadProfileLocked(const std::string& chunk_name, const std::string& source,
                               const std::string& second_name, const std::string& second_source) {
    UnloadProfileLocked();
    last_error.clear();
    if (!detached_memory && !host) {
        last_error = "no game is running";
        return false;
    }

    lua = LuaApi::NewState(*this);
    if (!lua) {
        last_error = "out of memory creating the Lua state";
        return false;
    }
    hooks_allowed = ProfileWantsHooks(source) || (!second_name.empty() && ProfileWantsHooks(second_source));

    const auto run = [this](const std::string& file, const std::string& text) {
        const std::string name = "@" + file;
        if (luaL_loadbufferx(lua, text.data(), text.size(), name.c_str(), "t") != LUA_OK) {
            return false;
        }
        LuaApi::ResetBudget(lua, LuaApi::Budget::Load);
        ++in_script;
        const bool ran = lua_pcall(lua, 0, 0, 0) == LUA_OK;
        --in_script;
        return ran;
    };
    if (trace) {
        trace->Loaded(frame);
    }
    // An engine script first, then the game's own file in the same state: what the engine
    // script made global, the game's file can use or replace.
    const bool ok = run(chunk_name, source) && (second_name.empty() || run(second_name, second_source));
    if (!ok) {
        last_error = ErrorText(lua);
        Log(LogLevel::Error, std::format("profile {} failed to load: {}", chunk_name, last_error));
        const std::string kept_error = last_error;
        UnloadProfileLocked();
        last_error = kept_error;
        return false;
    }

    Log(LogLevel::Info,
        std::format("profile {} loaded for {}: {} hooked address(es), {} frame callback(s)",
                    chunk_name, game_id, hooks.size(), frame_callbacks.size()));
    return true;
}

bool Engine::Execute(const std::string& code, std::string& output) {
    std::scoped_lock lock{mutex};
    output.clear();
    if (!lua && !LoadProfileLocked("interactive", "")) {
        output = last_error;
        return false;
    }
    const int base = lua_gettop(lua);
    // Try the chunk as an expression first so that `mem.u32(0x100000)` prints its value.
    const std::string expression = "return " + code;
    if (luaL_loadbufferx(lua, expression.data(), expression.size(), "=input", "t") != LUA_OK) {
        lua_settop(lua, base);
        if (luaL_loadbufferx(lua, code.data(), code.size(), "=input", "t") != LUA_OK) {
            output = ErrorText(lua);
            lua_settop(lua, base);
            return false;
        }
    }
    lua_pushcfunction(lua, LuaApi::CallAndFormat);
    lua_insert(lua, -2);
    LuaApi::ResetBudget(lua, LuaApi::Budget::Load);
    const bool ok = lua_pcall(lua, 1, 1, 0) == LUA_OK;
    output = ErrorText(lua); // CallAndFormat's text, or the error
    lua_settop(lua, base);
    return ok;
}

void Engine::UnloadProfile() {
    std::scoped_lock lock{mutex};
    UnloadProfileLocked();
}

void Engine::UnloadProfileLocked() {
    CloseAllLayouts();
    windows.clear();
    latest_sequence = 0;
    latest_id.clear();
    stopped_on.clear();
    last_quiet.reset();
    last_quiet_layout.reset();
    // Profile hooks go; hooks with C++ handlers belong to whoever added them.
    bool had_hooks = false;
    for (auto it = hooks.begin(); it != hooks.end();) {
        auto& list = it->second;
        had_hooks |= std::erase_if(list, [](const Hook& hook) { return !hook.native; }) != 0;
        it = list.empty() ? hooks.erase(it) : std::next(it);
    }
    has_hooks.store(!hooks.empty(), std::memory_order_relaxed);
    frame_callbacks.clear();
    state_callbacks.clear();
    progress_ref = NoLuaRef;
    writes_allowed = false;
    actions.clear();
    action_chosen = false;
    unusable_reported.clear();
    cursor.reset();
    if (lua) {
        // Closing the state runs the profile's finalizers, which may still call reader.*: what
        // they would add belongs to a state that is going, and is refused (closing).
        closing = true;
        LuaApi::CloseState(lua);
        lua = nullptr;
        closing = false;
    }
    if (had_hooks) {
        InvalidateCode();
    }
}

bool Engine::IsHookedSlow(u64 pc) const {
    std::scoped_lock lock{mutex};
    if (!hooks.contains(pc)) {
        return false;
    }
    return !host || host->RunningGameCode();
}

void Engine::Dispatch(const GuestRegisters& regs) {
    std::scoped_lock lock{mutex};
    const u64 pc = Registers::ProgramCounter(regs);
    if (!hooks.contains(pc)) {
        return;
    }
    bool traced = false;
    // A handler may register more hooks, which can rehash the map and reallocate this list, so
    // look the entry up again on every access instead of holding a reference across the call.
    for (std::size_t i = 0; i < hooks.at(pc).size(); ++i) {
        const Hook hook = hooks.at(pc)[i];
        if (hook.native) {
            hook.native(regs);
            if (!hooks.contains(pc)) {
                return; // the handler removed the hooks
            }
            continue;
        }
        if (!lua || hook.failures >= MaxConsecutiveFailures) {
            continue;
        }
        if (trace && !traced) {
            // Once for the address, however many handlers it has: a replay calls them all again.
            trace->Hook(pc, frame);
            traced = true;
        }
        lua_pushcfunction(lua, LuaApi::CallHook);
        lua_rawgeti(lua, LUA_REGISTRYINDEX, hook.lua_ref);
        lua_pushlightuserdata(lua, const_cast<GuestRegisters*>(&regs));
        const bool ok = CallTop(2, "hook");
        if (!hooks.contains(pc) || i >= hooks.at(pc).size()) {
            return; // the handler replaced the profile
        }
        Hook& after = hooks.at(pc)[i];
        if (ok) {
            after.failures = 0;
        } else if (++after.failures >= MaxConsecutiveFailures) {
            Log(LogLevel::Error, std::format("hook at {} disabled after {} consecutive errors",
                                             Registers::AddressText(pc), MaxConsecutiveFailures));
        }
    }
}

bool Engine::CallTop(int arg_count, const char* what) {
    LuaApi::ResetBudget(lua);
    const int base = lua_gettop(lua) - arg_count;
    lua_pushcfunction(lua, LuaApi::Traceback);
    lua_insert(lua, base);
    ++in_script;
    const int status = lua_pcall(lua, arg_count, 0, base);
    --in_script;
    if (status != LUA_OK) {
        const char* message = lua_tostring(lua, -1);
        last_error = message ? message : "unknown Lua error";
        Log(LogLevel::Error, std::format("{} handler failed: {}", what, last_error));
        lua_pop(lua, 1);
    }
    lua_remove(lua, base);
    return status == LUA_OK;
}

void Engine::InvalidateCode() const {
    // Code that was translated before a hook was added has no call for it, and code translated
    // for a hook that is gone still has one: drop everything. This only happens when a profile
    // is loaded or unloaded while the game runs.
    if (host) {
        host->InvalidateCode();
    }
}

std::string Engine::ReadMemory(u64 address, std::size_t size) const {
    if (size == 0) {
        return {};
    }
    size = std::min(size, MaxReadSize);
    std::scoped_lock lock{mutex};
    if (!detached_memory && !host) {
        return {};
    }
    std::string bytes = detached_memory ? detached_memory(address, size) : host->ReadMemory(address, size);
    if (trace && in_script > 0) {
        trace->Read(address, size, bytes);
    }
    return bytes;
}

void Engine::SetTrace(std::shared_ptr<ScriptTrace> trace_) {
    std::scoped_lock lock{mutex};
    EndTraceLocked();
    trace = std::move(trace_);
}

void Engine::EndTraceLocked() {
    if (const auto ended = std::exchange(trace, nullptr)) {
        ended->Ended(frame);
    }
}

void Engine::SetFrame(u64 frame_) {
    std::scoped_lock lock{mutex};
    if (detached_memory) {
        frame = frame_;
    }
}

std::vector<MemoryRegion> Engine::MemoryRegions() const {
    std::scoped_lock lock{mutex};
    if (!host) {
        return {};
    }
    return host->MemoryRegions();
}

std::optional<u32> Engine::ReadU32(u64 address) const {
    const std::string bytes = ReadMemory(address, 4);
    if (bytes.size() != 4) {
        return std::nullopt;
    }
    const auto b = [&](int i) { return static_cast<u32>(static_cast<u8>(bytes[i])); };
    return b(0) | (b(1) << 8) | (b(2) << 16) | (b(3) << 24);
}

bool Engine::AddHook(u64 address, int lua_ref, std::string& error) {
    if (closing) {
        error = "the profile is being unloaded";
        return false;
    }
    if (!hooks_allowed) {
        error = "this profile begins with \"-- reader: no hooks\", so its game may be running "
                "natively, where a hook is never reached";
        return false;
    }
    const auto at = Registers::HookAddress(
        address, [this](u64 where) { return ReadU32(where); }, error);
    if (!at) {
        return false;
    }
    address = *at;
    hooks[address].push_back(Hook{lua_ref, nullptr, 0});
    has_hooks.store(true, std::memory_order_relaxed);
    InvalidateCode();
    return true;
}

void Engine::AddNativeHook(u64 address, NativeHandler handler) {
    std::scoped_lock lock{mutex};
    hooks[address].push_back(Hook{NoLuaRef, std::move(handler), 0});
    has_hooks.store(true, std::memory_order_relaxed);
    InvalidateCode();
}

void Engine::ClearNativeHooks() {
    std::scoped_lock lock{mutex};
    bool removed = false;
    for (auto it = hooks.begin(); it != hooks.end();) {
        auto& list = it->second;
        removed |= std::erase_if(list, [](const Hook& hook) { return bool(hook.native); }) != 0;
        it = list.empty() ? hooks.erase(it) : std::next(it);
    }
    has_hooks.store(!hooks.empty(), std::memory_order_relaxed);
    if (removed) {
        InvalidateCode();
    }
}

void Engine::StartDetached(MemoryReader reader, const std::string& game_id_,
                           MemoryWriter writer) {
    StopDetached();
    std::scoped_lock lock{mutex};
    if (host) {
        return; // detached operation is for use without an emulated system
    }
    detached_memory = std::move(reader);
    detached_writer = std::move(writer);
    game_id = game_id_;
}

void Engine::StopDetached() {
    std::scoped_lock lock{mutex};
    if (host) {
        return;
    }
    UnloadProfileLocked();
    hooks.clear();
    has_hooks.store(false, std::memory_order_relaxed);
    detached_memory = nullptr;
    detached_writer = nullptr;
    modules.clear();
    game_id.clear();
    frame = 0;
    picture = 0;
    next_sequence = 1;
    last_error.clear();
}

void Engine::SetProgress(int lua_ref) {
    if (closing) {
        return;
    }
    if (lua && progress_ref != NoLuaRef) {
        luaL_unref(lua, LUA_REGISTRYINDEX, progress_ref);
    }
    progress_ref = lua_ref;
}

bool Engine::WriteMemory(u64 address, const std::string& bytes) {
    std::scoped_lock lock{mutex};
    if (!WritesAllowed() || bytes.empty() || bytes.size() > MaxReadSize ||
        address + bytes.size() < address) {
        return false;
    }
    if (detached_writer) {
        return detached_writer(address, bytes);
    }
    return host && host->WriteMemory(address, bytes);
}

std::optional<Engine::AnswerCursor> Engine::Cursor() const {
    std::scoped_lock lock{mutex};
    return cursor;
}

void Engine::SetCursor(std::optional<AnswerCursor> cursor_) {
    std::scoped_lock lock{mutex};
    cursor = cursor_;
    if (cursor) {
        cursor_told = true;
        marked_answer = cursor->index;
    }
}

void Engine::MarkAnswer(int index) {
    std::scoped_lock lock{mutex};
    if (choice_open && !cursor) {
        marked_answer = index;
    }
}

std::optional<ProgressList> Engine::Progress() {
    std::scoped_lock lock{mutex};
    if (!lua || progress_ref == NoLuaRef) {
        return std::nullopt;
    }
    ProgressList list;
    LuaApi::ResetBudget(lua, LuaApi::Budget::Load);
    const int base = lua_gettop(lua);
    lua_pushcfunction(lua, LuaApi::Traceback);
    lua_pushcfunction(lua, LuaApi::CollectProgress);
    lua_rawgeti(lua, LUA_REGISTRYINDEX, progress_ref);
    lua_pushlightuserdata(lua, &list);
    const int status = lua_pcall(lua, 2, 0, base + 1);
    if (status != LUA_OK) {
        const char* message = lua_tostring(lua, -1);
        last_error = message ? message : "unknown Lua error";
        Log(LogLevel::Error, std::format("progress failed: {}", last_error));
        lua_settop(lua, base);
        return std::nullopt;
    }
    lua_settop(lua, base);
    return list;
}

bool Engine::MarkProgress(const std::string& id, bool done, std::string& error) {
    std::scoped_lock lock{mutex};
    if (!lua || progress_ref == NoLuaRef) {
        error = "the game's script offers nothing to mark";
        return false;
    }
    LuaApi::ResetBudget(lua, LuaApi::Budget::Load);
    const int base = lua_gettop(lua);
    lua_pushcfunction(lua, LuaApi::Traceback);
    lua_pushcfunction(lua, LuaApi::CallMark);
    lua_rawgeti(lua, LUA_REGISTRYINDEX, progress_ref);
    // The ID is made a Lua string inside the protected call (CallMark): made here, a string
    // that cannot be allocated would end the process.
    lua_pushlightuserdata(lua, const_cast<std::string*>(&id));
    lua_pushboolean(lua, done);
    writes_allowed = true;
    const int status = lua_pcall(lua, 3, 0, base + 1);
    writes_allowed = false;
    if (status != LUA_OK) {
        const char* message = lua_tostring(lua, -1);
        error = message ? message : "unknown Lua error";
        last_error = error;
        Log(LogLevel::Error, std::format("marking {} failed: {}", id, error));
        lua_settop(lua, base);
        return false;
    }
    lua_settop(lua, base);
    Log(LogLevel::Info, std::format("progress {} marked {}", id, done ? "done" : "not done"));
    return true;
}

void Engine::ReportUnusableHook(u64 pc, const std::string& why) {
    std::scoped_lock lock{mutex};
    if (unusable_reported.insert(pc).second) {
        Log(LogLevel::Error, std::format("hook at {} has no effect: {}", Registers::AddressText(pc), why));
    }
}

void Engine::AddAction(std::string label, int lua_ref) {
    if (closing) {
        return;
    }
    actions.push_back(Action{std::move(label), lua_ref});
}

std::vector<std::string> Engine::Actions() const {
    std::scoped_lock lock{mutex};
    std::vector<std::string> labels;
    labels.reserve(actions.size());
    for (const Action& action : actions) {
        labels.push_back(action.label);
    }
    return labels;
}

std::optional<std::string> Engine::RunAction(std::size_t index) {
    std::scoped_lock lock{mutex};
    if (!lua || index >= actions.size()) {
        return std::nullopt;
    }
    const std::string label = actions[index].label;
    action_chosen = true;
    const int base = lua_gettop(lua);
    lua_pushcfunction(lua, LuaApi::Traceback);
    lua_rawgeti(lua, LUA_REGISTRYINDEX, actions[index].lua_ref);
    LuaApi::ResetBudget(lua);
    std::optional<std::string> said;
    if (lua_pcall(lua, 0, 1, base + 1) != LUA_OK) {
        const char* message = lua_tostring(lua, -1);
        last_error = message ? message : "unknown Lua error";
        Log(LogLevel::Error, std::format("action \"{}\" failed: {}", label, last_error));
        said = last_error;
    } else if (lua_type(lua, -1) == LUA_TSTRING) {
        std::size_t size = 0;
        const char* text = lua_tolstring(lua, -1, &size);
        said = std::string(text, size);
    }
    lua_settop(lua, base);
    return said;
}

void Engine::AddStateCallback(int lua_ref) {
    if (closing) {
        return;
    }
    state_callbacks.push_back(lua_ref);
}

void Engine::AddFrameCallback(int lua_ref) {
    if (closing) {
        return;
    }
    frame_callbacks.push_back(FrameCallback{lua_ref, 0});
}

void Engine::Emit(TextEvent event) {
    if (closing) {
        return;
    }
    event.text = SanitizeUtf8(event.text);
    if (event.text.empty()) {
        return;
    }
    event.speaker = SanitizeUtf8(event.speaker);
    event.channel = event.channel.empty() ? "dialogue" : SanitizeUtf8(event.channel);
    // Whoever receives the event may rely on ruby spans lying inside the text, in order and not
    // overlapping. A span that breaks this is dropped rather than the whole line.
    const std::size_t text_length = CountCodePoints(event.text);
    std::stable_sort(event.ruby.begin(), event.ruby.end(),
                     [](const auto& a, const auto& b) { return a.start < b.start; });
    std::vector<TextEvent::Ruby> spans;
    spans.reserve(event.ruby.size());
    u64 covered = 0;
    for (auto& ruby : event.ruby) {
        const u64 end = static_cast<u64>(ruby.start) + ruby.length;
        if (ruby.length == 0 || ruby.reading.empty() || ruby.start < covered || end > text_length) {
            Log(LogLevel::Warning,
                std::format("ruby span {}+{} dropped: outside the text or overlapping", ruby.start,
                            ruby.length));
            continue;
        }
        covered = end;
        ruby.reading = SanitizeUtf8(ruby.reading);
        spans.push_back(std::move(ruby));
    }
    event.ruby = std::move(spans);
    if (event.source_id.empty()) {
        const std::string key = event.channel + '\0' + event.speaker + '\0' + event.text;
        event.source_id =
            HashHex(std::span<const u8>{reinterpret_cast<const u8*>(key.data()), key.size()});
    } else {
        event.source_id = SanitizeUtf8(event.source_id);
    }
    event.sequence = next_sequence++;
    event.frame = frame;
    event.states_loaded = states_loaded.load(std::memory_order_relaxed);
    const u64 now_audio = AudioTap::Instance().Position();
    event.audio_position = now_audio;
    event.window = SanitizeUtf8(event.window);
    if (trace) {
        trace->Text(event);
    }
    const bool choice = event.channel == "choice";
    const bool kept = quiet && !choice;
    if (!choice && (!kept || read_lines) && !event.window.empty() && AudioTap::Instance().IsEnabled()) {
        // Most game profiles close the previous line's layout as soon as the new line begins
        // typing out (when the character starts speaking) and emit only once typing has settled.
        // Backdate audio_position to that close within a bounded typing window so the start of
        // the new voice is not lost and the previous line's clip ends before it.
        const auto prev = windows.find(event.window);
        constexpr u64 MaxCloseBacktrack = static_cast<u64>(AudioTap::SampleRate) * 2500 / 1000;
        if (prev != windows.end() && prev->second.has_closed_audio && !prev->second.choice &&
            (!prev->second.quiet || read_lines) && now_audio >= prev->second.closed_audio_position &&
            (now_audio - prev->second.closed_audio_position) <= MaxCloseBacktrack) {
            event.audio_position = prev->second.closed_audio_position;
        }
    }
    texts_emitted.fetch_add(1, std::memory_order_relaxed);
    if (choice) {
        choices_emitted.fetch_add(1, std::memory_order_relaxed);
    }
    if (!event.window.empty()) {
        // New text in the window: a layout reported earlier was for the text it replaces.
        windows[event.window] = WindowText{event.sequence, text_length, false, choice, kept};
    }
    if (!choice && event.channel != "menu") {
        if (kept && read_lines && !read_lines->Contains(event.source_id, latest_id, event.text) &&
            !stopped_on.contains({event.source_id, latest_id})) {
            if (++unread_lines == 1) {
                stopped_on.emplace(event.source_id, latest_id);
            }
        }
        latest_id = event.source_id;
        latest_window = event.window;
        latest_sequence = event.sequence;
    }
    if (kept) {
        last_quiet = std::move(event);
        last_quiet_layout.reset();
        return;
    }

    // A line that comes while the answers are still up is not what follows the choice.
    if (choice_open && (choice || !ChoiceShownLocked())) {
        event.answered = marked_answer;
        choice_open = false;
    }
    if (choice) {
        choice_open = true;
        choice_sequence = event.sequence;
        marked_answer = cursor && cursor_told ? cursor->index : -1;
    }

    EventCallback callback;
    {
        std::scoped_lock lock{frontend_mutex};
        callback = event_callback;
    }
    if (callback) {
        callback(event);
    }
}

bool Engine::ShowLayout(TextLayout layout) {
    if (closing) {
        return false;
    }
    layout.window = SanitizeUtf8(layout.window);
    const auto it = windows.find(layout.window);
    if (it == windows.end()) {
        return false;
    }
    WindowText& known = it->second;
    layout.sequence = known.sequence;
    layout.closed = false;
    if (!IsSaneSpace(layout.space_width) || !IsSaneSpace(layout.space_height)) {
        return false;
    }
    if (layout.box && !IsSane(*layout.box)) {
        layout.box.reset();
    }
    // One entry per code point of the text, no more and no fewer.
    layout.glyphs.resize(known.code_points);
    for (auto& glyph : layout.glyphs) {
        if (glyph && !IsSane(*glyph)) {
            glyph.reset();
        }
    }
    if (trace) {
        trace->Layout(layout);
    }
    known.shown = true;
    known.gone = false;
    known.has_closed_audio = false;
    if (known.quiet) {
        if (last_quiet && last_quiet->sequence == known.sequence) {
            last_quiet_layout = std::move(layout);
        }
        return true;
    }

    LayoutCallback callback;
    {
        std::scoped_lock lock{frontend_mutex};
        callback = layout_callback;
    }
    if (callback) {
        callback(layout);
    }
    return true;
}

void Engine::CloseLayout(const std::string& window_) {
    const std::string window = SanitizeUtf8(window_);
    const auto it = windows.find(window);
    if (it == windows.end() || !it->second.shown) {
        return;
    }
    it->second.shown = false;
    it->second.gone = true;
    if (trace) {
        trace->Closed(window);
    }
    if (!it->second.choice && (!it->second.quiet || read_lines) && AudioTap::Instance().IsEnabled()) {
        it->second.closed_audio_position = AudioTap::Instance().Position();
        it->second.has_closed_audio = true;
    }
    if (it->second.quiet) {
        if (last_quiet && last_quiet->sequence == it->second.sequence) {
            last_quiet_layout.reset();
        }
        return;
    }
    TextLayout layout;
    layout.window = window;
    layout.sequence = it->second.sequence;
    layout.closed = true;

    LayoutCallback callback;
    {
        std::scoped_lock lock{frontend_mutex};
        callback = layout_callback;
    }
    if (callback) {
        callback(layout);
    }
}

void Engine::SetQuiet(bool quiet_) {
    std::scoped_lock lock{mutex};
    if (quiet == quiet_) {
        return;
    }
    if (!quiet_) {
        EndQuiet(false);
        return;
    }
    quiet = true;
    last_quiet.reset();
    last_quiet_layout.reset();
}

void Engine::SkipFrom(std::shared_ptr<const ReadLines> read) {
    std::scoped_lock lock{mutex};
    read_lines = std::move(read);
    unread_lines = 0;
    quiet = true;
    last_quiet.reset();
    last_quiet_layout.reset();
}

SkipRead::Seen Engine::Skipped() const {
    std::scoped_lock lock{mutex};
    SkipRead::Seen seen;
    seen.choices = choices_emitted.load(std::memory_order_relaxed);
    seen.texts = texts_emitted.load(std::memory_order_relaxed);
    seen.unread = unread_lines;
    if (latest_sequence != 0) {
        const auto it = windows.find(latest_window);
        const bool known = it != windows.end() && it->second.sequence == latest_sequence;
        // A line of a script that reports no windows is up until the next one.
        seen.up = latest_window.empty() || (known && !it->second.gone);
        seen.placed = known && it->second.shown;
    }
    return seen;
}

void Engine::EndSkip(bool keep_line) {
    std::scoped_lock lock{mutex};
    read_lines.reset();
    if (quiet) {
        EndQuiet(keep_line);
    }
}

void Engine::EndQuiet(bool keep_line) {
    quiet = false;
    // The last message passed, if it is still up: it is what the choice is about.
    std::optional<TextEvent> event = std::move(last_quiet);
    std::optional<TextLayout> layout = std::move(last_quiet_layout);
    last_quiet.reset();
    last_quiet_layout.reset();
    if (!event || (!layout && !keep_line)) {
        return;
    }
    const auto it = windows.find(event->window);
    const bool known = it != windows.end() && it->second.sequence == event->sequence;
    if (layout ? !known || !it->second.shown : !event->window.empty() && !known) {
        return;
    }
    if (known) {
        it->second.quiet = false;
    }
    EventCallback event_to;
    LayoutCallback layout_to;
    {
        std::scoped_lock frontend{frontend_mutex};
        event_to = event_callback;
        layout_to = layout_callback;
    }
    if (choice_open && event->sequence > choice_sequence) {
        // The first line sent after an answered choice, as in Emit.
        event->answered = marked_answer;
        choice_open = false;
    }
    if (event_to) {
        event_to(*event);
    }
    if (layout && layout_to) {
        layout_to(*layout);
    }
}

bool Engine::ChoiceShown() const {
    std::scoped_lock lock{mutex};
    return ChoiceShownLocked();
}

bool Engine::ChoiceShownLocked() const {
    for (const auto& [window, text] : windows) {
        if (text.choice && text.shown) {
            return true;
        }
    }
    return false;
}

void Engine::CloseAllLayouts() {
    std::vector<std::string> shown;
    for (const auto& [window, text] : windows) {
        if (text.shown) {
            shown.push_back(window);
        }
    }
    for (const auto& window : shown) {
        CloseLayout(window);
    }
}

void Engine::Log(LogLevel level, const std::string& message) const {
    if (host) {
        host->Log(level, message);
    }
    LogCallback callback;
    {
        std::scoped_lock lock{frontend_mutex};
        callback = log_callback;
    }
    if (callback) {
        callback(level, message);
    }
}

std::optional<std::string> Engine::LoadData(const std::string& name) const {
    DataProvider provider;
    {
        std::scoped_lock lock{frontend_mutex};
        provider = data_provider;
    }
    if (!provider) {
        return std::nullopt;
    }
    return provider(name);
}

} // namespace Reader
