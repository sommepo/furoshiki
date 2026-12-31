// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The reader over the program's game window: what the shared reader windows ask of their
// surroundings (engine/reader/qt/host.h), answered with the core that runs the game, and what
// the game window calls (engine/reader/qt/install.h). The program's host.cpp, where each
// reader fork has its own for its emulator's window (Station Reader's, reader/qt/host.cpp, is
// the model: its emulator also draws into a window that is not Qt's).
//
// The program's window is Qt's, and so is the main loop: the game is drawn by the core into a
// native widget of that window (MainWindow's screen), from the core's own thread. Everything
// the core tells comes on that thread and reaches the windows through PostToGui.

#include <algorithm>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>
#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMainWindow>
#include <QMenu>
#include <QStandardPaths>
#include <QTimer>

#include "core_session.h"
#include "library.h"
#include "reader/core/console.h"
#include "reader/core/recording_run.h"
#include "reader/core/registers.h"
#include "reader/core/crt.h"
#include "reader/core/emulator.h"
#include "reader/desktop/screen_text.h"
#include "reader/qt/host.h"
#include "reader/qt/install.h"
#include "reader/qt/reader_control.h"
#include "reader/qt/open_line_flow.h"
#include "reader/qt/reader_controller.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi {

void WriteLog(HostLog level, const std::string& message) {
    switch (level) {
    case HostLog::Info:
        qInfo("%s", message.c_str());
        break;
    case HostLog::Warning:
        qWarning("%s", message.c_str());
        break;
    case HostLog::Error:
        qCritical("%s", message.c_str());
        break;
    }
}

namespace {
std::mutex g_gui_tasks_mutex;
std::deque<std::function<void()>> g_gui_tasks;

/// On the main thread: what the core's threads asked for.
void RunGuiTasks() {
    for (;;) {
        std::function<void()> task;
        {
            std::scoped_lock lock{g_gui_tasks_mutex};
            if (g_gui_tasks.empty()) {
                return;
            }
            task = std::move(g_gui_tasks.front());
            g_gui_tasks.pop_front();
        }
        task();
    }
}
} // namespace

void PostToGui(std::function<void()> task) {
    // Nothing of Qt on the caller's thread (a core's): the main thread takes the tasks from
    // the list with a timer of its own (Install).
    std::scoped_lock lock{g_gui_tasks_mutex};
    g_gui_tasks.push_back(std::move(task));
}

QString ReaderDirectory() {
    // Program-local reader data directory for statistics, backlog, and custom game profiles
    // (reader settings and dictionaries live in the shared folder alongside it).
    const QString directory = Home::SharedFolder() + QStringLiteral("/program/reader");
    QDir().mkpath(directory);
    return QDir::cleanPath(directory);
}

QString ReaderSettingsFile() {
    return ReaderDirectory() + QStringLiteral("/reader.ini");
}

QString CacheDirectory() {
    const QString directory = ReaderDirectory() + QStringLiteral("/cache");
    QDir().mkpath(directory);
    return directory;
}

