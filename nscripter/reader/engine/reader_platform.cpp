// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The engine's clock, events, picture and sound device, and the thread it runs on.
//
// ReaderRunFrame moves the clock on by 1/60 s for each tick, lets the engine's thread go on and waits until the
// engine waits for something that has not happened yet, or for FrameLimit at most: a script that
// loads pictures or counts in a loop must not hold up the program. The engine sees its own clock,
// which goes from one timer to the next inside the frame, so a wait of 20 ms is 20 ms long and
// not two frames.

#include "reader_platform.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>

#define READER_AUDIO_NO_REDIRECT
#include "reader_audio.h"
#include "reader_engine.h"
#include "reader_files.h"
#include "reader_game.h"
#include "reader_text.h"

namespace {

constexpr auto FrameLimit = std::chrono::milliseconds(12);

/// Thrown out of the engine's code when its thread has to end.
struct EngineEnd {
    int code = 0;
    bool stopped = false; ///< the core asked for it, not the game
};

struct Timer {
    SDL_TimerID id = 0;
    double due = 0;
    Uint32 interval = 0;
    SDL_TimerCallback callback = nullptr;
    void* param = nullptr;
};

std::thread g_thread;
std::mutex g_mutex;
std::condition_variable g_wake;
bool g_waiting = false; ///< the engine waits for the next frame
bool g_stop = false;
std::atomic<bool> g_ending = false; ///< the game is being taken apart: nothing waits or throws
bool g_open = false; ///< the game was read and its first frame may run
ReaderState g_state = ReaderState::Running;
std::string g_error;
std::string g_last_message;
uint64_t g_frame = 0; ///< frames begun

// The engine thread's own.
double g_now = 0;          ///< its clock, ms
uint64_t g_frame_seen = 0; ///< the frame the engine is in
int g_presents = 0;        ///< pictures shown since it last waited
std::vector<Timer> g_timers;
SDL_TimerID g_timer_id = 0;
SDL_Window* g_window = nullptr;

// The picture, handed over under g_mutex.
std::vector<uint32_t> g_picture;
uint32_t g_width = 0, g_height = 0;
bool g_shown = false; ///< the window has a picture that was not taken yet

std::mutex g_input_mutex;
int g_mouse_x = -1, g_mouse_y = -1;
Uint32 g_mouse_buttons = 0;

double FrameStart(uint64_t frame) {
    return static_cast<double>(frame) * 1000.0 / 60.0;
}

/// Copies the window's picture. The caller holds g_mutex; only the engine's thread draws in it.
void TakePicture() {
    if (!g_shown || g_window == nullptr) {
        return;
    }
    SDL_Surface* surface = SDL_GetWindowSurface(g_window);
    if (surface == nullptr || surface->format->BytesPerPixel != 4) {
        return;
    }
    g_shown = false;
    const auto width = std::min(g_width, static_cast<uint32_t>(surface->w));
    const auto height = std::min(g_height, static_cast<uint32_t>(surface->h));
    for (uint32_t y = 0; y < height; ++y) {
        std::memcpy(&g_picture[static_cast<size_t>(y) * g_width],
                    static_cast<const uint8_t*>(surface->pixels) + static_cast<size_t>(y) * surface->pitch, width * 4ull);
    }
}

/// Lets the frame end and waits for the next one.
void EndFrame() {
    ReaderGame::Look();
    std::unique_lock<std::mutex> lock{g_mutex};
    TakePicture();
    g_presents = 0;
    while (g_frame == g_frame_seen && !g_stop) {
        g_waiting = true;
        g_wake.notify_all();
        g_wake.wait(lock);
    }
    g_waiting = false;
    if (g_stop) {
        throw EngineEnd{0, true};
    }
    g_frame_seen = g_frame;
}

/// The end of the frame the engine is in, up to which its clock may go.
double FrameEnd() {
    return FrameStart(g_frame_seen + 1);
}

/// Moves on to the frame that has begun, when the engine was at work across its beginning.
void CatchUp() {
    if (g_ending) {
        return;
    }
    const std::lock_guard<std::mutex> lock{g_mutex};
    if (g_stop) {
        throw EngineEnd{0, true};
    }
    if (g_frame != g_frame_seen) {
        g_frame_seen = g_frame;
        TakePicture();
        g_presents = 0;
    }
    g_now = std::max(g_now, FrameStart(g_frame_seen));
}

/// Calls the timers that are due by `until`, moving the clock on to each. True when one was.
bool FireTimers(double until) {
    const auto next = std::min_element(g_timers.begin(), g_timers.end(),
                                       [](const Timer& a, const Timer& b) { return a.due < b.due; });
    if (next == g_timers.end() || next->due > until) {
        return false;
    }
    const Timer timer = *next;
    g_now = std::max(g_now, timer.due);
    const Uint32 again = timer.callback(timer.interval, timer.param);
    const auto still = std::find_if(g_timers.begin(), g_timers.end(), [&](const Timer& t) { return t.id == timer.id; });
    if (still != g_timers.end()) {
        if (again == 0) {
            g_timers.erase(still);
        } else {
            still->interval = again;
            still->due = timer.due + again;
        }
    }
    return true;
}

bool TakeEvent(SDL_Event* event) {
    return SDL_PeepEvents(event, 1, SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT) > 0;
}

void EngineThread() {
    ReaderState end = ReaderState::Failed;
    bool loaded = false;
    try {
        ReaderGame::Load(g_width, g_height);
        loaded = true;
        g_window = ReaderGame::Window();
        {
            const std::lock_guard<std::mutex> lock{g_mutex};
            g_picture.assign(static_cast<size_t>(g_width) * g_height, 0);
            g_open = true;
        }
        EndFrame();
        ReaderGame::Run();
    } catch (const EngineEnd& reason) {
        g_ending = true;
        end = reason.stopped || reason.code == 0 ? ReaderState::Quit : ReaderState::Failed;
        if (loaded && reason.stopped) {
            ReaderGame::SaveAll();
        }
    } catch (const std::exception& error) {
        g_last_message = error.what();
    }
    g_ending = true;
    // The window goes with the game.
    {
        const std::lock_guard<std::mutex> lock{g_mutex};
        g_window = nullptr;
        g_shown = false;
    }
    ReaderGame::Unload();
    g_timers.clear();
    const std::lock_guard<std::mutex> lock{g_mutex};
    g_state = end;
    g_error = g_last_message;
    g_waiting = true;
    g_wake.notify_all();
}

void Push(Uint32 type, const std::function<void(SDL_Event&)>& fill) {
    SDL_Event event;
    std::memset(&event, 0, sizeof event);
    event.type = type;
    fill(event);
    SDL_PushEvent(&event);
}

void PushKey(bool down, SDL_Keycode key) {
    Push(down ? SDL_KEYDOWN : SDL_KEYUP, [&](SDL_Event& event) {
        event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        event.key.keysym.sym = key;
    });
}

ReaderInput g_input_before;

/// What changed since the last frame, as the events of a mouse and a keyboard.
void PushInput(const ReaderInput& input) {
    const ReaderInput& before = g_input_before;
    if (input.pointer && (!before.pointer || input.x != before.x || input.y != before.y)) {
        {
            const std::lock_guard<std::mutex> lock{g_input_mutex};
            g_mouse_x = input.x;
            g_mouse_y = input.y;
        }
        Push(SDL_MOUSEMOTION, [&](SDL_Event& event) {
            event.motion.state = before.left ? SDL_BUTTON(SDL_BUTTON_LEFT) : before.right ? SDL_BUTTON(SDL_BUTTON_RIGHT) : 0;
            event.motion.x = input.x;
            event.motion.y = input.y;
        });
    }
    const auto button = [&](bool now, bool then, int which) {
        if (now == then) {
            return;
        }
        int x = 0, y = 0;
        {
            const std::lock_guard<std::mutex> lock{g_input_mutex};
            x = g_mouse_x;
            y = g_mouse_y;
            const Uint32 mask = SDL_BUTTON(which);
            g_mouse_buttons = now ? g_mouse_buttons | mask : g_mouse_buttons & ~mask;
        }
        Push(now ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP, [&](SDL_Event& event) {
            event.button.button = static_cast<Uint8>(which);
            event.button.state = now ? SDL_PRESSED : SDL_RELEASED;
            event.button.x = x;
            event.button.y = y;
        });
    };
    button(input.left, before.left, SDL_BUTTON_LEFT);
    button(input.right, before.right, SDL_BUTTON_RIGHT);
    const int wheel = input.wheel + (input.wheel_up && !before.wheel_up) - (input.wheel_down && !before.wheel_down);
    if (wheel != 0) {
        Push(SDL_MOUSEWHEEL, [&](SDL_Event& event) { event.wheel.y = wheel; });
    }
    const auto key = [](bool now, bool then, SDL_Keycode code) {
        if (now != then) {
            PushKey(now, code);
        }
    };
    key(input.confirm, before.confirm, SDLK_RETURN);
    key(input.cancel, before.cancel, SDLK_ESCAPE);
    key(input.skip, before.skip, SDLK_LCTRL);
    key(input.automatic, before.automatic, SDLK_a);
    key(input.up, before.up, SDLK_UP);
    key(input.down, before.down, SDLK_DOWN);
    g_input_before = input;
}

// ---- The mixer's sound device ----

std::recursive_mutex g_audio_mutex;
SDL_AudioCallback g_audio_callback = nullptr;
void* g_audio_user = nullptr;
bool g_audio_paused = true;

} // namespace

