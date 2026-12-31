// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The Android app's native side: a core loaded (cores/reader_core.h) and run through the session
// the desktop program runs it with (home/src/core_session.*), the game's sound, and the bridge
// to the Kotlin layer: GameNative (the app's own) and ReaderNative, which every reader app has
// (the rest of it is shared/reader/android/reader_jni_common.cpp).
//
// One core a process, and the process goes with the game: GameActivity and ScanService each
// run in a process of their own, so no two emulators ever meet.

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <jni.h>
#include <algorithm>
#include <cstddef>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "android/native/jni_text.h"
#include "core_json.h"
#include "cores/core_info.h"
#include "core_session.h"
#include "game_id.h"
#include "ocr/area_pad.h"
#include "install_discs.h"
#include "reader/core/audio_tap.h"
#include "reader/core/sound_buffer.h"
#include "reader/core/console.h"
#include "reader/core/emulator.h"
#include "reader/core/engine.h"
#include "reader/core/input_filter.h"
#include "reader/core/recording_run.h"

#include <cstdlib>
#include <ctime>
#include <filesystem>
#include "saves_index.h"
#ifndef READER_NO_SAVE_SYNC
#include <filesystem>
#include "reader/save_sync/host.h"
#include "save_sync_pc.h"
#endif

#include "reader/core/crt.h"
#include "reader/core/crt_jni.h"

#define GAME(name) Java_io_github_sommepo_furoshiki_GameNative_##name
#define READER(name) Java_io_github_sommepo_furoshiki_reader_ReaderNative_##name

void ReaderJniCommonLinked();

namespace {
std::mutex g_error_mutex;
std::string g_last_error;
} // namespace

namespace Home {

void CoreLog(uint32_t level, const std::string& text) {
    if (level == READER_CORE_LOG_ERROR) {
        std::scoped_lock lock{g_error_mutex};
        g_last_error = text;
    }
    const int priority = level >= READER_CORE_LOG_ERROR     ? ANDROID_LOG_ERROR
                         : level == READER_CORE_LOG_WARNING ? ANDROID_LOG_WARN
                                                            : ANDROID_LOG_INFO;
    __android_log_write(priority, "Furoshiki", text.c_str());
}

} // namespace Home

namespace {

using Jni::FromJava;
using Jni::ToJava;

JavaVM* g_jvm = nullptr;

// ---- The core ----

std::unique_ptr<Home::CoreSession> g_session;
std::string g_core_path; ///< The file of the core g_session runs
ANativeWindow* g_window = nullptr;
ANativeWindow* g_second_window = nullptr;
int g_width = 0, g_height = 0;

bool LoadCore(const std::string& path, Home::Core& core, std::string& error) {
    void* library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr) {
        error = dlerror();
        return false;
    }
    const auto get = reinterpret_cast<reader_core_get_fn>(dlsym(library, READER_CORE_ENTRY));
    const reader_core_api* api = get != nullptr ? get(READER_CORE_API_VERSION) : nullptr;
    if (api == nullptr || api->info == nullptr || api->info() == nullptr) {
        error = path + " is not a core of this version of the interface";
        return false;
    }
    core = Home::Core{path, api, api->info()};
    return true;
}

// ---- The controller, as GameActivity last told it ----

std::atomic<uint64_t> g_buttons{0};
std::atomic<int32_t> g_sticks[4];
std::atomic<int32_t> g_triggers[2];

void FillPad(uint32_t port, reader_core_pad& state) {
    if (port != 0) {
        return;
    }
    state.connected = 1;
    state.buttons = g_buttons.load();
    if (!Reader::InputFilter::Instance().SticksHeld()) {
        for (int i = 0; i < 4; ++i) {
            state.sticks[i] = static_cast<int16_t>(g_sticks[i].load());
        }
    }
    state.triggers[0] = static_cast<uint8_t>(g_triggers[0].load());
    state.triggers[1] = static_cast<uint8_t>(g_triggers[1].load());
}

// ---- The game's sound ----

/// What a core without a sound output of its own plays (reader_core_host.play). The core's pieces
/// come unevenly, so they wait in a buffer from which the output takes what it needs.
class Sound {
public:
    void Play(const int16_t* samples, size_t frames, uint32_t rate) {
        std::scoped_lock lock{mutex};
        // Made again for another rate, and when the output was taken away (Bluetooth earbuds
        // that connect or disconnect).
        if (stream == nullptr || rate != stream_rate || AAudioStream_getState(stream) == AAUDIO_STREAM_STATE_DISCONNECTED) {
            Open(rate);
        }
        if (!paused) {
            buffer.Push(samples, frames, rate);
        }
        Account(rate);
    }
    void Pause(bool pause) {
        std::scoped_lock lock{mutex};
        paused = pause;
        if (stream != nullptr) {
            pause ? AAudioStream_requestPause(stream) : AAudioStream_requestStart(stream);
        }
    }

private:
    static aaudio_data_callback_result_t Fill(AAudioStream*, void* user, void* data, int32_t frames) {
        auto& buffer = static_cast<Sound*>(user)->buffer;
        auto* out = static_cast<int16_t*>(data);
        const size_t wanted = static_cast<size_t>(frames);
        const size_t have = buffer.Pull(out, wanted);
        if (have < wanted) {
            std::fill(out + have * 2, out + wanted * 2, int16_t{0});
            buffer.RanDry();
        }
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    void Open(uint32_t rate) {
        if (stream != nullptr) {
            AAudioStream_close(stream);
            stream = nullptr;
        }
        AAudioStreamBuilder* builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) {
            return;
        }
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setSampleRate(builder, static_cast<int32_t>(rate));
        AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
        AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_SONIFICATION);
        AAudioStreamBuilder_setDataCallback(builder, &Fill, this);
        if (AAudioStreamBuilder_openStream(builder, &stream) == AAUDIO_OK) {
            stream_rate = rate;
            if (!paused) {
                AAudioStream_requestStart(stream);
            }
        } else {
            stream = nullptr;
        }
        AAudioStreamBuilder_delete(builder);
    }

    /// Once a minute, in the log, when the sound had gaps or was cut.
    void Account(uint32_t rate) {
        const auto now = std::chrono::steady_clock::now();
        const double seconds = std::chrono::duration<double>(now - counted).count();
        if (seconds < 60) {
            return;
        }
        const Reader::SoundBuffer::Counts counts = buffer.TakeCounts();
        // Longer than a minute: the game was paused or has just started.
        if (seconds < 62 && (counts.dry > 0 || counts.cuts > 0)) {
            __android_log_print(ANDROID_LOG_INFO, "Furoshiki",
                                "sound: ran dry %d times, cut %d times in the last minute (%d ms waiting; the core gave "
                                "%.0f frames a second at %u)",
                                counts.dry, counts.cuts, buffer.WaitingMs(), static_cast<double>(counts.given) / seconds, rate);
        }
        counted = now;
    }

    std::mutex mutex;
    AAudioStream* stream = nullptr;
    uint32_t stream_rate = 0;
    bool paused = false;
    std::chrono::steady_clock::time_point counted{};
    // The output fills its own buffer with silence at the start, so the whole reserve is here.
    Reader::SoundBuffer buffer{{.cushion_ms = 60, .target_ms = 60, .most_ms = 200}};
};