namespace {
bool g_pointer_said = false;
QPoint g_pointer_position;

QMainWindow* g_window = nullptr;
QWidget* g_screen = nullptr;
ReaderController* g_controller = nullptr;
ReaderPointerFilter* g_pointer_filter = nullptr;
bool g_has_pointer = false;
Home::CoreSession* g_session = nullptr;
bool g_screen_shown = false;
/// The reader stopped the game for one of its own windows, and starts it again.
bool g_paused_by_reader = false;
bool g_program_paused = false;
unsigned g_crt_revision = ~0u;
void (*g_end_game)(void*) = nullptr;
void* g_end_game_context = nullptr;
void (*g_game_stopped)(void*) = nullptr;
void* g_game_stopped_context = nullptr;

bool GameLoaded() {
    return g_session != nullptr && g_session->Running();
}

/// The game is going: loaded, in front, not paused.
bool Playing() {
    return GameLoaded() && g_screen_shown && !g_session->Paused();
}

bool GameInFront() {
    return GameLoaded() && g_screen_shown && (!g_session->Paused() || g_paused_by_reader);
}

/// Where the game's picture is in the screen, in its own (Qt's) units: as the core says, or,
/// until it has, the console's shape in the middle.
QRectF PictureRect() {
    if (g_screen == nullptr || g_session == nullptr) {
        return {};
    }
    const qreal scale = g_screen->devicePixelRatioF();
    const Home::CoreSession::Rect rect = g_session->PictureRect();
    if (rect.width > 0 && rect.height > 0) {
        return QRectF(rect.x / scale, rect.y / scale, rect.width / scale, rect.height / scale);
    }
    const QRectF area(g_screen->rect());
    const qreal width = std::min(area.width(), area.height() * 4.0 / 3.0);
    const qreal height = width * 3.0 / 4.0;
    return QRectF(area.center().x() - width / 2, area.center().y() - height / 2, width, height);
}

/// Copies a picture the core handed over (on its thread) and makes it an image on the main
/// thread.
void PostPicture(const uint8_t* rgba, uint32_t width, uint32_t height, uint32_t stride,
                 std::function<void(const QImage&)> callback) {
    if (rgba == nullptr || width == 0 || height == 0) {
        PostToGui([callback] { callback(QImage()); });
        return;
    }
    std::vector<uint8_t> pixels(static_cast<std::size_t>(width) * 4 * height);
    for (uint32_t y = 0; y < height; ++y) {
        std::copy_n(rgba + static_cast<std::size_t>(y) * stride, width * 4, pixels.data() + static_cast<std::size_t>(y) * width * 4);
    }
    PostToGui([pixels = std::move(pixels), width, height, callback] {
        const QImage image(pixels.data(), static_cast<int>(width), static_cast<int>(height),
                           static_cast<qsizetype>(width) * 4, QImage::Format_RGBA8888);
        callback(image.convertToFormat(QImage::Format_RGB32));
    });
}

/// The CRT filter's settings go to the core that draws it (its own copy of the shader's
/// table), whenever they changed here.
void SendCrt(bool always) {
    if (g_session == nullptr) {
        return;
    }
    const unsigned revision = Reader::Crt::Revision();
    if (!always && revision == g_crt_revision) {
        return;
    }
    g_crt_revision = revision;
    g_session->ApplySettings({{READER_CORE_SETTING_CRT, Reader::Crt::ForCore()}});
}
} // namespace

QPoint PointerPosition() {
    return g_pointer_said ? g_pointer_position : QCursor::pos();
}

void SetPointerPositionForTests(const QPoint& global) {
    g_pointer_said = true;
    g_pointer_position = global;
}

void RequestSurfaceGrab(const QString& path) {
    // The window as the core drew it, saved on the main thread.
    if (g_session == nullptr) {
        return;
    }
    g_session->Grab(READER_CORE_GRAB_WINDOW, [path](const uint8_t* rgba, uint32_t width, uint32_t height, uint32_t stride) {
        PostPicture(rgba, width, height, stride, [path](const QImage& image) {
            if (!image.isNull()) {
                image.save(path);
            }
        });
    });
}

namespace {
std::function<bool(const QString&, const QStringList&, const std::function<void(const QString&)>&)> g_program_commands;
} // namespace

void SetProgramCommands(
    std::function<bool(const QString&, const QStringList&, const std::function<void(const QString&)>&)> commands) {
    g_program_commands = std::move(commands);
}

namespace {
bool StartRecording(const QString& path, QString& error) {
    const auto [script, game_script] = ReaderUi::ReaderBridge::ScriptFiles();
    error = QString::fromStdString(Reader::StartRecording(std::filesystem::path(path.toStdU16String()),
                                                          {script, game_script}, &ReaderUi::ReaderBridge::ReloadProfile));
    return error.isEmpty();
}
} // namespace

