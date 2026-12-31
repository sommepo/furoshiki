// SPDX-FileCopyrightText: Furoshiki contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <vector>
#include <QSettings>
#include <QTimer>
#include "steam_pad.h"

#if defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#include <dbt.h>
#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include "reader/qt/hid_look.h"
#elif defined(__linux__) && !defined(__ANDROID__)
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <set>
#include <sys/ioctl.h>
#include <unistd.h>
#include <QDir>
#include <QSocketNotifier>
#endif

namespace Home {

namespace Bridge = ReaderApp::SteamBridge;

Bridge::Tuning TuningOf(const QJsonObject& steam) {
    const auto number = [&](const char* key, double otherwise, double low, double high) {
        return std::clamp(steam.value(QLatin1String(key)).toDouble(otherwise), low, high);
    };
    Bridge::Tuning made;
    made.swipe_pixels *= number("sensitivity", 1.0, 0.2, 4.0);
    made.acceleration = number("acceleration", made.acceleration, 0.0, 3.0);
    made.scroll_notches *= number("scroll", 1.0, 0.2, 4.0);
    made.trackball = steam.value(QStringLiteral("trackball")).toBool(true);
    made.glide = number("glide", 1.0, 0.25, 2.0);
    made.haptics = steam.value(QStringLiteral("haptics")).toBool(true);
    made.tick_micros = static_cast<int>(made.tick_micros * number("tick_strength", 1.0, 0.0, 4.0));
    made.click_micros = static_cast<int>(made.click_micros * number("click_strength", 1.0, 0.0, 4.0));
    return made;
}

namespace {

using Bridge::ValveProducts;
using Bridge::ValveVendor;

/// A button of the controller as a key of the menu; 0 for one the menu has no use for.
int KeyOf(Bridge::Button button) {
    switch (button) {
    case Bridge::A:
    case Bridge::Start:
        return Qt::Key_Return;
    case Bridge::B:
        return Qt::Key_Escape;
    case Bridge::Y:
        return Qt::Key_F5;
    case Bridge::LeftShoulder:
        return Qt::Key_Q;
    case Bridge::RightShoulder:
        return Qt::Key_E;
    case Bridge::DpadUp:
        return Qt::Key_Up;
    case Bridge::DpadDown:
        return Qt::Key_Down;
    case Bridge::DpadLeft:
        return Qt::Key_Left;
    case Bridge::DpadRight:
        return Qt::Key_Right;
    default:
        return 0;
    }
}

} // namespace

struct SteamPad::Private {
    explicit Private(SteamPad* owner_) : owner{owner_} {}

    /// Where the controller's doings go: the menu's keys and the system's mouse. Called from
    /// the thread that reads the controller.
    class Sink final : public Bridge::Sink {
    public:
        explicit Sink(SteamPad* owner_) : owner{owner_} {}
        void PadButton(Bridge::Button button, bool down) override {
            if (owner->d->game_mode.load()) {
                emit owner->ButtonChanged(button, down);
                return;
            }
            const int key = KeyOf(button);
            if (down && key != 0) {
                emit owner->KeyPressed(key);
            }
        }
        void ReaderButton(int button, bool down) override {
            emit owner->BackChanged(button, down);
        }
        void PadAxis(Bridge::Axis axis, int value) override {
            if (owner->d->game_mode.load()) {
                emit owner->AxisChanged(axis, value);
                return;
            }
            // The left stick is the d-pad: over halfway is a press, once.
            if (axis != Bridge::LeftX && axis != Bridge::LeftY) {
                return;
            }
            int& held = axis == Bridge::LeftX ? stick_x : stick_y;
            const int now = value > 18000 ? 1 : value < -18000 ? -1 : (std::abs(value) < 9000 ? 0 : held);
            if (now != held) {
                held = now;
                if (now != 0) {
                    emit owner->KeyPressed(axis == Bridge::LeftX ? (now > 0 ? Qt::Key_Right : Qt::Key_Left)
                                                                 : (now > 0 ? Qt::Key_Down : Qt::Key_Up));
                }
            }
        }
        void MouseMove(int dx, int dy) override {
#if defined(_WIN32)
            INPUT input{};
            input.type = INPUT_MOUSE;
            input.mi.dx = dx;
            input.mi.dy = dy;
            input.mi.dwFlags = MOUSEEVENTF_MOVE;
            SendInput(1, &input, sizeof(input));
#else
            (void)dx;
            (void)dy;
#endif
        }
        void MouseClick(Bridge::MouseButton button, bool down) override {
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
#if defined(_WIN32)
            INPUT input{};
            input.type = INPUT_MOUSE;
            input.mi.dwFlags = MOUSEEVENTF_WHEEL;
            input.mi.mouseData = static_cast<DWORD>(amount);
            SendInput(1, &input, sizeof(input));
#else
            (void)amount;
#endif
        }