// ---- What the engine calls in place of SDL and the C library ----

Uint32 ReaderGetTicks() {
    CatchUp();
    return static_cast<Uint32>(g_now);
}

void ReaderBreathe() {
    CatchUp();
}

void ReaderDelay(Uint32 ms) {
    CatchUp();
    const double until = g_now + ms;
    while (true) {
        while (FireTimers(std::min(until, FrameEnd()))) {
        }
        if (until <= FrameEnd()) {
            break;
        }
        EndFrame();
    }
    g_now = std::max(g_now, until);
}

int ReaderWaitEvent(SDL_Event* event) {
    CatchUp();
    while (true) {
        if (TakeEvent(event)) {
            // A wait of no length after a picture was shown: the engine draws a fade as fast as
            // it can this way. One picture a frame is all that can be seen.
            if (event->type == ReaderGame::BreakEvent() && g_presents > 0) {
                g_now = FrameEnd();
                EndFrame();
            }
            return 1;
        }
        if (!FireTimers(FrameEnd())) {
            g_now = FrameEnd();
            EndFrame();
        }
    }
}

int ReaderPollEvent(SDL_Event* event) {
    CatchUp();
    FireTimers(g_now);
    return TakeEvent(event) ? 1 : 0;
}

SDL_TimerID ReaderAddTimer(Uint32 interval, SDL_TimerCallback callback, void* param) {
    Timer timer;
    timer.id = ++g_timer_id;
    timer.interval = interval;
    timer.due = g_now + interval;
    timer.callback = callback;
    timer.param = param;
    g_timers.push_back(timer);
    return timer.id;
}