namespace {
/// The sticks and triggers the development channel holds, and a number for each change of one, so
/// that an earlier command's end does not let go of what a later one holds.
Home::CoreSession::HeldAxes g_held_axes;
int g_axis_holds[4]{};

/// Changes the held axes with `hold`, and after `ms` with `release`, unless `axis` was held again.
void HoldAxis(int axis, int ms, const std::function<void()>& hold, std::function<void()> release,
              std::function<void()> done, QObject* context) {
    hold();
    const int number = ++g_axis_holds[axis];
    g_session->HoldAxes(g_held_axes);
    QTimer::singleShot(std::clamp(ms, 20, 60000), context,
                       [axis, number, release = std::move(release), done = std::move(done)] {
                           if (g_axis_holds[axis] == number) {
                               release();
                               if (g_session != nullptr) {
                                   g_session->HoldAxes(g_held_axes);
                               }
                           }
                           done();
                       });
}

/// The console's button of this name (the core's own names, in any case), or nothing.
std::optional<int> ButtonNamed(const QString& name) {
    const reader_core_info& info = g_session->Info();
    for (uint32_t i = 0; i < info.button_count; ++i) {
        if (info.buttons[i].name != nullptr &&
            QString::fromUtf8(info.buttons[i].name).compare(name, Qt::CaseInsensitive) == 0) {
            return info.buttons[i].bit;
        }
    }
    return std::nullopt;
}
} // namespace