    private:
        SteamPad* owner;
        int stick_x{}, stick_y{};
    };

    SteamPad* owner;
    Sink sink{owner};
    QTimer scan;
    bool active{};
    std::atomic<bool> game_mode{false};
    std::atomic<int> controllers{0};
    std::atomic<bool> steam_runs{false};
#if defined(_WIN32)
    static constexpr QLatin1String SeenKey{"controllers/steam_controller_found"};
#endif
    std::atomic<int> pulses_sent{0}, pulses_failed{0};

    std::mutex tuning_mutex;
    Bridge::Tuning tuning;
    std::atomic<int> tuning_count{0};

    void TakeTuning(Bridge::Pad& pad, int& have) {
        const int now = tuning_count.load();
        if (now != have) {
            have = now;
            std::lock_guard lock{tuning_mutex};
            pad.SetTuning(tuning);
        }
    }

#if defined(_WIN32)
    struct Listener {
        std::thread thread;
        HANDLE device{INVALID_HANDLE_VALUE};
        HANDLE stop{nullptr};
        std::atomic<bool> gone{false};
        DWORD output_length{}; ///< Of an output report; 0 until asked
    };
    std::map<std::wstring, std::unique_ptr<Listener>> listeners; ///< by device path
    std::unique_ptr<ReaderUi::HidLook> look;
    SteamLooks looks;
    bool known{QSettings().value(SeenKey, false).toBool()}; ///< Found at this start or an earlier one

    /// Windows says to every window that the computer's devices have changed.
    class Arrivals final : public QAbstractNativeEventFilter {
    public:
        explicit Arrivals(Private* pad_) : pad{pad_} {
            QCoreApplication::instance()->installNativeEventFilter(this);
        }
        ~Arrivals() override {
            if (QCoreApplication* app = QCoreApplication::instance(); app != nullptr) {
                app->removeNativeEventFilter(this);
            }
        }
        bool nativeEventFilter(const QByteArray& type, void* message, qintptr*) override {
            const MSG* msg = static_cast<const MSG*>(message);
            if (type == "windows_generic_MSG" && msg->message == WM_DEVICECHANGE &&
                (msg->wParam == DBT_DEVNODES_CHANGED || msg->wParam == DBT_DEVICEARRIVAL)) {
                pad->looks.Connected();
                // One device says it several times, and every window hears it: one look for all.
                if (pad->active) {
                    pad->soon.start();
                }
            }
            return false;
        }

    private:
        Private* pad;
    };
    QTimer soon; ///< a look a moment after a device came or the window did
    std::unique_ptr<Arrivals> arrivals;