SDL_bool ReaderRemoveTimer(SDL_TimerID id) {
    const size_t before = g_timers.size();
    std::erase_if(g_timers, [&](const Timer& timer) { return timer.id == id; });
    return g_timers.size() != before ? SDL_TRUE : SDL_FALSE;
}

Uint32 ReaderGetMouseState(int* x, int* y) {
    const std::lock_guard<std::mutex> lock{g_input_mutex};
    // Out of the picture until the pointer has been somewhere.
    const bool known = g_mouse_x >= 0;
    if (x != nullptr) {
        *x = known ? g_mouse_x : static_cast<int>(g_width);
    }
    if (y != nullptr) {
        *y = known ? g_mouse_y : static_cast<int>(g_height);
    }
    return g_mouse_buttons;
}

void ReaderWarpMouse(int x, int y) {
    {
        const std::lock_guard<std::mutex> lock{g_input_mutex};
        g_mouse_x = x;
        g_mouse_y = y;
    }
    Push(SDL_MOUSEMOTION, [&](SDL_Event& event) {
        event.motion.x = x;
        event.motion.y = y;
    });
}

void ReaderPresent(SDL_Renderer* renderer) {
    SDL_RenderPresent(renderer);
    ++g_presents;
    const std::lock_guard<std::mutex> lock{g_mutex};
    g_shown = true;
}

void ReaderExit(int code) {
    throw EngineEnd{code, false};
}

int ReaderPrint(FILE* file, const char* format, va_list arguments) {
    if (file != stdout && file != stderr) {
        return std::vfprintf(file, format, arguments);
    }
    char text[1024];
    const int size = std::vsnprintf(text, sizeof text, format, arguments);
    if (file == stderr) {
        std::string message(text);
        while (!message.empty() && (message.back() == '\n' || message.back() == ' ')) {
            message.pop_back();
        }
        g_last_message = message;
        ReaderGame::Log(message);
    }
    return size;
}