bool HostCommand(const QString& name, const QStringList& parts, const QString& rest,
                 const std::function<void(const QString&)>& reply, QObject* context) {
    const auto ok = [&reply](const QString& text = {}) {
        reply(text.isEmpty() ? QStringLiteral("OK") : QStringLiteral("OK ") + text);
    };
    if (name == QStringLiteral("dump")) {
        // dump PATH: the game's memory, region after region, for finding a game's text.
        if (Reader::Emu::DumpMemory(rest.toStdString())) {
            ok(rest);
        } else {
            reply(QStringLiteral("ERR no memory to write (no game?)"));
        }
    } else if (name == QStringLiteral("mem-regions")) {
        // Report memory regions in dump order for the script tools.
        if (!GameLoaded() || g_session->Api().memory_regions == nullptr) {
            reply(QStringLiteral("ERR no game"));
            return true;
        }
        std::vector<reader_core_region> regions(16);
        for (;;) {
            const uint32_t count = g_session->Api().memory_regions(regions.data(),
                                                                   static_cast<uint32_t>(regions.size()));
            const bool fits = count <= regions.size();
            regions.resize(count);
            if (fits) {
                break;
            }
        }
        QString out = QStringLiteral("[");
        for (std::size_t i = 0; i < regions.size(); ++i) {
            out += QStringLiteral("%1{\"base\":%2,\"size\":%3,\"flags\":%4,\"state\":%5}")
                       .arg(i == 0 ? QString() : QStringLiteral(","))
                       .arg(regions[i].base)
                       .arg(regions[i].size)
                       .arg(regions[i].flags)
                       .arg(regions[i].state);
        }
        ok(out + u']');
    } else if (name == QStringLiteral("mem-read")) {
        // mem-read ADDRESS LENGTH: LENGTH bytes (at most 1 MiB) from ADDRESS (0x... or decimal),
        // as hex; fewer where the region ends.
        bool good_address = false;
        bool good_length = false;
        const qulonglong address = parts.value(1).toULongLong(&good_address, 0);
        const qulonglong length = parts.value(2).toULongLong(&good_length, 0);
        if (!good_address || !good_length || length == 0 || length > (1u << 20)) {
            reply(QStringLiteral("ERR mem-read ADDRESS LENGTH (LENGTH 1 to 1048576)"));
            return true;
        }
        if (!GameLoaded() || g_session->Api().read_memory == nullptr) {
            reply(QStringLiteral("ERR no game"));
            return true;
        }
        QByteArray bytes(static_cast<qsizetype>(length), '\0');
        const std::size_t got = g_session->Api().read_memory(address, bytes.data(), bytes.size());
        bytes.truncate(static_cast<qsizetype>(got));
        ok(QString::fromLatin1(bytes.toHex()));
    } else if (name == QStringLiteral("console")) {
        // console: the running core's console, {"key":"psp","name":"PSP","scripts":"psp"}.
        if (g_session == nullptr) {
            reply(QStringLiteral("ERR no core"));
            return true;
        }
        const reader_core_info& info = g_session->Info();
        const auto quoted = [](const char* text) {
            return QString::fromUtf8(QJsonDocument(QJsonArray{QString::fromUtf8(text ? text : "")})
                                         .toJson(QJsonDocument::Compact))
                .mid(1)
                .chopped(1);
        };
        ok(QStringLiteral("{\"key\":%1,\"name\":%2,\"scripts\":%3}")
               .arg(quoted(info.key), quoted(info.system), quoted(info.script_system)));
    } else if (name == QStringLiteral("buttons")) {
        // buttons: the running console's buttons, {"name": bit, ...}, for `pad BIT [MS]`.
        if (g_session == nullptr) {
            reply(QStringLiteral("ERR no core"));
            return true;
        }
        const reader_core_info& info = g_session->Info();
        QString out = QStringLiteral("{");
        for (uint32_t i = 0; i < info.button_count; ++i) {
            if (info.buttons[i].name == nullptr) {
                continue;
            }
            out += QStringLiteral("%1\"%2\":%3")
                       .arg(out.size() > 1 ? QStringLiteral(",") : QString())
                       .arg(QString::fromUtf8(info.buttons[i].name))
                       .arg(info.buttons[i].bit);
        }
        ok(out + u'}');
    } else if (name == QStringLiteral("scripts-folder")) {
        // scripts-folder: local game scripts directory, where <ID>.lua overrides take precedence.
        ok(QDir::toNativeSeparators(ReaderUi::ReaderBridge::UserProfileDirectory()));
    } else if (name == QStringLiteral("script-reload")) {
        // script-reload: the running game's script read again from its file (status says
        // whether it loaded, and its error).
        if (!GameLoaded()) {
            reply(QStringLiteral("ERR no game"));
            return true;
        }
        ReaderUi::ReaderBridge::ReloadProfile();
        ok();
    } else if (name == QStringLiteral("record")) {
        // record FILE: the running game's script is loaded again and what it reads and
        // produces from then on is written to FILE (reader/core/recording.h).
        // record stop: the recording ends. A recording is replayed with reader-replay.
        if (!GameLoaded()) {
            reply(QStringLiteral("ERR no game"));
            return true;
        }
        if (rest.trimmed() == QStringLiteral("stop")) {
            reply(Reader::StopRecording() ? QStringLiteral("OK") : QStringLiteral("ERR nothing is being recorded"));
            return true;
        }
        QString error;
        if (StartRecording(rest.trimmed(), error)) {
            ok(rest.trimmed());
        } else {
            reply(QStringLiteral("ERR ") + error);
        }
    } else if (name == QStringLiteral("state")) {
        // state save|load SLOT: one of the core's savestates of the running game.
        const bool save = parts.value(1) == QStringLiteral("save");
        const int slot = parts.value(2).toInt();
        const auto info = save || !GameLoaded() ? std::nullopt : g_session->StateInfo(slot);
        if (info && !info->exists) {
            reply(QStringLiteral("ERR nothing in that slot"));
        } else if (HostState(save, slot)) {
            ok();
        } else {
            reply(QStringLiteral("ERR no game, or no such slot"));
        }
    } else if (name == QStringLiteral("pad")) {
        // pad NAME|BIT [MS]: one of the console's buttons, by the name `buttons` lists or by its
        // bit, held a moment.
        if (!GameLoaded()) {
            reply(QStringLiteral("ERR no game"));
            return true;
        }
        bool is_bit = false;
        int bit = parts.value(1).toInt(&is_bit);
        if (!is_bit) {
            const auto named = ButtonNamed(parts.value(1));
            if (!named) {
                reply(QStringLiteral("ERR no such button (see: buttons)"));
                return true;
            }
            bit = *named;
        }
        const int hold = parts.size() > 2 ? std::clamp(parts.value(2).toInt(), 20, 60000) : 100;
        Reader::Emu::PressButton(bit, true);
        QTimer::singleShot(hold, context, [bit, reply] {
            Reader::Emu::PressButton(bit, false);
            reply(QStringLiteral("OK"));
        });
    } else if (name == QStringLiteral("analog") || name == QStringLiteral("analog2")) {
        // analog X Y [MS]: the first controller's left stick, each way from -100 to 100 (right and
        // down positive), held a moment. analog2: the right stick.
        if (!GameLoaded()) {
            reply(QStringLiteral("ERR no game"));
            return true;
        }
        bool good_x = false;
        bool good_y = false;
        const int x = parts.value(1).toInt(&good_x);
        const int y = parts.value(2).toInt(&good_y);
        if (!good_x || !good_y || std::abs(x) > 100 || std::abs(y) > 100) {
            reply(QStringLiteral("ERR %1 X Y [MS] (each from -100 to 100)").arg(name));
            return true;
        }
        const bool second = name == QStringLiteral("analog2");
        auto& stick = second ? g_held_axes.right : g_held_axes.left;
        HoldAxis(second ? 1 : 0, parts.size() > 3 ? parts.value(3).toInt() : 100,
                 [&stick, x, y] {
                     stick = {static_cast<int16_t>(x * 32767 / 100), static_cast<int16_t>(y * 32767 / 100)};
                 },
                 [&stick] { stick.reset(); }, [reply] { reply(QStringLiteral("OK")); }, context);
    } else if (name == QStringLiteral("trigger")) {
        // trigger L|R [MS]: the first controller's left or right trigger, held fully a moment.
        const QString which = parts.value(1).toUpper();
        if (!GameLoaded() || (which != QStringLiteral("L") && which != QStringLiteral("R"))) {
            reply(GameLoaded() ? QStringLiteral("ERR trigger L|R [MS]") : QStringLiteral("ERR no game"));
            return true;
        }
        const int side = which == QStringLiteral("L") ? 0 : 1;
        auto& trigger = g_held_axes.triggers[side];
        HoldAxis(2 + side, parts.size() > 2 ? parts.value(2).toInt() : 100, [&trigger] { trigger = 255; },
                 [&trigger] { trigger.reset(); }, [reply] { reply(QStringLiteral("OK")); }, context);
    } else if (name == QStringLiteral("pause")) {
        // pause on|off: the game stands still, or goes on.
        const QString how = parts.value(1);
        if (!GameLoaded() || (how != QStringLiteral("on") && how != QStringLiteral("off"))) {
            reply(GameLoaded() ? QStringLiteral("ERR pause on|off") : QStringLiteral("ERR no game"));
            return true;
        }
        g_session->Pause(how == QStringLiteral("on"));
        ok();
    } else if (name == QStringLiteral("profile")) {
        // profile PATH: the running game's script is replaced by this file until the game ends or
        // the script is reloaded.
        QFile file(rest);
        if (!GameLoaded() || !file.open(QIODevice::ReadOnly)) {
            reply(GameLoaded() ? QStringLiteral("ERR cannot read ") + rest : QStringLiteral("ERR no game"));
            return true;
        }
        const std::string source = file.readAll().toStdString();
        const std::string chunk = QFileInfo(rest).fileName().toStdString();
        auto& engine = Reader::Engine::Instance();
        const bool fine = engine.LoadProfile(chunk, source);
        // The status that the page shows is told by whoever loads a script.
        ReaderUi::ReaderSession::Instance().PostProfileStatus(
            engine.GameId(), fine, fine ? static_cast<int>(engine.HookCount()) : 0,
            fine ? std::string{} : engine.LastError());
        reply(fine ? QStringLiteral("OK loaded") : QStringLiteral("ERR ") + QString::fromStdString(engine.LastError()));
    } else if (name == QStringLiteral("iop") || name == QStringLiteral("vram") || name == QStringLiteral("watch") ||
               name == QStringLiteral("watch-read") || name == QStringLiteral("watch-log")) {
        // What only the core can do (reader_core_api.development). PS2: iop PATH and vram PATH
        // write those memories to a file. Dreamcast, in a build with READER_WATCH: watch ADDR LEN
        // [MAX], watch-read ADDR LEN [MAX], watch-log [clear].
        if (!GameLoaded()) {
            reply(QStringLiteral("ERR no game"));
            return true;
        }
        std::string answer;
        const int32_t result = g_session->Development((parts.size() > 1 ? name + u' ' + rest : name).toStdString(), answer);
        const QString text = QString::fromStdString(answer);
        if (result == 0) {
            ok(text);
        } else {
            reply(QStringLiteral("ERR ") + (result < 0 ? QStringLiteral("this core has no such command") : text));
        }
    } else if (name == QStringLiteral("home")) {
        // home: the game ends and Furoshiki's page comes back (the program's menu does it).
        if (g_end_game == nullptr) {
            reply(QStringLiteral("ERR not here"));
            return true;
        }
        g_end_game(g_end_game_context);
        ok();
    } else if (name == QStringLiteral("speed")) {
        // speed N|normal|turbo: the game's speed in percent (0 or turbo: as fast as it goes).
        if (g_session == nullptr) {
            reply(QStringLiteral("ERR no core"));
            return true;
        }
        const QString speed = parts.value(1);
        g_session->ApplySettings({{READER_CORE_SETTING_SPEED, speed == QStringLiteral("turbo")    ? "0"
                                                              : speed == QStringLiteral("normal") ? "100"
                                                                                                  : speed.toStdString()}});
        ok();
    } else {
        return g_program_commands && g_program_commands(name, parts, reply);
    }
    return true;
}

