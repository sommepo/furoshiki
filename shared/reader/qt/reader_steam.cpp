// SPDX-FileCopyrightText: Flycast Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <mutex>
#include <QJsonObject>
#include <QTimer>

#include "reader/desktop/steam_bridge.h"
#include "reader/qt/reader_link.h"
#include "reader/qt/reader_steam.h"

#include <SDL.h>
#if defined(_WIN32)
#include <windows.h>
#endif

namespace ReaderUi {

namespace Bridge = ReaderApp::SteamBridge;

namespace {

using Bridge::ValveVendor;

/// Where the controller's doings go: a gamepad inside the program, and the system's mouse.
/// Called from the thread that reads the controller.
class SystemSink final : public Bridge::Sink {
public:
    ~SystemSink() override {
        Detach();
    }

    void PadButton(Bridge::Button button, bool down) override {
        std::scoped_lock lock{mutex};
        if (!Attach()) {
            return;
        }
        SDL_LockJoysticks();
        SDL_JoystickSetVirtualButton(joystick, static_cast<int>(button), down ? 1 : 0);
        SDL_UnlockJoysticks();
        ++pad_events;
    }

    void PadAxis(Bridge::Axis axis, int value) override {
        std::scoped_lock lock{mutex};
        if (!Attach()) {
            return;
        }
        // The virtual gamepad's triggers are whole axes: at rest -32768, not 0. Given 0 at
        // rest, an emulator saw both triggers half pulled (Kita e's title took no Start).
        if (axis == Bridge::LeftTrigger || axis == Bridge::RightTrigger) {
            value = std::clamp(value, 0, 32767) * 2 - 32768;
        }
        SDL_LockJoysticks();
        SDL_JoystickSetVirtualAxis(joystick, static_cast<int>(axis), static_cast<Sint16>(value));
        SDL_UnlockJoysticks();
        ++pad_events;
    }

    void MouseMove(int dx, int dy) override {
        mouse_x += dx;
        mouse_y += dy;
#if defined(_WIN32)
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dx = dx;
        input.mi.dy = dy;
        input.mi.dwFlags = MOUSEEVENTF_MOVE;
        SendInput(1, &input, sizeof(input));
#endif
    }

    void MouseClick(Bridge::MouseButton button, bool down) override {
        ++mouse_clicks;
#if defined(_WIN32)
        INPUT input{};
        input.type = INPUT_MOUSE;
        if (button == Bridge::MouseButton::Left) {
            input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        } else {
            input.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
        }
        SendInput(1, &input, sizeof(input));
#else
        (void)button;
        (void)down;
#endif
    }

    void MouseWheel(int amount) override {
        mouse_wheel += amount;
#if defined(_WIN32)
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = MOUSEEVENTF_WHEEL;
        input.mi.mouseData = static_cast<DWORD>(amount);
        SendInput(1, &input, sizeof(input));
#endif
    }

    [[nodiscard]] bool Attached() const {
        return joystick != nullptr;
    }

    std::atomic<int> pad_events{0};
    std::atomic<int> mouse_x{0}, mouse_y{0}, mouse_clicks{0}, mouse_wheel{0};

private:
    /// Makes the gamepad once the emulator's input library is up. False until then.
    bool Attach() {
        if (joystick != nullptr) {
            return true;
        }
        if (!SDL_WasInit(SDL_INIT_JOYSTICK)) {
            return false;
        }
        SDL_VirtualJoystickDesc desc;
        SDL_zero(desc);
        desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        desc.naxes = Bridge::AxisCount;
        desc.nbuttons = Bridge::ButtonCount;
        desc.vendor_id = ValveVendor;
        desc.product_id = 0x1302;
        desc.button_mask = (1u << Bridge::ButtonCount) - 1;
        desc.axis_mask = (1u << Bridge::AxisCount) - 1;
        desc.name = "Steam Controller";
        index = SDL_JoystickAttachVirtualEx(&desc);
        if (index < 0) {
            return false;
        }
        joystick = SDL_JoystickOpen(index);
        return joystick != nullptr;
    }