Sound g_sound;

// ---- What the native side says to Kotlin ----

jclass g_bridge = nullptr;
jmethodID g_on_text_event, g_on_layout, g_on_log, g_on_profile_status, g_find_profile, g_profile_source,
    g_load_profile_data, g_on_game_started, g_on_game_stopped, g_user_script, g_bundled_script,
    g_user_script_names, g_bundled_script_names, g_script_chosen;

jbyteArray ToBytes(JNIEnv* env, const std::string& text) {
    const jbyteArray array = env->NewByteArray(static_cast<jsize>(text.size()));
    if (array != nullptr) {
        env->SetByteArrayRegion(array, 0, static_cast<jsize>(text.size()), reinterpret_cast<const jbyte*>(text.data()));
    }
    return array;
}

std::optional<std::string> FromBytes(JNIEnv* env, jbyteArray array) {
    if (array == nullptr) {
        return std::nullopt;
    }
    const jsize size = env->GetArrayLength(array);
    std::string out(static_cast<std::size_t>(size), '\0');
    env->GetByteArrayRegion(array, 0, size, reinterpret_cast<jbyte*>(out.data()));
    return out;
}

bool ClearException(JNIEnv* env, const char* what) {
    if (!env->ExceptionCheck()) {
        return false;
    }
    env->ExceptionDescribe();
    env->ExceptionClear();
    Home::CoreLog(READER_CORE_LOG_ERROR, std::string("a Kotlin callback threw: ") + what);
    return true;
}

/**
 * Everything the native side says to Kotlin is said on one thread of the bridge's own, which
 * stays attached to the Java runtime: the engine's callbacks arrive on the emulator's threads,
 * which come and go. Those hand their work over and, where they need an answer, wait for it.
 */
class Courier {
public:
    void Start() {
        std::scoped_lock lock{mutex};
        if (!worker.joinable()) {
            worker = std::thread([this] { Run(); });
        }
    }

    void Post(std::function<void(JNIEnv*)> job) {
        {
            std::scoped_lock lock{mutex};
            if (!worker.joinable()) {
                return;
            }
            jobs.push_back(std::move(job));
        }
        wake.notify_one();
    }

    void Call(const std::function<void(JNIEnv*)>& job) {
        if (std::this_thread::get_id() == worker.get_id()) {
            job(env);
            return;
        }
        std::mutex done_mutex;
        std::condition_variable done_wake;
        bool done = false;
        Post([&](JNIEnv* attached) {
            job(attached);
            {
                std::scoped_lock lock{done_mutex};
                done = true;
            }
            done_wake.notify_one();
        });
        std::unique_lock lock{done_mutex};
        done_wake.wait(lock, [&] { return done; });
    }

private:
    void Run() {
        JavaVMAttachArgs arguments{};
        arguments.version = JNI_VERSION_1_6;
        arguments.name = "ReaderBridge";
        if (g_jvm->AttachCurrentThread(&env, &arguments) != JNI_OK) {
            return;
        }
        std::unique_lock lock{mutex};
        for (;;) {
            wake.wait(lock, [this] { return !jobs.empty(); });
            auto job = std::move(jobs.front());
            jobs.pop_front();
            lock.unlock();
            job(env);
            lock.lock();
        }
    }

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void(JNIEnv*)>> jobs;
    std::thread worker;
    JNIEnv* env = nullptr;
};

Courier g_courier;
/// Set while a profile is being loaded: only then may it ask for its data files.
thread_local bool t_loading_profile = false;

void SendBytes(jmethodID method, const char* what, const std::string& payload) {
    g_courier.Post([method, what, payload](JNIEnv* env) {
        const jbyteArray bytes = ToBytes(env, payload);
        env->CallStaticVoidMethod(g_bridge, method, bytes);
        ClearException(env, what);
        env->DeleteLocalRef(bytes);
    });
}

void ReportStatus(bool loaded, std::size_t hooks, const std::string& message) {
    g_courier.Post([loaded, hooks, message](JNIEnv* env) {
        const jbyteArray text = ToBytes(env, message);
        env->CallStaticVoidMethod(g_bridge, g_on_profile_status, static_cast<jboolean>(loaded), static_cast<jint>(hooks), text);
        ClearException(env, "onProfileStatus");
        env->DeleteLocalRef(text);
    });
}

/// Asks Kotlin for a file by a name: a profile's source, or one of its data files.
std::optional<std::string> AskForFile(jmethodID method, const char* what, const std::string& name) {
    std::optional<std::string> result;
    g_courier.Call([&](JNIEnv* env) {
        const jstring text = ToJava(env, name.c_str());
        const auto data = static_cast<jbyteArray>(env->CallStaticObjectMethod(g_bridge, method, text));
        const bool threw = ClearException(env, what);
        env->DeleteLocalRef(text);
        if (!threw) {
            result = FromBytes(env, data);
        }
        if (data != nullptr) {
            env->DeleteLocalRef(data);
        }
    });
    return result;
}

/// Where scripts are kept, in order of precedence, for Reader::ChooseScript: the app's folder,
/// then its assets. The same order as the desktop's (reader_session.cpp, PlainPlaces).
std::vector<Reader::ScriptPlace> ScriptPlaces() {
    const auto place = [](jmethodID file, const char* file_name, jmethodID names, const char* names_name) {
        Reader::ScriptPlace out;
        out.read = [file, file_name](const std::string& name) { return AskForFile(file, file_name, name); };
        out.names = [names, names_name] {
            std::vector<std::string> list;
            const auto text = AskForFile(names, names_name, "");
            std::size_t begin = 0;
            while (text && begin < text->size()) {
                const std::size_t end = std::min(text->find('\n', begin), text->size());
                if (end > begin) {
                    list.push_back(text->substr(begin, end - begin));
                }
                begin = end + 1;
            }
            return list;
        };
        return out;
    };
    return {place(g_user_script, "userScript", g_user_script_names, "userScriptNames"),
            place(g_bundled_script, "bundledScript", g_bundled_script_names, "bundledScriptNames")};
}