    static bool SteamRuns() {
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) {
            return false;
        }
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        bool found = false;
        for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
            if (lstrcmpiW(entry.szExeFile, L"steam.exe") == 0) {
                found = true;
                break;
            }
        }
        CloseHandle(snapshot);
        return found;
    }

    /// The controllers that came and went, as often as SteamLooks says. Nothing while Steam runs
    /// (it plays the controller itself) or while Furoshiki is not the window in use.
    void Scan() {
        for (auto it = listeners.begin(); it != listeners.end();) {
            if (it->second->gone.load()) {
                End(*it->second);
                it = listeners.erase(it);
            } else {
                ++it;
            }
        }
        if (!active) {
            Stop();
            scan.stop(); // SetActive starts it again
            return;
        }
        if (!looks.Take()) {
            scan.stop();
            return;
        }
        if (!scan.isActive()) {
            scan.start();
        }
        std::set<std::wstring> have;
        for (const auto& [path, listener] : listeners) {
            have.insert(path);
        }
        if (!look) {
            look = std::make_unique<ReaderUi::HidLook>(
                owner, GENERIC_READ | GENERIC_WRITE,
                [this](std::vector<ReaderUi::HidLook::Found> found, bool allowed) { TakeFound(found, allowed); },
                [] { return !SteamRuns(); });
        }
        look->Start(std::move(have));
    }

    /// What a look found. The window may have left the front while it ran.
    void TakeFound(const std::vector<ReaderUi::HidLook::Found>& found, bool allowed) {
        steam_runs.store(!allowed);
        if (!allowed) {
            Stop();
        }
        looks.Took(!found.empty(), allowed, known);
        if (!found.empty() && !known) {
            known = true;
            QSettings().setValue(SeenKey, true);
            qInfo("Steam Controller: found");
            emit owner->FoundChanged();
        }
        for (const ReaderUi::HidLook::Found& each : found) {
            if (!active) {
                CloseHandle(each.device);
                continue;
            }
            auto listener = std::make_unique<Listener>();
            listener->device = each.device;
            listener->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            Listener* raw = listener.get();
            listener->thread = std::thread([this, raw] { Listen(*raw); });
            listeners[each.path] = std::move(listener);
        }
    }

    /// On the listener's own thread: one of the controller's interfaces. The one that sends
    /// state reports is the controller; the others stay silent and cost nothing.
    void Listen(Listener& listener) {
        Bridge::Pad pad;
        Sink local_sink(owner);
        int tuning_have = -1;
        OVERLAPPED pending{};
        pending.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        unsigned char report[256];
        bool counted = false;
        ULONGLONG lizard_at = 0;
        for (;;) {
            DWORD got = 0;
            ResetEvent(pending.hEvent);
            if (!ReadFile(listener.device, report, sizeof(report), &got, &pending)) {
                if (GetLastError() != ERROR_IO_PENDING) {
                    break; // the controller is gone
                }
                const HANDLE either[] = {pending.hEvent, listener.stop};
                if (WaitForMultipleObjects(2, either, FALSE, INFINITE) != WAIT_OBJECT_0) {
                    CancelIo(listener.device);
                    break; // Furoshiki is ending, or gave the controller up
                }
                if (!GetOverlappedResult(listener.device, &pending, &got, FALSE)) {
                    break;
                }
            }
            TakeTuning(pad, tuning_have);
            if (!pad.Report(report, got, local_sink)) {
                continue;
            }
            Bridge::Pulse pulse{};
            while (pad.TakePulse(pulse)) {
                Haptic(listener, pulse);
            }
            if (!counted) {
                counted = true;
                ++controllers;
            }
            // The controller's own keyboard and mouse are switched off, again and again: its
            // firmware switches them back on after a few seconds.
            const ULONGLONG now = GetTickCount64();
            if (now - lizard_at >= 2000) {
                lizard_at = now;
                unsigned char feature[Bridge::FeatureLength + 1] = {};
                for (std::size_t i = 0; i < Bridge::LizardOff.size(); ++i) {
                    feature[i] = Bridge::LizardOff[i];
                }
                HidD_SetFeature(listener.device, feature, static_cast<ULONG>(Bridge::FeatureLength));
            }
        }
        pad.Release(sink);
        if (counted) {
            --controllers;
        }
        CloseHandle(pending.hEvent);
        listener.gone.store(true);
    }

    /// A tick in one of the controller's pads: an output report, of the length the
    /// controller says its output reports have.
    void Haptic(Listener& listener, const Bridge::Pulse& pulse) {
        if (listener.output_length == 0) {
            listener.output_length = 64;
            PHIDP_PREPARSED_DATA parsed = nullptr;
            if (HidD_GetPreparsedData(listener.device, &parsed)) {
                HIDP_CAPS caps{};
                if (HidP_GetCaps(parsed, &caps) == HIDP_STATUS_SUCCESS && caps.OutputReportByteLength >= Bridge::HapticLength) {
                    listener.output_length = caps.OutputReportByteLength;
                }
                HidD_FreePreparsedData(parsed);
            }
        }
        unsigned char message[512] = {};
        const auto bytes = Bridge::HapticMessage(pulse);
        std::copy(bytes.begin(), bytes.end(), message);
        const DWORD length = std::min<DWORD>(listener.output_length, sizeof(message));
        OVERLAPPED done{};
        done.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        DWORD written = 0;
        bool sent = WriteFile(listener.device, message, length, &written, &done) != 0;
        if (!sent && GetLastError() == ERROR_IO_PENDING) {
            if (WaitForSingleObject(done.hEvent, 20) == WAIT_OBJECT_0) {
                sent = GetOverlappedResult(listener.device, &done, &written, FALSE) != 0;
            } else {
                CancelIoEx(listener.device, &done);
                GetOverlappedResult(listener.device, &done, &written, TRUE);
            }
        }
        CloseHandle(done.hEvent);
        if (sent || HidD_SetOutputReport(listener.device, message, length)) {
            ++pulses_sent;
        } else {
            ++pulses_failed;
        }
    }

    static void End(Listener& listener) {
        SetEvent(listener.stop);
        if (listener.thread.joinable()) {
            listener.thread.join();
        }
        CloseHandle(listener.device);
        CloseHandle(listener.stop);
    }

    void Stop() {
        for (auto& [path, listener] : listeners) {
            End(*listener);
        }
        listeners.clear();
    }