    void Detach() {
        std::scoped_lock lock{mutex};
        if (joystick == nullptr) {
            return;
        }
        SDL_JoystickClose(joystick);
        SDL_JoystickDetachVirtual(index);
        joystick = nullptr;
    }

    std::mutex mutex;
    SDL_Joystick* joystick{};
    int index{-1};
};

} // namespace

struct SteamControllerBridge::Private {
    SystemSink sink;
    Bridge::Pad injected; ///< The controller the development channel plays

    /// How the pads feel: the sliders (the shared settings' "steam"), read again when that file
    /// changes.
    void ReadTuning() {
        bool changed = false;
        const QJsonObject steam = HomeLink::SharedSettings(&changed).value(QStringLiteral("steam")).toObject();
        if (!changed) {
            return;
        }
        const auto number = [&](const char* key, double otherwise, double low, double high) {
            return std::clamp(steam.value(QLatin1String(key)).toDouble(otherwise), low, high);
        };
        Bridge::Tuning made;
        made.swipe_pixels *= number("sensitivity", 1.0, 0.2, 4.0);
        made.acceleration = number("acceleration", made.acceleration, 0.0, 3.0);
        made.scroll_notches *= number("scroll", 1.0, 0.2, 4.0);
        made.trackball = steam.value(QStringLiteral("trackball")).toBool(true);
        made.haptics = steam.value(QStringLiteral("haptics")).toBool(true);
        made.tick_micros = static_cast<int>(made.tick_micros * number("tick_strength", 1.0, 0.0, 4.0));
        made.click_micros = static_cast<int>(made.click_micros * number("click_strength", 1.0, 0.0, 4.0));
        injected.SetTuning(made);
    }
    int injected_pulses = 0;

    QTimer scan;
};

SteamControllerBridge::SteamControllerBridge(QObject* parent)
    : QObject(parent), d{std::make_unique<Private>()} {
#if defined(_WIN32) && defined(SDL_HINT_JOYSTICK_HIDAPI_STEAM)
    // Disable SDL's built-in Steam Controller HIDAPI driver on Windows so the controller is not
    // exposed twice (which would duplicate inputs and expose touch-pad contact sensors as buttons).
    // Needs testing when Steam is running its own virtual gamepad.
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_STEAM, "0", SDL_HINT_OVERRIDE);
#endif
    // The sliders' file, when it has changed.
    d->scan.setInterval(3000);
    connect(&d->scan, &QTimer::timeout, this, [this] { d->ReadTuning(); });
    d->ReadTuning();
    d->scan.start();
}

SteamControllerBridge::~SteamControllerBridge() {
    d->scan.stop();
}

bool SteamControllerBridge::InjectReport(const QByteArray& report) {
    const bool taken = d->injected.Report(reinterpret_cast<const std::uint8_t*>(report.constData()),
                                          static_cast<std::size_t>(report.size()), d->sink);
    // A played report has no controller to tick: the ticks are counted.
    Bridge::Pulse pulse{};
    while (d->injected.TakePulse(pulse)) {
        ++d->injected_pulses;
    }
    return taken;
}

QString SteamControllerBridge::Describe() const {
    return QStringLiteral("gamepad made %1, gamepad events %2, mouse moved %3 %4, clicks %5, wheel %6, pad ticks %7")
        .arg(d->sink.Attached() ? QStringLiteral("yes") : QStringLiteral("no"))
        .arg(d->sink.pad_events.load())
        .arg(d->sink.mouse_x.load())
        .arg(d->sink.mouse_y.load())
        .arg(d->sink.mouse_clicks.load())
        .arg(d->sink.mouse_wheel.load())
        .arg(d->injected_pulses);
}

} // namespace ReaderUi