// ---- The sound device of SDL2_mixer (reader_audio.h) ----

extern "C" SDL_AudioDeviceID ReaderOpenAudioDevice(const char*, int, const SDL_AudioSpec* desired, SDL_AudioSpec* obtained, int) {
    const std::lock_guard<std::recursive_mutex> lock{g_audio_mutex};
    SDL_AudioSpec spec = *desired;
    spec.freq = static_cast<int>(ReaderSampleRate);
    spec.format = AUDIO_S16SYS;
    spec.channels = 2;
    spec.silence = 0;
    spec.size = static_cast<Uint32>(spec.samples) * 4;
    if (obtained != nullptr) {
        *obtained = spec;
    }
    g_audio_callback = desired->callback;
    g_audio_user = desired->userdata;
    g_audio_paused = true;
    return 2; // SDL's first device opened this way
}

extern "C" void ReaderCloseAudioDevice(SDL_AudioDeviceID) {
    const std::lock_guard<std::recursive_mutex> lock{g_audio_mutex};
    g_audio_callback = nullptr;
}

extern "C" void ReaderPauseAudioDevice(SDL_AudioDeviceID, int pause) {
    const std::lock_guard<std::recursive_mutex> lock{g_audio_mutex};
    g_audio_paused = pause != 0;
}

extern "C" void ReaderLockAudioDevice(SDL_AudioDeviceID) {
    g_audio_mutex.lock();
}

extern "C" void ReaderUnlockAudioDevice(SDL_AudioDeviceID) {
    g_audio_mutex.unlock();
}

// ---- What the libretro front calls (reader_engine.h) ----

bool ReaderOpen(const std::string& folder, const std::string& saves, std::string& error) {
    ReaderClose();
    ReaderSetFolders(folder, saves);
    ReaderText::Clear();
    g_waiting = g_stop = g_open = g_shown = false;
    g_ending = false;
    g_state = ReaderState::Running;
    g_error.clear();
    g_last_message.clear();
    g_frame = g_frame_seen = 0;
    g_now = 0;
    g_presents = 0;
    g_timers.clear();
    g_width = g_height = 0;
    g_mouse_x = g_mouse_y = -1;
    g_mouse_buttons = 0;
    g_input_before = {};
    g_thread = std::thread(EngineThread);
    std::unique_lock<std::mutex> lock{g_mutex};
    g_wake.wait(lock, [] { return g_waiting; });
    if (g_open && g_state == ReaderState::Running) {
        return true;
    }
    error = g_error.empty() ? "the game's script could not be read" : g_error;
    lock.unlock();
    ReaderClose();
    return false;
}

void ReaderSize(uint32_t& width, uint32_t& height) {
    width = g_width;
    height = g_height;
}

ReaderState ReaderRunFrame(const ReaderInput& input, unsigned ticks) {
    {
        const std::lock_guard<std::mutex> lock{g_mutex};
        if (g_state != ReaderState::Running) {
            return g_state;
        }
    }
    PushInput(input);
    std::unique_lock<std::mutex> lock{g_mutex};
    g_frame += ticks;
    g_waiting = false;
    g_wake.notify_all();
    g_wake.wait_for(lock, FrameLimit, [] { return g_waiting; });
    lock.unlock();
    ReaderText::Publish(g_width, g_height);
    lock.lock();
    return g_state;
}

void ReaderPicture(uint32_t* pixels) {
    const std::lock_guard<std::mutex> lock{g_mutex};
    std::memcpy(pixels, g_picture.data(), g_picture.size() * 4);
}

void ReaderSound(int16_t* samples, size_t count) {
    const std::lock_guard<std::recursive_mutex> lock{g_audio_mutex};
    std::memset(samples, 0, count * 4);
    if (g_audio_callback != nullptr && !g_audio_paused) {
        g_audio_callback(g_audio_user, reinterpret_cast<Uint8*>(samples), static_cast<int>(count * 4));
    }
}

void ReaderClose() {
    if (!g_thread.joinable()) {
        return;
    }
    {
        const std::lock_guard<std::mutex> lock{g_mutex};
        g_stop = true;
        g_wake.notify_all();
    }
    g_thread.join();
    ReaderText::Clear();
}

std::string ReaderError() {
    const std::lock_guard<std::mutex> lock{g_mutex};
    return g_error;
}