#elif defined(__linux__) && !defined(__ANDROID__)
    // Steam Deck built-in controller (28DE:1205) support via hidraw alongside Steam: right pad
    // moves the pointer (press = left click), left pad scrolls (press = right click), routed
    // through the same SteamBridge decoder so it matches Steam Controller behavior on Windows.
    // Pointer events are emitted through a virtual uinput mouse accepted by gamescope, while
    // Steam continues handling gamepad buttons and sticks. Enabled only when launched under Steam
    // (SteamAppId, where Steam's non-Steam layout leaves trackpads unassigned); on the desktop,
    // Steam's desktop layout already maps the right pad to the mouse. Override with
    // FUROSHIKI_DECK_TRACKPAD=1 or 0.
    static constexpr unsigned DeckProduct = 0x1205;
    // Where the Deck's report has what the bridge reads in a Steam Controller's (SDL's
    // SDL_hidapi_steamdeck.c, the kernel's hid-steam): buttons from byte 8, the pads pressed
    // at 10.1 and 10.2, touched at 10.3 and 10.4, the left pad's x and y at 16 and 18, the
    // right pad's at 20 and 22.
    static constexpr std::size_t DeckLength = 24;
    static constexpr std::uint8_t DeckLeftPressed = 0x02, DeckRightPressed = 0x04, DeckLeftTouched = 0x08,
                                  DeckRightTouched = 0x10;
    static constexpr int DeckPressDown = 2000, DeckPressUp = 1000;
    bool deck_left_down{}, deck_right_down{};

    class DeckSink final : public Bridge::Sink {
    public:
        int fd{-1};
        int wheel{};
        void PadButton(Bridge::Button, bool) override {}
        void PadAxis(Bridge::Axis, int) override {}
        void MouseMove(int dx, int dy) override {
            Write(EV_REL, REL_X, dx);
            Write(EV_REL, REL_Y, dy);
            Write(EV_SYN, SYN_REPORT, 0);
        }
        void MouseClick(Bridge::MouseButton button, bool down) override {
            Write(EV_KEY, button == Bridge::MouseButton::Left ? BTN_LEFT : BTN_RIGHT, down ? 1 : 0);
            Write(EV_SYN, SYN_REPORT, 0);
        }
        void MouseWheel(int amount) override {
            Write(EV_REL, REL_WHEEL_HI_RES, amount);
            wheel += amount;
            const int notches = wheel / 120;
            if (notches != 0) {
                wheel -= notches * 120;
                Write(EV_REL, REL_WHEEL, notches);
            }
            Write(EV_SYN, SYN_REPORT, 0);
        }

    private:
        void Write(unsigned short type, unsigned short code, int value) const {
            if (fd < 0) {
                return;
            }
            input_event event{};
            event.type = type;
            event.code = code;
            event.value = value;
            [[maybe_unused]] const ssize_t written = ::write(fd, &event, sizeof(event));
        }
    };

    struct DeckNode {
        int fd{-1};
        QSocketNotifier* notifier{};
    };
    std::map<QString, DeckNode> deck_nodes; ///< the controller's hidraw nodes, by path
    std::set<QString> looked_at;            ///< hidraw nodes that are not the Deck's controller
    DeckSink deck_sink;
    Bridge::Pad deck_pad;
    int deck_tuning{-1};
    bool deck_said{};

    // Scale sensitivity to 0.5x on Steam Deck because its smaller thumb pads travel less distance
    // than the Steam Controller's pads.
    static constexpr double DeckSpeed = 0.5;
    // Buffer and drop the final ~4 reports (~4 ms each) before lift-off to suppress thumb roll
    // spikes (Bridge::Tuning::lift_hold).
    static constexpr int DeckLiftHold = 4;
    // Reduce trackball glide to 0.7x of the Steam Controller baseline on Steam Deck.
    static constexpr double DeckGlide = 0.7;
    void TakeDeckTuning() {
        const int now = tuning_count.load();
        if (now == deck_tuning) {
            return;
        }
        deck_tuning = now;
        Bridge::Tuning made;
        {
            std::lock_guard lock{tuning_mutex};
            made = tuning;
        }
        made.swipe_pixels *= DeckSpeed;
        made.lift_hold = DeckLiftHold;
        made.glide *= DeckGlide;
        deck_pad.SetTuning(made);
    }

    static bool DeckWanted() {
        const QByteArray said = qgetenv("FUROSHIKI_DECK_TRACKPAD");
        if (!said.isEmpty()) {
            return said != "0";
        }
        return !qEnvironmentVariableIsEmpty("SteamAppId") || !qEnvironmentVariableIsEmpty("SteamGameId");
    }

    void OpenMouse() {
        if (deck_sink.fd >= 0) {
            return;
        }
        const int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            if (!deck_said) {
                deck_said = true;
                qWarning("Steam Deck trackpad: /dev/uinput cannot be opened (%s): the pads move no pointer",
                         std::strerror(errno));
            }
            return;
        }
        ::ioctl(fd, UI_SET_EVBIT, EV_KEY);
        ::ioctl(fd, UI_SET_KEYBIT, BTN_LEFT);
        ::ioctl(fd, UI_SET_KEYBIT, BTN_RIGHT);
        ::ioctl(fd, UI_SET_EVBIT, EV_REL);
        ::ioctl(fd, UI_SET_RELBIT, REL_X);
        ::ioctl(fd, UI_SET_RELBIT, REL_Y);
        ::ioctl(fd, UI_SET_RELBIT, REL_WHEEL);
        ::ioctl(fd, UI_SET_RELBIT, REL_WHEEL_HI_RES);
        uinput_setup setup{};
        setup.id.bustype = BUS_VIRTUAL;
        // Ids of no controller's, so that neither Steam nor SDL takes it for a gamepad.
        setup.id.vendor = 0x0001;
        setup.id.product = 0x0001;
        std::snprintf(setup.name, sizeof(setup.name), "Furoshiki trackpad");
        if (::ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ::ioctl(fd, UI_DEV_CREATE) < 0) {
            qWarning("Steam Deck trackpad: the pointer device could not be made (%s)", std::strerror(errno));
            ::close(fd);
            return;
        }
        deck_sink.fd = fd;
        emit owner->FoundChanged();
        qInfo("Steam Deck trackpad: the right pad moves the pointer");
    }

    void Scan() {
        if (!DeckWanted()) {
            return;
        }
        const QDir dev(QStringLiteral("/dev"));
        std::set<QString> present;
        for (const QString& name : dev.entryList({QStringLiteral("hidraw*")}, QDir::System)) {
            const QString node = dev.filePath(name);
            present.insert(node);
            if (deck_nodes.count(node) != 0 || looked_at.count(node) != 0) {
                continue;
            }
            // Open read-write so haptic feature reports can be sent (permitted by Steam's udev rules).
            int fd = ::open(node.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0) {
                fd = ::open(node.toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            }
            hidraw_devinfo info{};
            if (fd < 0 || ::ioctl(fd, HIDIOCGRAWINFO, &info) < 0 ||
                static_cast<unsigned>(info.vendor & 0xFFFF) != ValveVendor ||
                static_cast<unsigned>(info.product & 0xFFFF) != DeckProduct) {
                if (fd >= 0) {
                    ::close(fd);
                }
                looked_at.insert(node);
                continue;
            }
            // The controller's keyboard and mouse interfaces are read too: they send no state report.
            auto* notifier = new QSocketNotifier(fd, QSocketNotifier::Read, owner);
            QObject::connect(notifier, &QSocketNotifier::activated, owner, [this, node] { ReadDeck(node); });
            deck_nodes[node] = DeckNode{fd, notifier};
            OpenMouse();
        }
        for (auto it = deck_nodes.begin(); it != deck_nodes.end();) {
            if (present.count(it->first) == 0) {
                CloseNode(it->second);
                it = deck_nodes.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = looked_at.begin(); it != looked_at.end();) {
            it = present.count(*it) == 0 ? looked_at.erase(it) : std::next(it);
        }
    }

    static void CloseNode(DeckNode& node) {
        if (node.notifier != nullptr) {
            node.notifier->setEnabled(false);
            node.notifier->deleteLater();
            node.notifier = nullptr;
        }
        if (node.fd >= 0) {
            ::close(node.fd);
            node.fd = -1;
        }
    }

    void ReadDeck(const QString& path) {
        const auto found = deck_nodes.find(path);
        if (found == deck_nodes.end() || found->second.fd < 0) {
            return;
        }
        std::uint8_t report[128];
        for (;;) {
            const ssize_t got = ::read(found->second.fd, report, sizeof(report));
            if (got <= 0) {
                if (got < 0 && errno != EAGAIN && errno != EINTR) {
                    CloseNode(found->second);
                    deck_nodes.erase(found);
                }
                return;
            }
            if (static_cast<std::size_t>(got) < DeckLength || report[2] != 0x09) {
                continue;
            }
            // The Deck's pads as a Steam Controller's state report says them, buttons and
            // sticks left out (Steam's gamepad has those).
            std::uint8_t made[64] = {};
            made[0] = 0x42;
            const std::uint8_t pads = report[10];
            // Detect pad clicks from pressure values (16-bit LE at bytes 56 and 58 for left/right)
            // because Steam keeps the digital "pressed" bits at 0. Typical values are 0 resting,
            // ~1700 pressing, and 3000-3900 pressed firmly; trigger down at >= 2000, up below 1000.
            if (static_cast<std::size_t>(got) >= 60) {
                const int left_pressure = report[56] | (report[57] << 8);
                const int right_pressure = report[58] | (report[59] << 8);
                deck_left_down = left_pressure >= DeckPressDown || (deck_left_down && left_pressure > DeckPressUp);
                deck_right_down = right_pressure >= DeckPressDown || (deck_right_down && right_pressure > DeckPressUp);
            }
            std::uint32_t bits = 0;
            bits |= (pads & DeckRightTouched) != 0 ? 0x00200000u : 0u;
            bits |= (pads & DeckRightPressed) != 0 || deck_right_down ? 0x00400000u : 0u;
            bits |= (pads & DeckLeftTouched) != 0 ? 0x02000000u : 0u;
            bits |= (pads & DeckLeftPressed) != 0 || deck_left_down ? 0x04000000u : 0u;
            made[2] = static_cast<std::uint8_t>(bits);
            made[3] = static_cast<std::uint8_t>(bits >> 8);
            made[4] = static_cast<std::uint8_t>(bits >> 16);
            made[5] = static_cast<std::uint8_t>(bits >> 24);
            made[20] = report[18]; // the left pad's y
            made[21] = report[19];
            made[24] = report[20]; // the right pad's x and y
            made[25] = report[21];
            made[26] = report[22];
            made[27] = report[23];
            TakeDeckTuning();
            deck_pad.Report(made, sizeof(made), deck_sink);
            Bridge::Pulse pulse{};
            while (deck_pad.TakePulse(pulse)) {
                DeckPulse(found->second.fd, pulse);
            }
        }
    }

    /// Sends a haptic tick to one of the Steam Deck's trackpads using the kernel's
    /// ID_TRIGGER_HAPTIC_PULSE (0x8F) 8-byte feature report (hid-steam.c): side (0 = right,
    /// 1 = left, matching Bridge::Pulse), pulse duration and gap in microseconds, repeat count,
    /// and gain in dB (-24 to +6; 0 matches kernel default), prefixed by report ID 0 and padded
    /// to the 64-byte feature report length.
    static void DeckPulse(int fd, const Bridge::Pulse& pulse) {
        if (fd < 0 || pulse.micros <= 0) {
            return;
        }
        const int micros = std::clamp(pulse.micros, 0, 0xFFFF);
        std::uint8_t report[65] = {};
        report[1] = 0x8F;
        report[2] = 8;
        report[3] = static_cast<std::uint8_t>(pulse.side == 1 ? 1 : 0);
        report[4] = static_cast<std::uint8_t>(micros & 0xFF);
        report[5] = static_cast<std::uint8_t>(micros >> 8);
        report[8] = 1; // one pulse
        report[10] = 0; // gain, dB
        [[maybe_unused]] const int sent = ::ioctl(fd, HIDIOCSFEATURE(sizeof(report)), report);
    }

    void Stop() {
        for (auto& [path, node] : deck_nodes) {
            CloseNode(node);
        }
        deck_nodes.clear();
        looked_at.clear();
        if (deck_sink.fd >= 0) {
            deck_pad.Release(deck_sink);
            ::ioctl(deck_sink.fd, UI_DEV_DESTROY);
            ::close(deck_sink.fd);
            deck_sink.fd = -1;
        }
    }
#else
    void Scan() {}
    void Stop() {}
#endif
};

SteamPad::SteamPad(QObject* parent) : QObject(parent), d{std::make_unique<Private>(this)} {
    d->scan.setInterval(3000);
    connect(&d->scan, &QTimer::timeout, this, [this] { d->Scan(); });
#if defined(_WIN32)
    d->soon.setSingleShot(true);
    d->soon.setInterval(200);
    connect(&d->soon, &QTimer::timeout, this, [this] { d->Scan(); });
    d->arrivals = std::make_unique<Private::Arrivals>(d.get());
#elif defined(__linux__) && !defined(__ANDROID__)
    if (Private::DeckWanted()) {
        d->scan.start();
        QTimer::singleShot(0, this, [this] { d->Scan(); }); // the Deck's pads at once, not in 3 s
    }
#endif
}

SteamPad::~SteamPad() {
    d->scan.stop();
    d->Stop();
}

void SteamPad::SetGameMode(bool on) {
    d->game_mode.store(on);
}

void SteamPad::SetActive(bool active) {
    if (d->active == active) {
        return;
    }
    d->active = active;
#if defined(_WIN32)
    // Given up at once (an app is starting and will play the controller); taken a moment
    // later, by the next look. (The Steam Deck's pads on Linux stay the pointer's, over a game
    // too: nothing else plays them.)
    if (!active) {
        d->Stop();
    } else {
        d->looks.InFront();
        d->soon.start();
    }
#endif
}

void SteamPad::SetTuning(const Bridge::Tuning& tuning) {
    {
        std::lock_guard lock{d->tuning_mutex};
        d->tuning = tuning;
    }
    ++d->tuning_count;
}

bool SteamPad::Connected() const {
#if defined(_WIN32)
    return !d->steam_runs.load() && d->controllers.load() > 0;
#else
    return false;
#endif
}

bool SteamPad::Found() const {
    static const bool stand_in = !qEnvironmentVariableIsEmpty("READER_HOME_FAKE_STEAM_PADS");
#if defined(_WIN32)
    return stand_in || d->known;
#elif defined(__linux__) && !defined(__ANDROID__)
    return stand_in || d->deck_sink.fd >= 0;
#else
    return stand_in;
#endif
}

QString SteamPad::Describe() const {
#if defined(_WIN32)
    if (d->steam_runs.load()) {
        return QStringLiteral("Close Steam to use these settings.");
    }
    if (d->controllers.load() == 0) {
        return QStringLiteral("No Steam Controller found.");
    }
    QString text = QStringLiteral("Steam Controller connected.");
    if (d->pulses_failed.load() > 0 && d->pulses_sent.load() == 0) {
        text += QStringLiteral(" Haptics unavailable (%1 tries).").arg(d->pulses_failed.load());
    }
    return text;
#elif defined(__linux__) && !defined(__ANDROID__)
    if (d->deck_sink.fd >= 0) {
        return QStringLiteral("Steam Deck trackpad");
    }
    return QStringLiteral("No Steam Deck trackpad");
#else
    return QString(); // the pads' rows are Windows' and Linux's only (home_window.cpp, SettingRows)
#endif
}

} // namespace Home