bool HomeKey(const QString&) {
    return false; // Furoshiki's own page is worked with its own keys (its --script)
}

bool HostState(bool save, int slot) {
    if (!GameLoaded() || slot < 1 || slot > 10) {
        return false;
    }
    const reader_core_api& api = g_session->Api();
    const auto call = save ? api.save_state : api.load_state;
    return call != nullptr && call(slot) == 0;
}

void HomeClick(float, float) {}

void Install(QMainWindow* window, QWidget* screen) {
    if (g_controller != nullptr) {
        return;
    }
    g_window = window;
    g_screen = screen;
    // The core's threads' tasks, a few milliseconds apart at most.
    auto* tasks = new QTimer(window);
    tasks->setInterval(4);
    QObject::connect(tasks, &QTimer::timeout, window, [] {
        RunGuiTasks();
        SendCrt(false);
        // The reader hears when the game goes on or stands still, whoever stopped it.
        static bool was_running = false;
        const bool running = Playing();
        if (running != was_running && g_controller != nullptr) {
            was_running = running;
            g_controller->OnEmulationRunning(running);
        }
    });
    tasks->start();

    ReaderSession::Instance();
    // The text engine reports to the windows from here on.
    ReaderBridge::OnGameLoading();
    ReaderBridge::PrepareFiles();

    EmulatorHost host;
    host.is_powered_on = [] { return GameLoaded(); };
    host.is_running = [] { return Playing(); };
    // Pause emulation (keeping the current frame visible) while reader modal windows are open
    // or during lookup mode.
    host.pause = [] {
        if (Playing()) {
            g_session->Pause(true);
            g_paused_by_reader = true;
        }
    };
    host.resume = [] {
        if (g_paused_by_reader) {
            g_paused_by_reader = false;
            if (GameLoaded() && !g_program_paused) {
                g_session->Pause(false);
            }
        }
    };
    host.picture_rect = [] { return PictureRect(); };
    // A console with two screens: each where the core says it is drawn.
    // A console with one: where its 2D is when the core says (the PS2's wide picture keeps its 2D
    // to its own shape in the middle), else the picture.
    host.screen_rect = [](int screen) {
        if (g_screen == nullptr || g_session == nullptr) {
            return QRectF();
        }
        const qreal scale = g_screen->devicePixelRatioF();
        if (Reader::ConsoleTraits::LowerScreenWidth <= 0.0f) {
            const Home::CoreSession::Rect rect = g_session->ScreenRect(0);
            if (screen != 0) {
                return QRectF();
            }
            return rect.width > 0 && rect.height > 0
                       ? QRectF(rect.x / scale, rect.y / scale, rect.width / scale, rect.height / scale)
                       : PictureRect();
        }
        const Home::CoreSession::Rect rect = g_session->ScreenRect(screen);
        return rect.width > 0 && rect.height > 0
                   ? QRectF(rect.x / scale, rect.y / scale, rect.width / scale, rect.height / scale)
                   : QRectF();
    };
    host.grab_picture = [](std::function<void(const QImage&)> callback) {
        if (!GameLoaded() || !g_session->Grab(READER_CORE_GRAB_PICTURE,
                                              [callback](const uint8_t* rgba, uint32_t width, uint32_t height,
                                                         uint32_t stride) {
                                                  PostPicture(rgba, width, height, stride, callback);
                                              })) {
            callback(QImage());
        }
    };
    host.grab_window_part = [](const QRectF& part, std::function<void(const QImage&)> callback) {
        // Cut on the core's thread: only the part is copied.
        if (!GameLoaded() ||
            !g_session->Grab(READER_CORE_GRAB_WINDOW, [part, callback](const uint8_t* rgba, uint32_t width, uint32_t height, uint32_t stride) {
                const QRect cut = QRectF(part.x() * width, part.y() * height, part.width() * width, part.height() * height)
                                      .toAlignedRect()
                                      .intersected(QRect(0, 0, static_cast<int>(width), static_cast<int>(height)));
                PostPicture(rgba == nullptr || cut.isEmpty() ? nullptr : rgba + static_cast<std::size_t>(cut.y()) * stride + static_cast<std::size_t>(cut.x()) * 4,
                            static_cast<uint32_t>(cut.width()), static_cast<uint32_t>(cut.height()), stride, callback);
            })) {
            callback(QImage());
        }
    };
    host.set_pointer_filter = [](ReaderPointerFilter* filter) {
        g_pointer_filter = filter;
        g_has_pointer = false;
    };
    g_controller = new ReaderController(window, screen, std::move(host));
    g_controller->OnApplicationActive(true);
    ReaderControl::StartIfWanted(window, screen, g_controller);
}