/// What the open core says of itself: the core.json beside it, or its own description where there
/// is none (a core packed with the app). Written by open() before the core's thread starts.
::Cores::CoreManifest g_core_manifest;

::Cores::CoreManifest ManifestOf(const Home::Core& core) {
    const std::size_t name = core.path.find_last_of('/') + 1;
    std::ifstream in{core.path.substr(0, name) + "core.json", std::ios::binary};
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    ::Cores::CoreManifest manifest;
    std::string why;
    if (!::Cores::ParseCoreJson(text, manifest, why)) {
        (void)::Cores::ParseCoreJson(Home::CoreJson(core, ::Cores::CoreIdOfFile(core.path.substr(name))), manifest, why);
    }
    return manifest;
}

/// GameNative and its onSay, found by open() before a session is tied.
jclass g_game_native = nullptr;
jmethodID g_on_say = nullptr;

/// Shows the player a message over the game, as a toast.
void Say(const std::string& line) {
    g_courier.Post([line](JNIEnv* env) {
        const jbyteArray bytes = ToBytes(env, line);
        env->CallStaticVoidMethod(g_game_native, g_on_say, bytes);
        ClearException(env, "onSay");
        env->DeleteLocalRef(bytes);
    });
}

/// The game's script: its own, or its engine's (Reader::ChooseScript), for the interface
/// version the open core offers, as the desktop chooses it (reader_session.cpp).
/// With `say`, the player is told of a script passed over, as MainWindow::ScriptProblem does.
std::optional<Reader::ScriptChoice> ChosenScript(const std::string& game_id, bool say = false) {
    std::optional<Reader::ScriptPassedOver> passed;
    auto choice = Reader::ChooseScript(game_id, Reader::Engine::Instance().ModuleNames(), ScriptPlaces(),
                                       g_core_manifest.script_api, &passed);
    if (say && passed) {
        const std::string problem = ::Cores::ScriptApiProblem(passed->script_api, g_core_manifest);
        __android_log_print(ANDROID_LOG_WARN, "Furoshiki", "script %s is for script interface %d, this core offers %d: %s",
                            passed->name.c_str(), passed->script_api, g_core_manifest.script_api, problem.c_str());
        Say("Playing without the game script. " + problem);
    }
    return choice;
}

/// What the core last said of a savestate written (what 0) or loaded (1) in a slot: the app
/// asks for it (stateReply) to tell the player how a save or a load really went.
struct StateReply {
    uint64_t serial{};
    int32_t result{};
    std::string message;
};
std::mutex g_state_mutex;
std::map<std::pair<int32_t, int32_t>, StateReply> g_state_replies;
uint64_t g_state_serial{0};

/// Loads the running game's profile, on the core's thread, before any of the game's code runs.
void LoadProfile(const std::string& game_id) {
    auto& engine = Reader::Engine::Instance();
    if (g_bridge == nullptr || game_id.empty()) {
        return;
    }
    const auto source = ChosenScript(game_id, true);
    AskForFile(g_script_chosen, "scriptChosen", game_id + "\n" + (source ? source->name : std::string{}));
    if (!source) {
        engine.UnloadProfile();
        ReportStatus(false, 0, "");
        return;
    }
    t_loading_profile = true;
    const bool loaded = engine.LoadProfile(*source);
    t_loading_profile = false;
    if (loaded) {
        ReportStatus(true, engine.HookCount(), "");
    } else {
        ReportStatus(false, 0, engine.LastError());
    }
}

/// The running game's profile loaded again at the next frame, on the core's thread.
void ReloadProfile() {
    Reader::Engine::Instance().Post([] { LoadProfile(Reader::Engine::Instance().GameId()); });
}

void InstallEngineCallbacks() {
    auto& engine = Reader::Engine::Instance();
    g_courier.Start();
    engine.SetEventCallback([](const Reader::TextEvent& event) {
        SendBytes(g_on_text_event, "onTextEvent", event.ToJson());
    });
    engine.SetLayoutCallback([](const Reader::TextLayout& layout) {
        SendBytes(g_on_layout, "onLayout", layout.ToJson());
    });
    engine.SetLogCallback([](Reader::LogLevel level, const std::string& message) {
        g_courier.Post([level, message](JNIEnv* env) {
            const jbyteArray bytes = ToBytes(env, message);
            env->CallStaticVoidMethod(g_bridge, g_on_log, static_cast<jint>(level), bytes);
            ClearException(env, "onLog");
            env->DeleteLocalRef(bytes);
        });
    });
    engine.SetDataProvider([](const std::string& name) -> std::optional<std::string> {
        return t_loading_profile ? AskForFile(g_load_profile_data, "loadProfileData", name) : std::nullopt;
    });
    engine.SetHookPredicate([](const std::string& game_id) {
        const auto choice = ChosenScript(game_id);
        return choice && choice->WantsHooks();
    });
}

#ifndef READER_NO_SAVE_SYNC
/// The PC engine cores' saves folders (the core's key and its saves folder), for the "pc" naming:
/// their games are synced as PC games, named by their title records (SaveSync::Pc::EngineGames).
std::vector<std::pair<std::string, std::filesystem::path>> g_engine_saves;

/// Tells the "pc" naming where each PC engine core's game keeps its saves, and where a running
/// game's are when its core says so.
void SetEngineGames(std::string_view running_core = {}, std::string_view running_id = {},
                    const std::string& running_folder = {}) {
    SaveSync::Pc::SetGames(SaveSync::Pc::EngineGameSaves(g_engine_saves, running_core, running_id,
                                                         std::filesystem::path(running_folder)));
}