void UseSession(Home::CoreSession* session) {
    g_session = session;
    Reader::Emu::SetSession(session);
    if (session == nullptr) {
        return;
    }
    // The emulator's threads start and stop games and tell the engine; the engine tells the
    // windows. Nothing of Qt on those threads (PostToGui says why).
    session->SetGameCallbacks(
        [](const std::string& game_id, const std::string& title) {
            ReaderBridge::OnGameStarted(); // the profile goes in before the game's code runs
            PostToGui([game_id, title] {
                g_controller->OnGameBooted(QString::fromStdString(game_id), QString::fromStdString(title));
            });
        },
        [] {
            PostToGui([] {
                g_paused_by_reader = false;
                ReaderBridge::OnGameStopped();
                g_controller->OnGameStopped();
                if (g_game_stopped != nullptr) {
                    g_game_stopped(g_game_stopped_context);
                }
            });
        });
    // The layer follows the picture when the core moves it.
    session->SetPictureCallback([] {
        PostToGui([] {
            if (g_screen != nullptr) {
                // The controller puts its windows in place on the screen's own events.
                QCoreApplication::postEvent(g_screen, new QEvent(QEvent::Move));
            }
        });
    });
    SendCrt(true);
    // The layer follows the glass only where the core draws it: Vita3K's picture stays flat.
    const reader_core_info& info = session->Info();
    const auto* const crt = std::find_if(info.settings, info.settings + info.setting_count, [](const reader_core_setting& setting) {
        return std::string_view(setting.key) == READER_CORE_SETTING_CRT;
    });
    const bool glass = crt != info.settings + info.setting_count;
    // A core from before the kinds of screen draws the older settings that come nearest.
    Reader::Crt::SetOldCore(glass && crt->high < READER_CORE_CRT_SCREENS);
    ReaderApp::PlacedText::SetBend(glass ? std::function<void(float&, float&)>([](float& x, float& y) { Reader::Crt::ToScreen(x, y); }) : nullptr);
}