/// The core's moments for save sync, as the desktop program's (MainWindow::StartSaveSync).
void TieSaveSync(Home::CoreSession& session) {
    const std::string console = session.Info().key;
    // A PC engine core's game (System 4, BGI, Lucifen, CatSystem2, NScripter) is synced as the PC game it is: the "pc" console's,
    // named by its title record.
    const bool engine = SaveSync::Pc::IsEngineCore(console);
    const std::string key = engine ? "pc" : console;
    if ((session.Features() & READER_CORE_HAS_SAVE_SYNC) == 0 || !SaveSync::Host::HasNaming(key)) {
        return;
    }
    session.SetSavesOpeningCallback([key, engine, console](const Home::CoreSession::SavesOpening& opening) {
        std::string game = opening.game_id;
        std::string title = opening.title;
        if (engine) {
            const SaveSync::Pc::EngineGame* known = SaveSync::Pc::EngineGameOf(console, opening.game_id);
            if (known == nullptr) {
                return 0; // a game no title record names for sync: its saves stay here
            }
            const std::string folder = opening.locations.empty() ? std::string{} : opening.locations.front().path;
            SetEngineGames(console, opening.game_id, folder);
            game = known->key;
            title = known->name;
        }
        if (SaveSync::ConsoleHost* host = SaveSync::Host::Of(key)) {
            host->GameStarting(game, title);
        }
        return 0;
    });
    session.SetSavesWrittenCallback([key](const std::string&, const std::string&, uint32_t) {
        if (SaveSync::ConsoleHost* host = SaveSync::Host::Of(key)) {
            host->NoteSaved();
        }
    });
    session.SetStopListener([key] {
        if (SaveSync::ConsoleHost* host = SaveSync::Host::Of(key)) {
            host->GameStopped();
        }
    });
}
#endif

void TieSession() {
    Home::CoreSession& session = *g_session;
#ifndef READER_NO_SAVE_SYNC
    TieSaveSync(session);
#endif
    session.SetPadSource(&FillPad);
    session.SetStateCallback([](uint32_t what, int32_t slot, int32_t result, const std::string& message) {
        std::scoped_lock lock{g_state_mutex};
        g_state_replies[{static_cast<int32_t>(what), slot}] = StateReply{++g_state_serial, result, message};
    });
    // A core's message for the player, as a toast.
    session.SetNotifyCallback([](const std::string& title, const std::string& text) {
        Say(title.empty() ? text : text.empty() ? title : title + " · " + text);
    });
    session.SetPlaySink([](const int16_t* samples, size_t frames, uint32_t rate) { g_sound.Play(samples, frames, rate); });
    session.SetGameCallbacks(
        [](const std::string& game_id, const std::string& title) {
            if (g_bridge == nullptr) {
                return;
            }
            g_courier.Call([&](JNIEnv* env) {
                const jstring id = ToJava(env, game_id.c_str());
                const jbyteArray name = ToBytes(env, title);
                env->CallStaticVoidMethod(g_bridge, g_on_game_started, id, name);
                ClearException(env, "onGameStarted");
                env->DeleteLocalRef(id);
                env->DeleteLocalRef(name);
            });
            LoadProfile(game_id);
        },
        [] {
            if (g_bridge != nullptr) {
                g_courier.Post([](JNIEnv* env) {
                    env->CallStaticVoidMethod(g_bridge, g_on_game_stopped);
                    ClearException(env, "onGameStopped");
                });
            }
        });
}

std::string JsonText(const char* text) {
    std::string out = "\"";
    for (const char* at = text != nullptr ? text : ""; *at != '\0'; ++at) {
        if (*at == '"' || *at == '\\') {
            out += '\\';
        }
        out += static_cast<unsigned char>(*at) < 0x20 ? ' ' : *at;
    }
    return out + "\"";
}

} // namespace

#ifndef READER_NO_SAVE_SYNC
void Reader::Emu::ConfigureSaveSync(const SaveSync::ConsoleHost::Settings& settings) {
    SaveSync::Host::Set(settings);
}
#endif

extern "C" {

JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) {
    g_jvm = vm;
    return JNI_VERSION_1_6;
}

// ---- GameNative ----

JNIEXPORT jstring JNICALL GAME(open)(JNIEnv* env, jobject self, jstring core_path, jstring data, jstring saves, jstring states,
                                     jstring system) {
    Home::Core core;
    std::string error;
    if (!LoadCore(FromJava(env, core_path), core, error)) {
        return ToJava(env, error.c_str());
    }
    if (g_game_native == nullptr) {
        g_game_native = static_cast<jclass>(env->NewGlobalRef(env->GetObjectClass(self)));
        g_on_say = env->GetStaticMethodID(g_game_native, "onSay", "([B)V");
    }
    g_courier.Start();
    Reader::Emu::SetSession(nullptr);
    g_session = std::make_unique<Home::CoreSession>(core);
    g_core_path = core.path;
    g_core_manifest = ManifestOf(core);
    {
        std::scoped_lock lock{g_state_mutex};
        g_state_replies.clear();
    }
    // A core keeps the strings of its folders, which it copies at init.
    const std::string data_text = FromJava(env, data), saves_text = FromJava(env, saves),
                      states_text = FromJava(env, states), system_text = FromJava(env, system);
    const reader_core_paths paths{sizeof(reader_core_paths), data_text.c_str(), saves_text.c_str(), states_text.c_str(),
                                  system_text.c_str()};
    TieSession();
    if (!g_session->Start(paths, error)) {
        Reader::Emu::SetSession(nullptr);
        g_session.reset();
        return ToJava(env, error.c_str());
    }
    Reader::Emu::SetSession(g_session.get());
    // A core from before the kinds of screen draws the older settings that come nearest.
    const reader_core_info& info = g_session->Info();
    const auto* const end = info.settings + info.setting_count;
    const auto* const crt = std::find_if(info.settings, end, [](const reader_core_setting& setting) {
        return std::string_view(setting.key) == READER_CORE_SETTING_CRT;
    });
    Reader::Crt::SetOldCore(crt != end && crt->high < READER_CORE_CRT_SCREENS);
    return nullptr;
}

JNIEXPORT jstring JNICALL GAME(info)(JNIEnv* env, jobject) {
    if (!g_session) {
        return nullptr;
    }
    // core.json's text (home/src/core_json.h), as the desktop program writes it.
    const Home::Core core{g_core_path, &g_session->Api(), &g_session->Info()};
    const std::string file = g_core_path.substr(g_core_path.find_last_of('/') + 1);
    return ToJava(env, Home::CoreJson(core, ::Cores::CoreIdOfFile(file)).c_str());
}

/// {id, title} of the game in `path`, or null when it is no game of this core's.
JNIEXPORT jobjectArray JNICALL GAME(identify)(JNIEnv* env, jobject, jstring path) {
    if (!g_session || !READER_CORE_HAS_FIELD(g_session->Api(), identify)) {
        return nullptr;
    }
    char id[64] = {}, title[256] = {};
    const std::string file = FromJava(env, path);
    if (g_session->Api().identify(file.c_str(), id, sizeof(id), title, sizeof(title)) != 0) {
        return nullptr;
    }
    const jobjectArray out = env->NewObjectArray(2, env->FindClass("java/lang/String"), nullptr);
    env->SetObjectArrayElement(out, 0, ToJava(env, id));
    env->SetObjectArrayElement(out, 1, ToJava(env, title));
    return out;
}

/// What the shared reader (shared/identify/game_id.h) says of `path`, with no core loaded:
/// {"found", console, id, title}, {"none"} for a file it reads that is no game, or {"unknown"}
/// for a kind of file only a core can say.
JNIEXPORT jobjectArray JNICALL GAME(readId)(JNIEnv* env, jobject, jstring path) {
    Identify::Game game;
    const Identify::Result result = Identify::IdentifyFile(FromJava(env, path), game);
    const bool found = result == Identify::Result::Found;
    const jobjectArray out = env->NewObjectArray(found ? 4 : 1, env->FindClass("java/lang/String"), nullptr);
    env->SetObjectArrayElement(out, 0, ToJava(env, found ? "found" : result == Identify::Result::NotAGame ? "none" : "unknown"));
    if (found) {
        env->SetObjectArrayElement(out, 1, ToJava(env, game.console.c_str()));
        env->SetObjectArrayElement(out, 2, ToJava(env, game.id.c_str()));
        env->SetObjectArrayElement(out, 3, ToJava(env, game.title.c_str()));
    }
    return out;
}

/// The art the game's own file carries, written to `to`.
JNIEXPORT jboolean JNICALL GAME(gameArt)(JNIEnv* env, jobject, jstring path, jstring to) {
    if (!g_session || !READER_CORE_HAS_FIELD(g_session->Api(), game_art) || g_session->Api().game_art == nullptr) {
        return JNI_FALSE;
    }
    return g_session->Api().game_art(FromJava(env, path).c_str(), FromJava(env, to).c_str()) == 0 ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL GAME(setSurface)(JNIEnv* env, jobject, jobject surface, jint width, jint height, jfloat scale) {
    ANativeWindow* window = surface != nullptr ? ANativeWindow_fromSurface(env, surface) : nullptr;
    g_width = width;
    g_height = height;
    if (g_session) {
        const reader_core_window given{sizeof(reader_core_window), READER_CORE_WINDOW_ANDROID, window, nullptr,
                                       static_cast<uint32_t>(width), static_cast<uint32_t>(height), scale};
        g_session->SetWindow(given);
    }
    // The core's EGL surface holds a reference of its own to the window it draws on now.
    if (g_window != nullptr) {
        ANativeWindow_release(g_window);
    }
    g_window = window;
}

JNIEXPORT jstring JNICALL GAME(lastError)(JNIEnv* env, jobject) {
    std::scoped_lock lock{g_error_mutex};
    return g_last_error.empty() ? nullptr : ToJava(env, g_last_error.c_str());
}

JNIEXPORT void JNICALL GAME(setSecondSurface)(JNIEnv* env, jobject, jobject surface, jint width, jint height) {
    ANativeWindow* window = surface != nullptr ? ANativeWindow_fromSurface(env, surface) : nullptr;
    if (g_session) {
        const reader_core_window given{sizeof(reader_core_window), READER_CORE_WINDOW_ANDROID, window, nullptr,
                                       static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1.0f};
        g_session->SetSecondWindow(given);
    }
    if (g_second_window != nullptr) {
        ANativeWindow_release(g_second_window);
    }
    g_second_window = window;
}

JNIEXPORT jintArray JNICALL GAME(screenRects)(JNIEnv* env, jobject) {
    if (!g_session || !g_session->Running()) {
        return nullptr;
    }
    const Home::CoreSession::Rect upper = g_session->ScreenRect(0), lower = g_session->ScreenRect(1);
    const jint values[8] = {upper.x, upper.y, upper.width, upper.height, lower.x, lower.y, lower.width, lower.height};
    const jintArray out = env->NewIntArray(8);
    if (out != nullptr) {
        env->SetIntArrayRegion(out, 0, 8, values);
    }
    return out;
}

JNIEXPORT void JNICALL GAME(pointer)(JNIEnv*, jobject, jint screen, jfloat x, jfloat y, jboolean pressed) {
    if (g_session) {
        g_session->Pointer(static_cast<uint32_t>(screen), 0, pressed != JNI_FALSE ? READER_CORE_POINTER_PRESSED : 0u, x, y);
    }
}

// Placing an OCR text area with a controller (ocr/OcrPad.kt): one at a time, on the UI's thread.
static Ocr::AreaPad g_area_pad;

JNIEXPORT void JNICALL GAME(areaPadOpen)(JNIEnv*, jobject) {
    g_area_pad = Ocr::AreaPad{};
}

JNIEXPORT jfloatArray JNICALL GAME(areaPadStep)(JNIEnv* env, jobject, jfloat move_x, jfloat move_y, jfloat size_x, jfloat size_y,
                                                jint pad_x, jint pad_y, jfloat seconds, jfloat aspect, jfloat x, jfloat y,
                                                jfloat width, jfloat height) {
    Ocr::AreaBox area{x, y, width, height};
    if (!g_area_pad.Step({move_x, move_y, size_x, size_y, pad_x, pad_y}, seconds, aspect, area)) {
        return nullptr;
    }
    const jfloat values[4]{area.x, area.y, area.width, area.height};
    const jfloatArray out = env->NewFloatArray(4);
    if (out != nullptr) {
        env->SetFloatArrayRegion(out, 0, 4, values);
    }
    return out;
}

JNIEXPORT void JNICALL GAME(mouse)(JNIEnv*, jobject, jfloat x, jfloat y, jboolean left, jboolean right) {
    if (g_session) {
        const uint32_t flags = (left != JNI_FALSE ? READER_CORE_POINTER_PRESSED : 0u) |
                               (right != JNI_FALSE ? READER_CORE_POINTER_SECONDARY : 0u);
        g_session->Pointer(0, 0, flags, x, y);
    }
}

JNIEXPORT jstring JNICALL GAME(load)(JNIEnv* env, jobject, jstring path) {
    std::string error = "no core";
    if (g_session && g_session->LoadGame(FromJava(env, path), error)) {
        return nullptr;
    }
    return ToJava(env, error.c_str());
}

JNIEXPORT void JNICALL GAME(pause)(JNIEnv*, jobject, jboolean paused) {
    g_sound.Pause(paused != JNI_FALSE);
    if (g_session) {
        g_session->Pause(paused != JNI_FALSE);
    }
}

JNIEXPORT void JNICALL GAME(stop)(JNIEnv*, jobject) {
    if (g_session) {
        g_session->Stop();
    }
}

JNIEXPORT void JNICALL GAME(setPad)(JNIEnv*, jobject, jlong buttons, jint left_x, jint left_y, jint right_x, jint right_y,
                                    jint left_trigger, jint right_trigger) {
    g_buttons = static_cast<uint64_t>(buttons);
    g_sticks[0] = left_x;
    g_sticks[1] = left_y;
    g_sticks[2] = right_x;
    g_sticks[3] = right_y;
    g_triggers[0] = left_trigger;
    g_triggers[1] = right_trigger;
}

JNIEXPORT jboolean JNICALL GAME(saveState)(JNIEnv*, jobject, jint slot) {
    return g_session && g_session->SaveState(slot) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL GAME(loadState)(JNIEnv*, jobject, jint slot) {
    return g_session && g_session->LoadState(slot) ? JNI_TRUE : JNI_FALSE;
}

/// The core's last answer about a savestate written (`what` 0) or loaded (1) in `slot`, as
/// "serial\nresult\nmessage" (result 0: done), or null when it has not answered since the core
/// was opened. The serial grows with every answer: a caller notes it before asking for a state
/// and waits for another.
JNIEXPORT jstring JNICALL GAME(stateReply)(JNIEnv* env, jobject, jint what, jint slot) {
    std::scoped_lock lock{g_state_mutex};
    const auto found = g_state_replies.find({what, slot});
    if (found == g_state_replies.end()) {
        return nullptr;
    }
    const std::string text = std::to_string(found->second.serial) + "\n" + std::to_string(found->second.result) + "\n" + found->second.message;
    return ToJava(env, text.c_str());
}

/// Where the running core says the game `game_id` keeps its own saves: a line each,
/// "kind\tlabel\tpath" (reader_core_save_kind). Empty when the core names none.
JNIEXPORT jstring JNICALL GAME(saveSpots)(JNIEnv* env, jobject, jstring game_id) {
    std::string out;
    if (g_session) {
        for (const Home::CoreSession::SaveLocation& location : g_session->SaveLocations(FromJava(env, game_id))) {
            out += std::to_string(location.kind) + "\t" + location.label + "\t" + location.path + "\n";
        }
    }
    return ToJava(env, out.c_str());
}

/// The newest time a file of the saves in `spots` (saveSpots' lines) was written, by the rule
/// the desktop uses too (Saves::NewestSave): 0 with none.
JNIEXPORT jlong JNICALL GAME(newestSave)(JNIEnv* env, jobject, jstring spots) {
    const std::string text = FromJava(env, spots);
    std::vector<Saves::SaveSpot> list;
    std::size_t begin = 0;
    while (begin < text.size()) {
        const std::size_t end = std::min(text.find('\n', begin), text.size());
        const std::string line = text.substr(begin, end - begin);
        begin = end + 1;
        const std::size_t first = line.find('\t');
        const std::size_t second = first == std::string::npos ? first : line.find('\t', first + 1);
        if (second == std::string::npos) {
            continue;
        }
        Saves::SaveSpot spot;
        spot.kind = std::atoi(line.substr(0, first).c_str());
        spot.label = line.substr(first + 1, second - first - 1);
        spot.path = std::filesystem::path(line.substr(second + 1));
        list.push_back(std::move(spot));
    }
    return static_cast<jlong>(Saves::NewestSave(list));
}

/// Renames the states in `states` that are named after the game's file alone to the names
/// with its ID (Saves::AdoptOldStates); how many were renamed.
JNIEXPORT jint JNICALL GAME(adoptStates)(JNIEnv* env, jobject, jstring states, jstring file, jstring id) {
    return Saves::AdoptOldStates(std::filesystem::path(FromJava(env, states)), FromJava(env, file), FromJava(env, id));
}

/// The CRT filter's settings live in this library (the settings page's), the shader's values in the core.
JNIEXPORT void JNICALL GAME(sendCrt)(JNIEnv*, jobject) {
    static std::string sent;
    std::string now = Reader::Crt::ForCore();
    if (g_session && now != sent) {
        sent = now;
        g_session->ApplySettings({{READER_CORE_SETTING_CRT, std::move(now)}});
    }
}

/// Save sync for the console of `key`, with or without its core in this process: the Save sync
/// page works with no game running. `savedata` as that console's core keeps it.
JNIEXPORT void JNICALL GAME(startSaveSync)(JNIEnv* env, jobject self, jstring key, jstring savedata, jstring data,
                                           jstring device) {
#ifndef READER_NO_SAVE_SYNC
    static jclass game_class = static_cast<jclass>(env->NewGlobalRef(env->GetObjectClass(self)));
    static jmethodID on_say = env->GetStaticMethodID(game_class, "onSay", "([B)V");
    g_courier.Start();
    std::string console = FromJava(env, key);
    if (SaveSync::Pc::IsEngineCore(console)) {
        // A PC engine core's games are synced as the PC games they are (TieSaveSync), all of them
        // through the one "pc" console, started once.
        g_engine_saves.emplace_back(console, std::filesystem::path(FromJava(env, savedata)));
        SetEngineGames();
        static bool pc_started = false;
        if (pc_started) {
            return;
        }
        pc_started = true;
        console = "pc";
    }
    // Save sync's notes (state.json) say which version each save in the folder is. They are
    // true of one save folder: after another was chosen they would call a save a known version
    // that is another, and a save could be sent over a newer one of the service. The notes name
    // the folder they were made for and are set aside when it is another: every save there is
    // then compared anew, and one that differs from the service's is asked about. What still
    // runs on the old folder is ended first, so that it cannot write the notes back.
    if (console != "pc") {
        if (SaveSync::ConsoleHost* running = SaveSync::Host::Of(console)) {
            running->Shutdown();
        }
        std::error_code error;
        const std::filesystem::path notes = std::filesystem::path(FromJava(env, data));
        std::filesystem::create_directories(notes, error);
        std::string made_for = std::filesystem::weakly_canonical(std::filesystem::path(FromJava(env, savedata)), error).string();
        if (error || made_for.empty()) {
            made_for = FromJava(env, savedata);
        }
        std::string noted;
        {
            std::ifstream in{notes / "saves-folder.txt", std::ios::binary};
            std::getline(in, noted);
        }
        if (!noted.empty() && noted != made_for && std::filesystem::exists(notes / "state.json", error)) {
            const std::string aside = "state.before-" + std::to_string(static_cast<long long>(std::time(nullptr))) + ".json";
            std::filesystem::rename(notes / "state.json", notes / aside, error);
            __android_log_print(ANDROID_LOG_INFO, "Furoshiki", "%s: the save folder changed, save sync's notes set aside as %s%s",
                                console.c_str(), aside.c_str(), error ? " (failed)" : "");
        }
        if (noted != made_for) {
            std::ofstream out{notes / "saves-folder.txt", std::ios::binary | std::ios::trunc};
            out << made_for << "\n";
        }
    }
    SaveSync::Host::StartConsole(console, FromJava(env, savedata), FromJava(env, data), {},
                                 [](const std::string& text) {
                                     g_courier.Post([text](JNIEnv* attached) {
                                         const jbyteArray bytes = ToBytes(attached, text);
                                         attached->CallStaticVoidMethod(game_class, on_say, bytes);
                                         ClearException(attached, "onSay");
                                         attached->DeleteLocalRef(bytes);
                                     });
                                 },
                                 FromJava(env, device));
#endif
}

// ---- What the menu over a game offers besides: savestate slots, discs, as the core has them ----

/// The core's features (READER_CORE_HAS_*), 0 without a core.
// ---- The Saves screen (SavesActivity.kt): what the consoles' folders hold, and save sync's notes ----

/// The savestates in a console's states folder, as JSON (Saves::StatesJson).
JNIEXPORT jbyteArray JNICALL GAME(listStates)(JNIEnv* env, jobject, jstring states) {
    return ToBytes(env, Saves::StatesJson(Saves::ListStates(std::filesystem::path(FromJava(env, states)))));
}

/// The games' own saves of the console `key` in its save folder, as JSON (Saves::SavesJson).
JNIEXPORT jbyteArray JNICALL GAME(listSaves)(JNIEnv* env, jobject, jstring key, jstring savedata) {
    return ToBytes(env, Saves::SavesJson(Saves::ListSaves(FromJava(env, key), std::filesystem::path(FromJava(env, savedata)))));
}

/// What save sync knows of every game of every console started here, as JSON: an array of
/// {console, title, disc, name, here, base, backups}. "[]" in a build without save sync.
JNIEXPORT jbyteArray JNICALL GAME(saveSyncNotes)(JNIEnv* env, jobject) {
    std::string out = "[";
#ifndef READER_NO_SAVE_SYNC
    bool first = true;
    for (const auto& [key, note] : SaveSync::Host::Notes()) {
        out += first ? "" : ",";
        first = false;
        // A PC game as the Saves page lists it: by its core and the name of its save folder.
        const SaveSync::Pc::EngineGame* game = key == "pc" ? SaveSync::Pc::EngineGameOfKey(note.disc) : nullptr;
        const std::string console = game != nullptr ? game->core : key;
        const std::string disc = game != nullptr ? SaveSync::Pc::FolderName(*game) : note.disc;
        out += "{\"console\":" + JsonText(console.c_str()) + ",\"title\":" + JsonText(note.title.c_str()) +
               ",\"disc\":" + JsonText(disc.c_str()) + ",\"name\":" + JsonText(note.name.c_str()) +
               ",\"here\":" + (note.here ? "true" : "false") + ",\"base\":" + std::to_string(note.base) + ",\"backups\":[";
        for (size_t i = 0; i < note.backups.size(); ++i) {
            out += (i > 0 ? "," : "") + JsonText(note.backups[i].c_str());
        }
        out += "]}";
    }
#endif
    return ToBytes(env, out + "]");
}

/// Puts one of save sync's backups of a game in place (ConsoleHost::RestoreBackup), in the background.
JNIEXPORT void JNICALL GAME(restoreBackup)(JNIEnv* env, jobject, jstring key, jstring title, jstring backup) {
#ifndef READER_NO_SAVE_SYNC
    const std::string console = FromJava(env, key);
    SaveSync::Host::RestoreBackup(SaveSync::Pc::IsEngineCore(console) ? "pc" : console, FromJava(env, title), FromJava(env, backup));
#else
    (void)env, (void)key, (void)title, (void)backup;
#endif
}

JNIEXPORT jint JNICALL GAME(features)(JNIEnv*, jobject) {
    return g_session ? static_cast<jint>(g_session->Features()) : 0;
}

/// How many savestate slots the core has, numbered from 1.
JNIEXPORT jint JNICALL GAME(stateSlots)(JNIEnv*, jobject) {
    return g_session ? g_session->Info().state_slots : 0;
}

/// When the running game's savestate `slot` was written (ms since 1970): 0 when there is none,
/// -1 when the core does not tell.
JNIEXPORT jlong JNICALL GAME(stateSaved)(JNIEnv*, jobject, jint slot) {
    if (!g_session) {
        return -1;
    }
    const auto info = g_session->StateInfo(slot);
    return !info ? -1 : info->exists ? static_cast<jlong>(std::max<int64_t>(info->saved_ms, 1)) : 0;
}

JNIEXPORT jboolean JNICALL GAME(requiresBootDisc)(JNIEnv* env, jobject, jstring id) {
    return InstallDiscs::For(FromJava(env, id)) != nullptr;
}

JNIEXPORT jint JNICALL GAME(discCount)(JNIEnv*, jobject) {
    return g_session ? static_cast<jint>(g_session->DiscCount()) : 0;
}

JNIEXPORT jint JNICALL GAME(discCurrent)(JNIEnv*, jobject) {
    return g_session ? g_session->DiscCurrent() : -1;
}

JNIEXPORT jint JNICALL GAME(discDrive)(JNIEnv*, jobject) {
    return g_session ? g_session->DiscDrive() : 0;
}

JNIEXPORT jbyteArray JNICALL GAME(discLabel)(JNIEnv* env, jobject, jint index) {
    return ToBytes(env, g_session ? g_session->DiscLabel(static_cast<uint32_t>(index)) : std::string());
}

JNIEXPORT jboolean JNICALL GAME(insertDisc)(JNIEnv*, jobject, jint index) {
    return g_session && g_session->InsertDisc(index) ? JNI_TRUE : JNI_FALSE;
}

/// Another disc of the running game (a game on several discs, Discs.kt): 0 when the core took it.
JNIEXPORT jint JNICALL GAME(addDisc)(JNIEnv* env, jobject, jstring path) {
    return g_session ? static_cast<jint>(g_session->AddDisc(FromJava(env, path))) : -1;
}

/// The patches the core has for a game: [{"name","about","on"}], "on" what it has by itself.
JNIEXPORT jbyteArray JNICALL GAME(patches)(JNIEnv* env, jobject, jstring game_id) {
    std::string json = "[";
    if (g_session) {
        bool first = true;
        for (const Home::CoreSession::Patch& patch : g_session->Patches(FromJava(env, game_id))) {
            json += std::string(first ? "" : ",") + "{\"name\":" + JsonText(patch.name.c_str()) + ",\"about\":" +
                    JsonText(patch.about.c_str()) + ",\"on\":" + (patch.on_by_default ? "true" : "false") + "}";
            first = false;
        }
    }
    json += "]";
    return ToBytes(env, json);
}

JNIEXPORT void JNICALL GAME(applySetting)(JNIEnv* env, jobject, jstring key, jstring value) {
    if (g_session) {
        g_session->ApplySettings({{FromJava(env, key), FromJava(env, value)}});
    }
}

// ---- ReaderNative ----

JNIEXPORT void JNICALL READER(attach)(JNIEnv* env, jobject self) {
    ReaderJniCommonLinked();
    if (g_bridge != nullptr) {
        return;
    }
    const jclass bridge = env->GetObjectClass(self);
    g_bridge = static_cast<jclass>(env->NewGlobalRef(bridge));
    g_on_text_event = env->GetStaticMethodID(g_bridge, "onTextEvent", "([B)V");
    g_on_layout = env->GetStaticMethodID(g_bridge, "onLayout", "([B)V");
    g_on_log = env->GetStaticMethodID(g_bridge, "onLog", "(I[B)V");
    g_on_profile_status = env->GetStaticMethodID(g_bridge, "onProfileStatus", "(ZI[B)V");
    g_find_profile = env->GetStaticMethodID(g_bridge, "findProfile", "(Ljava/lang/String;)[B");
    g_profile_source = env->GetStaticMethodID(g_bridge, "profileSource", "(Ljava/lang/String;)[B");
    g_load_profile_data = env->GetStaticMethodID(g_bridge, "loadProfileData", "(Ljava/lang/String;)[B");
    g_user_script = env->GetStaticMethodID(g_bridge, "userScript", "(Ljava/lang/String;)[B");
    g_bundled_script = env->GetStaticMethodID(g_bridge, "bundledScript", "(Ljava/lang/String;)[B");
    g_user_script_names = env->GetStaticMethodID(g_bridge, "userScriptNames", "(Ljava/lang/String;)[B");
    g_bundled_script_names = env->GetStaticMethodID(g_bridge, "bundledScriptNames", "(Ljava/lang/String;)[B");
    g_script_chosen = env->GetStaticMethodID(g_bridge, "scriptChosen", "(Ljava/lang/String;)[B");
    g_on_game_started = env->GetStaticMethodID(g_bridge, "onGameStarted", "(Ljava/lang/String;[B)V");
    g_on_game_stopped = env->GetStaticMethodID(g_bridge, "onGameStopped", "()V");
    env->DeleteLocalRef(bridge);
    InstallEngineCallbacks();
}

JNIEXPORT void JNICALL READER(reloadProfile)(JNIEnv*, jobject) {
    ReloadProfile();
}

JNIEXPORT void JNICALL READER(setAudioCapture)(JNIEnv*, jobject, jboolean enabled, jint seconds) {
    Reader::AudioTap::Instance().SetEnabled(enabled != JNI_FALSE, static_cast<u32>(seconds > 0 ? seconds : 1));
}

JNIEXPORT jlong JNICALL READER(audioPosition)(JNIEnv*, jobject) {
    return static_cast<jlong>(Reader::AudioTap::Instance().Position());
}

JNIEXPORT jint JNICALL READER(audioSampleRate)(JNIEnv*, jobject) {
    return static_cast<jint>(Reader::AudioTap::SampleRate);
}

JNIEXPORT jshortArray JNICALL READER(readAudio)(JNIEnv* env, jobject, jlong start, jlong end, jlongArray actual_start) {
    u64 first = 0;
    const std::vector<s16> samples = Reader::AudioTap::Instance().Read(static_cast<u64>(start < 0 ? 0 : start),
                                                                       static_cast<u64>(end < 0 ? 0 : end), first);
    if (actual_start != nullptr && env->GetArrayLength(actual_start) > 0) {
        const jlong value = static_cast<jlong>(first);
        env->SetLongArrayRegion(actual_start, 0, 1, &value);
    }
    const jshortArray out = env->NewShortArray(static_cast<jsize>(samples.size()));
    if (out != nullptr && !samples.empty()) {
        env->SetShortArrayRegion(out, 0, static_cast<jsize>(samples.size()), samples.data());
    }
    return out;
}

JNIEXPORT jintArray JNICALL READER(pictureRect)(JNIEnv* env, jobject, jint, jint) {
    if (!g_session || !g_session->Running() || g_width <= 0 || g_height <= 0) {
        return nullptr;
    }
    const Home::CoreSession::Rect rect = g_session->PictureRect();
    if (rect.width <= 0 || rect.height <= 0) {
        return nullptr;
    }
    const jint values[6] = {g_width, g_height, rect.x, rect.y, rect.x + rect.width, rect.y + rect.height};
    const jintArray out = env->NewIntArray(6);
    if (out != nullptr) {
        env->SetIntArrayRegion(out, 0, 6, values);
    }
    return out;
}

JNIEXPORT void JNICALL READER(holdSticks)(JNIEnv*, jobject, jboolean held) {
    Reader::InputFilter::Instance().HoldSticks(held != JNI_FALSE);
}

JNIEXPORT void JNICALL READER(pressButton)(JNIEnv*, jobject, jint bit, jboolean down) {
    Reader::Emu::PressButton(bit, down != JNI_FALSE);
}

JNIEXPORT jintArray JNICALL READER(answerCursor)(JNIEnv* env, jobject) {
    const auto cursor = Reader::Engine::Instance().Cursor();
    if (!cursor) {
        return nullptr;
    }
    const jint values[2]{cursor->index, cursor->horizontal ? 1 : 0};
    const jintArray out = env->NewIntArray(2);
    if (out != nullptr) {
        env->SetIntArrayRegion(out, 0, 2, values);
    }
    return out;
}

JNIEXPORT jboolean JNICALL READER(inGame)(JNIEnv*, jobject) {
    return g_session && g_session->Running() && !g_session->Paused() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jobjectArray JNICALL READER(saveSyncService)(JNIEnv* env, jobject) {
#ifndef READER_NO_SAVE_SYNC
    const SaveSync::Host::Settings settings = SaveSync::Host::Get();
    if (settings.enabled && !settings.addresses.empty() && !settings.code.empty()) {
        const jobjectArray out = env->NewObjectArray(2, env->FindClass("java/lang/String"), nullptr);
        env->SetObjectArrayElement(out, 0, ToJava(env, settings.addresses.c_str()));
        env->SetObjectArrayElement(out, 1, ToJava(env, settings.code.c_str()));
        return out;
    }
#endif
    return nullptr;
}


} // extern "C"

// The CRT picture's settings page (reader/ui/CrtSettings.kt).
READER_CRT_JNI(io_github_sommepo_furoshiki)