void GrabPicture(int max_width, std::function<void(const QImage&)> done) {
    if (g_controller == nullptr) {
        done(QImage());
        return;
    }
    g_controller->CaptureFrame(max_width, std::move(done));
}

QRectF PictureArea() {
    return g_controller != nullptr ? g_controller->PictureArea() : QRectF();
}

QRectF ScreenArea(int screen) {
    return g_controller != nullptr ? g_controller->ScreenArea(screen) : QRectF();
}

void UseSource(ReadingSource* source) {
    if (g_controller != nullptr) {
        g_controller->Use(source);
    }
}

void SetScreenShown(bool shown) {
    g_screen_shown = shown;
}

void GamePicture(std::function<void(const QImage& frame, const QRectF& where)> done) {
    if (g_controller == nullptr || !GameLoaded()) {
        done(QImage(), QRectF());
        return;
    }
    const QRectF where = g_controller->PictureArea();
    g_controller->CaptureFrame(640, [done = std::move(done), where](const QImage& frame) { done(frame, where); });
}

void ProgramPaused(bool paused) {
    g_program_paused = paused;
    if (paused && g_controller != nullptr) {
        g_controller->Voice().End(); // the program's pause stands: the game does not go on in between
    }
    if (g_session == nullptr) {
        return;
    }
    if (paused) {
        g_session->Pause(true);
        if (g_controller != nullptr) {
            g_controller->OpenedLine().Close(true); // what is on top now has the game's picture under it
        }
    } else if (!g_paused_by_reader || g_controller == nullptr) {
        g_session->Pause(false);
    } else {
        // The program's menu ended what the reader began, too.
        g_paused_by_reader = false;
        g_session->Pause(false);
        g_controller->GamePauseEnded();
    }
}

bool Shortcut(int key) {
    static const std::map<int, QString> actions{
        {'g', QStringLiteral("reader_pause_game")},
        {'t', QStringLiteral("reader_pause_stats")},
        {'d', QStringLiteral("reader_sentence_card")},
        {'h', QStringLiteral("reader_backlog")},
        {'p', QStringLiteral("reader_say_word")},
        {'c', QStringLiteral("reader_copy")},
    };
    const auto action = actions.find(key);
    if (action == actions.end() || g_controller == nullptr || !GameInFront()) {
        return false;
    }
    const QString name = action->second;
    QTimer::singleShot(0, g_controller, [name] { g_controller->TriggerAction(name); });
    return true;
}

void SetEndGame(void (*end_game)(void*), void* context) {
    g_end_game = end_game;
    g_end_game_context = context;
}

void SetGameStopped(void (*stopped)(void*), void* context) {
    g_game_stopped = stopped;
    g_game_stopped_context = context;
}

void Notify(const QString& text) {
    if (g_controller != nullptr) {
        g_controller->Notify(text);
    }
}

void RunAction(const QString& name) {
    if (g_controller != nullptr) {
        g_controller->RunAction(name);
    }
}

bool HoldAction(const QString& name, bool down) {
    return g_controller != nullptr && g_controller->HoldAction(name, down);
}

LookupFlow* GameLookups() {
    return g_controller != nullptr ? &g_controller->Lookups() : nullptr;
}

ReaderController* GameController() {
    return g_controller;
}

void CaptureBackButtons(std::function<bool(int)> capture) {
    ReaderController::BackButtonCapture() = std::move(capture);
}

QList<int> PointerButtons() {
    QList<int> buttons{-1};
    for (const auto& button : Reader::ConsoleTraits::ReaderButtons) {
        if (!button.menu_only) {
            buttons.append(button.number);
        }
    }
    return buttons;
}

QString PointerButtonName(int button) {
    for (const auto& one : Reader::ConsoleTraits::ReaderButtons) {
        if (one.number == button) {
            return QString::fromLatin1(one.name);
        }
    }
    return QStringLiteral("None");
}

void SetPointerButton(int button) {
    auto& settings = ReaderSession::Instance().Settings();
    settings.SetValue(ReaderApp::ReaderSettings::KeyCursorButton, button);
    settings.Sync();
    if (g_controller != nullptr) {
        g_controller->TriggerAction(QStringLiteral("reader_apply_settings"));
    }
}

QMenu* Menu() {
    return g_controller != nullptr ? g_controller->Menu() : nullptr;
}

bool PointerPress(float x, float y, bool left_button) {
    if (!g_pointer_filter || !GameInFront()) {
        return false;
    }
    if (g_pointer_filter->OnPointerPress(QPointF(x, y), left_button)) {
        g_has_pointer = true;
        return true;
    }
    return false;
}

void GamePress(float x, float y) {
    if (g_controller != nullptr && GameInFront()) {
        g_controller->OnGamePress(QPointF(x, y));
    }
}

bool PointerMove(float x, float y) {
    if (!g_pointer_filter || !GameInFront()) {
        return false;
    }
    g_pointer_filter->OnPointerMove(QPointF(x, y));
    return g_has_pointer;
}

bool PointerRelease(float x, float y) {
    if (!g_has_pointer) {
        return false;
    }
    g_has_pointer = false;
    if (g_pointer_filter) {
        g_pointer_filter->OnPointerRelease(QPointF(x, y));
    }
    return true;
}

} // namespace ReaderUi
