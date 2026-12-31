// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <deque>
#include <utility>
#include <algorithm>
#include <memory>
#include <csignal>
#include <cstdlib>
#include <QPointer>
#include <QApplication>
#include <QBuffer>
#include <QAudioFormat>
#include <QAudioSink>
#include <QElapsedTimer>
#include <QCloseEvent>
#include <QDateTime>
#include <QLocale>
#include <QDesktopServices>
#include <QFileDialog>
#include <QInputDialog>
#include <QMimeData>
#include <QPainter>
#include <QUrl>
#include <QIODevice>
#include <QMediaDevices>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <QSettings>
#include <QSet>
#include <QThread>
#include <QThreadPool>
#include <QFileInfo>
#include <QStandardPaths>
#include <QProcess>
#include <QProcessEnvironment>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QStackedWidget>
#include <SDL.h>
#include <QClipboard>
#include "library/discs.h"
#include "saves/psp_stick.h"
#include "library/scan_rules.h"
#include "cover_files.h"
#include "restart.h"
#include "ask_card.h"
#include "downloads.h"
#include "log_report.h"
#include "saved_pages.h"
#include "session_sound.h"
#include "settings_places.h"
#include "start_log.h"
#include "edition.h"
#include "home_window.h"
#include "shared_stats.h"
#include "hook_processes.h"
#include "hook_scripts.h"
#include "scripts/script_store.h"
#include "game_overlays.h"
#include "backlog/choice_map.h"
#include "reader/core/emulator.h"
#include "reader/core/engine.h"
#include "reader/desktop/json_file.h"
#include "reader/qt/open_line_flow.h"
#include "reader/qt/reader_word_mark.h"
#include "reader/qt/reader_overlay.h"
#include "hook_source.h"
#include "hook_try.h"
#include "hook_fetch.h"
#include "pc_launch.h"
#include "loopback_audio.h"
#include "line_source.h"
#include "library/console_rules.h"
#include "ocr_overlay.h"
#include "reader/core/console.h"
#include <QShortcut>
#include "global_key.h"
#include "ocr_source.h"
#include "ocr_local.h"
#include "core_json.h"
#include "cores/core_folder.h"
#include "game_id.h"
#include "core_ocr.h"
#include "ocr_service.h"
#include "line_titles.h"
#include "text_strip.h"
#include "companion_window.h"
#include "x11_windows.h"
#include "reader/qt/copied_text.h"
#include "reader/qt/lookup_flow.h"
#include "reader/qt/reader_controller.h"
#include "reader/qt/reader_pad.h"
#include "library.h"
#include "addons.h"
#include "aside.h"
#include "app_folders.h"
#include "main_window.h"
#include "anki_box.h"
#include "saves_panel.h"
#include "resume_note.h"
#include <QProgressDialog>
#include <QTemporaryFile>
#include <thread>
#include "controller_screen.h"
#include "pad_setup.h"
#include "pad_shortcuts.h"
#include "pc_keys.h"
#ifndef READER_NO_SAVE_SYNC
#endif
#include <QCryptographicHash>
#include "often_words.h"
#include "old_settings.h"
#include "reader/core/input_filter.h"
#include "reader/qt/host.h"
#include "reader/qt/install.h"
#include "reader/qt/reader_link.h"
#include "reader/qt/reader_dialogs.h"
#include "reader/qt/reader_games.h"
#include "reader_rows.h"
#include "services.h"
#include "guide_window.h"
#include "vn_guides.h"
#ifndef HOME_PUBLIC // the updater is the dev line's
#include "updater.h"
#endif
#include "release_notice.h"
#include "reader/qt/reader_session.h"
#include "reader/qt/lookup_popup.h"
#include "reader/desktop/popup_model.h"
#include "reader/qt/popup_web.h"
#include "reader/qt/reduced_motion.h"
#include "crt_layers.h"
#include "crt_menus.h"
#include "crt_page.h"
#include "preview_shots.h"
#include "hdr_display.h"
#include "popup_custom.h"
#include "popup_design.h"
#include "popup_style.h"
#include "reader/desktop/anki.h"
#include "reader/desktop/word_audio.h"
#include "reader/qt/reader_crt_page.h"
#include "settings_cards.h"
#ifndef READER_NO_SAVE_SYNC
#include "settings_window.h"
#endif
#ifndef HOME_PUBLIC
#include "feedback_dialog.h"
#endif
#include "reader/qt/reader_look.h"
#ifndef READER_NO_SAVE_SYNC
#include "reader/save_sync/host.h"
#include "save_sync_pc.h"
#endif

namespace Home {

namespace {

/// Where the Steam Controller's letters are kept (pad_layouts): this program reads it itself, so
/// it has none of SDL's keys.
const QString SteamPadKey = QStringLiteral("steam-controller");

/// The models a line can be explained with (Ctrl+E), the first the one it starts with.
QStringList ExplainModels() {
    return {QStringLiteral("claude-sonnet-5-5"), QStringLiteral("claude-opus-5-5"), QStringLiteral("claude-haiku-5-5"),
            QStringLiteral("claude-fable-5-2")};
}

/// The Popup page's opacity in per cent: below the least, the text behind shows through too much
/// for the popup to be read.
constexpr int OpacityLeast = 40, OpacityStep = 5;
/// Its corners: the popup's own (12 px, Rounded) among them.
const QStringList CornerSteps{QStringLiteral("-1"), QStringLiteral("0"), QStringLiteral("12"), QStringLiteral("24")};
const QStringList CornerSaid{QStringLiteral("Style default"), QStringLiteral("Sharp"), QStringLiteral("Rounded"),
                             QStringLiteral("Rounded+")};

int CornerIndex(const QString& raw) {
    const int value = raw.isEmpty() ? 12 : raw.toInt();
    return value < 0 ? 0 : value >= 18 ? 3 : value >= 6 ? 2 : 1;
}

} // namespace

namespace {

QHash<QString, int>& LayoutCache();
void SetStoredLayout(const QString& key, int family);

} // namespace

namespace {

/// The program's names for a controller's buttons and the console's names they stand for, by
/// place on the pad (the lower of the four face buttons is "south"): the first name a core
/// lists is the one. A console's own names come with its core's description.
struct Role {
    const char* names[3];
    int key;        ///< On the keyboard
    int sdl;        ///< SDL_GameControllerButton, or -1 (a trigger: below)
    int filter;     ///< The reader's number for it (console.h's Pad* and ReaderButtons), or -1
};
constexpr Role Roles[] = {
    {{"Up"}, Qt::Key_Up, SDL_CONTROLLER_BUTTON_DPAD_UP, 19},
    {{"Down"}, Qt::Key_Down, SDL_CONTROLLER_BUTTON_DPAD_DOWN, 20},
    {{"Left"}, Qt::Key_Left, SDL_CONTROLLER_BUTTON_DPAD_LEFT, 21},
    {{"Right"}, Qt::Key_Right, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 22},
    {{"Cross", "A"}, Qt::Key_Z, SDL_CONTROLLER_BUTTON_A, 96},
    {{"Circle", "B"}, Qt::Key_X, SDL_CONTROLLER_BUTTON_B, 97},
    {{"Square", "X"}, Qt::Key_A, SDL_CONTROLLER_BUTTON_X, 99},
    {{"Triangle", "Y"}, Qt::Key_S, SDL_CONTROLLER_BUTTON_Y, 100},
    {{"L1", "L"}, Qt::Key_Q, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 102},
    {{"R1", "R"}, Qt::Key_W, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 103},
    {{"L2", "ZL"}, Qt::Key_1, -1, 104},
    {{"R2", "ZR"}, Qt::Key_2, -1, 105},
    {{"L3", "LStick"}, Qt::Key_3, SDL_CONTROLLER_BUTTON_LEFTSTICK, 106},
    {{"R3", "RStick"}, Qt::Key_4, SDL_CONTROLLER_BUTTON_RIGHTSTICK, 107},
    {{"Start", "Plus"}, Qt::Key_Return, SDL_CONTROLLER_BUTTON_START, 108},
    {{"Select", "Minus"}, Qt::Key_Backspace, SDL_CONTROLLER_BUTTON_BACK, 109},
};

/// The console's bit for a role, by the core's names for its buttons; -1 where it has none.
int BitOf(const reader_core_info& info, const Role& role) {
    for (const char* name : role.names) {
        if (name == nullptr) {
            break;
        }
        for (uint32_t i = 0; i < info.button_count; ++i) {
            if (info.buttons[i].name != nullptr && QString::fromUtf8(info.buttons[i].name).compare(
                                                       QLatin1String(name), Qt::CaseInsensitive) == 0) {
                return info.buttons[i].bit;
            }
        }
    }
    return -1;
}

/// The program's own data, in Furoshiki's folder: each core's folders below it.
QString ProgramFolder() {
    return SharedFolder() + QStringLiteral("/program");
}

/// A file's size and time: what a core said of the file is asked again once they change.
QString FileStamp(const QFileInfo& info) {
    return QStringLiteral("%1:%2").arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
}

/// Where identified.json keeps the programs that are no game's, beside the cores' ids.
constexpr const char* NoGamePrograms = "programs";

/// A file of a console's types found in its folders, and what its core said of it.
struct GameFile {
    QString path, canonical, stamp;
    bool known{}; ///< What the core says of it is known (identified.json or asked now)
    QString id, title; ///< An empty id: no game of the core's
};

/// One console's look through its folders (MainWindow::FindGames).
struct GameSearch {
    QString key, core, core_stamp; ///< The console, its core's id, its core's file's stamp
    QStringList folders, types;
    QStringList played; ///< Files of games played here (games.json)
    std::map<std::string, ::Cores::Identified> known; ///< identified.json's entries of the core, by canonical path
    QList<GameFile> files;
    bool needs_engine{};
    /// The console's games as the library has them; after the search only those on a drive that
    /// is not connected (OnMissingDrive), which stay.
    QList<Game> listed;
    PictureFolders pictures; ///< The pictures beside the console's games
};

/// The title a game's profile gives it ("-- reader: title 弟切草 蘇生篇"), or empty.
QString ProfileTitle(const QString& game_id) {
    const auto source = ReaderUi::ReaderBridge::ProfileSource(game_id);
    if (!source) {
        return {};
    }
    for (const QByteArray& line : source->split('\n')) {
        const QByteArray text = line.trimmed();
        if (!text.startsWith("--")) {
            break; // only the comments the file begins with
        }
        if (text.startsWith("-- reader: title ")) {
            return QString::fromUtf8(text.mid(17)).trimmed();
        }
    }
    return {};
}

} // namespace

// ---- Sound ----

/// What a core hands over to be played, kept until the sound output asks for it: written on
/// the core's thread, read on the sound thread (where the output lives). A fifth of a second at
/// most: what comes beyond that pushes the oldest out (the output fell behind).
class SoundOut final : public QIODevice {
public:
    // A core makes its sound by its own clock, the output plays it by the sound card's: the two
    // never quite agree, so what waits grows or shrinks. Cutting what grew too much was a click,
    // and what waited too long made the sound late. Instead each piece is played a hair faster or
    // slower (at most MaxStretch, which nobody hears) so that what waits stays near TargetMs.
    void Push(const int16_t* samples, size_t frames, uint32_t rate) {
        std::scoped_lock lock{mutex};
        if (rate != sound_rate) {
            sound_rate = rate;
            buffer.clear();
            primed = false;
            phase = 0;
        }
        const double target = rate * TargetMs / 1000.0;
        const double waiting = static_cast<double>(buffer.size() / 4);
        // Above the target: more input per output frame, fewer frames out.
        const double step = 1.0 + std::clamp((waiting - target) / target, -1.0, 1.0) * MaxStretch;
        const auto at = [&](qint64 i, int channel) -> double {
            return i == 0 ? last[channel] : samples[(i - 1) * 2 + channel];
        };
        QByteArray out;
        out.reserve(static_cast<qsizetype>(frames / step + 2) * 4);
        double position = phase; // 0 is the last frame of the piece before
        const auto count = static_cast<qint64>(frames);
        while (position < count) {
            const auto i = static_cast<qint64>(position);
            const double fraction = position - i;
            for (int channel = 0; channel < 2; ++channel) {
                const double value = at(i, channel) * (1 - fraction) + at(i + 1, channel) * fraction;
                const auto sample = static_cast<int16_t>(std::clamp(value, -32768.0, 32767.0));
                out.append(reinterpret_cast<const char*>(&sample), 2);
            }
            position += step;
        }
        phase = position - count;
        if (count > 0) {
            last[0] = samples[(count - 1) * 2];
            last[1] = samples[(count - 1) * 2 + 1];
        }
        buffer.append(out);
        given += count;
        // Only if the two clocks are far apart (a core paused, a hitch) is anything cut.
        const qsizetype most = static_cast<qsizetype>(rate) * 4 * MostMs / 1000 / 4 * 4;
        if (buffer.size() > most) {
            buffer.remove(0, (buffer.size() - most) / 4 * 4);
            ++cuts;
        }
        Account();
    }
    /// Once a minute, in the log: how often the sound ran dry or had to be cut, and how much
    /// waited; what a click on someone's computer is to be read from.
    void Account() {
        if (!counted.isValid()) {
            counted.start();
            return;
        }
        if (counted.elapsed() < 60000) {
            return;
        }
        if (dry > 0 || cuts > 0) {
            // What the core gave, against its rate: below it, the core is slower than the console.
            qInfo("sound: ran dry %d times, cut %d times in the last minute (%lld ms waiting; the core gave "
                  "%lld frames a second at %u)",
                  dry, cuts, static_cast<long long>(buffer.size() / 4 * 1000 / std::max<uint32_t>(sound_rate, 1)),
                  static_cast<long long>(given * 1000 / std::max<qint64>(counted.elapsed(), 1)), sound_rate);
        }
        dry = 0;
        given = 0;
        cuts = 0;
        counted.restart();
    }
    void Clear() {
        std::scoped_lock lock{mutex};
        buffer.clear();
        primed = false;
    }
    /// The output played all it had (its state went idle): it waits for the cushion again.
    void RanDry() {
        std::scoped_lock lock{mutex};
        if (primed) {
            ++dry;
            primed = false;
        }
    }

protected:
    // Core audio arrives in uneven frame-sized chunks (for example, pairs of frames spaced
    // roughly 1/30 s apart on Windows). The output's 100 ms buffer absorbs that jitter: return
    // only available audio rather than padding with silence, which would create audible gaps when
    // a chunk arrives late. Wait until CushionMs of audio is buffered on startup and after an
    // underrun (RanDry), then fade in over FadeFrames.
    qint64 readData(char* data, qint64 size) override {
        std::scoped_lock lock{mutex};
        if (!primed) {
            return 0;
        }
        const qint64 have = std::min<qint64>(size / 4 * 4, buffer.size());
        std::memcpy(data, buffer.constData(), static_cast<size_t>(have));
        buffer.remove(0, have);
        if (starting) {
            auto* frames = reinterpret_cast<int16_t*>(data);
            const qint64 fade = std::min<qint64>(FadeFrames, have / 4);
            for (qint64 i = 0; i < fade; ++i) {
                frames[i * 2] = static_cast<int16_t>(frames[i * 2] * i / fade);
                frames[i * 2 + 1] = static_cast<int16_t>(frames[i * 2 + 1] * i / fade);
            }
            starting = have == 0;
        }
        return have;
    }
    qint64 writeData(const char*, qint64) override {
        return -1;
    }
    [[nodiscard]] qint64 bytesAvailable() const override {
        std::scoped_lock lock{mutex};
        if (!primed) {
            const qint64 cushion = static_cast<qint64>(sound_rate) * 4 * CushionMs / 1000 / 4 * 4;
            if (buffer.size() < cushion) {
                return QIODevice::bytesAvailable();
            }
            primed = true;
            starting = true;
        }
        return buffer.size() / 4 * 4 + QIODevice::bytesAvailable();
    }

private:
    static constexpr qint64 CushionMs = 80;
    static constexpr qint64 FadeFrames = 64;
    // What waits here beyond the output's own buffer, which it keeps full.
    static constexpr double TargetMs = 20;
    static constexpr qint64 MostMs = 250;
    static constexpr double MaxStretch = 0.005;
    double phase{};
    double last[2]{};
    int dry{};
    int cuts{};
    qint64 given{}; ///< Frames the core gave since the last account
    QElapsedTimer counted;
    mutable std::mutex mutex;
    mutable bool starting{};
    QByteArray buffer;
    uint32_t sound_rate{44100};
    mutable bool primed{};
};

void MainWindow::PlaySound(const int16_t* samples, size_t frames, uint32_t rate) {
    if (sound == nullptr) {
        return;
    }
    sound->Push(samples, frames, rate);
    if (rate != sink_rate.exchange(rate)) {
        // The output is made (again) for the console's rate, on its own thread.
        QMetaObject::invokeMethod(sound, [this, rate] {
            if (sink != nullptr) {
                sink->stop();
                delete sink;
                sink = nullptr;
            }
            QAudioFormat format;
            format.setSampleRate(static_cast<int>(rate));
            format.setChannelCount(2);
            format.setSampleFormat(QAudioFormat::Int16);
            const QAudioDevice device = QMediaDevices::defaultAudioOutput();
            if (device.isNull() || !device.isFormatSupported(format)) {
                // No sound to be had here now. The game's sound asks again a second later: an
                // output that was taken away may be back.
                QTimer::singleShot(1000, sound, [this] {
                    if (sink == nullptr) {
                        sink_rate = 0;
                    }
                });
                return;
            }
            sink = new QAudioSink(device, format);
            // A tenth of a second at the sound card, kept full; SoundOut keeps the rest.
            sink->setBufferSize(static_cast<qsizetype>(rate) * 4 / 10 / 4 * 4);
            // Idle: it played everything it was given and had nothing more.
            QObject::connect(sink, &QAudioSink::stateChanged, sound, [this](QAudio::State state) {
                if (state == QAudio::IdleState) {
                    sound->RanDry();
                } else if (state == QAudio::StoppedState && sink != nullptr && sink->error() != QAudio::NoError) {
                    // The device was taken away (Windows: AUDCLNT_E_DEVICE_INVALIDATED): the
                    // game's next sound makes a new output, as a new rate does.
                    qWarning("game sound: the output stopped (%d), made again", static_cast<int>(sink->error()));
                    sink_rate = 0;
                }
            });
            sink->setVolume(qEnvironmentVariableIsSet("READER_HOME_SILENT") ? 0.0 : 1.0);
            sink->start(sound);
        }, Qt::QueuedConnection);
    }
}

// ---- The screen ----

GameScreen::GameScreen(QWidget* parent) : QWidget(parent) {
    // A window of its own for the core's renderer, which nothing of Qt's paints over.
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_PaintOnScreen);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

void GameScreen::RenewWindow() {
    const bool shown = !isHidden();
    if (shown) {
        hide();
    }
    destroy();
    create();
    if (shown) {
        show();
    }
}

void GameScreen::SetButtons(const reader_core_info& info) {
    key_bits.clear();
    for (const Role& role : Roles) {
        const int bit = BitOf(info, role);
        if (bit >= 0) {
            key_bits[role.key] = bit;
            if (role.key == Qt::Key_Return) {
                key_bits[Qt::Key_Enter] = bit; // the number pad's
            }
        }
    }
    // Space for going on, as the reader apps have it on a keyboard.
    if (const auto yes = info.button_yes; yes >= 0) {
        key_bits[Qt::Key_Space] = yes;
    }
    key_buttons = 0;
}

void GameScreen::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    emit Resized();
}

bool GameScreen::LineVoiceKey(const QKeyEvent* event) const {
    ReaderUi::ReaderController* const reader = ReaderUi::GameController();
    if (reader == nullptr || !reader->Voice().On()) {
        return false;
    }
    const int key = event->key();
    if (key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt || key == Qt::Key_Meta || event->isAutoRepeat()) {
        return event->isAutoRepeat();
    }
    reader->Voice().End();
    return key == Qt::Key_Escape || key_bits.contains(key);
}

void GameScreen::keyPressEvent(QKeyEvent* event) {
    if (!event->isAutoRepeat()) {
        line_key = 0;
    } else if (event->key() == line_key) {
        return;
    }
    if (ReaderUi::ReaderController* const reader = ReaderUi::GameController();
        reader != nullptr && reader->OpenedLine().IsOpen() && !reader->Lookups().IsOpen() && !reader->OpenedLine().IsHeld()) {
        // Any key closes a line that is open, and does nothing else.
        if (!event->isAutoRepeat()) {
            line_key = event->key();
            reader->OpenedLine().Close();
        }
        return;
    }
    if (event->spontaneous()) {
        ReaderUi::LookupPopup::SetPadInUse(false); // the keyboard is the input: no controller marks
    }
    if ((event->modifiers() & Qt::ControlModifier) != 0 && (event->modifiers() & Qt::ShiftModifier) != 0 && event->key() == Qt::Key_R) {
        emit ReadAskedWanted(); // the boxes read only on request, of a game read by OCR
        return;
    }
    if (ReadingMode() && (event->modifiers() & Qt::ControlModifier) != 0 && event->key() >= Qt::Key_A && event->key() <= Qt::Key_Z &&
        ReaderUi::Shortcut('a' + (event->key() - Qt::Key_A))) {
        return;
    }
    if (LineVoiceKey(event)) {
        line_key = event->key();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        emit BackWanted();
        return;
    }
    if (event->key() == Qt::Key_F1) {
        emit ReaderMenuWanted();
        return;
    }
    if (event->key() == Qt::Key_F2) {
        emit SettingsWanted();
        return;
    }
    if (event->key() == Qt::Key_F11) {
        emit FullScreenWanted();
        return;
    }
    if ((event->key() == Qt::Key_F5 || event->key() == Qt::Key_F8) && !event->isAutoRepeat()) {
        emit QuickStateWanted(event->key() == Qt::Key_F8);
        return;
    }
    const auto found = key_bits.find(event->key());
    if (found == key_bits.end()) {
        QWidget::keyPressEvent(event);
        return;
    }
    key_buttons |= uint64_t{1} << found->second;
}

void GameScreen::keyReleaseEvent(QKeyEvent* event) {
    const auto found = key_bits.find(event->key());
    if (found == key_bits.end() || event->isAutoRepeat()) {
        QWidget::keyReleaseEvent(event);
        return;
    }
    key_buttons &= ~(uint64_t{1} << found->second);
}

void GameScreen::focusOutEvent(QFocusEvent* event) {
    // The release of a key that is held now goes to whatever has the keyboard next (the Game menu,
    // another program): the game would have its button down until the key is pressed again.
    key_buttons = 0;
    QWidget::focusOutEvent(event);
}

void GameScreen::mousePressEvent(QMouseEvent* event) {
    setFocus();
    if (event->button() == Qt::RightButton) {
        switch (right_button) {
        case RightButton::QuickMenu:
            emit ReaderMenuWanted();
            break;
        case RightButton::GameMenu:
            emit MenuWanted();
            break;
        case RightButton::Game:
            if (popup_open && popup_open()) {
                emit BackWanted();
            } else if (pointer_sink && pointer_sink(event->position(), game_pointer | READER_CORE_POINTER_SECONDARY)) {
                game_pointer |= READER_CORE_POINTER_SECONDARY;
            }
            break;
        }
        return;
    }
    const auto x = static_cast<float>(event->position().x()), y = static_cast<float>(event->position().y());
    // The reader first (a word clicked); what it leaves is the game's, where it takes a pointer
    // there: the middle button is a light gun's second (its reload).
    if (event->button() == Qt::LeftButton && ReaderUi::PointerPress(x, y, true)) {
        return;
    }
    if (event->button() == Qt::LeftButton) {
        ReaderUi::GamePress(x, y);
    }
    const uint32_t flags = READER_CORE_POINTER_PRESSED |
                           (event->button() == Qt::MiddleButton ? READER_CORE_POINTER_SECONDARY : 0u);
    if (pointer_sink && pointer_sink(event->position(), flags)) {
        game_pointer = flags;
    }
}

void GameScreen::mouseMoveEvent(QMouseEvent* event) {
    const bool kept = ReaderUi::PointerMove(static_cast<float>(event->position().x()), static_cast<float>(event->position().y()));
    if (!kept && pointer_sink && !clicking) {
        pointer_sink(event->position(), game_pointer);
    }
}

void GameScreen::ClickGame(const QPointF& at) {
    // Held for a few frames, as a game reads its mouse once a frame, and let go where it was pressed.
    constexpr int PressMs = 100;
    if (clicking || !pointer_sink || !pointer_sink(at, READER_CORE_POINTER_PRESSED)) {
        return;
    }
    clicking = true;
    QTimer::singleShot(PressMs, this, [this, at] {
        clicking = false;
        pointer_sink(at, game_pointer);
    });
}

void GameScreen::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::RightButton) {
        // The reader never has the right button. The left one may still be held.
        if (right_button == RightButton::Game && (game_pointer & READER_CORE_POINTER_SECONDARY) != 0) {
            game_pointer &= ~READER_CORE_POINTER_SECONDARY;
            if (pointer_sink) {
                pointer_sink(event->position(), game_pointer);
            }
        }
        return;
    }
    const bool kept =
        ReaderUi::PointerRelease(static_cast<float>(event->position().x()), static_cast<float>(event->position().y()));
    if (!kept && game_pointer != 0) {
        game_pointer = 0;
        if (pointer_sink) {
            pointer_sink(event->position(), 0);
        }
    }
}

// ---- The window ----

/// SDL's controllers started, with the mappings it does not have itself: the GUIDs of the bundled
/// ones. SDL asks every input device of the computer what it is, and one that sleeps can take
/// seconds to answer.
static QSet<QString> StartControllers() {
    StartLog log;
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    log.Step("finding the controllers");
    QSet<QString> bundled;
    // Load extra controller mappings for pads unknown to SDL: first the bundled
    // SDL_GameControllerDB next to the binary (or in PPSSPP's assets in older packages), then
    // any custom gamecontrollerdb.txt in the program data folder so local entries take precedence.
    const QString beside = QCoreApplication::applicationDirPath();
    QStringList files;
    for (const QString& file : {beside + QStringLiteral("/gamecontrollerdb.txt"), beside + QStringLiteral("/cores/ppsspp/gamecontrollerdb.txt")}) {
        if (QFileInfo::exists(file)) {
            files.append(file);
            break;
        }
    }
    if (const QString own = ProgramFolder() + QStringLiteral("/gamecontrollerdb.txt"); QFileInfo::exists(own)) {
        files.append(own);
    }
#if defined(_WIN32)
    const QString platform = QStringLiteral("platform:Windows");
#elif defined(__APPLE__)
    const QString platform = QStringLiteral("platform:Mac OS X");
#else
    const QString platform = QStringLiteral("platform:Linux");
#endif
    for (const QString& file : std::as_const(files)) {
        const int added = SDL_GameControllerAddMappingsFromFile(QDir::toNativeSeparators(file).toUtf8().constData());
        qInfo("controllers: %d mappings from %s%s", std::max(added, 0), qPrintable(QDir::toNativeSeparators(file)),
              added < 0 ? qPrintable(QStringLiteral(" (%1)").arg(QString::fromUtf8(SDL_GetError()))) : "");
        if (QFile in(file); in.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!in.atEnd()) {
                const QString line = QString::fromUtf8(in.readLine()).trimmed();
                if (!line.startsWith(QLatin1Char('#')) && line.contains(platform)) {
                    bundled.insert(line.section(QLatin1Char(','), 0, 0).toLower());
                }
            }
        }
    }
    if (files.isEmpty()) {
        qInfo("controllers: no gamecontrollerdb.txt beside the program; SDL's own mappings only");
    }
    return bundled;
}

MainWindow::MainWindow() {
    StartLog start_log;
    setWindowTitle(QStringLiteral("Furoshiki"));
    MakeGuideKeys(); // Ctrl+Shift+G, N and B over the game (guide_window.h)
    pages = new QStackedWidget(this);
    home = new HomeWindow(pages);
    screen = new GameScreen(pages);
    pages->addWidget(home);
    pages->addWidget(screen);
    setCentralWidget(pages);
    resize(1280, 720);
    home->PlaceFirst();
    setStyleSheet(QStringLiteral("QMainWindow { background: black; }"));

    sound = new SoundOut;
    sound->open(QIODevice::ReadOnly);
    sound_thread.setObjectName(QStringLiteral("sound"));
    sound->moveToThread(&sound_thread);
    sound_thread.start(QThread::TimeCriticalPriority);

    play_settings = PlaySettings(ProgramFolder() + QStringLiteral("/settings.json"));
    // The old reader apps' own settings, the first time only: what was changed there becomes
    // that console's setting here.
    const QList<OldSettings::Value> old = OldSettings::ReadOnce(play_settings, QCoreApplication::applicationDirPath());
    for (const OldSettings::Value& value : old) {
        qInfo("from an old app's settings: %s %s = %s", qPrintable(value.console), qPrintable(value.key),
              qPrintable(value.value));
    }
    // What the Cores page left for this start (an update of a core that was loaded, a removal,
    // a roll back), before any core is found or loaded; by the one Furoshiki running only.
    {
        const QString cores_folder = ProgramFolder() + QStringLiteral("/cores");
        QDir().mkpath(ProgramFolder());
        Restart::WaitForFormer(QCoreApplication::arguments());
        instance_lock = std::make_unique<QLockFile>(ProgramFolder() + QStringLiteral("/instance.lock"));
        instance_lock->setStaleLockTime(0);
        if (instance_lock->tryLock(3000)) {
            QLockFile cores_lock(cores_folder + QStringLiteral("/.lock"));
            if (!QFileInfo::exists(cores_folder) || cores_lock.tryLock(1000)) {
                for (const std::string& line : ::Cores::CoresFolder(cores_folder.toStdString()).ApplyPending()) {
                    qInfo("cores: %s", line.c_str());
                }
            }
            Home::OcrEngines::ApplyPending(); // an OCR engine removed while it was in use
        } else {
            qInfo("cores: another Furoshiki is running; what waits in the cores folder is left to it");
            instance_lock.reset();
        }
        for (const QString& name : QDir(cores_folder).entryList({QStringLiteral("*.loading")}, QDir::Files)) {
            crashed_cores.insert(name.chopped(8));
            qWarning("cores: %s was being started when Furoshiki stopped last; not loaded until a game of it is started",
                     qPrintable(name.chopped(8)));
        }
    }
    start_log.Step("the page and what was read");
    FindCores();
    start_log.Step("finding the cores");
#ifndef READER_NO_SAVE_SYNC
    for (const InstalledCore& core : std::as_const(installed_cores)) {
        if (InstalledOf(manifests.at(core.id).key) == &core) { // once a console
            StartSaveSync(manifests.at(core.id));
        }
    }
#endif
    // The game add-ons (addons.h): those with a companion get the companion channel, opened with
    // the reader's windows; a development run's own channel is theirs too.
    {
        QStringList problems;
        addons = FindAddons(AddonFolders(SharedFolder(), QCoreApplication::applicationDirPath()), &problems);
        for (const QString& problem : std::as_const(problems)) {
            qWarning("add-on: %s", qPrintable(problem));
        }
        QString address = qEnvironmentVariable("READER_DESKTOP_CONTROL");
#ifdef Q_OS_WIN
        if (!address.isEmpty() && !address.startsWith(QStringLiteral("\\\\"))) {
            address = QStringLiteral("\\\\.\\pipe\\") + address;
        }
#endif
        const bool companion = std::any_of(addons.cbegin(), addons.cend(),
                                           [](const Addon& addon) { return !addon.companion.isEmpty(); });
        if (companion && address.isEmpty()) {
            const CompanionChannel channel = MakeCompanionChannel(ProgramFolder());
            qputenv("READER_COMPANION_CONTROL", channel.listen.toUtf8());
            address = channel.address;
        }
        companions = new Companions(address, ProgramFolder() + QStringLiteral("/addons"), this);
        for (const Addon& addon : std::as_const(addons)) {
            qInfo("add-on %s (%s): %s", qPrintable(addon.name), qPrintable(addon.games.join(u',')),
                  qPrintable(addon.folder));
        }
    }
    popup_folder = PopupStyle::Folder(ProgramFolder());
    AddPopupSettings();
    home->SetConsoles(consoles, &play_settings);
    // Which core plays a game, for its line and spine, as CoreFor chooses it but with no core
    // loaded: the console's only core, else the one that took the file when games were looked
    // for (identified.json), else the first. Kept per game, as the shelf asks on every paint.
    // Forgotten when the games are looked for again, as after a change of cores (core_names).
    home->SetCoreName([this](const QString& app, const QString& path) {
        const QString key = app + QLatin1Char('\n') + path;
        if (const auto found = core_names.constFind(key); found != core_names.constEnd()) {
            return *found;
        }
        // As CoreFor chooses, without opening the file or loading a core (ChooseCore's rules).
        std::vector<::Cores::CoreManifest> kept;
        for (const InstalledCore& core : std::as_const(installed_cores)) {
            kept.push_back(ToShared(manifests.at(core.id)));
        }
        std::vector<const ::Cores::CoreManifest*> shared;
        for (const ::Cores::CoreManifest& manifest : kept) {
            shared.push_back(&manifest);
        }
        ::Cores::IdentifiedCache cache;
        (void)cache.Load((ProgramFolder() + QStringLiteral("/identified.json")).toStdString());
        const QString canonical = QFileInfo(path).canonicalFilePath();
        const ::Cores::GameFile game{path.toStdString(), canonical.toStdString(), {}};
        const std::optional<std::size_t> chosen =
            ::Cores::ChooseCore(shared, app.toStdString(), game, StoredCoreOf(path).toStdString(), cache, {}, {false, false});
        const QString name = chosen ? QString::fromStdString(kept[*chosen].name) : QString();
        core_names.insert(key, name);
        return name;
    });
    // A core that crashed while it was started last time: said once, its page offers Roll back.
    for (const QString& id : std::as_const(crashed_cores)) {
        if (const auto found = manifests.find(id); found != manifests.end()) {
            const QString system = found->second.system.isEmpty() ? id : found->second.system;
            QTimer::singleShot(1500, this, [this, system] {
                home->Say(QStringLiteral("The %1 core failed to start last time. You can roll it back in Settings › Cores.").arg(system));
            });
        }
    }
    // The popup's settings in the layers come before the reader's own: for the game playing
    // and its console, or all consoles' on the page.
    ReaderUi::ReaderSession::Instance().Settings().SetLayered([this](const QString& key) -> std::optional<QString> {
        // The CRT filter: for the game playing, its console, all consoles (crt_layers.h).
        if (key == CrtLayers::ReaderKey) {
            const bool running = game_open;
            return CrtLayers::Join(CrtLayers::Resolved(play_settings,
                                                       running ? QString::fromUtf8(current->core.info->key) : QString(),
                                                       running ? playing_id : QString()));
        }
        // The controller map's (controller_map.h): the console playing's own bindings first.
        if (key == ReaderApp::ReaderSettings::KeyCursorButton || key == ReaderApp::ReaderSettings::KeyMenuButton ||
            key == ReaderApp::ReaderSettings::KeyStatsButton || key.startsWith(QStringLiteral("reader_back_button_")) ||
            key.startsWith(QStringLiteral("reader_button_action_")) || key.startsWith(QStringLiteral("pad_button_"))) {
            if (!game_open) {
                return std::nullopt;
            }
            const QString own = play_settings.Raw(QStringLiteral("controller.") + key, QString::fromUtf8(current->core.info->key));
            return own.isEmpty() ? std::nullopt : std::optional<QString>(own);
        }
        // The popup's: Layered has nothing for any other key.
        const bool running = game_open;
        return PopupStyle::Layered(play_settings, popup_folder, key,
                                   running ? QString::fromUtf8(current->core.info->key) : QString(),
                                   running ? playing_id : QString());
    });
    // CRT values that the reader's settings write over a game go to the layers too: the game's
    // own where it has them, else its console's where that has, else all consoles'.
    ReaderUi::ReaderSession::Instance().Settings().SetLayeredWrite([this](const QString& key, const QVariant& value) {
        if (key == ReaderApp::ReaderSettings::KeyPopupScale) {
            // The popup's text size, where the console or the game playing has its own.
            const PopupStyle::Layer layer = PopupPageLayer();
            if (!play_settings.IsSet(QStringLiteral("popup.scale"), layer.console, layer.game)) {
                return false;
            }
            play_settings.Set(QStringLiteral("popup.scale"), value.toString(), layer.console, layer.game);
            play_settings.Save();
            return true;
        }
        if (key != CrtLayers::ReaderKey) {
            return false;
        }
        const bool running = game_open;
        if (running && !CrtLayers::Takes(QString::fromUtf8(current->core.info->key))) {
            return true; // always off there: nothing to keep, and all consoles' stays as it is
        }
        const CrtLayers::Layer layer = CrtLayers::Target(play_settings, running ? QString::fromUtf8(current->core.info->key) : QString(),
                                                         running ? playing_id : QString());
        CrtLayers::Store(play_settings, CrtLayers::Parse(value.toString()), layer.console, layer.game);
        play_settings.Save();
        return true;
    });
    ReaderCrtPage::Load(ReaderUi::ReaderSession::Instance().Settings()); // all consoles' layer
    play_settings.SetSaved([this](bool written) { PlaySettingsSaved(written); });
    ReaderUi::ReaderSession::Instance().Settings().SetNotSaved([this] {
        QMetaObject::invokeMethod(this, [this] { PlaySettingsSaved(false); }, Qt::QueuedConnection);
    });
    home->SetSettingsWindow([this](const QString& tab) { OpenSettings(tab); });
    home->SetPopupPreview([this](const QRect& place) { PlacePopupPreview(place); });
    home->SetPopupThemePreview([this](int index) {
        const QList<PopupStyle::Choice> all = PopupStyle::ChoicesOn(play_settings, popup_folder, PopupPageLayer()).all;
        popup_preview_trying = index >= 0 && index < all.size() ? std::optional(all[index]) : std::nullopt;
        ShowPopupPreviewSoon();
    });
#ifdef HOME_PUBLIC
    // A newer release, once a day. An edition is updated by the system it is part of.
    if (!TheEdition().present && Home::ReleaseNotice::IsRelease()) {
        QTimer::singleShot(8000, this, [this] {
            if (current == nullptr) {
                CheckUpdate(false);
            }
        });
    }
#endif
    // Query the paired save sync service for configured companion services shortly after startup.
    QTimer::singleShot(4000, this, [this] {
        if (ReadingMode()) {
            AskHomeServer(false);
        }
    });
    // Route line explanations to the configured Furochibi service when available (services.h).
    ReaderUi::ExplainService() = [] { return Home::Services::Of(QStringLiteral("furochibi")); };
    // Fall back to a remote Anki service when no local Anki instance responds (services.h).
    ReaderUi::AnkiElsewhere() = [] { return Home::Services::Of(QStringLiteral("anki")); };
    // The game's or its console's own deck and tags (the Anki group of their settings).
    ReaderUi::AnkiPlaceOfGame() = [this](const QString& game) {
        if (game.isEmpty() && !game_open) {
            return ReaderUi::AnkiPlace{};
        }
        const std::pair<QString, QString> of =
            game.isEmpty() ? std::pair(QString::fromUtf8(current->core.info->key), playing_id) : PlaceOfGame(game);
        const auto own = [&](const PlaySetting& setting) { return play_settings.Value(setting, of.first, of.second).value; };
        const QString name = QString::fromStdString(::Library::ConsoleName(of.first.toStdString()));
        return ReaderUi::AnkiPlace{own(Home::AnkiSettings()[0]), own(Home::AnkiSettings()[1]),
                                   game.isEmpty() ? QString() : name.isEmpty() ? Home::ConsoleFull(of.first, {}) : name};
    };
    // The states that cards link to ({scene}).
    ReaderUi::ScenesOfCards() = {[this](const QString& line) { return KeepScene(line); }, [this](const QString& link) { DropScene(link); }};
    if (ReaderUi::ReaderSession::Instance().Settings().AnkiScenes()) {
        QTimer::singleShot(0, this, [this] { ListenForScenes(); });
    }
#ifndef READER_NO_DEV_FEATURES
    // A state at each choice, to go back to it.
    connect(&ReaderUi::ReaderSession::Instance(), &ReaderUi::ReaderSession::LinePresented, this,
            [this](const ReaderApp::PresentedLine& presented) { ChoiceShown(presented); });
#endif
    ReaderUi::AnkiDecksOfGames() = [this] {
        QStringList decks;
        const QString key = Home::AnkiSettings()[0].key;
        for (const auto& [console, game] : play_settings.LayersWith(key)) {
            decks.append(play_settings.Raw(key, console, game));
        }
        return decks;
    };
    home->SetAnkiDecks({[] { return ReaderUi::ReaderSession::Instance().Settings().AnkiDeck(); },
                        [this](std::function<void(const QStringList&, const QString&)> then) { AskAnkiDecks({}, std::move(then)); },
                        [this](const QString& deck, std::function<void(const QString&)> then) {
                            AskAnkiDecks(deck, [then = std::move(then)](const QStringList&, const QString& problem) { then(problem); });
                        },
                        [](const QString& console) { return Scenes::Suits(console) && ReaderUi::ReaderSession::Instance().Settings().AnkiScenes(); }});
    // A card's tag is the program's, not the running core's app key ("ppsspp-reader").
    ReaderApp::ReaderSettings::AnkiTagsDefault() = QStringLiteral("furoshiki {source}");
    // The dictionaries are a page of the settings (Settings › Dictionaries), not a window of their own.
    dictionary_shelf = Home::MakeReaderDictionaryShelf();
    home->SetDictionaries(dictionary_shelf.get());
    // Every console's game scripts, their names and box art: a page of the settings too.
    script_shelf = Home::MakeReaderScriptShelf();
    script_shelf->scripts_changed = [this] { FindGames(); };
    script_shelf->dictionaries_changed = [this] {
        if (dictionary_shelf) {
            dictionary_shelf->Refresh();
        }
    };
    home->SetScripts(script_shelf.get());
    SetUpSaves();
    // Settings › Cores: cores installed, updated, rolled back and removed (core_shelf.h).
    {
        Home::CoreShelfHooks hooks;
        hooks.loaded = [this](const QString& id) { return CoreLoaded(id); };
        hooks.cores_changed = [this] { CoresChanged(); };
        hooks.restart = [this] { RestartProgram(); };
        core_shelf = Home::MakeCoreShelf(ProgramFolder(), QCoreApplication::applicationDirPath(), std::move(hooks));
        home->SetCores(core_shelf.get());
    }
    ReaderUi::DictionaryPages() = [this] {
        ShowSettingsPages();
        home->ShowDictionaries();
    };
    ReaderUi::BacklogPage() = [this] { OpenBacklogOverlay(); };
    ReaderUi::BacklogAtLine() = [this](const QString& game, qint64 line) { OpenBacklogAt(game, line); };
#ifndef READER_NO_EXPLAIN
    ReaderUi::ExplainPage() = [this] {
        if (const auto current_line = ReaderUi::ReaderSession::Instance().Current()) {
            OpenExplainOverlay(*current_line);
        }
    };
#endif
    // L2 was the pointer's by default, and the Reader settings window wrote that default down
    // on saving, so a stored L2 says nothing of a choice. Once, it goes back to the games.
    if (QSettings program; !program.contains(QStringLiteral("pointer_button_left_to_games"))) {
        program.setValue(QStringLiteral("pointer_button_left_to_games"), true);
        if (ReaderUi::ReaderSession::Instance().Settings().CursorButton() == 104) {
            ReaderUi::SetPointerButton(-1);
        }
    }
    // One-time migration: turn off the CRT filter across reader.ini and all saved settings layers
    // while keeping the remaining CRT parameters intact. Re-enabling CRT afterwards is preserved.
    if (QSettings program; !program.contains(QStringLiteral("crt_switched_off_once"))) {
        int changed = 0;
        bool play_changed = false;
        auto& reader = ReaderUi::ReaderSession::Instance().Settings();
        const QString own = reader.FileValue(CrtLayers::ReaderKey).toString();
        if (const QString off = CrtLayers::Off(own); off != own) {
            reader.SetFileValue(CrtLayers::ReaderKey, off);
            reader.Sync();
            ++changed;
        }
        for (const auto& [console, game] : play_settings.LayersWith(CrtLayers::OldKey)) {
            const QString kept = play_settings.Raw(CrtLayers::OldKey, console, game);
            if (const QString off = CrtLayers::Off(kept); off != kept) {
                play_settings.Set(CrtLayers::OldKey, off, console, game);
                play_changed = true;
                ++changed;
            }
        }
        if (play_changed) {
            play_settings.Save();
        }
        program.setValue(QStringLiteral("crt_switched_off_once"), true);
        qInfo("CRT picture switched off once: %d kept settings changed", changed);
    }
    // One-time migration: the settings from before there were kinds of screen become the nearest
    // of today's, beside the old ones, which an earlier version still reads.
    if (QSettings program; !program.contains(QStringLiteral("crt_screens_carried_over"))) {
        auto& reader = ReaderUi::ReaderSession::Instance().Settings();
        const int carried = CrtLayers::CarryOver(play_settings, reader.FileValue(CrtLayers::ReaderKey).toString());
        if (carried == 0 || play_settings.Save()) {
            program.setValue(QStringLiteral("crt_screens_carried_over"), true);
        }
        ReaderCrtPage::Load(reader);
        qInfo("CRT filter: %d kept settings carried over", carried);
    }
    // Looks of the popup that the app no longer has become the closest of today's, in the program's
    // layers and in reader.ini. At every start: an older version may have written one since.
    {
        auto& reader = ReaderUi::ReaderSession::Instance().Settings();
        int moved = PopupStyle::CarryOver(play_settings);
        if (moved > 0) {
            play_settings.Save();
        }
        for (const QString& key : {ReaderApp::ReaderSettings::KeyPopupTheme, ReaderApp::ReaderSettings::KeyStatsStyle}) {
            const QString kept = reader.FileValue(key).toString();
            if (const QString now = ReaderApp::ReaderSettings::CurrentPopupTheme(kept); now != kept) {
                reader.SetFileValue(key, now);
                reader.Sync();
                ++moved;
            }
        }
        if (moved > 0) {
            qInfo("popup: %d kept looks moved to today's", moved);
        }
    }
    // One-time migration: tidy reading time for older sessions recorded before automatic cleanup
    // on game exit (ReaderDatabase::TidyReadingTime; repeated or undone from Statistics ›
    // Recalculate reading time).
    if (QSettings program; !program.contains(QStringLiteral("reading_time_tidied"))) {
        program.setValue(QStringLiteral("reading_time_tidied"), true);
        ReaderUi::ReaderSession::Instance().TidyReadingTime([this](const ReaderApp::TidyReport& report) {
            qInfo("reading time tidied once: %s", qPrintable(TidyReportText(report)));
            StatsChanged();
        });
    }
    anki_box = new Home::AnkiBox(home);
    anki_box->sound = [this](int which) { home->PlayPageSound(which); };
    anki_box->scenes_on = [this](const QString& console) { return play_settings.Value(Home::AnkiSettings()[2], console).value == QStringLiteral("1"); };
    anki_box->set_scenes_on = [this](const QString& console, bool on) {
        play_settings.Set(Home::AnkiSettings()[2].key, on ? QString() : QStringLiteral("0"), console); // on is the default
        play_settings.Save();
    };
    anki_box->closed = [this](bool) {
        home->AnkiClosed();
        if (std::exchange(anki_from_menu, false)) {
            // Opened by the Game menu's Anki row: back to the game, where the menu opens again.
            home->LeavePagesForGame();
        }
    };
    SetUpCrt();
    SetUpPopupEditor();
    connect(pages, &QStackedWidget::currentChanged, this, [this] {
        if (!quitting && pages->currentWidget() != home) {
            CloseLibraryBacklog(); // it would take the game's keys unseen
        }
    });
    home->open_backlog = [this](const QString& game, const QString& search) { OpenLibraryBacklog(game, search); };
    home->over_key = [this](int key) {
#ifndef READER_NO_EXPLAIN
        if (explain_overlay != nullptr && explain_overlay->parentWidget() == home && explain_overlay->Key(key)) {
            return true;
        }
#endif
        if (LibraryBacklog() && backlog_overlay->Key(key)) {
            return true;
        }
        return (crt_page && crt_page->IsOpen() && crt_page->Key(key)) || (popup_editor && popup_editor->IsOpen() && popup_editor->Key(key)) ||
               (anki_box && anki_box->Key(key));
    };
    home->over_open = [this] {
        return LibraryBacklog() || (anki_box && anki_box->isVisible()) || (crt_page && crt_page->IsOpen()) || (popup_editor && popup_editor->IsOpen());
    };
    using SessionSave = Home::HomeWindow::SessionSave;
    home->session_audio = [this](const QString& id) {
        return id.isEmpty() || ended.id != id || ended.session.kept.voices.isEmpty() ? SessionSave::None
               : ended.voices_saved                                                  ? SessionSave::Saved
                                                                                     : SessionSave::Unsaved;
    };
    home->save_session_audio = [this] { SaveOrOpenSessionVoices(); };
    home->session_log = [this](const QString& id) {
        return id.isEmpty() || ended.id != id ? SessionSave::None : ended.log_saved ? SessionSave::Saved : SessionSave::Unsaved;
    };
    home->save_session_log = [this] { SaveSessionLog(); };
    home->jiten_status = [this](qint64 deck, const QString& title) { AskJitenStatus(deck, title); };
    home->page_dressed = [this](const Home::DictionaryPanel::Style& style) {
        if (anki_box) {
            anki_box->SetStyle(style);
        }
        if (crt_page) {
            crt_page->SetStyle(style);
        }
        if (popup_editor) {
            popup_editor->SetStyle(style);
        }
    };
    home->script_more = [this](const QString& word, const QString& rest) {
        // For page scripts: anki-open, anki-click X Y (the box's own measures),
        // anki-set WHAT VALUE (a value as if typed: url, key, tags, deck, model, field:NAME).
        if (crt_page && word == QStringLiteral("crt-open")) {
            OpenCrtPage();
            return true;
        }
        if (crt_page && word == QStringLiteral("crt-click")) {
            const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (parts.size() >= 2) {
                crt_page->ClickAt(QPointF(parts[0].toDouble(), parts[1].toDouble())); // the window's units, 1280 by 720
            }
            return true;
        }
        // popup-open, popup-click X Y, popup-point X Y (the pointer, for a word of the picture) and
        // popup-say (what the page shows, to the log).
        if (popup_editor && word == QStringLiteral("popup-open")) {
            OpenPopupEditor();
            return true;
        }
        if (popup_editor && (word == QStringLiteral("popup-click") || word == QStringLiteral("popup-point"))) {
            const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (parts.size() >= 2) {
                const QPointF place(parts[0].toDouble(), parts[1].toDouble());
                word == QStringLiteral("popup-click") ? popup_editor->ClickAt(place) : popup_editor->PointAt(place);
            }
            return true;
        }
        // popup-pad MASK: buttons held in the editor's try-out as well as the controller's own.
        if (popup_editor && word == QStringLiteral("popup-pad")) {
            popup_pad_script = rest.toUInt();
            return true;
        }
        if (popup_editor && word == QStringLiteral("popup-say")) {
            qInfo("popup editor: %s", qPrintable(popup_editor->Said()));
            return true;
        }
        if (!anki_box || !word.startsWith(QStringLiteral("anki-"))) {
            return false;
        }
        if (word == QStringLiteral("anki-open")) {
            anki_box->Open();
        } else if (word == QStringLiteral("anki-click")) {
            const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (parts.size() >= 2) {
                anki_box->ClickAt(QPointF(parts[0].toDouble(), parts[1].toDouble()));
            }
        } else if (word == QStringLiteral("anki-set")) {
            const qsizetype space = rest.indexOf(QLatin1Char(' '));
            anki_box->Set(space < 0 ? rest : rest.left(space), space < 0 ? QString() : rest.mid(space + 1));
        } else {
            return false;
        }
        return true;
    };
    home->SetSettingStep([this](const QString& row, int step) {
        using Settings = ReaderApp::ReaderSettings;
        auto& session = ReaderUi::ReaderSession::Instance();
        Settings& settings = session.Settings();
        // The reader's own rows (reader_rows.h), then the few that are something else.
        if (ReaderRows::IsNumber(row) && step == 0) {
            return; // typed on a card (SetSettingNumber)
        }
        if (row == QStringLiteral("Popup theme")) {
            const PopupStyle::Layer layer = PopupPageLayer();
            const PopupStyle::Choices styles = PopupStyle::ChoicesOn(play_settings, popup_folder, layer);
            const int count = static_cast<int>(styles.all.size());
            PopupStyle::Choose(play_settings, styles.all[((styles.now + (step == 0 ? 1 : step)) % count + count) % count], layer);
            play_settings.Save();
            popup_preview_trying.reset();
            ApplyPlaySettings(playing_id);
            ShowPopupPreviewSoon();
            return;
        }
        if (row == QStringLiteral("How solid")) {
            SetPopupOpacity(static_cast<int>(Home::Stepped(PopupOpacity(), step, OpacityStep, OpacityLeast, 100)));
            return;
        }
        if (row == QStringLiteral("Corner radius")) {
            // A few fixed steps, the popup's own among them.
            const PopupStyle::Layer layer = PopupPageLayer();
            const int count = static_cast<int>(CornerSteps.size());
            const int now = CornerIndex(PopupStyle::Resolved(play_settings, QStringLiteral("popup.radius"), layer));
            play_settings.Set(QStringLiteral("popup.radius"), CornerSteps[((now + (step == 0 ? 1 : step)) % count + count) % count], layer.console, layer.game);
            play_settings.Save();
            ApplyPlaySettings(playing_id);
            ShowPopupPreview();
            return;
        }
        if (row == QStringLiteral("Jiten API key")) {
            Home::AskCard::Question ask;
            ask.title = QStringLiteral("Jiten API key");
            ask.field = Home::AskCard::Field::Password;
            ask.hint = QStringLiteral("Create one on jiten.moe in Settings › Advanced");
            ask.accept = QStringLiteral("Save");
            Home::AskCard::Open(home, ask, [this](const QString& typed) {
                if (!Home::JitenList::SetKey(typed)) {
                    home->Say(QStringLiteral("That isn't a valid Jiten API key. Keys start with ak_"));
                    return;
                }
                home->SettingsChanged();
                home->Refresh();
            });
            return;
        }
        if (row == QStringLiteral("Send characters read to Jiten")) {
            Home::JitenList::SetSendsCharacters(!Home::JitenList::SendsCharacters());
            home->SettingsChanged();
            return;
        }
        if (row.contains(QStringLiteral("RetroAchievements"))) {
            const auto changed = [this] {
                home->SettingsChanged();
                home->Refresh();
            };
            const auto say = [this](const QString& text) { home->Say(text); };
            // A game that is open was started with the account from before.
            const auto stored = [this, changed, say] {
                changed();
                if (current != nullptr) {
                    say(QStringLiteral("This change takes effect the next time the game starts"));
                }
            };
            if (row.endsWith(QStringLiteral("username"))) {
                Home::SettingsCards::AskRetroUser(home, play_settings, stored);
            } else if (row.endsWith(QStringLiteral("token"))) {
                Home::SettingsCards::AskRetroToken(home, play_settings, stored);
            } else if (row.endsWith(QStringLiteral("hardcore mode"))) {
                Home::SettingsCards::SwitchRetroHardcore(play_settings);
                stored();
            } else if (row.startsWith(QStringLiteral("Sign in"))) {
                Home::SettingsCards::SignInRetro(home, play_settings, say, changed);
            } else if (row.startsWith(QStringLiteral("Sign out"))) {
                Home::SettingsCards::SignOutRetro(play_settings);
                changed();
                say(QStringLiteral("Signed out of RetroAchievements"));
            }
            return;
        }
        if (row == QStringLiteral("Audio sources")) {
            EditPopupText(QStringLiteral("popup.audio_sources"), row,
                          QStringLiteral("One source per line, tried in order"),
                          QStringLiteral("jpod, or an address with {term} and {reading}"));
            return;
        }
        if (row == QStringLiteral("Text replacements")) {
            EditPopupText(QStringLiteral("popup.replacements"), row,
                          QStringLiteral("One rule per line, applied before lookup"),
                          QStringLiteral("pattern => replacement"));
            return;
        }
        for (const PlaySetting& ps : PopupStyle::Settings(popup_folder)) {
            if (ps.label == row && ps.key != QStringLiteral("popup.theme") && ps.key != QStringLiteral("popup.design")) {
                const PopupStyle::Layer layer = PopupPageLayer();
                const QString cur = play_settings.Value(ps, layer.console, layer.game).value;
                if (ps.kind == PlaySetting::Switch) {
                    play_settings.Set(ps.key, cur == QStringLiteral("1") ? QStringLiteral("0") : QStringLiteral("1"), layer.console, layer.game);
                } else if (ps.kind == PlaySetting::Choice && !ps.choices.isEmpty()) {
                    const int now = std::max<int>(0, static_cast<int>(ps.choices.indexOf(cur)));
                    const int delta = step == 0 ? 1 : step;
                    const int count = static_cast<int>(ps.choices.size());
                    play_settings.Set(ps.key, ps.choices[((now + delta) % count + count) % count], layer.console, layer.game);
                } else if (ps.kind == PlaySetting::Number && step != 0) {
                    play_settings.Set(ps.key, ps.Moved(cur, step), layer.console, layer.game);
                }
                play_settings.Save();
                ApplyPlaySettings(playing_id);
                ShowPopupPreview();
                return;
            }
        }
        if (ReaderRows::Step(settings, row, step == 0 ? 1 : step)) {
            session.OnSettingsChanged();
            return;
        }
        if (row == QStringLiteral("Explain with")) {
            const QStringList models = ExplainModels();
            const int now = std::max<int>(0, models.indexOf(settings.ExplainModel()));
            settings.SetValue(Settings::KeyExplainModel, models[(now + step + models.size()) % models.size()]);
            settings.Sync();
        } else if (row == QStringLiteral("Customise the popup")) {
            OpenPopupEditor();
        } else if (row == QStringLiteral("Import style")) {
            ImportPopupStyle();
        } else if (row == QStringLiteral("Export style")) {
            ExportPopupStyle();
        } else if (row == QStringLiteral("Offline word audio")) {
            ChooseLocalAudio();
        } else if (row == QStringLiteral("Map the controller")) {
            OpenControllerMap();
        } else if (row == QStringLiteral("Controller layout")) {
            // The letters on the controller in use, changed by hand (its setup's answer).
            if (const auto pad = InHand()) {
                const int now = StoredLayout(pad->key) >= 0 ? StoredLayout(pad->key) : pad->reported;
                static constexpr int order[] = {Home::PadNames::Xbox, Home::PadNames::Nintendo, Home::PadNames::PlayStation};
                const int at = static_cast<int>(std::find(std::begin(order), std::end(order), now) - std::begin(order));
                SetStoredLayout(pad->key, order[((at + step) % 3 + 3) % 3]);
            }
        } else if (row == QStringLiteral("Set up this controller again")) {
            if (const auto pad = InHand()) {
                SetStoredLayout(pad->key, -1);
                pad_setup_skipped.remove(pad->key);
                OpenPadSetup(pad->key, pad->name, pad->reported);
            } else {
                home->Say(QStringLiteral("No controller found. Connect one and press a button on it."));
            }
        } else if (row == QStringLiteral("CRT picture")) {
            OpenCrtPage();
        } else if (row == QStringLiteral("Tidy reading time")) {
            Home::SettingsCards::AskTidyReading(home, [this](const QString& text) { home->Say(text); }, [this] {
                home->SettingsChanged();
                StatsChanged();
            });
        } else if (row == QStringLiteral("Statistics management")) {
            home->OpenHistoryPage();
        } else if (row == QStringLiteral("Restore deleted statistics")) {
            home->RestoreDeletedReading();
        } else if (row == QStringLiteral("Often looked up")) {
            if (often_words == nullptr) {
                often_words = new Home::OftenWords(home);
            }
            often_words->Open();
        } else if (row == QStringLiteral("Anki")) {
            // The setup drawn as the pages are (anki_box.h); the stock window only while the
            // pages have no look yet.
            if (!anki_box || !anki_box->Open()) {
                ReaderUi::RunAnkiSetupDialog(this);
            }
#ifndef HOME_PUBLIC
        } else if (row == QStringLiteral("Update")) {
            // Enter looks; with a build offered, Enter takes it.
            if (!update_offer.IsNone()) {
                home->Say(QStringLiteral("Downloading update…"));
                Home::Updater::Take(this, update_offer, [this](const QString& error) {
                    if (error.isEmpty()) {
                        update_offer = {};
                        update_said = QStringLiteral("RESTART TO UPDATE");
                        home->Say(QStringLiteral("Update installed. Restart Furoshiki to finish"));
                    } else {
                        home->Say(QStringLiteral("Update failed: %1").arg(error));
                    }
                    home->Refresh();
                });
            } else {
                CheckUpdate(true);
            }
#else
        } else if (row == QStringLiteral("Update")) {
            // Enter looks; with a release found, Enter opens its page.
            if (const Home::ReleaseNotice::Release newer = Home::ReleaseNotice::Newer(); newer.IsNone()) {
                CheckUpdate(true);
            } else if (!QDesktopServices::openUrl(QUrl(newer.page))) {
                home->Say(QStringLiteral("Couldn't open %1").arg(newer.page));
            }
#endif
        } else if (row == QStringLiteral("Home server's services")) {
            AskHomeServer(true);
        } else if (row == QStringLiteral("Export statistics")) {
            home->Choose(QStringLiteral("Export statistics"), {QStringLiteral("Sessions as CSV"), QStringLiteral("Days and sessions as JSON")},
                         [this](int index) { ExportStatistics(index == 0); });
        } else if (row == QStringLiteral("Export settings")) {
            QSettings program;
            const QJsonObject file = Home::SettingsFile::Read(Home::SettingsFile::PlacesOf(program), Home::LogReport::KeptSecrets());
            SayExported(SaveToDownloads(QStringLiteral("furoshiki-settings.json"), Home::SettingsFile::Text(file)));
        } else if (row == QStringLiteral("Import settings")) {
            ImportSettings();
        } else if (row == QStringLiteral("Statistics folder")) {
            // A folder kept in sync between devices (Syncthing, a network share): each device
            // writes its own reading there and adds up everyone's.
            const QString chosen = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose a folder to share statistics through"),
                                                                     Home::SharedStats::Folder());
            if (!chosen.isEmpty()) {
                Home::SharedStats::SetFolder(chosen);
                // The folder's goals win; this device's go there only when it has none.
                if (!Home::SharedStats::TakeGoalsOnChoosing(chosen)) {
                    home->ShareGoals();
                }
                home->Refresh();
            }
        } else if (row == QStringLiteral("Study tracker")) {
            Home::AskCard::Question ask;
            ask.title = QStringLiteral("Study tracker address");
            ask.field = Home::AskCard::Field::Line;
            ask.text = home->TrackerUrl();
            ask.placeholder = QStringLiteral("http://host:8788");
            Home::AskCard::Open(home, ask, [this](const QString& typed) {
                home->SetTrackerUrl(typed.trimmed());
                home->Refresh();
            });
        }
    });
    // What each of these rows is: asked for at every drawing, so each is worked out once.
    home->SetSettingKind([this, known = QHash<QString, HomeWindow::Sign>()](const QString& row) mutable {
        using Sign = HomeWindow::Sign;
        if (row == QStringLiteral("Controller layout")) {
            return ActivePad() != nullptr && !steam_last ? Sign::List : Sign::None;
        }
        if (const auto at = known.constFind(row); at != known.cend()) {
            return *at;
        }
        static const QHash<QString, Sign> own{{QStringLiteral("Popup theme"), Sign::List},
                                              {QStringLiteral("Corner radius"), Sign::List},
                                              {QStringLiteral("Explain with"), Sign::List},
                                              {QStringLiteral("How solid"), Sign::Number},
                                              {QStringLiteral("Study tracker"), Sign::Typed},
                                              {QStringLiteral("Jiten API key"), Sign::Typed},
                                              {QStringLiteral("Send characters read to Jiten"), Sign::Switch},
                                              {QStringLiteral("RetroAchievements username"), Sign::Typed},
                                              {QStringLiteral("RetroAchievements token"), Sign::Typed},
                                              {QStringLiteral("RetroAchievements hardcore mode"), Sign::Switch}};
        Sign sign = own.value(row, Sign::Opens);
        if (!own.contains(row)) {
            const ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
            int now = 0;
            if (ReaderRows::IsNumber(row)) {
                sign = Sign::Number;
            } else if (!ReaderRows::Choices(settings, row, &now).isEmpty()) {
                sign = Sign::List;
            } else if (!ReaderRows::Value(settings, row).isEmpty()) {
                sign = Sign::Switch;
            } else {
                for (const PlaySetting& setting : PopupStyle::Settings(popup_folder)) {
                    sign = setting.label == row ? HomeWindow::SignOf(setting) : sign;
                }
            }
        }
        known.insert(row, sign);
        return sign;
    });
    home->SetSettingNumber(
        [this](const QString& row) -> std::optional<HomeWindow::NumberRow> {
            if (row == QStringLiteral("How solid")) {
                return HomeWindow::NumberRow{PopupOpacity(), OpacityLeast, 100, OpacityStep, 0, QStringLiteral(" per cent")};
            }
            if (const auto range = ReaderRows::RangeOf(ReaderUi::ReaderSession::Instance().Settings(), row)) {
                return HomeWindow::NumberRow{range->now, range->low, range->high, range->step, 0, range->more};
            }
            if (row == QStringLiteral("Maximum width") || row.startsWith(QStringLiteral("Meanings before"))) {
                for (const PlaySetting& setting : PopupStyle::Settings(popup_folder)) {
                    if (setting.label == row && setting.kind == PlaySetting::Number) {
                        const PopupStyle::Layer layer = PopupPageLayer();
                        const bool width = row == QStringLiteral("Maximum width");
                        return HomeWindow::NumberRow{static_cast<int>(std::lround(play_settings.Value(setting, layer.console, layer.game).value.toDouble())),
                                                     static_cast<int>(setting.low), static_cast<int>(setting.high), static_cast<int>(setting.step),
                                                     static_cast<int>(setting.least),
                                                     width ? QStringLiteral(" pixels, 0 for automatic") : QString()};
                    }
                }
            }
            return std::nullopt;
        },
        [this](const QString& row, int value) {
            if (row == QStringLiteral("How solid")) {
                SetPopupOpacity(value);
                return;
            }
            auto& session = ReaderUi::ReaderSession::Instance();
            if (ReaderRows::SetNumber(session.Settings(), row, value)) {
                session.Settings().Sync();
                session.OnSettingsChanged();
                return;
            }
            for (const PlaySetting& setting : PopupStyle::Settings(popup_folder)) {
                if (setting.label == row && setting.kind == PlaySetting::Number) {
                    const PopupStyle::Layer layer = PopupPageLayer();
                    play_settings.Set(setting.key, QString::number(setting.Nearest(value)), layer.console, layer.game);
                    play_settings.Save();
                    ApplyPlaySettings(playing_id);
                    ShowPopupPreview();
                }
            }
        });
    // What each choice looks like in its picker: the backlog's font on a line, the mark's style
    // and colour on a word.
    home->SetSettingSample([](const QString& row) -> Home::ChoicePicker::Sample {
        const QStringList values = ReaderRows::Values(row);
        Home::ChoicePicker::Sample sample;
        if (values.isEmpty()) {
            return sample;
        }
        static const QString line = QStringLiteral("今日もいい天気だな");
        constexpr int word_at = 5, word_length = 2; // 天気
        if (row == QStringLiteral("Backlog font")) {
            sample.width = 190;
            sample.paint = [values](QPainter& p, const QRectF& area, int index, const Home::ChoicePicker::Colours& c) {
                p.setFont(Home::BacklogFont(values[index], static_cast<int>(std::lround(area.height() * 0.6))));
                p.setPen(c.txt);
                p.drawText(area, Qt::AlignRight | Qt::AlignVCenter, line);
            };
        } else if (row == QStringLiteral("Mark the word looked up") || row == QStringLiteral("Mark colour")) {
            const bool styles = row == QStringLiteral("Mark the word looked up");
            sample.width = 190;
            sample.paint = [values, styles](QPainter& p, const QRectF& area, int index, const Home::ChoicePicker::Colours& c) {
                const auto& settings = ReaderUi::ReaderSession::Instance().Settings();
                QString style = styles ? values[index] : settings.WordMark();
                if (!styles && style == ReaderUi::WordMark::None) {
                    style = ReaderUi::WordMark::Highlight; // a colour is seen on a mark of some kind
                }
                const QColor colour = ReaderUi::WordMark::ColourOf(styles ? settings.WordMarkColour() : values[index], c.accent);
                const QFont font = Home::BacklogFont(settings.BacklogFont(), static_cast<int>(std::lround(area.height() * 0.6)));
                const QFontMetricsF metrics(font);
                const double width = metrics.horizontalAdvance(line);
                const double left = area.right() - width;
                const double baseline = area.center().y() + (metrics.ascent() - metrics.descent()) / 2;
                const double x1 = left + metrics.horizontalAdvance(line.left(word_at));
                const double x2 = left + metrics.horizontalAdvance(line.left(word_at + word_length));
                const QRectF word(x1, baseline - metrics.ascent(), x2 - x1, metrics.ascent() + metrics.descent());
                ReaderUi::WordMark::Draw(p, {word}, style, colour, false);
                p.setFont(font);
                p.setPen(c.txt);
                p.drawText(QPointF(left, baseline), line);
            };
        } else if (row == QStringLiteral("Session line's look")) {
            sample.width = 190;
            sample.paint = [values](QPainter& p, const QRectF& area, int index, const Home::ChoicePicker::Colours&) {
                ReaderUi::ReaderOverlay::PaintSessionSample(p, ReaderUi::ReaderController::PopupLook(values[index]), area);
            };
        }
        return sample;
    });
    home->SetSettingChoices([this](const QString& row) -> std::pair<QStringList, int> {
        const ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
        if (row == QStringLiteral("Popup theme")) {
            const PopupStyle::Choices styles = PopupStyle::ChoicesOn(play_settings, popup_folder, PopupPageLayer());
            QStringList said;
            for (const PopupStyle::Choice& choice : styles.all) {
                said.append(choice.name);
            }
            return {said, styles.now};
        }
        if (row == QStringLiteral("Corner radius")) {
            return {CornerSaid, CornerIndex(PopupStyle::Resolved(play_settings, QStringLiteral("popup.radius"), PopupPageLayer()))};
        }
        for (const PlaySetting& ps : PopupStyle::Settings(popup_folder)) {
            if (ps.label == row && ps.kind == PlaySetting::Choice && !ps.choices.isEmpty()) {
                QStringList said;
                for (const QString& c : ps.choices) {
                    said.append(ps.Said(c));
                }
                const PopupStyle::Layer layer = PopupPageLayer();
                const QString cur = play_settings.Value(ps, layer.console, layer.game).value;
                return {said, std::max<int>(0, static_cast<int>(ps.choices.indexOf(cur)))};
            }
        }
        if (row == QStringLiteral("Controller layout")) {
            const auto pad = InHand();
            if (!pad) {
                return {};
            }
            const int now = StoredLayout(pad->key) >= 0 ? StoredLayout(pad->key) : pad->reported;
            return {{QStringLiteral("Xbox"), QStringLiteral("Nintendo"), QStringLiteral("PlayStation")},
                    now == Home::PadNames::Nintendo ? 1 : now == Home::PadNames::PlayStation ? 2 : 0};
        }
        if (row == QStringLiteral("Explain with")) {
            const QStringList models = ExplainModels();
            QStringList said;
            for (const QString& model : models) {
                // "claude-sonnet-5-5" as Sonnet 5.5
                QStringList words = model.mid(7).split(QLatin1Char('-'));
                QString first = words.isEmpty() ? model : words.takeFirst();
                if (!first.isEmpty()) {
                    first[0] = first[0].toUpper();
                }
                said.append(first + QLatin1Char(' ') + words.join(QLatin1Char('.')));
            }
            return {said, static_cast<int>(models.indexOf(settings.ExplainModel()))};
        }
        int now = -1;
        QStringList said = ReaderRows::Choices(settings, row, &now);
        return {said, now};
    });
    home->SetSettingReset(
        [this](const QString& row) {
            const PopupStyle::Layer layer = PopupPageLayer();
            if (const QString key = PopupPageKey(row); !key.isEmpty()) {
                return play_settings.IsSet(key, layer.console, layer.game);
            }
            const ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
            if (row == QStringLiteral("Statistics folder")) {
                return Home::SharedStats::Folder() != SharedFolder() + QStringLiteral("/stats");
            }
            if (row == QStringLiteral("Study tracker")) {
                return !home->TrackerUrl().isEmpty();
            }
            if (row == QStringLiteral("Offline word audio")) {
                return !settings.WordAudioLocal().isEmpty();
            }
            if (row == QStringLiteral("Explain with")) {
                return settings.Has(ReaderApp::ReaderSettings::KeyExplainModel);
            }
            return ReaderRows::IsSet(settings, row);
        },
        [this](const QString& row) {
            if (const QString key = PopupPageKey(row); !key.isEmpty()) {
                const PopupStyle::Layer layer = PopupPageLayer();
                play_settings.Clear(key, layer.console, layer.game);
                if (key == QStringLiteral("popup.theme")) {
                    play_settings.Clear(QStringLiteral("popup.design"), layer.console, layer.game);
                    popup_preview_trying.reset();
                }
                play_settings.Save();
                ApplyPlaySettings(playing_id);
                ShowPopupPreview();
                return;
            }
            auto& session = ReaderUi::ReaderSession::Instance();
            if (row == QStringLiteral("Statistics folder")) {
                Home::SharedStats::SetFolder({});
                home->ShareGoals();
                home->Refresh();
            } else if (row == QStringLiteral("Study tracker")) {
                home->SetTrackerUrl({});
            } else if (row == QStringLiteral("Offline word audio") || row == QStringLiteral("Explain with")) {
                session.Settings().Remove(row == QStringLiteral("Explain with") ? ReaderApp::ReaderSettings::KeyExplainModel
                                                                                : ReaderApp::ReaderSettings::KeyWordAudioLocal);
                session.Settings().Sync();
                session.OnSettingsChanged();
            } else if (ReaderRows::Reset(session.Settings(), row)) {
                session.OnSettingsChanged();
            }
        });
    // The shelf's stage and Log show what the reader kept of a title on this device.
    home->SetTitleReading([](const QString& game) {
        HomeWindow::TitleReading reading;
        ReaderApp::ReaderDatabase& database = ReaderUi::ReaderSession::Instance().Database();
        for (const ReaderApp::BacklogEntry& entry : database.RecentLines(game, 200)) {
            reading.lines.prepend({entry.line.speaker, entry.line.text, entry.line.timestamp, entry.counted});
        }
        reading.line_count = database.LineCount(game);
        for (const auto& day : database.DailyHistory(game, 30)) {
            reading.days.append({day.first, day.second.characters});
        }
        return reading;
    });
    home->SetRowIdle([this](const QString& row) -> QString {
        const ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
        const auto is = [&row](std::initializer_list<const char*> names) {
            return std::any_of(names.begin(), names.end(), [&row](const char* name) { return row == QLatin1String(name); });
        };
        if (row == QStringLiteral("Height, at most") && settings.PopupFitEntry()) {
            return QStringLiteral("Fit height to entry");
        }
        if (row == QStringLiteral("Send characters read to Jiten") && !Home::JitenList::HasKey()) {
            return QStringLiteral("Jiten API key");
        }
        // The pointer's rows wait for its button (Button mapping, Pointer).
        if (is({"Pointer button: press once", "Pointer speed"}) && settings.CursorButton() < 0) {
            return QStringLiteral("Map the controller");
        }
        if (row == QStringLiteral("Mark colour") && settings.WordMark() == ReaderUi::WordMark::None) {
            return QStringLiteral("Mark the word looked up");
        }
        if (row == QStringLiteral("Pointer hover delay") && settings.HoverLookup() == QStringLiteral("off")) {
            return QStringLiteral("Look up by pointing");
        }
        if (is({"Cut the clip to the voice", "Session audio", "Clip, at most", "Start the clip earlier by"}) && !settings.CaptureAudio()) {
            return QStringLiteral("Keep the game's audio");
        }
        if (is({"Session line's look", "Reading stats period", "Show daily goal", "Reading stats size"}) && !settings.SessionHud()) {
            return QStringLiteral("Session line over the game");
        }
#ifndef READER_NO_TEXT_SERVER
        if (is({"Text server's port", "Other devices may connect", "Text server's format", "Speaker's name before the line"}) && !settings.TextHookEnabled()) {
            return QStringLiteral("Text server");
        }
#endif
        if (is({"Offline word audio", "Audio sources"})) {
            const PopupStyle::Layer layer = PopupPageLayer();
            if (PopupStyle::Resolved(play_settings, QStringLiteral("popup.audio"), layer) == QStringLiteral("off")) {
                return QStringLiteral("Word audio");
            }
        }
        if (row == QStringLiteral("Sign in to RetroAchievements") && Home::SettingsCards::RetroSignedIn(play_settings)) {
            return QStringLiteral("Sign out of RetroAchievements");
        }
        if (row == QStringLiteral("Sign out of RetroAchievements") && !Home::SettingsCards::RetroSignedIn(play_settings)) {
            return QStringLiteral("Sign in to RetroAchievements");
        }
        return {};
    });
    home->SetSettingValue([this](const QString& row) -> QString {
        if (row == QStringLiteral("CRT picture")) {
            QStringList keys;
            for (const PlayConsole& console : std::as_const(consoles)) {
                keys.append(console.key);
            }
            return CrtLayers::Summary(play_settings, keys);
        }
        if (row == QStringLiteral("Lookup mode")) {
            // The Keys page's row: what Settings, Controls has for it, in the controller's words.
            const QStringList caps = ReadStartCaps(pad_names);
            QString said = caps.isEmpty() ? QStringLiteral("Always during dialogue") : QStringLiteral("Controller: ") + caps.join(QStringLiteral(" + "));
            // A combo from the controller map, for all consoles, beside it.
            for (const Home::ControllerMap::Action& one : Home::ControllerMap::Load().actions) {
                if (one.id == QStringLiteral("furoshiki_read")) {
                    if (const QString combo = Home::ControllerMap::ComboOf(ControllerStore(), one, {}); !combo.isEmpty()) {
                        QStringList parts;
                        for (const QString& part : combo.split(QLatin1Char('+'))) {
                            const QString own = Home::PadNames::Label(pad_names, part);
                            parts.append(own.isEmpty() ? Home::ControllerMap::NameOf(Home::ControllerMap::PadOf({}), part) : own);
                        }
                        said += QStringLiteral(" · ") + parts.join(QStringLiteral(" + "));
                    }
                }
            }
            return said;
        }
        if (row == QStringLiteral("Controller layout")) {
            const auto pad = InHand();
            if (!pad) {
                return QStringLiteral("NO CONTROLLER");
            }
            const int now = StoredLayout(pad->key) >= 0 ? StoredLayout(pad->key) : pad->reported;
            return now == Home::PadNames::Nintendo ? QStringLiteral("NINTENDO") : now == Home::PadNames::PlayStation ? QStringLiteral("PLAYSTATION") : QStringLiteral("XBOX");
        }
        if (row == QStringLiteral("Guide's next step over the game")) {
            return QStringLiteral("Ctrl+Shift+G · ") + pad_names.select + QLatin1Char('+') + pad_names.l1;
        }
        if (row == QStringLiteral("Tick the guide's step shown")) {
            return QStringLiteral("Ctrl+Shift+N · ") + pad_names.select + QLatin1Char('+') + pad_names.r1;
        }
        if (row == QStringLiteral("Jiten API key")) {
            return Home::JitenList::HasKey() ? QStringLiteral("SET") : QStringLiteral("NOT SET");
        }
        if (row == QStringLiteral("Send characters read to Jiten")) {
            return Home::JitenList::SendsCharacters() ? QStringLiteral("ON") : QStringLiteral("OFF");
        }
        if (row == QStringLiteral("RetroAchievements")) {
            const bool signed_in = Home::SettingsCards::RetroSignedIn(play_settings) || !qEnvironmentVariable("READER_RA_USER").isEmpty();
            return signed_in ? Home::SettingsCards::RetroUser(play_settings) : QStringLiteral("NOT SIGNED IN");
        }
        if (row == QStringLiteral("RetroAchievements username")) {
            const QString user = Home::SettingsCards::RetroUser(play_settings);
            return user.isEmpty() ? QStringLiteral("NOT SET") : user;
        }
        if (row == QStringLiteral("RetroAchievements token")) {
            return play_settings.Raw(QStringLiteral(READER_CORE_SETTING_ACHIEVEMENTS_TOKEN)).isEmpty() ? QStringLiteral("NOT SET") : QStringLiteral("SET");
        }
        if (row == QStringLiteral("RetroAchievements hardcore mode")) {
            return Home::SettingsCards::RetroHardcore(play_settings) ? QStringLiteral("ON") : QStringLiteral("OFF");
        }
        if (row == QStringLiteral("Dictionaries")) {
            // How many general dictionaries are installed (excluding per-game names dictionaries):
            // with none, no word can be looked up and first-run Setup still runs.
            try {
                const auto all = ReaderUi::ReaderSession::Instance().Dictionaries().Dictionaries();
                const qsizetype count = std::count_if(all.cbegin(), all.cend(),
                                                      [](const ReaderApp::DictionaryInfo& info) { return info.scope.isEmpty(); });
                return count == 0 ? QStringLiteral("NONE INSTALLED") : QStringLiteral("%1 INSTALLED").arg(count);
            } catch (const std::exception&) {
                return QString();
            }
        }
        const ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
        if (row == QStringLiteral("Offline word audio")) {
            return LocalAudioSaid(settings.WordAudioLocal());
        }
        if (const QString said = ReaderRows::Value(settings, row); !said.isEmpty()) {
            return said;
        }
        if (row == QStringLiteral("Popup theme")) {
            const PopupStyle::Choices styles = PopupStyle::ChoicesOn(play_settings, popup_folder, PopupPageLayer());
            return styles.all.value(styles.now).name.toUpper();
        }
        if (row == QStringLiteral("How solid")) {
            // What the popup is drawn with: unset is 80 % (PopupStyle::LookOf), not the first step.
            return QStringLiteral("%1%").arg(PopupOpacity());
        }
        if (row == QStringLiteral("Corner radius")) {
            return CornerSaid[CornerIndex(PopupStyle::Resolved(play_settings, QStringLiteral("popup.radius"), PopupPageLayer()))].toUpper();
        }
        for (const PlaySetting& ps : PopupStyle::Settings(popup_folder)) {
            if (ps.label == row && ps.key != QStringLiteral("popup.theme") && ps.key != QStringLiteral("popup.design")) {
                const PopupStyle::Layer layer = PopupPageLayer();
                const QString value = play_settings.Value(ps, layer.console, layer.game).value;
                if (ps.kind == PlaySetting::Text) {
                    const qsizetype lines = value.split(QLatin1Char('\n'), Qt::SkipEmptyParts).size();
                    return lines == 0 ? QStringLiteral("DEFAULT") : lines == 1 ? QStringLiteral("1 LINE") : QStringLiteral("%1 LINES").arg(lines);
                }
                return ps.Said(value).toUpper();
            }
        }
        if (row == QStringLiteral("Explain with")) {
            // "claude-sonnet-5-5" as SONNET 5.5
            QStringList words = settings.ExplainModel().mid(7).split(QLatin1Char('-'));
            const QString name = words.isEmpty() ? QString() : words.takeFirst();
            return (name + QLatin1Char(' ') + words.join(QLatin1Char('.'))).toUpper();
        }
        if (row == QStringLiteral("Update")) {
#ifdef HOME_PUBLIC
            if (const Home::ReleaseNotice::Release newer = Home::ReleaseNotice::Newer(); !newer.IsNone()) {
                return QStringLiteral("DOWNLOAD %1").arg(newer.version);
            }
#endif
            return update_said;
        }
        if (row == QStringLiteral("Home server's services")) {
            const QMap<QString, QString> known = Home::Services::All();
            return known.isEmpty() ? QStringLiteral("NONE") : QStringList(known.keys()).join(QStringLiteral(" · ")).toUpper();
        }
        if (row == QStringLiteral("Study tracker")) {
            return home->TrackerUrl().isEmpty() ? QStringLiteral("NOT SET") : home->TrackerUrl();
        }
        if (row == QStringLiteral("Statistics folder")) {
            const int others = home->SharedDevices();
            return QDir::toNativeSeparators(Home::SharedStats::Folder()) +
                   (others > 0 ? QStringLiteral(" · %1 OTHER DEVICE%2").arg(others).arg(others == 1 ? QString() : QStringLiteral("S")) : QString());
        }
        if (row == QStringLiteral("Anki")) {
            if (settings.AnkiTransport() != QStringLiteral("ankiconnect")) {
                return QStringLiteral("OFF");
            }
            // Cards that wait for an Anki that answers are said with the deck.
            const int waiting = ReaderUi::Miner::Waiting();
            const QString deck = settings.AnkiDeck().isEmpty() ? QStringLiteral("NOT SET") : settings.AnkiDeck();
            return waiting > 0 ? QStringLiteral("%1 · %2 WAITING").arg(deck).arg(waiting) : deck;
        }
        return {};
    });
#ifndef READER_NO_SAVE_SYNC
    home->SetSaveSync(
        [] { return SaveSyncEnabled() ? QStringLiteral("ON") : QStringLiteral("OFF"); },
        [this] { OpenSaveSync(); });
#endif
    home->SetConsoleSetup([this](const QString& key) { return SetupOf(key); },
                          [this](const QString& key) {
                              announce_console = key; // what was found there is said once it is known
                              FindGames();
                          });
    // Reading that was recorded but not yet in the consoles' files, which are written as a game
    // ends: a run that crashed or was ended leaves its last session so.
    QTimer::singleShot(1500, this, [this] {
        WriteLinesFile(true);
        WriteOwnStats();
    });
    // The feet of the pages show a controller's buttons while one is the input (as the popup marks
    // its own: LookupPopup::PadInUse, set in PollPads), and keys again once the keyboard or mouse is used.
    // The first steps, on a first start with nothing set up: once the window is up and the
    // library was read. Not in a test run, which asks for them itself.
    if (qEnvironmentVariableIsEmpty("READER_DESKTOP_CONTROL")) {
        QTimer::singleShot(900, this, [this] {
            if (current == nullptr && !home->WelcomeIfFirst()) {
                OfferCoreMigrationIfNeeded();
            }
        });
    }
    ReaderUi::LookupPopup::SetFeedback([this](const QString& kind) {
        // Play a confirmation tick when a card is created; keep entry navigation silent.
        if (kind == QStringLiteral("land")) {
            home->Tick(true);
        }
    });
    Home::ChoicePicker::PadButton() = [this](const QString& id) {
        return ReaderUi::LookupPopup::PadInUse() ? Home::PadNames::Label(pad_names, id) : QString();
    };
    Home::ChoicePicker::KeysUsed() = [] { ReaderUi::LookupPopup::SetPadInUse(false); };
    // Show controller button labels in menu footers instead of keyboard keys while a controller is active.
    Home::ChoicePicker::PadFoot() = [this] {
        if (!ReaderUi::LookupPopup::PadInUse()) {
            return QString();
        }
        return QStringLiteral("%1 SELECT · %2 BACK").arg(pad_names.south.toUpper(), pad_names.east.toUpper());
    };
    Home::SectionMenu::PadKeys() = [this](bool turns) {
        if (!turns || !ReaderUi::LookupPopup::PadInUse()) {
            return Home::ChoicePicker::PadFoot()();
        }
        return QStringLiteral("%1 SELECT · %2 %3 SECTION · %4 BACK")
            .arg(pad_names.south.toUpper(), pad_names.l1.toUpper(), pad_names.r1.toUpper(), pad_names.east.toUpper());
    };
    home->SetReadKeys([this] {
        // The key, then the controller's button that "Read text now" is on.
        QString said = QStringLiteral("Ctrl+Shift+R");
        for (const Home::ControllerMap::Action& one : Home::ControllerMap::Load().actions) {
            if (one.id != QStringLiteral("furoshiki_ocr_read")) {
                continue;
            }
            for (const Home::ControllerMap::Binding& binding : Home::ControllerMap::BindingsOf(ControllerStore(), one, {})) {
                QStringList parts;
                for (const QString& part : binding.input.split(QLatin1Char('+'))) {
                    const QString own = Home::PadNames::Label(pad_names, part);
                    parts.append(own.isEmpty() ? Home::ControllerMap::NameOf(Home::ControllerMap::PadOf({}), part) : own);
                }
                said += QStringLiteral(" · ") + parts.join(QStringLiteral(" + "));
            }
        }
        return said;
    });
    home->SetPadInput([this] { return ReaderUi::LookupPopup::PadInUse() ? pad_style : -1; },
                      [] { ReaderUi::LookupPopup::SetPadInUse(false); });
    // The titles read from lines, listed as a console's games are; the page's own commands for them.
    home->SetLinesChanged([this] { WriteLinesFile(); });
    home->SetReadingDeleted([this] {
        WriteLinesFile(true);
        StatsChanged();
    });
    ReaderUi::ReaderBridge::SetReading(ReadingMode());
    home->SetReadingChanged([this] {
        // The library as it is with reading or without it; a game stopped for the settings takes
        // or leaves its script at once.
        ReaderUi::ReaderBridge::SetReading(ReadingMode());
        if (current != nullptr && current->session && current->session->Running()) {
            ReaderUi::ReaderBridge::ReloadProfile();
        }
        StartCoreOcr();
        FindGames();
    });
    home->SetHookStop([this](const QString& process) {
        if (hook == nullptr || !hook->Running() || hook->Of().process.compare(process, Qt::CaseInsensitive) != 0) {
            return;
        }
        qInfo("hook: %s stopped, the wizard hooks it", qUtf8Printable(hook->Of().process));
        EndLines();
        // Not seen: once the wizard is closed its title is read again by itself (WatchHooks).
        hooks_seen.remove(process.toLower());
    });
    home->SetTitleRemoved([this](const QString& id) {
        if (pc_waiting == id) {
            pc_waiting.clear(); // a download it waited for no longer starts it
        }
        // Its program stays among those seen: another title of the same program is not opened by
        // itself in its place.
        if (ReadsTitle(id)) {
            qInfo("%s was removed from the library: no longer read", qUtf8Printable(id));
            EndLines();
        }
    });
    // A console's games that no script reads, for the wizard's way of reading one by hook.
    home->SetUnscriptedGames([this](const QString& key) {
        QList<HomeWindow::UnscriptedGame> games;
        for (const OwnGame& game : unscripted[key]) {
            games.append({game.id, game.title, game.path});
        }
        return games;
    });
    {
        auto* watch = new QTimer(this);
        watch->setInterval(3000);
        connect(watch, &QTimer::timeout, this, [this] { WatchHooks(); });
        watch->start();
    }
    home->SetScriptCommands([this](const QString& word, const QString& rest) {
        // locate FILE: chosen for the missing game that was asked about.
        if (word == QStringLiteral("locate")) {
            LocateAt(rest.trimmed());
            return true;
        }
        // pad-setup [NAME]: a controller's first-use setup, for pictures (nothing is kept);
        // pad-setup-press south: a button pressed in it, by place. controller-map: the map.
        if (word == QStringLiteral("pad-setup")) {
            // "pad-setup steam": the Steam Controller's, its answer kept as from the settings row.
            const QString name = rest.trimmed();
            const bool steam = name == QStringLiteral("steam");
            OpenPadSetup(steam ? SteamPadKey : QString(), steam ? QStringLiteral("Steam Controller") : name.isEmpty() ? QStringLiteral("8BitDo Pro 2") : name,
                         Home::PadNames::Xbox);
            return true;
        }
        if (word == QStringLiteral("pad-setup-press")) {
            if (pad_setup != nullptr) {
                static_cast<Home::PadSetup*>(pad_setup.data())->Pressed(rest.trimmed());
            }
            if (pad_setup != nullptr) {
                static_cast<Home::PadSetup*>(pad_setup.data())->Released(rest.trimmed());
            }
            return true;
        }
        // pad-setup-chord south select: two buttons held together in the setup, then let go.
        if (word == QStringLiteral("pad-setup-chord")) {
            const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            for (const QString& part : parts) {
                if (pad_setup != nullptr) {
                    static_cast<Home::PadSetup*>(pad_setup.data())->Pressed(part);
                }
            }
            for (const QString& part : parts) {
                if (pad_setup != nullptr) {
                    static_cast<Home::PadSetup*>(pad_setup.data())->Released(part);
                }
            }
            return true;
        }
        // back-hold N down|up: a back button of the Steam Controller (1 to 5), as it says it itself.
        if (word == QStringLiteral("back-hold")) {
            emit home->Steam().BackChanged(rest.section(QLatin1Char(' '), 0, 0).toInt(), rest.endsWith(QStringLiteral("down")));
            return true;
        }
        if (word == QStringLiteral("controller-map")) {
            OpenControllerMap(rest.trimmed() == QStringLiteral("shortcuts"));
            return true;
        }
        // controller-map-wheel X Y N: the wheel turned by N there (120 is one step up).
        if (word == QStringLiteral("controller-map-wheel")) {
            if (controller_screen) {
                const QStringList xyn = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                const QPointF at(xyn.value(0).toDouble(), xyn.value(1).toDouble());
                QWheelEvent turned(at, controller_screen->mapToGlobal(at), {}, QPoint(0, xyn.value(2).toInt()), Qt::NoButton, Qt::NoModifier,
                                   Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(controller_screen, &turned);
            }
            return true;
        }
        // controller-map-hover X Y, controller-map-click X Y: the pointer on the map's sheet.
        if (word == QStringLiteral("controller-map-hover") || word == QStringLiteral("controller-map-click")) {
            if (controller_screen) {
                const QStringList xy = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                controller_screen->ScriptPointer(QPointF(xy.value(0).toDouble(), xy.value(1).toDouble()),
                                                 word.endsWith(QStringLiteral("click")));
            }
            return true;
        }
        // pad-virtual [NAME]: a made-up controller plugged in (SDL's virtual joystick), so that a
        // test goes through everything a real pad's press does; pad-virtual-button N 1|0 presses
        // or lets go its button N (SDL's number); pad-virtual-off unplugs it.
        if (word == QStringLiteral("pad-virtual")) {
            static QByteArray name;
            name = (rest.trimmed().isEmpty() ? QStringLiteral("Test Pad") : rest.trimmed()).toUtf8();
            SDL_VirtualJoystickDesc desc;
            SDL_zero(desc);
            desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
            desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
            desc.naxes = SDL_CONTROLLER_AXIS_MAX;
            desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
            desc.vendor_id = 0x1234;
            desc.product_id = 0x5678;
            desc.name = name.constData();
            qInfo("controllers: virtual pad attached at %d", SDL_JoystickAttachVirtualEx(&desc));
            return true;
        }
        if (word == QStringLiteral("pad-virtual-button")) {
            const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            for (int i = 0; i < SDL_NumJoysticks(); ++i) {
                if (SDL_JoystickIsVirtual(i)) {
                    if (SDL_Joystick* joystick = SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(i))) {
                        SDL_JoystickSetVirtualButton(joystick, parts.value(0).toInt(), static_cast<Uint8>(parts.value(1).toInt()));
                    }
                }
            }
            return true;
        }
        // pad-virtual-axis N V: the made-up controller's axis N (SDL's number: 0 left x, 1 left y,
        // down positive) set to V, from -32768 to 32767; 0 lets it go back to the middle.
        if (word == QStringLiteral("pad-virtual-axis")) {
            const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            for (int i = 0; i < SDL_NumJoysticks(); ++i) {
                if (SDL_JoystickIsVirtual(i)) {
                    if (SDL_Joystick* joystick = SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(i))) {
                        SDL_JoystickSetVirtualAxis(joystick, parts.value(0).toInt(),
                                                   static_cast<Sint16>(std::clamp(parts.value(1).toInt(), -32768, 32767)));
                    }
                }
            }
            return true;
        }
        if (word == QStringLiteral("pointer-move")) {
            // pointer-move X Y: the mouse pointer put there on the screen, as a mouse moves it.
            const QStringList at = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            QCursor::setPos(at.value(0).toInt(), at.value(1).toInt());
            return true;
        }
        if (word == QStringLiteral("pointer-say")) {
            const QCursor* const over = QGuiApplication::overrideCursor();
            qInfo("pointer: %s, %s", over != nullptr && over->shape() == Qt::BlankCursor ? "hidden" : "shown",
                  screen->cursor().shape() == Qt::BitmapCursor ? "drawn" : "the system's");
            return true;
        }
        if (word == QStringLiteral("pad-virtual-off")) {
            for (int i = SDL_NumJoysticks() - 1; i >= 0; --i) {
                if (SDL_JoystickIsVirtual(i)) {
                    SDL_JoystickDetachVirtual(i);
                }
            }
            return true;
        }
        // map-press south: a controller's button pressed on the controller map, as a test has it.
        if (word == QStringLiteral("map-press")) {
            if (controller_screen != nullptr) {
                controller_screen->Pressed(rest.trimmed(), true);
                controller_screen->Pressed(rest.trimmed(), false);
            }
            return true;
        }
        // pad-hold N: the controller's button N (SDL's number) held, as the development channel's
        // pad-hold has it; -1 lets all go. Then what the console is handed, in the log.
        if (word == QStringLiteral("pad-hold")) {
            const int button = rest.trimmed().toInt();
            steam_buttons = button >= 0 && button < 32 ? 1U << button : 0;
            steam_seen = true;
            return true;
        }
        // read WHAT: reading with the d-pad, a button's doing said by its name (ReadCommand).
        if (word == QStringLiteral("read")) {
            qInfo("read %s: %s", qPrintable(rest.trimmed()), qPrintable(ReadCommand(rest.trimmed())));
            return true;
        }
        if (word == QStringLiteral("pad-say")) {
            std::scoped_lock lock{pads_mutex};
            qInfo("pad: buttons=0x%llx, popup %s", static_cast<unsigned long long>(gamepads[0].buttons),
                  OpenPopup() != nullptr ? "open" : "closed");
            return true;
        }
        return LinesCommand(word, rest);
    });
    if (!Lines::Load(SharedFolder()).titles.isEmpty()) {
        WriteLinesFile();
    }
    // The games of the consoles played here, listed by Furoshiki's page as an app's are.
    QTimer::singleShot(0, this, [this] { FindGames(); });
    SaveLeftVoices();
    home->SetCorePlayer([this](const QString& app, const QString& path) {
        pending_play = {};
        QString error;
        if (app == Lines::AppKey) {
            if (!ReadLines(path, error)) {
                home->Notify(error);
            }
            return true;
        }
        if (!Plays(app)) {
            // Our own cached library entries can point to an older executable after an upgrade.
            // Only external apps may fall through to the launcher.
            const QString prefix = QStringLiteral("reader-home-");
            if (!app.startsWith(prefix)) {
                return false;
            }
            const QString key = app.mid(prefix.size());
            if (core_shelf != nullptr && !core_shelf->Fetched()) {
                core_shelf->Refresh();
            }
            Home::CoreRow matched;
            bool found_row = false;
            if (core_shelf != nullptr) {
                for (const auto& row : core_shelf->Cores()) {
                    if (row.console == key) {
                        matched = row;
                        found_row = true;
                        break;
                    }
                }
            }
            const QString system = found_row && !matched.system.isEmpty() ? matched.system : ConsoleFull(key, key.toUpper());
            const bool can_get = found_row && matched.listed && matched.download_size > 0 && matched.needs_program.isEmpty();
            const auto format_mb = [](qint64 bytes) {
                const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
                return mb < 10.0 ? QStringLiteral("%1 MB").arg(mb, 0, 'f', 1) : QStringLiteral("%1 MB").arg(qRound(mb));
            };
            QStringList choices;
            if (can_get) {
                choices.append(QStringLiteral("Get %1 · %2").arg(system, format_mb(matched.download_size)));
            }
            choices.append(QStringLiteral("Open cores"));
            choices.append(QStringLiteral("Cancel"));
            home->Ask(QStringLiteral("Needs the %1 core to play.").arg(system), choices,
                      [this, path, app, key, found_row, can_get, id = matched.id](int choice) {
                          if (can_get && choice == 0) {
                              pending_play = {path, app, key};
                              core_shelf->Install({id});
                              home->ShowCores(id);
                              return;
                          }
                          const int open_index = can_get ? 1 : 0;
                          if (choice == open_index) {
                              pending_play = {path, app, key};
                              if (found_row) {
                                  home->ShowCores(id);
                              } else {
                                  home->ShowCores();
                              }
                          }
                      });
            return true;
        }
        if (!Play(path, app, error) && !OfferLocate(app, path)) {
            home->Notify(error);
        }
        return true;
    });

    connect(screen, &GameScreen::Resized, this, [this] {
        if (!OwnWindowGame()) {
            SendWindow();
        }
        FitPicker();
    });
    connect(screen, &GameScreen::MenuWanted, this, [this] { OpenMenu(); });
    connect(screen, &GameScreen::BackWanted, this, [this] {
        // Escape leaves what is on top first: the dictionary popup, then the game for its menu.
        if (ReaderUi::LookupFlow* popup = OpenPopup(); popup != nullptr) {
            popup->Close();
            return;
        }
        OpenMenu();
    });
    connect(screen, &GameScreen::ReadAskedWanted, this, [this] { ReadAskedBoxes(); });
    home->SetCoreOcrAdder([this](const QString& console, const QString& path) { return AddCoreOcrGame(console, path); });
    home->SetGamePlayer([this](const QString& path) {
        QString error;
        if (!Play(path, QString(), error)) {
            home->Notify(error);
            return false;
        }
        return true;
    });
    connect(screen, &GameScreen::ReaderMenuWanted, this, [this] {
        OpenReadingMenu();
    });
    connect(screen, &GameScreen::SettingsWanted, this, [this] { OpenSettings(); });
    connect(screen, &GameScreen::FullScreenWanted, this, [this] { ToggleFullScreen(); });
    connect(screen, &GameScreen::QuickStateWanted, this, [this](bool load) {
        load ? LoadStateFrom(state_slot) : SaveStateTo(state_slot);
    });
    screen->SetPopupOpen([this] { return OpenPopup() != nullptr; });
    screen->SetPointerSink([this](const QPointF& at, uint32_t flags) { return PointerToGame(at, flags); });
    ReaderUi::ReaderController::Mouse() = {
        [this] {
            return current != nullptr && current->session->Running() &&
                   (current->session->Features() & READER_CORE_HAS_POINTER) != 0 &&
                   PlayedWithMouse(QString::fromUtf8(current->core.info->key));
        },
        [this](const QPointF& at) { screen->ClickGame(at); },
    };

    // The controllers, read here once for the console's first one (SDL's game controllers:
    // the Steam Controller's own gamepad too, which the reader's bridge makes on Windows).
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Qt has the program's events: SDL's own handling of SIGINT and SIGTERM (a quit event
    // nobody reads) would keep the program from ending when it is asked to.
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    // SDL's buttons by their place (south, east, west, north) on every pad, a Nintendo one too:
    // the program names them by the pad's kind (pad_names.h), and the game has them by place.
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    // SDL's own ways of finding controllers are left as SDL has them (XInput, raw input and
    // HIDAPI on Windows): SDL makes sure one pad is opened once. The log says which way found
    // each (its GUID and path), so a pad seen twice would show there.
#if defined(_WIN32)
    // Disable SDL 2 raw input on Windows because raw input messages require a message pump on the
    // initializing thread and are otherwise dropped (for example, XInput-mode 8BitDo pads would
    // connect with no button events). Poll XInput controllers directly instead, and use SDL's
    // joystick thread for remaining device events.
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
#ifdef SDL_HINT_JOYSTICK_HIDAPI_STEAM
    // Home::SteamPad reads Valve's Steam Controller directly on Windows; keep SDL from opening it too.
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_STEAM, "0", SDL_HINT_OVERRIDE);
#endif
#endif
#if defined(_WIN32)
    // Beside the start, which does not wait for it. The thread stays to the end: what SDL made on
    // it (its hidden window, DirectInput) belongs to it.
    pads_thread = new QThread;
    pads_thread->setObjectName(QStringLiteral("controllers"));
    auto* const worker = new QObject;
    worker->moveToThread(pads_thread);
    connect(pads_thread, &QThread::finished, worker, &QObject::deleteLater);
    pads_thread->start();
    QMetaObject::invokeMethod(worker, [self = QPointer<MainWindow>(this)] {
        const QSet<QString> bundled = StartControllers();
        if (QCoreApplication* const app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [self, bundled] {
                if (self) {
                    self->bundled_mappings = bundled;
                    self->pads_ready = true;
                }
            }, Qt::QueuedConnection);
        }
    }, Qt::QueuedConnection);
#else
    bundled_mappings = StartControllers();
    pads_ready = true;
#endif
    connect(&home->Steam(), &SteamPad::KeyPressed, this, [this] { HidePointer(); }, Qt::QueuedConnection);
    connect(&home->Steam(), &SteamPad::ButtonChanged, this, [this](int button, bool down) {
        if (down) {
            HidePointer();
        }
        if (button >= 0 && button < 32) {
            steam_buttons = down ? steam_buttons | (1U << button) : steam_buttons & ~(1U << button);
            steam_seen = true;
            steam_last = steam_last || down; // the Steam Controller is the one in the hand now
        }
    });
    connect(&home->Steam(), &SteamPad::BackChanged, this, [this](int button, bool down) {
        steam_back = down ? steam_back | (1U << button) : steam_back & ~(1U << button);
        steam_last = steam_last || down;
        steam_seen = true;
        // The screens that learn a button hear it here too: outside a game nothing else reads it.
        for (const Home::ControllerMap::Input& input : Home::ControllerMap::Load().inputs) {
            if (input.back != button) {
                continue;
            }
            if (controller_screen != nullptr) {
                controller_screen->Pressed(input.id, down);
            } else if (pad_setup != nullptr) {
                auto* setup = static_cast<Home::PadSetup*>(pad_setup.data());
                down ? setup->Pressed(input.id) : setup->Released(input.id);
            }
        }
    }, Qt::QueuedConnection);
    connect(&home->Steam(), &SteamPad::AxisChanged, this, [this](int axis, int value) {
        if (axis >= 0 && axis < static_cast<int>(std::size(steam_axes))) {
            steam_axes[axis] = value;
            steam_seen = true;
            steam_last = steam_last || std::abs(value) > 16000;
        }
    });
    pads_timer.setInterval(8);
    connect(&pads_timer, &QTimer::timeout, this, [this] { PollPads(); });
    pads_timer.start();
    start_log.Step("the rest of the window");
    if (TheEdition().present) {
        TellReadingMode();
        ListenForSignals();
    }
#ifndef READER_NO_SAVE_SYNC
    // The statistics every few minutes of a game, as every reader app sends them (and soon
    // after a game starts, and when it stops: StartGame, SetGameStopped).
    stats_timer.setInterval(5 * 60 * 1000);
    connect(&stats_timer, &QTimer::timeout, this, [this] {
        if (current != nullptr && ReaderUi::ReaderSession::Instance().IsActive()) {
            SendStats();
        }
    });
    stats_timer.start();
    // The other devices' reading, from the save sync service (shared_stats.h): soon after the
    // start and every ten minutes.
    QTimer::singleShot(6000, this, [this] { TakeOthersStats(); });
    auto* others_timer = new QTimer(this);
    others_timer->setInterval(10 * 60 * 1000);
    connect(others_timer, &QTimer::timeout, this, [this] { TakeOthersStats(); });
    others_timer->start();
#endif
}

MainWindow::~MainWindow() {
    ++*scan_number; // a scan still under way is given up
    delete companion; // a window of its own, not a child of this one
    companion = nullptr;
    if (home != nullptr) {
        home->SetDictionaries(nullptr);
        home->SetScripts(nullptr);
        home->SetCores(nullptr);
    }
    if (script_shelf) {
        script_shelf->scripts_changed = nullptr;
    }
#ifndef READER_NO_SAVE_SYNC
    SaveSync::Host::Shutdown(); // what is still to be sent, a moment at most
#endif
    for (SDL_GameController* pad : sdl_pads) {
        SDL_GameControllerClose(pad);
    }
    if (pads_thread != nullptr) {
        pads_thread->quit();
        if (pads_thread->wait(2000)) { // else still at a device that does not answer: it ends with the program
            delete pads_thread;
        }
    }
    for (auto& [file, core] : loaded) {
        if (core->session) { // a core loaded for its description only has none
            core->session->Stop();
        }
    }
    // The sound output and its thread, once no core plays into it any more.
    QMetaObject::invokeMethod(
        sound,
        [this] {
            if (sink != nullptr) {
                sink->stop();
                delete sink;
                sink = nullptr;
            }
            delete sound;
        },
        Qt::BlockingQueuedConnection);
    sound = nullptr;
    sound_thread.quit();
    sound_thread.wait();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    // Out of the program with a game on the screen: the player is asked first whether its place
    // is kept, and the window closes with the answer. Not when the system is closing its session.
    if (!quit_answered && isVisible() && !qApp->isSavingSession() && current != nullptr && current->session &&
        current->session->Running() && pages->currentWidget() == screen && !playing_id.isEmpty() &&
        (current->session->Features() & READER_CORE_HAS_STATES) != 0 && ResumeAsks()) {
        event->ignore();
        OpenPickerOverlay(QStringLiteral("Quit Furoshiki?"), QuitChoices(), 0, [this](int index) { QuitAs(index); });
        return;
    }
    // Log why the window closed so a normal exit is distinguishable from a crash in the log.
    qInfo("quitting: the window %s%s", event->spontaneous() ? "was closed by Windows or its close button" : "was closed by the program",
          current != nullptr && current->session && current->session->Running() ? ", a game running" : "");
    // The window may be hidden behind the companion: ending the reading must not show it again,
    // and the program ends all the same (Qt ends it on a visible window's close only).
    quitting = true;
    const bool hidden = !isVisible();
    EndLines();
    if (current != nullptr && current->session && current->session->Running()) {
        LeaveSessionVoices();
        StopGame();
    } else if (joining_voices) {
        // The audio of the last game is still being saved, which the end of the program cuts off.
        LeaveVoicesOf(ended.session);
    }
    QMainWindow::closeEvent(event);
    if (hidden && event->isAccepted()) {
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    }
}

void MainWindow::FindCores() {
    // The user-data folder first (cores downloaded or installed from a file), then the
    // program's own; READER_HOME_CORES before both, for tests.
    const QString user_data = ProgramFolder() + QStringLiteral("/cores");
    const QStringList folders =
        CoreFolders(qEnvironmentVariable("READER_HOME_CORES"), ProgramFolder(), QCoreApplication::applicationDirPath());
    const QString cache = ProgramFolder() + QStringLiteral("/core-info");
    for (const InstalledCore& core : FindInstalledCores(folders, user_data)) {
        CoreManifest manifest;
        QString why;
        const QByteArray stored = StoredCoreJson(core, cache);
        if (stored.isEmpty() || !ParseCoreJson(stored, manifest, why)) {
            // No description kept for this file (a core packaged before core.json, or one that
            // changed since): loaded once to write it.
            Loaded* entry = LoadedCore(core, false, why);
            if (entry == nullptr) {
                qWarning("%s", qPrintable(why));
                continue;
            }
            const std::string json = CoreJson(entry->core, core.id.toStdString());
            KeepCoreJson(core, cache, json);
            if (!ParseCoreJson(QByteArray::fromStdString(json), manifest, why)) {
                qWarning("%s: %s", qPrintable(core.binary), qPrintable(why));
                continue;
            }
        }
        manifest.id = core.id;
        if (manifest.api_version != READER_CORE_API_VERSION) {
            qWarning("%s: built for version %d of the interface, this program has %d", qPrintable(core.binary),
                     manifest.api_version, READER_CORE_API_VERSION);
            continue;
        }
        if (manifests.contains(core.id)) {
            qInfo("%s: core %s is found already", qPrintable(core.binary), qPrintable(core.id));
            continue;
        }
        // A console may have several cores, each playing the games it says are its own (its
        // identify). The console, its settings and its folders are the first core's; a game goes
        // to the core that took it (CoreFor).
        const bool first_of_console = ManifestOf(manifest.key) == nullptr;
        manifests.emplace(core.id, manifest);
        installed_cores.append(core);
        if (first_of_console) {
            consoles.append(ConsoleOf(manifest));
            system_folders[manifest.key] = FoldersOf(manifest.key, manifest.app).system;
        }
        qInfo("core %s for %s: %s%s", qPrintable(core.id), qPrintable(manifest.key), qPrintable(core.binary),
              core.user_data ? " (installed)" : "");
    }
}

MainWindow::Loaded* MainWindow::LoadedCore(const InstalledCore& core, bool start, QString& error) {
    auto found = loaded.find(core.binary);
    const bool loading = found == loaded.end() || (start && !found->second->session);
    if (loading && crashed_cores.contains(core.id)) {
        if (!starting_game) {
            error = QStringLiteral("Couldn't start the %1 core last time").arg(core.id);
            return nullptr;
        }
        crashed_cores.remove(core.id); // the user starts one of its games: tried again
    }
    // A mark while the core is loaded and started: still there at the next start, it crashed.
    const ::Cores::CoresFolder cores((ProgramFolder() + QStringLiteral("/cores")).toStdString());
    const std::string id = core.id.toStdString();
    if (loading) {
        cores.MarkLoading(id, true);
    }
    if (found == loaded.end()) {
        auto entry = std::make_unique<Loaded>();
        if (!LoadCore(core.binary, entry->core, error)) {
            cores.MarkLoading(id, false);
            return nullptr;
        }
        qInfo("core %s loaded", qPrintable(core.id));
        found = loaded.emplace(core.binary, std::move(entry)).first;
    }
    Loaded* entry = found->second.get();
    if (start && !entry->session && !StartSession(entry, error)) {
        cores.MarkLoading(id, false);
        return nullptr;
    }
    if (loading) {
        cores.MarkLoading(id, false);
    }
    return entry;
}

bool MainWindow::CoreLoaded(const QString& id) const {
    for (const auto& [binary, entry] : loaded) {
        if (QString::fromStdString(::Cores::CoreIdOfFile(QFileInfo(binary).fileName().toStdString())) == id) {
            return true;
        }
    }
    return false;
}

void MainWindow::CoresChanged() {
    // Found again from the folders; a loaded core's file was not replaced (it is
    // staged, core_folder.h), so what is loaded stays as it is.
    QSet<QString> had;
    for (const auto& [id, manifest] : manifests) {
        had.insert(manifest.key);
    }
    manifests.clear();
    installed_cores.clear();
    consoles.clear();
    system_folders.clear();
    // Drop crash marks that a reinstall, rollback, or removal has already cleared on disk.
    const ::Cores::CoresFolder cores((ProgramFolder() + QStringLiteral("/cores")).toStdString());
    for (auto it = crashed_cores.begin(); it != crashed_cores.end();) {
        if (!cores.CrashedLoading(it->toStdString())) {
            it = crashed_cores.erase(it);
        } else {
            ++it;
        }
    }
    FindCores();
#ifndef READER_NO_SAVE_SYNC
    // Save sync for a console whose core is new here; the others' goes on as it was.
    for (const InstalledCore& core : std::as_const(installed_cores)) {
        if (!had.contains(manifests.at(core.id).key) && InstalledOf(manifests.at(core.id).key) == &core) {
            StartSaveSync(manifests.at(core.id));
        }
    }
#endif
    AddPopupSettings();
    home->SetConsoles(consoles, &play_settings);
    FindGames();
    if (!pending_play.path.isEmpty() && Plays(pending_play.app)) {
        const PendingPlay launch = std::exchange(pending_play, {});
        if (home->CoresActive()) {
            home->ClosePages();
            QTimer::singleShot(0, this, [this, launch] {
                QString error;
                if (!Play(launch.path, launch.app, error)) {
                    home->Notify(error);
                }
            });
        }
    }
}

void MainWindow::OfferCoreMigrationIfNeeded() {
    if (core_shelf == nullptr || current != nullptr) {
        return;
    }
    QSettings settings;
    if (settings.value(QStringLiteral("cores/migration_offered")).toBool()) {
        return;
    }
    // Collect consoles that already have games or saves in this profile.
    QSet<QString> needed_consoles = home->CoreHints() + Home::ConsolesIn(Load(SharedFolder()));
    const QDir consoles_dir(ProgramFolder() + QStringLiteral("/consoles"));
    for (const QString& entry : consoles_dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QDir saves(consoles_dir.filePath(entry + QStringLiteral("/saves")));
        if (saves.exists() && !saves.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).isEmpty()) {
            needed_consoles.insert(entry);
        }
    }
    for (const auto& [id, manifest] : manifests) {
        needed_consoles.remove(manifest.key);
    }
    if (needed_consoles.isEmpty()) {
        return;
    }
    if (!core_shelf->Fetched() && !core_shelf->Offline()) {
        if (!core_migration_waiting) {
            core_migration_waiting = true;
            auto prev_changed = core_shelf->changed;
            core_shelf->changed = [this, prev_changed = std::move(prev_changed)] {
                if (prev_changed) {
                    prev_changed();
                }
                if (core_migration_waiting && (core_shelf->Fetched() || core_shelf->Offline() || !core_shelf->IndexProblem().isEmpty())) {
                    core_migration_waiting = false;
                    QTimer::singleShot(0, this, [this] { OfferCoreMigrationIfNeeded(); });
                }
            };
            core_shelf->Refresh();
        }
        return;
    }
    const auto [ids, systems, bytes] = Home::MissingFor(core_shelf->Cores(), needed_consoles);
    if (!ids.isEmpty()) {
        settings.setValue(QStringLiteral("cores/migration_offered"), true);
        const QString size = Home::SizeSaid(bytes);
        const QString get_button = ids.size() == 1
            ? QStringLiteral("Get %1 · %2").arg(systems.first(), size)
            : QStringLiteral("Get %1 cores · %2").arg(ids.size()).arg(size);
        home->Ask(QStringLiteral("Download cores for your games?"),
                  {get_button, QStringLiteral("Open cores"), QStringLiteral("Not now")}, [this, ids = ids](int choice) {
                      if (choice == 0) {
                          core_shelf->Install(ids);
                          home->ShowCores();
                      } else if (choice == 1) {
                          home->ShowCores();
                      }
                  });
    }
}

void MainWindow::SayExported(const QString& path) {
    home->Say(path.isEmpty() ? QStringLiteral("Couldn't save the file. Check that the Downloads folder can be written to")
                             : QStringLiteral("Saved to %1").arg(QDir::toNativeSeparators(path)));
}

void MainWindow::ExportStatistics(bool csv) {
    QByteArray out;
    try {
        ReaderApp::ReaderDatabase& database = ReaderUi::ReaderSession::Instance().Database();
        out = csv ? QByteArray("\xEF\xBB\xBF") + database.ExportSessionsCsv().toUtf8() : QJsonDocument(database.ExportActivityJson()).toJson();
    } catch (const std::exception& error) {
        home->Say(QStringLiteral("Couldn't read the statistics: %1").arg(QString::fromUtf8(error.what())));
        return;
    }
    SayExported(SaveToDownloads(csv ? QStringLiteral("furoshiki-statistics.csv") : QStringLiteral("furoshiki-statistics.json"), out));
}

void MainWindow::ImportSettings(const QString& from) {
    if (game_open) {
        home->Say(QStringLiteral("Quit the game before importing settings"));
        return;
    }
    const QString path = !from.isEmpty() ? from
                                         : QFileDialog::getOpenFileName(this, QStringLiteral("Import settings"),
                                                                        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                                                        QStringLiteral("Furoshiki settings (*.json);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        home->Say(QStringLiteral("Couldn't open %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    QString error;
    const QJsonObject settings = Home::SettingsFile::Parse(file.readAll(), error);
    if (settings.isEmpty()) {
        home->Say(error);
        return;
    }
    Home::AskCard::Question ask;
    ask.title = QStringLiteral("Import settings?");
    ask.body = QStringLiteral("This will replace your current settings and keep a backup. Furoshiki will restart.");
    ask.accept = QStringLiteral("Import");
    ask.careful = true;
    Home::AskCard::Open(window(), ask, [this, settings](const QString&) {
        QSettings program;
        const QJsonObject now = Home::SettingsFile::Read(Home::SettingsFile::PlacesOf(program), Home::LogReport::KeptSecrets());
        const QString copy = Home::SettingsFile::LeaveForNextStart(ProgramFolder(), settings, now);
        if (copy.isEmpty()) {
            home->Say(QStringLiteral("Couldn't back up your current settings, so nothing was imported"));
            return;
        }
        qInfo("settings: the former ones are kept in %s", qPrintable(copy));
        RestartProgram();
    });
}

void MainWindow::RestartProgram() {
    qInfo("restarting");
    const QStringList arguments = Restart::Arguments(QCoreApplication::arguments().mid(1), QCoreApplication::applicationPid());
    if (instance_lock) {
        instance_lock->unlock(); // the new one applies what waits
        instance_lock.reset();
    }
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments)) {
        instance_lock = std::make_unique<QLockFile>(ProgramFolder() + QStringLiteral("/instance.lock"));
        instance_lock->setStaleLockTime(0);
        if (!instance_lock->tryLock(500)) {
            instance_lock.reset();
        }
        home->Say(QStringLiteral("Couldn't start Furoshiki again. Close it and start it yourself"));
        return;
    }
    close();
}

const InstalledCore* MainWindow::InstalledOf(const QString& key) const {
    for (const InstalledCore& core : installed_cores) {
        if (const auto found = manifests.find(core.id); found != manifests.end() && found->second.key == key) {
            return &core;
        }
    }
    return nullptr;
}

const CoreManifest* MainWindow::ManifestOf(const QString& key) const {
    for (const auto& [id, manifest] : manifests) {
        if (manifest.key == key) {
            return &manifest;
        }
    }
    return nullptr;
}

QString MainWindow::SavedataOf(const QString& key, const QString& saves) {
    // The PSP's are its memory stick's PSP/SAVEDATA; the 3DS's its SD card's title folder
    // (Azahar's libretro build keeps its folders in Azahar/ of the saves folder); the Vita's are
    // on its memory card, in the core's data folder; a PlayStation's, a PS2's and a Dreamcast's
    // a folder per game in the saves folder.
    if (key == QStringLiteral("psp")) {
        const auto folder = Saves::PspFolder(std::filesystem::path(QDir::fromNativeSeparators(saves).toStdU16String()));
        return QString::fromStdU16String(folder.generic_u16string()) + QStringLiteral("/SAVEDATA");
    }
    if (key == QStringLiteral("3ds")) {
        const QString id = QStringLiteral("00000000000000000000000000000000");
        return saves + QStringLiteral("/Azahar/sdmc/Nintendo 3DS/%1/%1/title").arg(id);
    }
    if (key == QStringLiteral("psvita")) {
        // Vita3K's own memory card, beside the saves folder: a game's folder in it holds its files.
        return QFileInfo(saves).path() + QStringLiteral("/data/fs/ux0/user/00/savedata");
    }
    return saves;
}

void MainWindow::RepairPspSaves() {
    // Only in a folder chosen in Furoshiki, where it copied the saves: another program's folder
    // is left as it is.
    const QString chosen = play_settings.Raw(QStringLiteral("saves.folder"), QStringLiteral("psp"));
    if (chosen.isEmpty() || psp_repaired == chosen) {
        return;
    }
    psp_repaired = chosen;
    const Saves::PspRepair done = Saves::RepairPspStick(std::filesystem::path(QDir::fromNativeSeparators(chosen).toStdU16String()));
    if (done.added + done.replaced + done.older + done.failed == 0) {
        return;
    }
    qInfo("psp saves: %d added, %d replaced, %d older, %d failed in %s", done.added, done.replaced, done.older, done.failed, qPrintable(chosen));
    const auto count = [](int n) { return n == 1 ? QStringLiteral("1 PSP save") : QStringLiteral("%1 PSP saves").arg(n); };
    const QString where = QDir::toNativeSeparators(chosen);
    QStringList said;
    if (done.added + done.replaced > 0) {
        said += QStringLiteral("Restored %1.").arg(count(done.added + done.replaced));
    }
    if (done.replaced > 0) {
        said += QStringLiteral("The replaced ones are in %1.").arg(QDir::toNativeSeparators(chosen + QStringLiteral("/Replaced saves")));
    }
    if (done.older > 0) {
        said += QStringLiteral("Older saves are still in %1.").arg(QDir::toNativeSeparators(chosen + QStringLiteral("/PSP/SAVEDATA")));
    }
    if (done.failed > 0) {
        said += QStringLiteral("Couldn't copy %1 in %2.").arg(count(done.failed), where);
    }
    // Later: this may run while the window is being made.
    QTimer::singleShot(0, this, [this, line = said.join(QLatin1Char(' '))] { home->Notify(line); });
}

/// Where the states of a game's choices are, and the places kept before one is gone back to (scene_store.h).
static QString ChoicesFolder() {
    return ProgramFolder() + QStringLiteral("/choices");
}

static QString PlacesFolder() {
    return ChoicesFolder() + QStringLiteral("/places");
}

void MainWindow::SetUpSaves() {
    RepairPspSaves();
    Home::SavesPanel* saves = home->EnableSaves();
    home->SetDsSaves([this] {
        const CoreManifest* ds = ManifestOf(QStringLiteral("nds"));
        return ds != nullptr ? QDir::fromNativeSeparators(FoldersOf(ds->key, ds->app).saves) : QString();
    });
    saves->consoles = [this] {
        QList<Home::SavesPanel::Console> out;
        QSet<QString> seen;
        for (const auto& [id, manifest] : manifests) {
            if (seen.contains(manifest.key)) {
                continue;
            }
            seen.insert(manifest.key);
            const ConsoleFolders folders = FoldersOf(manifest.key, manifest.app);
            const QString name = !manifest.short_name.isEmpty() ? manifest.short_name : !manifest.system.isEmpty() ? manifest.system : manifest.key;
            out.append({manifest.key, name, QDir::fromNativeSeparators(folders.states),
                        QDir::fromNativeSeparators(SavedataOf(manifest.key, QDir::fromNativeSeparators(folders.saves)))});
        }
        return out;
    };
    saves->choose_folder = [this, saves](const QString& key) { ChooseSaveFolder(saves, key); };
    saves->scene_bytes = [folder = ProgramFolder() + QStringLiteral("/scenes")] { return Scenes::Bytes(folder); };
    saves->scene_limit = Scenes::Limit;
#ifndef READER_NO_DEV_FEATURES
    saves->choice_bytes = [] { return Scenes::Bytes(ChoicesFolder()) + Scenes::Bytes(PlacesFolder()); };
    saves->choice_limit = Scenes::ChoiceLimit + Scenes::PlaceLimit;
    saves->choices_on = [] { return ReaderUi::ReaderSession::Instance().Settings().ChoiceStates(); };
    saves->set_choices_on = [](bool on) { ReaderUi::ReaderSession::Instance().Settings().SetValue(ReaderApp::ReaderSettings::KeyChoiceStates, on); };
#endif
    saves->play = [this](const Home::SavesPanel::GameRef& game, const QString& console, int slot, qint64 saved) {
        // Only a game of the console whose folder the state is in: a file of the same name on
        // another console is another game.
        if (game.path.isEmpty() || game.app != QStringLiteral("reader-home-") + console) {
            return false;
        }
        // The state is loaded once the core says the game is under way, as a resume state is.
        resume_skip = true;
        slot_wanted = slot;
        slot_wanted_saved = saved;
        QString error;
        if (!Play(game.path, game.app, error)) {
            resume_skip = false;
            slot_wanted = -1;
            slot_wanted_saved = 0;
            slot_pending = -1;
            home->Notify(error);
            return false;
        }
        return true;
    };
#ifndef READER_NO_SAVE_SYNC
    saves->notes = [] {
        QList<Home::SavesPanel::Note> out;
        for (const auto& [key, note] : SaveSync::Host::Notes()) {
            Home::SavesPanel::Note one;
            one.console = QString::fromStdString(key);
            one.title = QString::fromStdString(note.title);
            one.disc = QString::fromStdString(note.disc);
            if (const SaveSync::Pc::EngineGame* game = key == "pc" ? SaveSync::Pc::EngineGameOfKey(note.disc) : nullptr) {
                // As the Saves page lists it: by its core and the name of its save folder.
                one.console = QString::fromStdString(game->core);
                one.disc = QString::fromStdString(SaveSync::Pc::FolderName(*game));
            }
            one.name = QString::fromStdString(note.name);
            one.here = note.here;
            one.base = note.base;
            for (const std::string& backup : note.backups) {
                one.backups.append(QString::fromStdString(backup));
            }
            out.append(one);
        }
        return out;
    };
    saves->conflicts = [] {
        QList<Home::SavesPanel::Conflict> out;
        for (const auto& c : SaveSync::Host::Conflicts()) {
            out.append({QString::fromStdString(c.title), QString::fromStdString(c.disc), QString::fromStdString(c.name),
                        QString::fromStdString(c.message)});
        }
        return out;
    };
    saves->resolve = [](const QString& title, bool keep_mine) { SaveSync::Host::Resolve(title.toStdString(), keep_mine); };
    saves->restore = [](const QString& console, const QString& title, const QString& backup) {
        const std::string core = console.toStdString();
        SaveSync::Host::RestoreBackup(SaveSync::Pc::IsEngineCore(core) ? std::string{"pc"} : core, title.toStdString(), backup.toStdString());
    };
    saves->sync_now = [] { SaveSync::Host::SyncAll(); };
    saves->service = [this] { OpenSaveSync(); };
    saves->status = [] { return QString::fromStdString(SaveSync::Host::Status()); };
    saves->generation = [] { return static_cast<quint64>(SaveSync::Host::Generation()); };
    saves->sync_on = [] { return SaveSync::Host::Started() && SaveSync::Host::Get().enabled; };
#endif
}

void MainWindow::ChooseSaveFolder(Home::SavesPanel* saves, const QString& key) {
    QString app;
    QString name = key;
    for (const auto& [id, manifest] : manifests) {
        if (manifest.key == key) {
            app = manifest.app;
            name = !manifest.short_name.isEmpty() ? manifest.short_name : manifest.key;
            break;
        }
    }
    if (SaveFolderInUse(key, name)) {
        return;
    }
    const auto pick = [this, saves, key, app, name] {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
            home->Notify(QStringLiteral("Couldn't open the folder chooser: there is no display."));
            return;
        }
        const QString now = QDir::fromNativeSeparators(FoldersOf(key, app).saves);
        const QString folder = QDir::fromNativeSeparators(
            QFileDialog::getExistingDirectory(this, QStringLiteral("Choose the %1 save folder").arg(name), now));
        if (folder.isEmpty() || QDir(folder).canonicalPath() == QDir(now).canonicalPath()) {
            return;
        }
        // A folder inside the one in use would be copied into itself.
        if (const QString inside = QDir(now).canonicalPath();
            !inside.isEmpty() && QDir(folder).canonicalPath().startsWith(inside + QLatin1Char('/'))) {
            home->Notify(QStringLiteral("Choose a folder outside the current save folder."));
            return;
        }
        // A file of a name made up for this try, so that no file of the user's is written over
        // or removed; it goes when the try ends.
        if (QTemporaryFile probe(folder + QStringLiteral("/.furoshiki-write-test-XXXXXX")); !probe.open()) {
            home->Notify(QStringLiteral("Furoshiki can't write to %1. Choose another folder.").arg(QDir::toNativeSeparators(folder)));
            return;
        }
        QDirIterator files(now, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        if (!files.hasNext()) {
            UseSaveFolder(saves, key, name, app, folder, false);
            return;
        }
        AskCopySaves(saves, key, name, app, folder);
    };
    if (play_settings.Raw(QStringLiteral("saves.folder"), key).isEmpty()) {
        pick();
        return;
    }
    saves->ask(QStringLiteral("%1 SAVES").arg(name.toUpper()),
               {QStringLiteral("Choose another folder"), QStringLiteral("Use default folder")}, 0,
               [this, saves, key, name, app, pick](int index) {
                   if (index == 0) {
                       QTimer::singleShot(0, this, pick);
                   } else if (index == 1) {
                       // The chosen folder may hold saves made since it was chosen: the same
                       // question as on the way there.
                       const QString now = QDir::fromNativeSeparators(FoldersOf(key, app).saves);
                       QDirIterator files(now, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
                       if (!files.hasNext()) {
                           UseSaveFolder(saves, key, name, app, QString(), false);
                           return;
                       }
                       QTimer::singleShot(0, this, [this, saves, key, name, app] { AskCopySaves(saves, key, name, app, QString()); });
                   }
               });
}

namespace {
/// How many of `key`'s saves in `from` are newer than the ones a copy to `to` would find there.
int NewerSaves(const QString& key, const QString& from, const QString& to) {
    const std::filesystem::path old_folder(from.toStdU16String()), new_folder(to.toStdU16String());
    if (key != QStringLiteral("psp")) {
        return Saves::NewerFiles(old_folder, new_folder);
    }
    // The PSP core looks for saves by the name of the folder it is given.
    return Saves::NewerFiles(old_folder, new_folder,
                             [&](const std::string& file) { return Saves::PspCopyPath(old_folder, new_folder, file); });
}
} // namespace

QString MainWindow::SaveFolderWith(const QString& key, const QString& app, const QString& folder) {
    if (!folder.isEmpty()) {
        return folder;
    }
    // What FoldersOf says with the setting gone.
    const QString before = play_settings.Raw(QStringLiteral("saves.folder"), key);
    play_settings.Clear(QStringLiteral("saves.folder"), key);
    const QString own = QDir::fromNativeSeparators(FoldersOf(key, app).saves);
    if (!before.isEmpty()) {
        play_settings.Set(QStringLiteral("saves.folder"), before, key);
    }
    return own;
}

void MainWindow::AskCopySaves(Home::SavesPanel* saves, const QString& key, const QString& name, const QString& app,
                              const QString& folder) {
    // A folder used before may hold older saves of the same games: with either answer those are
    // what the games find in it.
    const QString from = QDir::fromNativeSeparators(FoldersOf(key, app).saves);
    const QString to = SaveFolderWith(key, app, folder);
    const int newer = NewerSaves(key, from, to);
    const QString note = newer == 0   ? QString()
                         : newer == 1 ? QStringLiteral("That folder has an older version of 1 save file. It is kept, not replaced.")
                                      : QStringLiteral("That folder has older versions of %1 save files. They are kept, not replaced.").arg(newer);
    home->Ask(QStringLiteral("COPY %1 SAVES?").arg(name.toUpper()),
              {folder.isEmpty() ? QStringLiteral("Copy saves to default folder") : QStringLiteral("Copy saves to new folder"),
               QStringLiteral("Use folder without copying")},
              [this, saves, key, name, app, folder](int index) {
                  if (index == 0 || index == 1) {
                      UseSaveFolder(saves, key, name, app, folder, index == 0);
                  }
              },
              note);
}

namespace {

struct SavesCopy {
    int copied{0};
    int failed{0};
    int redated{0};     ///< copied, but the copy does not have the file's time
    bool cancelled{false};
    QStringList made;   ///< the files this copy made, to take away again if it does not end well
};

/// Every file of `from` into the same place under `to`; a file already there is kept, and
/// nothing is taken from `from`. Runs on a thread of its own: `cancel` ends it between files.
/// `place` says where under `to` a file goes, by its path under `from`; empty: it is not copied.
SavesCopy CopySaves(const QString& from, const QString& to, const std::function<QString(const QString&)>& place,
                    const std::atomic<bool>& cancel, const std::function<void(int, int)>& progress) {
    SavesCopy out;
    // The files are listed before any is copied. Where the new folder is inside the old one,
    // what is under the new folder is not taken, so that the folder is not copied into itself.
    // (Where the old folder is inside the new one, every file is under the new folder, and all
    // are taken.)
    const QString old_folder = QDir(from).canonicalPath();
    const QString under = QDir(to).canonicalPath();
    const bool inside = !under.isEmpty() && !old_folder.isEmpty() && under.startsWith(old_folder + QLatin1Char('/'));
    QStringList listed;
    QDirIterator files(from, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString file = files.next();
        if (!inside || !QFileInfo(file).canonicalFilePath().startsWith(under + QLatin1Char('/'))) {
            listed.append(file);
        }
    }
    int done = 0;
    for (const QString& file : std::as_const(listed)) {
        if (cancel.load()) {
            out.cancelled = true;
            break;
        }
        progress(done++, static_cast<int>(listed.size()));
        const QString placed = place(QDir(from).relativeFilePath(file));
        if (placed.isEmpty()) {
            continue;
        }
        const QString target = to + QLatin1Char('/') + placed;
        if (QFileInfo::exists(target)) {
            continue;
        }
        QDir().mkpath(QFileInfo(target).path());
        // Under another name until it is whole: a file there is kept, so one cut short when the
        // program ended would be taken for a save by the next copy.
        const QString part = target + QStringLiteral(".furoshiki-part");
        QFile::remove(part);
        if (!QFile::copy(file, part)) {
            QFile::remove(part); // a part of it, where the disk filled
            ++out.failed;
            continue;
        }
        // The copy keeps the file's time, so that a resume state made after that save still
        // counts as the newer. Looked at again after: some file systems refuse the time.
        const QDateTime written = QFileInfo(file).lastModified();
        bool dated = false;
        if (QFile copy(part); copy.open(QIODevice::ReadWrite)) {
            dated = copy.setFileTime(written, QFileDevice::FileModificationTime);
        }
        if (!QFile::rename(part, target)) {
            QFile::remove(part);
            ++out.failed;
            continue;
        }
        out.made.append(target);
        ++out.copied;
        if (!dated || std::abs(QFileInfo(target).lastModified().msecsTo(written)) > 2000) {
            ++out.redated;
        }
    }
    return out;
}

} // namespace

bool MainWindow::SaveFolderInUse(const QString& key, const QString& name) {
    if (game_open && QString::fromUtf8(current->core.info->key) == key) {
        home->Notify(QStringLiteral("Quit the game that is running first."));
        return true;
    }
    // A core keeps the folder it was handed at its first game until the program starts again: a
    // change now would leave what the next games save in the old folder.
    for (const auto& [file, entry] : loaded) {
        if (entry->session != nullptr && entry->core.info != nullptr && QString::fromUtf8(entry->core.info->key) == key) {
            home->Notify(QStringLiteral("Restart Furoshiki, then change the %1 save folder.").arg(name));
            return true;
        }
    }
    return false;
}

void MainWindow::UseSaveFolder(Home::SavesPanel* saves, const QString& key, const QString& name, const QString& app,
                               const QString& folder, bool copy) {
    // Asked again here: the question before this may have stood while a game was started.
    if (SaveFolderInUse(key, name)) {
        return;
    }
    const QString from = QDir::fromNativeSeparators(FoldersOf(key, app).saves);
    // The setting itself changes only once the copy has ended well.
    const QString before = play_settings.Raw(QStringLiteral("saves.folder"), key);
    const QString to = SaveFolderWith(key, app, folder);
    const int newer = NewerSaves(key, from, to);
    SavesCopy result;
    if (copy) {
        // On a thread of its own, with how far it is and a way to stop it: a memory card folder
        // on a slow card takes minutes, and the window must not stand still for them.
        QProgressDialog box(QStringLiteral("Copying the %1 saves…").arg(name), QStringLiteral("Cancel"), 0, 0, this);
        box.setWindowTitle(QStringLiteral("Furoshiki"));
        box.setWindowModality(Qt::WindowModal);
        box.setMinimumDuration(500);
        box.setAutoClose(false);
        box.setAutoReset(false);
        std::atomic<bool> cancel{false};
        std::atomic<bool> ended{false};
        QEventLoop wait;
        connect(&box, &QProgressDialog::canceled, &wait, [&cancel] { cancel.store(true); });
        std::thread worker([&] {
            // The PSP core looks for saves by the name of the folder it is given.
            const std::filesystem::path psp_from(from.toStdU16String()), psp_to(to.toStdU16String());
            const auto place = [&](const QString& file) {
                if (key != QStringLiteral("psp")) {
                    return file;
                }
                const std::optional<std::string> placed = Saves::PspCopyPath(psp_from, psp_to, file.toStdString());
                return placed ? QString::fromStdString(*placed) : QString();
            };
            if (key == QStringLiteral("psp") && !before.isEmpty()) {
                result.failed = Saves::RepairPspStick(psp_from).failed; // else those saves would stay behind
            }
            if (result.failed == 0) {
                result = CopySaves(from, to, place, cancel, [&](int done, int total) {
                    QMetaObject::invokeMethod(&box, [&box, done, total] {
                        box.setMaximum(total);
                        box.setValue(done);
                    }, Qt::QueuedConnection);
                });
            }
            ended.store(true);
            QMetaObject::invokeMethod(&wait, &QEventLoop::quit, Qt::QueuedConnection);
        });
        while (!ended.load()) {
            wait.exec();
        }
        worker.join();
        box.reset();
    }
    if (result.failed > 0 || result.cancelled) {
        // What this copy made goes again: the new folder is as it was found.
        for (const QString& file : std::as_const(result.made)) {
            QFile::remove(file);
        }
        home->Notify(result.cancelled ? QStringLiteral("Copy cancelled. The %1 save folder is unchanged.").arg(name)
                                      : QStringLiteral("Couldn't copy %1 files to %2. The save folder is unchanged.")
                                            .arg(result.failed)
                                            .arg(QDir::toNativeSeparators(to)));
        return;
    }
    if (folder.isEmpty()) {
        play_settings.Clear(QStringLiteral("saves.folder"), key);
    } else {
        play_settings.Set(QStringLiteral("saves.folder"), folder, key);
    }
    if (!play_settings.Save()) {
        // The setting in memory goes back too, so that the page and the file say the same.
        before.isEmpty() ? play_settings.Clear(QStringLiteral("saves.folder"), key)
                         : play_settings.Set(QStringLiteral("saves.folder"), before, key);
        home->Notify(QStringLiteral("Couldn't save the settings. The %1 save folder is unchanged.").arg(name));
        return;
    }
    RepairPspSaves(); // the new folder may be one that saves were copied to before
    const QString where = folder.isEmpty() ? QStringLiteral("default folder") : QDir::toNativeSeparators(folder);
    QString also = !copy ? QString() : result.copied == 1 ? QStringLiteral(" 1 file copied.") : QStringLiteral(" %1 files copied.").arg(result.copied);
    if (newer > 0) {
        also += (newer == 1 ? QStringLiteral(" %1 newer save file is still in %2.") : QStringLiteral(" %1 newer save files are still in %2."))
                    .arg(newer)
                    .arg(QDir::toNativeSeparators(from));
    }
    if (result.redated > 0) {
        also += result.redated == 1 ? QStringLiteral(" 1 file timestamp updated.") : QStringLiteral(" %1 file timestamps updated.").arg(result.redated);
    }
    home->Notify(QStringLiteral("%1 saves: %2.%3").arg(name, where, also));
    saves->Reload();
}

MainWindow::ConsoleFolders MainWindow::FoldersOf(const QString& key, const QString& app) const {
    // Each console's directories are program/consoles/<key>/{data,saves,states,system} (system
    // holds placed BIOS/firmware files). No subdirectory is named after the console itself
    // because some emulators misinterpret it (PPSSPP treats a memory stick folder named "psp"
    // as its internal PSP directory).
    const QString folder = ProgramFolder() + QStringLiteral("/consoles/") + key;
    ConsoleFolders out{folder + QStringLiteral("/data"), folder + QStringLiteral("/saves"),
                       folder + QStringLiteral("/states"), folder + QStringLiteral("/system"), {}, {}};
    // The console's app's own saves, where it has them on this computer: the same files in the
    // app and here (app_folders.h); its BIOS, firmware or keys too while the program's system
    // folder is empty.
    for (const App& candidate : home->Listed().apps) {
        out.program = candidate.app == app ? candidate.program : out.program;
    }
    // A portable copy keeps its saves in its own folder: never another program's.
    const AppFolders::Folders shared = PortableFolder().isEmpty() ? AppFolders::Of(key, out.program) : AppFolders::Folders{};
    if (!shared.saves.isEmpty()) {
        out.saves = QDir::toNativeSeparators(shared.saves);
    }
    if (!shared.system.isEmpty() && !AppFolders::HasSystemFiles(key, out.system)) {
        out.system = QDir::toNativeSeparators(shared.system);
    }
    // A folder chosen for the console's system files (its settings page) comes before both.
    const QString chosen = play_settings.Raw(QStringLiteral("system.folder"), key);
    if (!chosen.isEmpty()) {
        out.system = QDir::toNativeSeparators(chosen);
    }
    out.sync = shared.sync;
    // A folder chosen for the console's saves (Settings › Saves) comes before both, with save
    // sync's notes in the program's own folder. The Vita's saves are on Vita3K's memory card,
    // in its data folder, and stay there.
    const QString chosen_saves = key == QStringLiteral("psvita") ? QString() : play_settings.Raw(QStringLiteral("saves.folder"), key);
    if (!chosen_saves.isEmpty()) {
        out.saves = QDir::toNativeSeparators(chosen_saves);
        out.sync.clear();
    }
    return out;
}

bool MainWindow::StartSession(Loaded* entry, QString& error) {
    // The core is started (its init) with its folders in the program's: once, whether a game of
    // it is played or only its files are looked at (a libretro-made core tells a disc only then).
    const reader_core_info& info = *entry->core.info;
    entry->session = std::make_unique<CoreSession>(entry->core);
    const ConsoleFolders folders = FoldersOf(QString::fromUtf8(info.key), QString::fromUtf8(info.app_key));
    for (const QString& made : {folders.data, folders.saves, folders.states, folders.system}) {
        QDir().mkpath(made);
    }
    if (!folders.program.isEmpty()) {
        qInfo("%s: the saves and system files of %s: %s, %s", info.key, info.app_name, qPrintable(folders.saves),
              qPrintable(folders.system));
    }
    const QByteArray data = folders.data.toUtf8(), saves = folders.saves.toUtf8(), states = folders.states.toUtf8(),
                     system = folders.system.toUtf8();
    system_folders[QString::fromUtf8(info.key)] = folders.system;
    reader_core_paths paths{sizeof(reader_core_paths), data.constData(), saves.constData(), states.constData(),
                            system.constData()};
    std::string why;
    if (!entry->session->Start(paths, why)) {
        error = QString::fromStdString(why);
        entry->session.reset();
        return false;
    }
#ifndef READER_NO_SAVE_SYNC
    AttachSaveSync(entry);
#endif
    entry->session->SetPlaySink([this](const int16_t* samples, size_t frames, uint32_t rate) {
        PlaySound(samples, frames, rate);
    });
    entry->session->SetPadSource([this](uint32_t port, reader_core_pad& state) {
        if (port >= MaxPorts) {
            return;
        }
        std::scoped_lock lock{pads_mutex};
        state = gamepads[port];
        if (port == 0) { // the keyboard and the Steam Controller are the first controller's
            state.buttons |= screen->KeyButtons();
            state.connected = 1;
        }
    });
    entry->session->SetRumbleCallback([this](uint32_t port, uint16_t strong, uint16_t weak) {
        ReaderUi::PostToGui([this, port, strong, weak] { Rumble(port, strong, weak); });
    });
    entry->session->SetDiscCallback([](int32_t index, int32_t result) {
        ReaderUi::PostToGui([index, result] {
            ReaderUi::Notify(result != 0    ? QStringLiteral("Couldn't change disc")
                             : index < 0    ? QStringLiteral("Disc tray open")
                                            : QStringLiteral("Disc %1 inserted").arg(index + 1));
        });
    });
    // A core's message for the player (RetroAchievements' unlocks), where the game is shown.
    entry->session->SetNotifyCallback([this](const std::string& title, const std::string& text) {
        ReaderUi::PostToGui([this, line = QString::fromStdString(title.empty() ? text : text.empty() ? title : title + " · " + text)] {
            // A game that has ended (or never started) is on its way back to the page.
            const bool game_shown = pages->currentWidget() == screen && current != nullptr && !current->session->Ended();
            game_shown ? ReaderUi::Notify(line) : home->Notify(line);
        });
    });
    entry->session->SetStateCallback([this](uint32_t what, int32_t slot, int32_t result, const std::string& message) {
        ReaderUi::PostToGui([this, what, slot, result, why = QString::fromStdString(message)] {
            if (what == 1 && slot == chosen_slot) {
                // The state chosen on the Saves page: asked again while the core refuses it.
                if (result != 0 && --chosen_tries > 0) {
                    qInfo("state %d not loaded yet%s, asked again", slot, why.isEmpty() ? "" : qPrintable(QStringLiteral(": ") + why));
                    QTimer::singleShot(700, this, [this, started = playing] {
                        if (playing == started) {
                            LoadChosenState();
                        }
                    });
                    return;
                }
                chosen_slot = -1;
                chosen_saved = 0;
                if (result != 0 && slot == ResumeSlot) {
                    ReaderUi::Notify(QStringLiteral("Couldn't load the resume state") + (why.isEmpty() ? QString() : QStringLiteral(": ") + why));
                }
            }
            if (what == 1 && slot == ResumeSlot && result != 0) {
                ReaderUi::ReaderSession::Instance().ExpectState({}); // the next state loaded is another one
            }
            if (slot == Scenes::Slot) {
                if (what == 0) {
                    SceneSaved(result == 0, why);
                } else {
                    Scenes::Clear(console_folder + QStringLiteral("/states"));
                    if (result != 0) {
                        ReaderUi::Notify(QStringLiteral("Couldn't open the scene") + (why.isEmpty() ? QString() : QStringLiteral(": ") + why));
                    }
                }
                return;
            }
            if (slot == Scenes::ChoiceSlot || slot == Scenes::PlaceSlot) {
                ChoiceStateDone(what == 0, slot, result == 0, why);
                return;
            }
            if (what == 0) {
                PictureDone(slot, result == 0);
            }
            if (slot == ResumeSlot) {
                if (what == 0 && result != 0) {
                    resume_why = why;
                }
                qInfo("resume: the state was %s%s%s", result != 0 ? "not " : "", what == 0 ? "saved" : "loaded",
                      why.isEmpty() ? "" : qPrintable(QStringLiteral(": ") + why));
                if (what == 0 && resume_saved) {
                    resume_saved(result == 0);
                } else if (what == 1 && result == 0) {
                    ReaderUi::Notify(QStringLiteral("Resumed"));
                }
                return;
            }
            if (result == 0) {
                ReaderUi::Notify(what == 0 ? QStringLiteral("Saved to slot %1").arg(slot)
                                           : QStringLiteral("Loaded slot %1").arg(slot));
            } else {
                ReaderUi::Notify((what == 0 ? QStringLiteral("Couldn't save to slot %1") : QStringLiteral("Couldn't load slot %1"))
                                     .arg(slot) +
                                 (why.isEmpty() ? QString() : QStringLiteral(": ") + why));
            }
        });
    });
    return true;
}

#ifndef READER_NO_SAVE_SYNC
namespace {

/// The PC engine cores whose games are synced here, with their saves folders: the "pc" naming's
/// games (SaveSync::Pc::EngineGames).
std::vector<std::pair<std::string, std::filesystem::path>> g_engine_saves;

bool SyncedEngineCore(const std::string& key) {
    return SaveSync::Pc::IsEngineCore(key);
}

/// The games of `g_engine_saves` that are synced here.
std::vector<SaveSync::Pc::GameSaves> SyncedEngineGames(std::string_view core = {}, std::string_view id = {},
                                                       const std::filesystem::path& folder = {}) {
    return SaveSync::Pc::BothWays(SaveSync::Pc::EngineGameSaves(g_engine_saves, core, id, folder));
}

} // namespace

void MainWindow::StartSaveSync(const CoreManifest& manifest) {
    const std::string core_key = manifest.key.toStdString();
    // A PC engine core's games are synced as the PC games they are, through the console "pc".
    const bool engine = SyncedEngineCore(core_key);
    const std::string key = engine ? std::string{"pc"} : core_key;
    if ((manifest.features & READER_CORE_HAS_SAVE_SYNC) == 0 || !SaveSync::Host::HasNaming(key)) {
        return;
    }
    if (engine) {
        const QString saves = FoldersOf(manifest.key, manifest.app).saves;
        QDir().mkpath(saves);
        // Two cores of one engine (System 4's) share a saves folder: listed once.
        const std::pair<std::string, std::filesystem::path> place{core_key, saves.toStdU16String()};
        if (std::find(g_engine_saves.begin(), g_engine_saves.end(), place) == g_engine_saves.end()) {
            g_engine_saves.push_back(place);
        }
        SaveSync::Pc::SetGames(SyncedEngineGames());
        if (SaveSync::Host::Of(key) != nullptr) {
            return;
        }
        const QString data = ProgramFolder() + QStringLiteral("/save-sync/pc");
        QDir().mkpath(data);
        if (!sync_folders.contains(data)) {
            sync_folders.append(data);
        }
        std::vector<std::string> settings_from;
        for (const char* other : {"ps1", "ps2", "psp", "dc", "3ds", "psvita"}) {
            settings_from.push_back(QDir::toNativeSeparators(ProgramFolder() + QStringLiteral("/save-sync/") + QLatin1String(other)).toStdString());
        }
        SaveSync::Host::StartConsole(
            key, QDir::toNativeSeparators(saves).toStdString(), QDir::toNativeSeparators(data).toStdString(), settings_from,
            [this](const std::string& text) {
                QMetaObject::invokeMethod(this, [this, line = QString::fromStdString(text)] {
                    pages->currentWidget() == screen ? ReaderUi::Notify(line) : home->Notify(line);
                }, Qt::QueuedConnection);
            },
            QSysInfo::machineHostName().toStdString());
        qInfo("pc: save sync's notes in %s, for the %s core's games", qPrintable(data), core_key.c_str());
        return;
    }
    const ConsoleFolders folders = FoldersOf(manifest.key, manifest.app);
    const QString& saves = folders.saves;
    // Save sync's own folder for the console: the app's, where the core keeps the app's saves
    // (both go on from the same notes on which version each save is), else the program's.
    const QString own = ProgramFolder() + QStringLiteral("/save-sync/") + manifest.key;
    const QString data = !folders.sync.isEmpty() ? folders.sync : own;
    QDir().mkpath(data);
    if (!sync_folders.contains(data)) {
        sync_folders.append(data);
    }
    // A console with no settings yet takes another's: the program's other consoles', then the
    // reader apps' (the first set up gives them).
    std::vector<std::string> settings_from;
    for (const char* other : {"ps1", "ps2", "psp", "dc", "3ds", "psvita"}) {
        const QString folder = ProgramFolder() + QStringLiteral("/save-sync/") + QLatin1String(other);
        if (folder != data) {
            settings_from.push_back(QDir::toNativeSeparators(folder).toStdString());
        }
    }
    for (const App& app : Load(SharedFolder()).apps) {
        for (const char* other : {"ps1", "ps2", "psp"}) {
            const QString folder = AppFolders::Of(QLatin1String(other), app.program).sync;
            if (!folder.isEmpty() && folder != data && QFileInfo(folder).isDir()) {
                settings_from.push_back(QDir::toNativeSeparators(folder).toStdString());
            }
        }
    }
    if (manifest.key == QStringLiteral("psp")) {
        RepairPspSaves();
    }
    const QString savedata = SavedataOf(manifest.key, saves);
    QDir().mkpath(savedata);
    // Save sync's notes say which version each save in the folder is. They are true of one
    // folder: after another save folder was chosen (and its saves not copied, or others found
    // there) the notes would call a save a known version that is another, and a save could be
    // sent over a newer one of the service. The notes name the folder they were made for, and
    // are set aside when it is another: every save there is then compared anew, and one that
    // differs from the service's is asked about.
    {
        const QString made_for = QDir(savedata).canonicalPath();
        const QString marker = data + QStringLiteral("/saves-folder.txt");
        QString noted;
        if (QFile in(marker); in.open(QIODevice::ReadOnly)) {
            noted = QString::fromUtf8(in.readAll()).trimmed();
        }
        if (!noted.isEmpty() && noted != made_for && QFileInfo::exists(data + QStringLiteral("/state.json"))) {
            const QString aside = data + QStringLiteral("/state.before-%1.json").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
            if (QFile::rename(data + QStringLiteral("/state.json"), aside)) {
                qInfo("%s: the save folder changed (%s, was %s): save sync's notes set aside as %s", key.c_str(), qPrintable(made_for),
                      qPrintable(noted), qPrintable(aside));
            }
        }
        if (noted != made_for) {
            JsonFile::WriteBytes(marker, made_for.toUtf8());
        }
    }
    SaveSync::Host::StartConsole(
        key, QDir::toNativeSeparators(savedata).toStdString(), QDir::toNativeSeparators(data).toStdString(), settings_from,
        [this](const std::string& text) {
            QMetaObject::invokeMethod(this, [this, line = QString::fromStdString(text)] {
                pages->currentWidget() == screen ? ReaderUi::Notify(line) : home->Notify(line);
            }, Qt::QueuedConnection);
        },
        QSysInfo::machineHostName().toStdString());
    qInfo("%s: save sync's notes in %s", key.c_str(), qPrintable(data));
}

void MainWindow::AttachSaveSync(Loaded* entry) {
    const std::string core_key = entry->core.info->key;
    const bool engine = SyncedEngineCore(core_key);
    const std::string key = engine ? std::string{"pc"} : core_key;
    if (SaveSync::Host::Of(key) == nullptr) {
        return; // save sync was not started for this console (StartSaveSync)
    }
    // The core's moments: before the game opens its saves (waited for: the newest is fetched
    // meanwhile), each change of one, the game's end (a last send). A PC engine core's game is
    // named by its title record, and its folder is the one the core gives.
    entry->session->SetSavesOpeningCallback([key, engine, core_key](const CoreSession::SavesOpening& opening) {
        std::string game = opening.game_id;
        std::string title = opening.title;
        if (engine) {
            const SaveSync::Pc::EngineGame* known = SaveSync::Pc::EngineGameOf(core_key, opening.game_id);
            if (known == nullptr || known->receive_only) {
                return 0; // a game that is not synced here: its saves stay as they are
            }
            const std::string folder = opening.locations.empty() ? std::string{} : opening.locations.front().path;
            SaveSync::Pc::SetGames(SyncedEngineGames(core_key, opening.game_id,
                                                     std::filesystem::path(std::u8string(folder.begin(), folder.end()))));
            game = known->key;
            title = known->name;
        }
        if (SaveSync::ConsoleHost* host = SaveSync::Host::Of(key)) {
            host->GameStarting(game, title);
        }
        return 0;
    });
    entry->session->SetSavesWrittenCallback([key](const std::string&, const std::string&, uint32_t) {
        if (SaveSync::ConsoleHost* host = SaveSync::Host::Of(key)) {
            host->NoteSaved(); // the emulator's own writes too: every byte that changed is sent
        }
    });
    entry->session->SetStopListener([key] {
        if (SaveSync::ConsoleHost* host = SaveSync::Host::Of(key)) {
            host->GameStopped();
        }
    });
}

void MainWindow::OpenSaveSync() {
    // One Save sync window: the settings window's, with the pairing link and the conflicts.
    OpenSettings(QStringLiteral("Save sync"));
}

bool MainWindow::UsePairing(const QString& link, QString& error) {
    OpenSettings(QStringLiteral("Save sync"));
    return settings_window && settings_window->UsePairing(link, &error);
}
#endif

#ifndef HOME_PUBLIC
void MainWindow::CheckUpdate(bool say) {
    Home::Updater::Check(this, Home::Services::Of(QStringLiteral("files")), [this, say](const Home::Updater::Offer& offer, const QString& error) {
        update_offer = offer;
        update_said = !error.isEmpty() ? QStringLiteral("UNKNOWN")
                      : offer.IsNone() ? QStringLiteral("UP TO DATE")
                                       : QStringLiteral("UPDATE AVAILABLE");
        if (!offer.IsNone()) {
            // Said once on the page, whoever asked: what changed, where the index says it.
            home->Say(offer.changes.isEmpty() ? QStringLiteral("Update available")
                                              : QStringLiteral("Update available: %1").arg(offer.changes));
        } else if (say) {
            home->Say(error.isEmpty() ? QStringLiteral("Furoshiki is up to date") : QStringLiteral("Couldn't check for updates: %1").arg(error));
        }
        home->Refresh();
    });
}
#else
void MainWindow::CheckUpdate(bool say) {
    Home::ReleaseNotice::Check(this, !say, [this, say](const Home::ReleaseNotice::Release& newer, const QString& error) {
        update_said = !error.isEmpty() ? QStringLiteral("UNKNOWN") : QStringLiteral("UP TO DATE");
        if (!newer.IsNone()) {
            if (say || Home::ReleaseNotice::TellOnce(newer)) {
                home->Say(QStringLiteral("Furoshiki %1 is available. Open Settings › About to download it").arg(newer.version));
            }
        } else if (say) {
            home->Say(error.isEmpty() ? QStringLiteral("Furoshiki is up to date") : QStringLiteral("Couldn't check for updates: %1").arg(error));
        }
        home->Redraw();
    });
}
#endif

void MainWindow::AskHomeServer(bool say) {
#ifndef READER_NO_SAVE_SYNC
    QStringList addresses;
    QString code;
    PairedService(&addresses, &code);
    if (addresses.isEmpty() || code.isEmpty()) {
        if (say) {
            home->Say(QStringLiteral("Not paired. Pair this computer in Save sync first"));
        }
        return;
    }
    // Which device read each game last, for the stage, comes from the same /v1/stats record as
    // the other devices' statistics (TakeOthersStats, six seconds after the start): asked once
    // for both. The settings' row asks for it again.
    if (say) {
        TakeOthersStats();
    }
    Home::Services::AskPaired(this, addresses, code, [this, say](int count) {
        if (say) {
            home->Say(count < 0 ? QStringLiteral("Couldn't reach the save sync service")
                                : count == 0 ? QStringLiteral("No services found")
                                             : QStringLiteral("%1 services known").arg(count));
        }
        if (count > 0) {
            home->Refresh();
        }
        // With the Files page known: whether it has another build of this program.
        if (!say && !Home::Services::Of(QStringLiteral("files")).isEmpty()) {
            CheckUpdate(false);
        }
    });
#else
    Q_UNUSED(say);
#endif
}

void MainWindow::ShowSettingsPages() {
    if (current != nullptr && pages->currentWidget() == screen) {
        // Over the game, which stands still meanwhile; leaving the pages goes back to it.
        ReaderUi::ProgramPaused(true);
        ReaderUi::SetScreenShown(false);
        pages->setCurrentWidget(home);
        home->SetPlaying(false);
        home->setFocus();
        home->OpenPages([this, previous_shape = picture_settings, fit = home->Sizing().AutomaticFit()] {
            const QString menu_row = std::exchange(menu_return_row, QString());
            anki_from_menu = false;
            if (current == nullptr) {
                return;
            }
            pages->setCurrentWidget(screen);
            home->SetPlaying(true);
            ReaderUi::SetScreenShown(true);
            screen->setFocus();
            // The core may not draw the new aspect until the settings pages close.
            if (previous_shape != picture_settings || fit != home->Sizing().AutomaticFit()) {
                home->Sizing().AspectChanged();
            }
            if (menu_row.isEmpty()) {
                ReaderUi::ProgramPaused(false);
                return;
            }
            // Opened from the Game menu: the menu again at the row it was opened from, the game
            // still paused, over the picture the menu took when it first opened.
            menu_reopening = true;
            OpenMenu(menu_row);
            menu_reopening = false;
        });
    } else {
        home->OpenPages();
    }
}

void MainWindow::OpenAnkiFromMenu(int tries) {
    if (current == nullptr || pages->currentWidget() != home || menu_return_row.isEmpty()) {
        return; // the pages were left meanwhile
    }
    // The box takes the pages' look, which they are given when first drawn: a game started
    // with --play may not have drawn them yet.
    if (anki_box && anki_box->Open()) {
        anki_from_menu = true;
        return;
    }
    if (tries > 0) {
        QTimer::singleShot(50, this, [this, tries] { OpenAnkiFromMenu(tries - 1); });
        return;
    }
    ReaderUi::RunAnkiSetupDialog(this);
    home->LeavePagesForGame();
}

PopupStyle::Layer MainWindow::PopupPageLayer() const {
    const bool running = game_open;
    return PopupStyle::PageLayer(play_settings, popup_folder, running ? QString::fromUtf8(current->core.info->key) : QString(),
                                 running ? playing_id : QString());
}

QString MainWindow::PopupPageKey(const QString& row) const {
    if (row == QStringLiteral("Popup theme")) {
        return QStringLiteral("popup.theme");
    }
    if (row == QStringLiteral("How solid")) {
        return QStringLiteral("popup.opacity");
    }
    if (row == QStringLiteral("Corner radius")) {
        return QStringLiteral("popup.radius");
    }
    if (row == QStringLiteral("Text size")) {
        // The reader's own setting, unless a console or a game has its own text size.
        const PopupStyle::Layer layer = PopupPageLayer();
        return play_settings.IsSet(QStringLiteral("popup.scale"), layer.console, layer.game) ? QStringLiteral("popup.scale") : QString();
    }
    for (const PlaySetting& ps : PopupStyle::Settings(popup_folder)) {
        if (ps.label == row) {
            return ps.key;
        }
    }
    return {};
}

QString MainWindow::LocalAudioSaid(const QString& path) {
    if (path.isEmpty()) {
        return QStringLiteral("OFF");
    }
    // Counted once for each file and change: the row is drawn every frame, and the add-on's
    // file can hold hundreds of thousands of recordings.
    static QString counted_path;
    static QDateTime counted_time;
    static qint64 counted = -1;
    const QFileInfo info(path);
    if (path != counted_path || info.lastModified() != counted_time) {
        counted_path = path;
        counted_time = info.lastModified();
        counted = ReaderApp::WordAudio::LocalCount(path);
    }
    if (counted < 0) {
        return QStringLiteral("%1 · CAN'T BE READ").arg(info.fileName());
    }
    return QStringLiteral("%1 · %2 RECORDINGS").arg(info.fileName(), QLocale(QLocale::English).toString(counted));
}

void MainWindow::ChooseLocalAudio() {
    auto& settings = ReaderUi::ReaderSession::Instance().Settings();
    const QString now = settings.WordAudioLocal();
    const auto choose = [this] {
        auto& reader = ReaderUi::ReaderSession::Instance().Settings();
        const QString was = reader.WordAudioLocal();
        const QString file = QFileDialog::getOpenFileName(
            this, QStringLiteral("Choose offline word audio"),
            was.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : QFileInfo(was).path(),
            QStringLiteral("Local Audio Server files (android.db entries.db *.db);;All files (*)"));
        if (file.isEmpty()) {
            return;
        }
        const qint64 count = ReaderApp::WordAudio::LocalCount(file);
        if (count < 0) {
            home->Say(QStringLiteral("Couldn't read %1. Choose the android.db or entries.db of the Local Audio Server add-on for Anki")
                          .arg(QFileInfo(file).fileName()));
            return;
        }
        reader.SetValue(ReaderApp::ReaderSettings::KeyWordAudioLocal, QDir::toNativeSeparators(file));
        reader.Sync();
        ReaderUi::ReaderSession::Instance().OnSettingsChanged();
        home->Say(QStringLiteral("Offline word audio on: %1 recordings").arg(QLocale(QLocale::English).toString(count)));
    };
    if (now.isEmpty()) {
        choose();
        return;
    }
    home->Choose(QStringLiteral("Offline word audio"), {QStringLiteral("Choose file…"), QStringLiteral("Turn off")}, [this, choose](int index) {
        if (index == 0) {
            QTimer::singleShot(0, this, choose);
        } else if (index == 1) {
            auto& reader = ReaderUi::ReaderSession::Instance().Settings();
            reader.SetValue(ReaderApp::ReaderSettings::KeyWordAudioLocal, QString());
            reader.Sync();
            ReaderUi::ReaderSession::Instance().OnSettingsChanged();
            home->Say(QStringLiteral("Offline word audio off"));
            }
    });
}

void MainWindow::OpenSettings(const QString& tab) {
    if (tab == QStringLiteral("Popup")) {
        OpenPopupEditor();
        return;
    }
    if (tab.isEmpty()) {
        // The settings are the shelf's pages; a tab named is one of the few editors they open.
        ShowSettingsPages();
        return;
    }
#ifndef READER_NO_SAVE_SYNC
    if (!settings_window) {
        SettingsWindow::Hooks hooks;
        hooks.sync_folders = [this] { return sync_folders; };
        settings_window = new SettingsWindow(this, play_settings, home, std::move(hooks));
        settings_window->setAttribute(Qt::WA_DeleteOnClose);
    } else {
        settings_window->Refresh();
    }
    settings_window->ShowTab(tab);
    settings_window->show();
    settings_window->raise();
    settings_window->activateWindow();
#endif
}

void MainWindow::AskAnkiDecks(const QString& make, std::function<void(const QStringList&, const QString&)> then) {
    const ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
    const QString url = settings.AnkiConnectUrl().split(QRegularExpression(QStringLiteral("[\\s,;]+")), Qt::SkipEmptyParts).value(0);
    const bool off = settings.AnkiTransport() != QStringLiteral("ankiconnect") || url.isEmpty();
    if (off) {
        then({}, QStringLiteral("Set up Anki first"));
        return;
    }
    // The window may be gone before a slow Anki answers: posted through the application.
    QThread* thread = QThread::create([self = QPointer<MainWindow>(this), url, key = settings.AnkiConnectKey(), make, then = std::move(then)] {
        QStringList decks;
        QString problem;
        try {
            ReaderApp::AnkiConnectClient anki(url, key, 4000, 15000);
            if (make.isEmpty()) {
                decks = anki.DeckNames();
            } else {
                anki.CreateDeck(make);
            }
        } catch (const ReaderApp::AnkiError& error) {
            problem = error.Message();
        }
        if (QCoreApplication* const app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [self, then, decks, problem] {
                if (self) {
                    then(decks, problem);
                }
            }, Qt::QueuedConnection);
        }
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void MainWindow::AddPopupSettings() {
    // Popup settings live on Settings › Popup globally, not per-console under Consoles.
    for (PlayConsole& console : consoles) {
        console.settings.erase(std::remove_if(console.settings.begin(), console.settings.end(),
                                              [](const PlaySetting& setting) {
                                                  return setting.key.startsWith(QStringLiteral("popup."));
                                              }),
                               console.settings.end());
    }
}

void MainWindow::SetUpCrt() {
    crt_menus = new Home::CrtMenus(home);
    home->setGraphicsEffect(crt_menus);
    home->over_frame_ms = [this] { return crt_menus ? crt_menus->FrameMs() : 0.0; };
    crt_page = new Home::CrtPage(home, play_settings);
    crt_menus->clear = [this] {
        // The page's own preview, while the filter is what it shows.
        // The popup's editor shows a game's picture too, which has the filter over a game alone.
        return crt_page && crt_page->IsOpen() ? crt_page->PreviewArea() : popup_editor && popup_editor->IsOpen() ? popup_editor->PreviewArea() : QRect();
    };
    crt_page->sound = [this](int which) { home->PlayPageSound(which); };
    crt_page->changed = [this] {
        ReaderCrtPage::Load(ReaderUi::ReaderSession::Instance().Settings());
        ApplyCrtMenus();
    };
    crt_page->in_menus = [] { return QSettings().value(QStringLiteral("crt_in_menus"), false).toBool(); };
    crt_page->set_in_menus = [this](bool on) {
        QSettings().setValue(QStringLiteral("crt_in_menus"), on);
        ApplyCrtMenus();
    };
    crt_page->closed = [this] {
        home->setFocus();
        home->update();
        ApplyCrtMenus();
    };
    crt_shots = new Home::Art::PreviewShots(SharedFolder(), this);
    connect(crt_shots, &Home::Art::PreviewShots::Changed, this, [this] {
        if (crt_page && crt_page->IsOpen()) {
            crt_page->SourceChanged();
        }
        if (popup_editor && popup_editor->IsOpen()) {
            popup_editor->SourceChanged();
        }
    });
    crt_page->another = [this](const Home::CrtPage::Target& target) {
        crt_shots->Another(target.console.isEmpty() ? QString() : Home::Art::PlatformOfConsole(target.console), home->PreviewGames());
    };
    crt_page->nsfw = &Home::Art::PreviewShots::Nsfw;
    crt_page->set_nsfw = [this](bool on) { crt_shots->SetNsfw(on); };
    crt_page->source_of = [this](const Home::CrtPage::Target& target) { return CrtPreview(target); };
    home->SetSubRows(QStringLiteral("CRT picture"), {[this] {
        QList<HomeWindow::SubRow> rows;
        for (const Home::CrtPage::Target& target : CrtTargets()) {
            // Its own screen, or the one it takes from the layers under it.
            const QString own = play_settings.IsSet(CrtLayers::Key, target.console, target.game)
                                    ? play_settings.Raw(CrtLayers::Key, target.console, target.game) : QString();
            rows.append({target.name, CrtLayers::ScreenName(play_settings, target.console, target.game),
                         target.console.isEmpty() || CrtLayers::Parse(own).contains(QStringLiteral("screen"))});
        }
        return rows;
    }, [this](int row) { OpenCrtPage(row); }, {}});
    // Once the window is there: its display and its pointer's events are then known.
    QTimer::singleShot(0, this, [this] { ApplyCrtMenus(); });
}

void MainWindow::ApplyCrtMenus() {
    if (!crt_menus) {
        return;
    }
    Reader::Crt::Values values = CrtLayers::ForCrt(CrtLayers::Resolved(play_settings, {}));
    if (!QSettings().value(QStringLiteral("crt_in_menus"), false).toBool()) {
        values[Reader::Crt::kScreen] = Reader::Crt::ScreenOff;
    }
    crt_menus->SetValues(values);
}

QList<Home::CrtPage::Target> MainWindow::CrtTargets() const {
    QList<Home::CrtPage::Target> targets{{QStringLiteral("All consoles"), {}, {}}};
    for (const PlayConsole& console : std::as_const(consoles)) {
        if (CrtLayers::Takes(console.key)) {
            targets.append({console.name, console.key, {}});
        }
    }
    if (current != nullptr && !playing_id.isEmpty()) {
        if (const QString key = QString::fromUtf8(current->core.info->key); CrtLayers::Takes(key)) {
            const QString title = ProfileTitle(playing_id);
            targets.append({title.isEmpty() ? playing_id : title, key, playing_id});
        }
    }
    return targets;
}

void MainWindow::OpenCrtPage(int at) {
    const QList<Home::CrtPage::Target> targets = CrtTargets();
    const bool over_game = current != nullptr && CrtLayers::Takes(QString::fromUtf8(current->core.info->key));
    if (at < 0 && over_game) {
        // Over a game, the settings its picture comes from now.
        const CrtLayers::Layer layer = CrtLayers::Target(play_settings, QString::fromUtf8(current->core.info->key), playing_id);
        for (int i = 0; i < targets.size(); ++i) {
            if (targets[i].console == layer.console && targets[i].game == layer.game) {
                at = i;
            }
        }
    }
    at = std::max(at, 0);
    crt_game_picture = QImage();
    crt_shots->Opened();
    crt_page->SetHdrDisplay(Home::HdrDisplayOf(this).on);
    if (!crt_page->Open(targets, at)) {
        home->PlayPageSound(3);
        return;
    }
    home->PlayPageSound(1);
    if (over_game) {
        // The game's own picture as it stands, without the filter.
        ReaderUi::GrabPicture(1920, [this](const QImage& picture) {
            crt_game_picture = picture;
            if (crt_page && crt_page->IsOpen()) {
                crt_page->SourceChanged();
            }
        });
    }
}

Home::CrtPage::Source MainWindow::CrtPreview(const Home::CrtPage::Target& target) const {
    const auto of = [](const QImage& picture, const QString& platform) {
        const Home::Art::PreviewPlatform how = Home::Art::PreviewPlatformOf(platform);
        const double shape = picture.height() > 0 ? picture.width() / static_cast<double>(picture.height()) : 4.0 / 3.0;
        // A home console's pixels are not square: its picture is a television's. A handheld's are.
        Home::CrtPage::Source out;
        out.picture = picture;
        out.aspect = how.square || shape > 1.6 ? shape : 4.0 / 3.0;
        out.lines = how.lines;
        return out;
    };
    const QString playing_on = current != nullptr ? QString::fromUtf8(current->core.info->key) : QString();
    if (!crt_game_picture.isNull() && (target.console.isEmpty() || target.console == playing_on)) {
        return of(crt_game_picture, Home::Art::PlatformOfConsole(playing_on));
    }
    const Home::Art::PreviewShots::Shot shot =
        crt_shots->Of(target.console.isEmpty() ? QString() : Home::Art::PlatformOfConsole(target.console), home->PreviewGames());
    Home::CrtPage::Source out = shot.picture.isNull() ? Home::CrtPage::Source() : of(shot.picture, shot.platform);
    out.screenshots = Home::Art::LoadSources().vndb;
    out.loading = shot.loading;
    out.failed = shot.failed;
    return out;
}

void MainWindow::SetUpPopupEditor() {
    // A style's own colours, for what is changed on it (popup_custom.h).
    PopupCustom::StyleSheet() = [](const QString& style) {
        return style == QStringLiteral("console") ? ReaderUi::LookupPopup::ConsoleStyle() : ReaderUi::LookupPopup::ThemeStyle(style);
    };
    popup_editor = new Home::PopupEditor(home, play_settings, popup_folder);
    popup_editor->sound = [this](int which) { home->PlayPageSound(which); };
    popup_editor->source_of = [this](const Home::CrtPage::Target& target) { return CrtPreview(target); };
    popup_editor->another = crt_page->another;
    popup_editor->nsfw = crt_page->nsfw;
    popup_editor->set_nsfw = crt_page->set_nsfw;
    popup_editor->changed = [this] { PopupSettingsChanged(); };
    popup_editor->pad_keys = [this] { return PopupKeys(pad_names, true, say_pad_button); };
    popup_editor->try_words = [this](bool inside, bool opened) {
        const QString enter = (inside ? QStringLiteral("%1: back to text") : QStringLiteral("%1: enter popup")).arg(pad_names.r3);
        return opened   ? enter + QStringLiteral(" · %1: collapse").arg(pad_names.south)
               : inside ? enter
                        : enter + QStringLiteral(" · %1: back to settings").arg(pad_names.south);
    };
    popup_editor->closed = [this] {
        home->setFocus();
        PlacePopupPreview(popup_preview_place);
        home->update();
        ApplyCrtMenus();
    };
}

void MainWindow::PopupSettingsChanged() {
    AddPopupSettings(); // the designs there are now, as choices
    home->SettingsChanged();
    ReaderUi::ReaderSession::Instance().OnSettingsChanged();
}

void MainWindow::OpenPopupEditor() {
    if (!popup_editor) {
        return;
    }
    QList<Home::CrtPage::Target> targets{{QStringLiteral("All consoles"), {}, {}}};
    for (const PlayConsole& console : std::as_const(consoles)) {
        targets.append({console.name, console.key, {}});
    }
    if (current != nullptr && !playing_id.isEmpty()) {
        const QString title = ProfileTitle(playing_id);
        targets.append({title.isEmpty() ? playing_id : title, QString::fromUtf8(current->core.info->key), playing_id});
    }
    // At the settings the Popup page changes too.
    const PopupStyle::Layer layer = PopupPageLayer();
    int at = 0;
    for (int i = 0; i < targets.size(); ++i) {
        if (targets[i].console == layer.console && targets[i].game == layer.game) {
            at = i;
        }
    }
    crt_game_picture = QImage();
    crt_shots->Opened();
    if (popup_preview != nullptr) {
        // An engine's view stands over everything drawn in the window.
        popup_preview->hide();
        popup_preview_timer->stop();
    }
    if (!popup_editor->Open(targets, at)) {
        PlacePopupPreview(popup_preview_place);
        home->PlayPageSound(3);
        return;
    }
    home->PlayPageSound(1);
    ApplyCrtMenus();
    if (current != nullptr) {
        // The game's own picture as it stands: its own text to point at.
        ReaderUi::GrabPicture(1920, [this](const QImage& picture) {
            crt_game_picture = picture;
            if (popup_editor && popup_editor->IsOpen()) {
                popup_editor->SourceChanged();
            }
        });
    }
}

void MainWindow::ExportPopupStyle() {
    QTimer::singleShot(0, this, [this] {
        const QString file = QFileDialog::getSaveFileName(
            this, QStringLiteral("Export style"),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/popup-style.json"),
            QStringLiteral("Popup style (*.json)"));
        if (file.isEmpty()) {
            return;
        }
        if (Home::PopupDesign::IsDesignFile(file)) {
            home->Say(QStringLiteral("Furoshiki uses %1. Choose another name").arg(QFileInfo(file).fileName()));
            return;
        }
        const PopupStyle::Layer layer = PopupPageLayer();
        const auto& settings = ReaderUi::ReaderSession::Instance().Settings();
        const QJsonObject style = PopupStyle::Export(play_settings, popup_folder, layer.console, layer.game,
                                                     [&settings](const QString& key) { return settings.Value(key).toString(); });
        const bool kept = JsonFile::Write(file, style);
        home->Say(kept ? QStringLiteral("Style exported to %1").arg(QFileInfo(file).fileName())
                       : QStringLiteral("Couldn't save %1. Check that the folder can be written to").arg(QFileInfo(file).fileName()));
    });
}

void MainWindow::ImportPopupStyle() {
    QTimer::singleShot(0, this, [this] {
        const QString file =
            QFileDialog::getOpenFileName(this, QStringLiteral("Import style"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                                         QStringLiteral("Popup style (*.json)"));
        if (file.isEmpty()) {
            return;
        }
        const QJsonObject style = JsonFile::Read(file);
        const PopupStyle::Layer layer = PopupPageLayer();
        const QString failed = PopupStyle::Import(style, play_settings, popup_folder,
                                                  QFileInfo(file).completeBaseName().remove(QStringLiteral("-popup-style")), layer.console, layer.game);
        if (!failed.isEmpty()) {
            home->Say(QStringLiteral("Couldn't import the style: %1").arg(failed));
            return;
        }
        PopupSettingsChanged();
        ShowPopupPreview();
        home->Say(QStringLiteral("Style imported"));
    });
}

void MainWindow::EditPopupText(const QString& key, const QString& title, const QString& hint, const QString& example) {
    const PopupStyle::Layer layer = PopupPageLayer();
    Home::AskCard::Question ask;
    ask.title = title;
    ask.field = Home::AskCard::Field::Lines;
    ask.text = PopupStyle::Resolved(play_settings, key, layer);
    ask.placeholder = example;
    ask.hint = hint;
    Home::AskCard::Open(home, ask, [this, key, layer](const QString& text) {
        play_settings.Set(key, text.trimmed().isEmpty() ? QString() : text, layer.console, layer.game);
        play_settings.Save();
        PopupSettingsChanged();
        home->Refresh();
    });
}

int MainWindow::PopupOpacity() const {
    // What the popup is drawn with: unset is 80 % (PopupStyle::LookOf).
    const QString raw = PopupStyle::Resolved(play_settings, QStringLiteral("popup.opacity"), PopupPageLayer());
    return raw.isEmpty() ? 80 : std::clamp(raw.toInt(), 0, 100);
}

void MainWindow::SetPopupOpacity(int per_cent) {
    const PopupStyle::Layer layer = PopupPageLayer();
    play_settings.Set(QStringLiteral("popup.opacity"), QString::number(per_cent), layer.console, layer.game);
    play_settings.Save();
    ApplyPlaySettings(playing_id);
    ShowPopupPreview();
}

void MainWindow::Tell(const QString& text) {
    if (pages->currentWidget() == home) {
        home->Say(text);
    } else {
        ReaderUi::Notify(text);
    }
}

QMap<QString, QString> MainWindow::StartValues() const {
    QMap<QString, QString> values;
    if (current == nullptr) {
        return values;
    }
    const QString key = QString::fromUtf8(current->core.info->key);
    for (const PlayConsole& console : std::as_const(consoles)) {
        if (console.key == key) {
            for (const PlaySetting& setting : console.settings) {
                if (setting.at_start) {
                    values.insert(setting.key, play_settings.Value(setting, key, playing_id).value);
                }
            }
        }
    }
    return values;
}

void MainWindow::PlaySettingsSaved(bool written) {
    if (!written) {
        Tell(QStringLiteral("Couldn't save the setting. It applies until Furoshiki closes"));
        return;
    }
    if (current == nullptr || !current->session) {
        return;
    }
    // Handed over once for the several saves that one change can make.
    if (!apply_waiting) {
        apply_waiting = true;
        QTimer::singleShot(0, this, [this] {
            apply_waiting = false;
            ApplyPlaySettings(playing_id);
        });
    }
    const QMap<QString, QString> now = StartValues();
    for (auto one = now.cbegin(); one != now.cend(); ++one) {
        if (one.value() == start_said.value(one.key())) {
            continue; // not what was changed
        }
        if (one.value() != started_with.value(one.key())) {
            Tell(QStringLiteral("This change takes effect the next time the game starts"));
        }
    }
    start_said = now;
}

void MainWindow::ApplyPlaySettings(const QString& game) {
    if (current == nullptr || !current->session) {
        return;
    }
    const Home::HdrDisplay display = Home::HdrDisplayOf(this);
    Reader::Crt::Set("hdr_white", display.white);
    Reader::Crt::Set("hdr_peak", display.peak > 0 ? display.peak : 1000.f);
    // The CRT filter of this game's layers, to the core and the frame (they follow its revision).
    ReaderCrtPage::Load(ReaderUi::ReaderSession::Instance().Settings());
    const QString key = QString::fromUtf8(current->core.info->key);
    for (const PlayConsole& console : std::as_const(consoles)) {
        if (console.key == key) {
            std::vector<std::pair<std::string, std::string>> values;
            for (const auto& [name, value] : play_settings.ValuesFor(console, game)) {
                values.emplace_back(name.toStdString(), value.toStdString());
            }
            // The game's cheats and patches are its own (READER_CORE_SETTING_CODES, _PATCHES),
            // listed by the core or not; empty for another game. A port's controller is its
            // console's.
            const uint32_t features = current->session->Features();
            for (const auto& [flag, name] : {std::pair{READER_CORE_HAS_CODES, READER_CORE_SETTING_CODES},
                                             std::pair{READER_CORE_HAS_PATCHES, READER_CORE_SETTING_PATCHES}}) {
                const QString setting = QString::fromLatin1(name);
                if ((features & flag) != 0 &&
                    std::none_of(console.settings.cbegin(), console.settings.cend(),
                                 [&](const PlaySetting& listed) { return listed.key == setting; })) {
                    values.emplace_back(name, play_settings.Raw(setting, key, game).toStdString());
                }
            }
            // RetroAchievements credentials: read from layered settings (`achievements.*` in
            // program/settings.json), falling back to environment variables (READER_RA_USER,
            // READER_RA_TOKEN, READER_RA_HARDCORE) provided by an external launcher such as Batocera.
            if ((features & READER_CORE_HAS_ACHIEVEMENTS) != 0) {
                for (const auto& [name, variable] :
                     {std::pair{READER_CORE_SETTING_ACHIEVEMENTS_USER, "READER_RA_USER"},
                      std::pair{READER_CORE_SETTING_ACHIEVEMENTS_TOKEN, "READER_RA_TOKEN"},
                      std::pair{READER_CORE_SETTING_ACHIEVEMENTS_HARDCORE, "READER_RA_HARDCORE"}}) {
                    // The game's layer, then its console's, then all consoles'.
                    const QString setting = QString::fromLatin1(name);
                    QString value = game.isEmpty() ? QString() : play_settings.Raw(setting, key, game);
                    for (const QString& console : {key, QString()}) {
                        if (value.isEmpty()) {
                            value = play_settings.Raw(setting, console);
                        }
                    }
                    if (value.isEmpty()) {
                        value = qEnvironmentVariable(variable);
                    }
                    values.emplace_back(name, value.toStdString());
                }
            }
            QStringList shape;
            for (const auto& [name, value] : values) {
                if (name == READER_CORE_SETTING_ASPECT || name == "ps2.wide") {
                    shape.append(QString::fromStdString(name + "=" + value));
                }
            }
            if (fast_forward) {
                values.emplace_back(READER_CORE_SETTING_SPEED, "0"); // after the setting's own, still on
            }
            current->session->ApplySettings(values);
            if (picture_settings != shape) {
                picture_settings = shape;
                home->Sizing().AspectChanged();
            }
            const QList<reader_core_device> devices = Devices(*current->core.info);
            for (uint32_t port = 0; port < PortCount(*current->core.info) && !devices.isEmpty(); ++port) {
                bool ok = false;
                const uint32_t id = play_settings.Raw(QStringLiteral("ports.%1").arg(port + 1), key).toUInt(&ok);
                if (ok) {
                    current->session->SetPortDevice(port, id);
                }
            }
        }
    }
}

MainWindow::Loaded* MainWindow::CoreFor(const QString& app, const QString& path, QString& error) {
    // The core manager chooses (shared/cores, ChooseCore): the console's only core; else the
    // core stored with the game's library entry, the console the file's header names, the core
    // that took the file when the games were looked for, each core that can tell loaded and
    // asked, the first. Only the core that plays it is loaded, except those asked.
    std::vector<const ::Cores::CoreManifest*> shared;
    std::vector<const InstalledCore*> cores;
    std::vector<::Cores::CoreManifest> kept;
    kept.reserve(installed_cores.size());
    for (const InstalledCore& core : std::as_const(installed_cores)) {
        kept.push_back(ToShared(manifests.at(core.id)));
        cores.push_back(&core);
    }
    for (const ::Cores::CoreManifest& manifest : kept) {
        shared.push_back(&manifest);
    }
    ::Cores::IdentifiedCache cache;
    (void)cache.Load((ProgramFolder() + QStringLiteral("/identified.json")).toStdString());
    const QFileInfo file(path);
    const ::Cores::GameFile game{path.toStdString(), file.canonicalFilePath().toStdString(), FileStamp(file).toStdString()};
    const QByteArray utf8 = QDir::toNativeSeparators(path).toUtf8();
    const auto ask = [&](std::size_t index) {
        QString why;
        Loaded* entry = LoadedCore(*cores[index], true, why); // a core tells a disc once it is started
        if (entry == nullptr) {
            qWarning("%s", qPrintable(why));
            return false;
        }
        char id[128] = {}, title[256] = {};
        return entry->core.api->identify(utf8.constData(), id, sizeof(id), title, sizeof(title)) == 0;
    };
    const std::optional<std::size_t> chosen =
        ::Cores::ChooseCore(shared, app.toStdString(), game, StoredCoreOf(path).toStdString(), cache, ask);
    if (chosen) {
        qInfo("core %s chosen for %s", qPrintable(cores[*chosen]->id), qPrintable(path));
        return LoadedCore(*cores[*chosen], false, error);
    }
    const QString suffix = file.suffix().toLower();
    error = app.isEmpty() ? QStringLiteral("Couldn't open this file: no installed core plays .%1 files. Install one in Settings › Cores").arg(suffix)
                          : QStringLiteral("Couldn't start the game: no core for it is installed. Install one in Settings › Cores");
    return nullptr;
}

QString MainWindow::ScriptProblem(const Loaded* entry, const QString& path) const {
    QString core_id;
    for (const auto& [binary, loaded_core] : loaded) {
        if (loaded_core.get() == entry) {
            core_id = QString::fromStdString(::Cores::CoreIdOfFile(QFileInfo(binary).fileName().toStdString()));
        }
    }
    const auto manifest = manifests.find(core_id);
    // The reader passes over a script written for another interface version than this core's.
    ReaderUi::ReaderBridge::SetScriptApi(manifest == manifests.end() ? 1 : manifest->second.script_api);
    if (manifest == manifests.end()) {
        return {};
    }
    // The game's ID: what its core said of the file, else what the file's header says.
    const QFileInfo file(path);
    QString id;
    ::Cores::IdentifiedCache cache;
    (void)cache.Load((ProgramFolder() + QStringLiteral("/identified.json")).toStdString());
    if (const auto known = cache.Find(core_id.toStdString(), file.canonicalFilePath().toStdString(),
                                      FileStamp(file).toStdString())) {
        id = QString::fromStdString(known->id);
    } else if (Identify::Game game; Identify::IdentifyFile(path.toUtf8().toStdString(), game) == Identify::Result::Found) {
        id = QString::fromStdString(game.id);
    }
    if (id.isEmpty()) {
        return {};
    }
    const auto passed = ReaderUi::ReaderBridge::PassedOver(id);
    if (!passed) {
        return {};
    }
    const std::string problem = ::Cores::ScriptApiProblem(passed->second, ToShared(manifest->second));
    qWarning("%s: %s passed over: %s", qPrintable(id), qPrintable(passed->first), problem.c_str());
    return QString::fromStdString(problem);
}

std::pair<QString, QString> MainWindow::PlaceOfGame(const QString& id) const {
    std::vector<::Library::ListedGame> listed;
    for (const auto& [console, game] : play_settings.GamesKept()) {
        listed.push_back({console.toStdString(), game.toStdString()});
    }
    const QString prefix = QStringLiteral("reader-home-");
    for (const Game& game : home->Listed().games) {
        if (game.app.startsWith(prefix)) {
            listed.push_back({game.app.mid(prefix.size()).toStdString(), game.id.toStdString()});
        }
    }
    const ::Library::ListedGame found = ::Library::PlaceOfGame(id.toStdString(), listed);
    return {QString::fromStdString(found.console), QString::fromStdString(found.id)};
}

QString MainWindow::StoredCoreOf(const QString& path) const {
    // The core kept with the game's library entry (FindGames writes it), by its file however
    // its folder was spelt.
    const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
    for (const auto& [key, games] : own_games) {
        for (const OwnGame& game : games) {
            if (!game.core.isEmpty() &&
                QDir::cleanPath(QDir::fromNativeSeparators(game.path)).compare(clean, Qt::CaseInsensitive) == 0) {
                return game.core;
            }
        }
    }
    return {};
}

bool MainWindow::Plays(const QString& app) {
    // The program's own file of a console's games names it "reader-home-<console>".
    for (const auto& [id, manifest] : manifests) {
        if (manifest.app == app || app == QStringLiteral("reader-home-") + manifest.key) {
            return true;
        }
    }
    return false;
}

bool MainWindow::Play(const QString& chosen, const QString& app, QString& error) {
    QString path = chosen;
    QStringList discs{chosen};
    if (const QFileInfo picked(chosen); ::Library::DiscNumber(picked.fileName().toStdString()) > 0) {
        const QString selected = picked.path() + QLatin1Char('/') + picked.fileName();
        std::vector<std::string> beside;
        for (const QFileInfo& file : QDir(picked.path()).entryInfoList(QDir::Files)) {
            beside.push_back((picked.path() + QLatin1Char('/') + file.fileName()).toStdString());
        }
        std::vector<::Library::LaunchDisc> found;
        for (const std::string& file : ::Library::DiscsBeside(selected.toStdString(), beside)) {
            found.push_back({file, {}, {}});
        }
        if (found.size() > 1) {
            for (::Library::LaunchDisc& disc : found) {
                Identify::Game game;
                if (Identify::IdentifyFile(disc.path, game) == Identify::Result::Found) {
                    disc.id = game.id;
                    disc.record = HomeWindow::TitleRecordKey(QString::fromStdString(game.id)).toStdString();
                }
            }
            // A scene is of one disc, whichever was in last.
            const QString kept = slot_wanted == Scenes::Slot ? selected
                                                             : QSettings().value(Home::ResumeNote::KeptDiscKey(chosen)).toString();
            discs.clear();
            for (const std::string& file : ::Library::DiscsForLaunch(found, selected.toStdString(), kept.toStdString())) {
                discs.append(QString::fromStdString(file));
            }
            path = discs.first();
        }
    }
    // A file that is not there (a link to a folder since moved) is said here, before a game
    // that plays is stopped, an add-on started or a core handed a file it can only log.
    if (const std::string missing = CoreSession::MissingGame(path.toStdString()); !missing.empty()) {
        error = QString::fromStdString(missing);
        return false;
    }
    starting_game = true;
    Loaded* entry = CoreFor(app, path, error);
    starting_game = false;
    if (entry == nullptr) {
        return false;
    }
    // A game script written for another version of the script interface than its core offers
    // is passed over: the game plays without it, and once it runs the player is told why
    // (OfferScriptNote).
    const QString script_problem = ScriptProblem(entry, path);
    NormalSpeed(); // of the game before, whose core keeps its speed
    if (current != nullptr && current->session && current->session->Running()) {
        // The game given up for this one keeps its place. It is stopped first, on the same core
        // too: its saves are written as it stops, and the note must have their time.
        StopGame();
    }
    const reader_core_info& info = *entry->core.info;
    if (!entry->session && !StartSession(entry, error)) {
        return false;
    }
    // A console that plays nothing without its BIOS or firmware says so inside the picker, and
    // takes the file, before its emulator is handed the game: the emulator's own failure says only
    // that the game could not be started ("Check that the file is a PlayStation game").
    if (const QString key = QString::fromUtf8(info.key);
        key == QStringLiteral("ps1") || key == QStringLiteral("ps2") || key == QStringLiteral("psvita") ||
        key == QStringLiteral("saturn")) {
        const HomeWindow::ConsoleSetup setup = SetupOf(key);
        if (!setup.ready && !(current == entry && entry->session && entry->session->Running())) {
            const QString name = ConsoleFull(key, key.toUpper());
            QString title, note;
            if (key == QStringLiteral("ps1")) {
                title = QStringLiteral("%1 BIOS needed").arg(name);
                note = setup.zipped
                           ? QStringLiteral("The PlayStation BIOS in that folder is still zipped. Unzip it there (512 KB, for example scph5500.bin), then start the game again.")
                           : QStringLiteral("PlayStation needs a BIOS file (512 KB, for example scph5500.bin). Add it, then start the game again.");
            } else if (key == QStringLiteral("ps2")) {
                title = QStringLiteral("%1 BIOS needed").arg(name);
                note = setup.zipped
                           ? QStringLiteral("The PlayStation 2 BIOS in that folder is still zipped. Unzip it there (about 4 MB, usually a .bin file), then start the game again.")
                           : QStringLiteral("PlayStation 2 needs a BIOS file (about 4 MB, usually a .bin file). Add it, then start the game again.");
            } else if (key == QStringLiteral("saturn")) {
                title = QStringLiteral("%1 BIOS needed").arg(name);
                note = setup.zipped
                           ? QStringLiteral("The Saturn BIOS in that folder is still zipped. Unzip it there (512 KB, for example sega_101.bin), then start the game again.")
                           : QStringLiteral("Saturn needs a BIOS file (512 KB, for example sega_101.bin). Add it, then start the game again.");
            } else {
                title = QStringLiteral("PS Vita firmware needed");
                note = setup.zipped
                           ? QStringLiteral("The PS Vita firmware in that folder is still zipped. Unzip it there (PSP2UPDAT.PUP or PSVUPDAT.PUP), then start the game again.")
                           : QStringLiteral("PS Vita needs Sony's firmware file (PSP2UPDAT.PUP or PSVUPDAT.PUP). Add it, then start the game again.");
            }
            qWarning("%s. %s", qPrintable(title), qPrintable(note)); // the page asks; a run by command reads the log
            home->AskSystemFiles(key, title, note);
            return false;
        }
    }
    // One thing is read at a time: a title read from lines ends as a game starts.
    EndLines();
    StopCoreOcr();
    InstallReader();
    current = entry;
    game_open = true;
    button_actions_known = false; // the console's own buttons, if it has any
    ApplyConsole(info); // the console's values are the reader's now
    ReaderUi::ReaderSession::Instance().SetConsoleName(QString::fromUtf8(info.system != nullptr ? info.system : "")); // a card's {console}
    ReaderUi::Style::SetConsoleLook(info.key);
    ReaderUi::LookupPopup::SetConsoleKey(QString::fromUtf8(info.key));
    screen->SetButtons(info);
    // A PC game is played with the computer's own pointer, which is the game's mouse: the reader
    // draws no pointer of its own over it. The right button opens the Game menu, or is the game's.
    const bool pc_game = IsPcEngine(QString::fromUtf8(info.key));
    pc_face_click.Reset();
    screen->SetRightButton(RightButtonIsGames(QString::fromUtf8(info.key)) ? GameScreen::RightButton::Game
                           : pc_game                                      ? GameScreen::RightButton::GameMenu
                                                                          : GameScreen::RightButton::QuickMenu);
    const bool with_mouse = PlayedWithMouse(QString::fromUtf8(info.key));
    if (with_mouse) {
        unsetCursor();
    } else if (property("readerSystemPointer").toBool()) {
        // After a PC game: the console's pointer again, as the reader's layer puts it there.
        setCursor(ReaderUi::Style::PointerCursor(ReaderUi::Style::PointerSize(this), devicePixelRatioF()));
    }
    setProperty("readerSystemPointer", with_mouse);
    ReaderUi::UseSession(current->session.get());
    // The settings for the game go in before it starts: the core says which game the file is
    // (identify) so that its own settings, and those that count only at start, are there from
    // the first frame; again once the core has said which game it is, where that differs.
    playing = path;
    playing_chosen = chosen;
    playing_app = app;
    resume_pending = !resume_skip;
    resume_skip = false;
    // A state chosen on the Saves page is for this start alone: a slot left from a start whose
    // game never reported itself is not loaded into this one.
    slot_pending = std::exchange(slot_wanted, -1);
    chosen_saved = std::exchange(slot_wanted_saved, 0);
    resume_kept = false;
    playing_id.clear();
    ended = {}; // the clips and pictures of the game before go as this one starts
    script_note = script_problem;
    console_folder = ProgramFolder() + QStringLiteral("/consoles/") + QString::fromUtf8(info.key);
    if (READER_CORE_HAS_FIELD(current->session->Api(), identify)) {
        char id[128] = {}, title[256] = {};
        if (current->session->Api().identify(QDir::toNativeSeparators(path).toUtf8().constData(), id, sizeof(id), title, sizeof(title)) == 0) {
            playing_id = QString::fromUtf8(id);
        }
    }
    playing_scene = slot_pending == Scenes::Slot;
    AdoptOldStates(QString::fromUtf8(info.key), playing_id, path);
    StartAddons(QString::fromUtf8(info.key), playing_id);
    ApplyPlaySettings(playing_id);
    started_with = start_said = StartValues();
    current->session->SetGameListener([this](const std::string& game_id) {
        ReaderUi::PostToGui([this, id = QString::fromStdString(game_id)] {
            if (current == nullptr) {
                return;
            }
            const QString key = QString::fromUtf8(current->core.info->key);
            if (id != playing_id) {
                playing_id = id;
                if (StartAddons(key, id)) {
                    ReaderUi::ReaderBridge::ReloadProfile(); // an add-on's script, come late
                }
                ApplyPlaySettings(id);
                started_with = start_said = StartValues();
            }
            const bool added = !ocr_pending.isEmpty() && ocr_pending == playing;
            if (added) {
                // The wizard's game: it says which it is now, and goes on the shelf read by OCR.
                ocr_pending.clear();
                if (HasScript(id) || EveryGameRead(key)) {
                    ReaderUi::Notify(QStringLiteral("This game already has a game script, so it needs no OCR"));
                } else if (Lines::Sources sources = Lines::Load(SharedFolder()); Lines::GameOf(sources, id) == nullptr) {
                    Lines::SetGame(sources, PlayingCoreGame());
                    Lines::Save(SharedFolder(), sources);
                    ShelveOcrGames();
                }
            }
            RememberGame(key, id, playing);
            StartCoreOcr();
            AskWhereText(added);
            if (slot_pending >= 0) {
                // A state chosen on the Saves page: loaded once the game is under way.
                // A core may refuse a state in a game's first seconds (PCSX2 while
                // RetroAchievements still decides on hardcore mode), so the load is asked again
                // for a while before the player is told it failed.
                chosen_slot = std::exchange(slot_pending, -1);
                chosen_tries = 12;
                resume_pending = false;
                QTimer::singleShot(1500, this, [this, started = playing] {
                    if (playing == started) {
                        LoadChosenState();
                    }
                });
            } else if (resume_pending) {
                // Once the game is under way: a core takes a state only then. The note on a
                // passed-over script follows the resume question (OfferResume).
                resume_pending = false;
                QTimer::singleShot(400, this, [this, started = playing] {
                    if (playing == started) {
                        OfferResume();
                    }
                });
            } else if (!script_note.isEmpty()) {
                QTimer::singleShot(400, this, [this, started = playing] {
                    if (playing == started) {
                        OfferScriptNote();
                    }
                });
            }
        });
    });
    if (const QStringList& before = TheEdition().before_game; !before.isEmpty()) {
        // The edition's own step before a game (a save fetched, say), given a moment at most.
        QProcess step;
        step.setStandardOutputFile(QProcess::nullDevice());
        step.setStandardErrorFile(QProcess::nullDevice());
        step.start(before.first(), before.mid(1) + QStringList{QString::fromUtf8(info.key), playing_id, path});
        if (!step.waitForFinished(12000)) {
            qWarning("before the game: %s did not end in time", qPrintable(before.first()));
            step.kill();
            step.waitForFinished(1000);
        }
    }
#if defined(_WIN32)
    // Windows ties a window to the first kind of picture shown in it. After Direct3D's flip model
    // (PS2, PSP) OpenGL's pictures (PS1) are not seen there any more, and a window's OpenGL pixel
    // format cannot be changed: each core that follows another gets a new window.
    if (const QString key = QString::fromUtf8(info.key); window_core != key) {
        if (!window_core.isEmpty()) {
            screen->RenewWindow();
        }
        window_core = key;
    }
#endif
    ShowGame(true);
    if ((current->session->Features() & READER_CORE_HAS_OWN_WINDOW) != 0) {
        ReaderUi::SetScreenShown(false); // nothing of the program is drawn over another's window
    } else {
        SendWindow();
    }
    std::string why;
    if (!current->session->LoadGame(path.toStdString(), why)) {
        error = QString::fromStdString(why);
        ShowGame(false);
        return false;
    }
    NotePlayed(chosen);
    TellPlaying(chosen);
    play_started = QDateTime::currentMSecsSinceEpoch();
    const QString system = QString::fromUtf8(info.key);
    home->Sizing().BeginGame([this, system]() -> QRect {
        if (!current || !current->session || !current->session->Running() || pages->currentWidget() != screen ||
            system == QStringLiteral("3ds") || system == QStringLiteral("nds")) {
            return {};
        }
        const auto rect = current->session->PictureRect();
        return {rect.x, rect.y, rect.width, rect.height};
    });
    // Its other discs, for the menu's "Change disc".
    playing_discs = discs;
    for (qsizetype i = 1; i < discs.size(); ++i) {
        current->session->AddDisc(discs[i].toStdString());
    }
    QTimer::singleShot(10000, this, [this] { SendStats(); }); // what earlier runs counted
    return true;
}

bool MainWindow::StartAddons(const QString& console_key, const QString& game) {
    if (!ReadingMode()) {
        return false;
    }
    bool scripts = false;
    for (const Addon& addon : std::as_const(addons)) {
        if (!addon.For(console_key, game)) {
            continue;
        }
        const QString state = ProgramFolder() + QStringLiteral("/addons.json");
        const QStringList copied =
            InstallScripts(addon, ReaderUi::ReaderBridge::UserProfileDirectory(), state);
        if (!copied.isEmpty()) {
            qInfo("add-on %s: %s into the profiles", qPrintable(addon.name), qPrintable(copied.join(u' ')));
            scripts = true;
        }
        if (ApplySettings(addon, play_settings, console_key, game, state)) {
            play_settings.Save();
        }
        if (addon.companion.isEmpty()) {
            continue;
        }
        const bool was = companions->Running(addon.name);
        QString problem;
        if (!companions->Start(addon, &problem)) {
            qWarning("add-on %s: its companion did not start: %s", qPrintable(addon.name), qPrintable(problem));
            ReaderUi::Notify(QStringLiteral("Couldn't start %1 companion").arg(addon.name));
        } else if (!was) {
            qInfo("add-on %s: its companion started", qPrintable(addon.name));
            ReaderUi::Notify(addon.url.isEmpty()
                                 ? QStringLiteral("%1 companion started").arg(addon.name)
                                 : QStringLiteral("%1 companion: %2").arg(addon.name, addon.url));
        }
    }
    return scripts;
}

const Addon* MainWindow::PlayingCompanion() const {
    if (current == nullptr) {
        return nullptr;
    }
    const QString key = QString::fromUtf8(current->core.info->key);
    for (const Addon& addon : addons) {
        if (addon.For(key, playing_id) && !addon.url.isEmpty()) {
            return &addon;
        }
    }
    return nullptr;
}

void MainWindow::InstallReader() {
    if (reader_installed) {
        return;
    }
    reader_installed = true;
    ReaderUi::Install(this, screen);
    ReaderUi::SetEndGame([](void* window) { static_cast<MainWindow*>(window)->EndGame(); }, this);
    ReaderUi::SetProgramCommands([this](const QString& name, const QStringList& parts,
                                        const std::function<void(const QString&)>& reply) {
        return ProgramCommand(name, parts, reply);
    });
    // What was read goes into Furoshiki's sums once the reader has written it.
    ReaderUi::SetGameStopped(
        [](void* context) {
            auto* window = static_cast<MainWindow*>(context);
            window->StopCoreOcr();
            if (window->companion_core) {
                window->EndCompanion(); // the companion beside the game goes with it
            }
            if (window->current != nullptr) {
                window->WriteOwnFile(QString::fromUtf8(window->current->core.info->key), true);
            }
            window->SendStats();
        },
        this);
}

// ---- Titles read from lines ----

bool MainWindow::ReadLines(const QString& path, QString& error) {
    const Lines::Sources sources = Lines::Load(SharedFolder());
    const Lines::Title* title = nullptr;
    for (const Lines::Title& known : sources.titles) {
        title = Lines::PathOf(known) == path ? &known : title;
    }
    if (title == nullptr) {
        error = QStringLiteral("Couldn't find this game in the library. Add it again");
        return false;
    }
    const bool by_ocr = title->by == QStringLiteral("ocr");
    if (title->by == QStringLiteral("hook")) {
        // Show the PC companion automatically when reading a hooked PC game.
        companion_wanted = true;
        return ReadHook(*title, error);
    }
    if ((!by_ocr && lines != nullptr && lines->Running() && lines->GameId() == title->id && lines->By() == title->by) ||
        (by_ocr && ocr != nullptr && ocr->Running() && ocr->GameId() == title->id)) {
        if (by_ocr && ocr->WindowHandle() == 0) {
            StartOcrProgram(*title); // still waiting for its window: start the game, unless it runs
        }
        StartCompanion(*title);
        return true;
    }
    // One thing is read at a time.
    if (current != nullptr && current->session && current->session->Running()) {
        EndGame();
    }
    EndLines();
    InstallReader();
    auto& session = ReaderUi::ReaderSession::Instance();
#ifndef READER_NO_TEXT_SERVER
    // Furoshiki's own text server sends the lines read on: reading from it would read each
    // line back for ever.
    if (title->by == QStringLiteral("websocket") && session.Settings().TextHookEnabled()) {
        const QUrl address(sources.address);
        const QString host = address.host().toLower();
        if (address.port() == session.Settings().TextHookPort() &&
            (host == QStringLiteral("localhost") || host == QStringLiteral("127.0.0.1") || host == QStringLiteral("::1"))) {
            error = QStringLiteral("%1 is Furoshiki's text server. Use another port").arg(sources.address);
            return false;
        }
    }
#endif
    MakeStrip();
    if (!by_ocr && lines == nullptr) {
        lines = new LineSource(this);
        ReaderUi::UseSource(lines);
        connect(lines, &LineSource::StatusChanged, strip, [this] {
            if (lines->Running()) {
                strip->SetHead(lines->Title(), lines->Describe().label.toUpper(), lines->Said());
            }
        });
    }
    if (by_ocr && ocr == nullptr) {
        ocr = new OcrSource(this);
        ReaderUi::UseSource(ocr);
        // After the reader's own (connected by UseSource): its cards, from the window.
        connect(ocr, &ReaderUi::ReadingSource::Began, this, [this] { CardsFromWindow(); });
        connect(ocr, &ReaderUi::ReadingSource::Ended, this, [] { Loopback::Instance().Stop(); });
        overlay = new OcrOverlay(this);
        connect(&overlay->Lookups(), &ReaderUi::LookupFlow::Opened, this, [this] { companion_lookups_last = false; });
        connect(ocr, &OcrSource::StatusChanged, strip, [this] {
            if (ocr->Running()) {
                strip->SetHead(ocr->Title(), QStringLiteral("OCR · WINDOW"), ocr->Said());
            }
        });
        connect(ocr, &OcrSource::ScreenChanged, this, [this] { PlaceOverlay(); });
        // The program whose window is read, kept with the title the first time the window is
        // seen, so that the library starts the game next time instead of waiting for it.
        auto looked = std::make_shared<QString>(); // the title and window looked at last: once each
        connect(ocr, &OcrSource::StatusChanged, this, [this, looked] {
            if (ocr == nullptr || !ocr->Running() || ocr->WindowHandle() == 0 || !ocr->WindowCertain()) {
                return;
            }
            const Lines::Title of = ocr->Of();
            const QString seen = of.id + QLatin1Char('@') + QString::number(ocr->WindowHandle());
            if (*looked == seen) {
                return;
            }
            *looked = seen;
            if (!of.process.isEmpty() || !Lines::EmulatorConsole(of.window, true).isEmpty()) {
                return; // known already, or an emulator's window (its program is no game)
            }
            const Hooks::Program program = Hooks::ProgramOfWindow(Hooks::Programs(), ocr->WindowHandle(), ocr->WindowTitle());
            if (program.name.isEmpty() || !Lines::EmulatorConsole(program.name, false).isEmpty()) {
                return;
            }
            const QString shared = SharedFolder();
            Lines::Sources sources = Lines::Load(shared);
            for (Lines::Title& known : sources.titles) {
                if (known.id == of.id && known.process != program.name) {
                    known.process = program.name;
                    known.path = program.path;
                    Lines::Save(shared, sources);
                    ocr->SetProgram(known.process, known.path);
                    if (read_title.id == known.id) {
                        read_title.process = known.process;
                        read_title.path = known.path;
                    }
                    qInfo("ocr: %s's program is %s", qPrintable(known.title), qPrintable(program.path.isEmpty() ? program.name : program.path));
                    break;
                }
            }
        });
        // The boxes read only on request (a menu, a status screen): R on the strip, and
        // Ctrl+Shift+R from anywhere, the game's own window too, where the system gives a key.
        const auto read_asked = [this] {
            if (ocr == nullptr || !ocr->Running()) {
                return;
            }
            ocr->ReadAsked([this](bool ok, const QString& what) {
                if (!ok && ocr != nullptr && ocr->Running()) {
                    strip->SetHead(ocr->Title(), QStringLiteral("OCR · WINDOW"), what.isEmpty() ? QStringLiteral("No text found in the text areas") : what);
                }
            });
        };
        connect(new QShortcut(QKeySequence(Qt::Key_R), strip), &QShortcut::activated, this, read_asked);
        auto* read_key = new QAction(this); // a back button's (MakeGuideKeys)
        read_key->setObjectName(QStringLiteral("furoshiki_ocr_read"));
        connect(read_key, &QAction::triggered, this, read_asked);
        auto* anywhere = new GlobalKey(ocr);
        connect(anywhere, &GlobalKey::Pressed, this, read_asked);
        connect(ocr, &ReaderUi::ReadingSource::Began, anywhere, [anywhere] { anywhere->Set('R'); });
        connect(ocr, &ReaderUi::ReadingSource::Ended, anywhere, [anywhere] { anywhere->Clear(); });
    }
    // The popup is the reader's own, in a look no console gave it.
    ReaderUi::ReaderSession::Instance().SetConsoleName(QString());
    ReaderUi::Style::SetConsoleLook("lines");
    ReaderUi::LookupPopup::SetConsoleKey(QStringLiteral("lines"));
    const StripTheme look = home->LookOfStrip();
    if (by_ocr) {
        overlay->SetAccent(look.accent);
        overlay->SetLine({}, {});
        if (!ocr->Start(*title, OcrInUse(sources.ocr), error)) {
            return false;
        }
        if (!ocr->WindowThere()) {
            StartOcrProgram(*title); // its window is not open: start the game, as a hooked one is
        }
    } else if (!lines->Start(title->by, title->id, title->title, sources.address, error)) {
        return false;
    }
    strip->SetLook(look);
    strip->SetOpacity(session.Settings().PopupOpacity());
    strip->SetLine({});
    strip->Place();
    // The PC companion replaces the legacy mini text strip for all external reading sources.
    strip->hide();
    home->Notify(QStringLiteral("%1 · %2").arg(title->title, by_ocr ? ocr->Said() : lines->Said()));
    StartCompanion(*title);
    if (by_ocr && title->hooks == QStringLiteral("try")) {
        TryHooks();
    }
    return true;
}

void MainWindow::StartOcrProgram(const Lines::Title& title) {
    if (!Lines::EmulatorConsole(title.window, true).isEmpty()) {
        return; // an emulator's window: its program is no game
    }
    Lines::Title start = title;
    if (start.process.isEmpty()) {
        // A title added before its program was kept: asked once, then kept with it.
        const QString file = QFileDialog::getOpenFileName(home, QStringLiteral("Where is %1?").arg(title.title), QDir::homePath(),
                                                          QStringLiteral("Programs (*.exe);;All files (*)"));
        if (file.isEmpty()) {
            home->Notify(QStringLiteral("Start %1 yourself and Furoshiki will read it.").arg(title.title));
            return;
        }
        start.process = QFileInfo(file).fileName();
        start.path = file;
        const QString shared = SharedFolder();
        Lines::Sources sources = Lines::Load(shared);
        for (Lines::Title& known : sources.titles) {
            if (known.id == title.id) {
                known.process = start.process;
                known.path = start.path;
                Lines::Save(shared, sources);
                ocr->SetProgram(known.process, known.path); // its window is found by it from now on
                qInfo("ocr: %s's program is %s", qPrintable(known.title), qPrintable(file));
                break;
            }
        }
    }
    StartPcProgram(start);
}

// ---- Titles read by a hook Furoshiki starts itself ----

bool MainWindow::ReadHook(const Lines::Title& title, QString& error) {
    if (hook != nullptr && hook->Running() && hook->GameId() == title.id) {
        // Being read, or waiting for its program: the program is started where it is not running
        // (chosen again, or once what it needed was downloaded).
        strip->hide();
        StartPcProgram(title, [this, title](bool now) {
            if (now) {
                StartCompanion(title);
            }
        });
        return true;
    }
    if (current != nullptr && current->session && current->session->Running()) {
        EndGame();
    }
    EndLines();
    InstallReader();
    MakeStrip();
    if (hook == nullptr) {
        hook = new HookSource(this);
        ReaderUi::UseSource(hook);
        connect(hook, &ReaderUi::ReadingSource::Began, this, [this] { CardsFromWindow(); });
        connect(hook, &ReaderUi::ReadingSource::Ended, this, [] { Loopback::Instance().Stop(); });
        connect(hook, &HookSource::StatusChanged, strip, [this] {
            if (hook->Running()) {
                strip->SetHead(hook->Title(), hook->Label(), hook->Said());
            }
        });
        connect(hook, &HookSource::StatusChanged, this, [this] { RememberPcProgram(); });
    }
    ReaderUi::ReaderSession::Instance().SetConsoleName(QString());
    ReaderUi::Style::SetConsoleLook("lines");
    ReaderUi::LookupPopup::SetConsoleKey(QStringLiteral("lines"));
    if (!hook->Start(title, SharedFolder(), error)) {
        return false;
    }
    // Where OCR can read, the hooked text is also laid over the game's own: invisibly, to be
    // pointed at there as in a game a core plays.
    if (const Lines::OcrSettings use = OcrInUse(Lines::Load(SharedFolder()).ocr);
        !use.address.isEmpty() && (use.address != Lines::BuiltInAddress || LocalOcr::Ready())) {
        if (overlay == nullptr) {
            overlay = new OcrOverlay(this);
            connect(&overlay->Lookups(), &ReaderUi::LookupFlow::Opened, this, [this] { companion_lookups_last = false; });
        }
        overlay->SetAccent(home->LookOfStrip().accent);
        overlay->SetLine({}, {});
        overlay->SetPlace({}, false);
        if (placer == nullptr) {
            placer = new OcrClient(this);
        }
        placer->Set(use);
        placer->Choose(); // this device's pictures are the ones it reads
        place_area = QRectF(0, 0, 1, 1);
    } else if (placer != nullptr) {
        placer->Set({});
    }
    const StripTheme look = home->LookOfStrip();
    strip->SetLook(look);
    strip->SetOpacity(ReaderUi::ReaderSession::Instance().Settings().PopupOpacity());
    strip->SetLine({});
    strip->Place();
    strip->hide();
    home->Notify(QStringLiteral("%1 · %2").arg(title.title, hook->Said()));
    // Its program is started from here when it is not running, as a core's game is.
    StartPcProgram(title, [this, title](bool now) {
        if (now) {
            StartCompanion(title);
        }
    });
    return true;
}

// ---- A PC title's program started from the library (pc_launch.h) ----

namespace {
/// The title's program file kept in the library (its `path`).
void KeepPcPath(const QString& shared, const QString& id, const QString& file) {
    Lines::Sources sources = Lines::Load(shared);
    for (Lines::Title& known : sources.titles) {
        if (known.id == id && known.path != file) {
            known.path = file;
            Lines::Save(shared, sources);
            qInfo("pc: %s's program is %s", qPrintable(known.title), qPrintable(file));
            return;
        }
    }
}
} // namespace

bool MainWindow::ReadsTitle(const QString& id) const {
    return (hook != nullptr && hook->Running() && hook->GameId() == id) || (ocr != nullptr && ocr->Running() && ocr->GameId() == id) ||
           (lines != nullptr && lines->Running() && lines->GameId() == id);
}

void MainWindow::StartPcProgram(const Lines::Title& title, std::function<void(bool companion)> then) {
    if (pc_starting == title.id) {
        return; // chosen twice: started once
    }
    pc_starting = title.id;
    const auto end = [this, id = title.id, then = std::move(then)](bool companion) {
        if (pc_starting == id) {
            pc_starting.clear();
        }
        if (then && ReadsTitle(id)) {
            then(companion);
        }
    };
    QStringList folders = play_settings.Folders(QStringLiteral("pc"));
    struct Found {
        bool runs{};
        QString file;
    };
    // The game folders are looked through file by file, on a slow card for seconds.
    Aside(this, [title, folders] {
        Found found;
        found.runs = title.process.isEmpty() || Hooks::ProgramNamed(title.process).has_value();
        if (!found.runs) {
            found.file = PcLaunch::FindProgram(title.process, title.path, folders + PcLaunch::UsualFolders(QDir::homePath()));
        }
        return found;
    }, [this, title, end](const Found& found) {
        if (found.runs || !ReadsTitle(title.id)) {
            end(true);
            return;
        }
        QString file = found.file;
        if (file.isEmpty()) {
            // Executable was not found in configured folders or running processes; prompt for its path.
            file = QFileDialog::getOpenFileName(home, QStringLiteral("Where is %1?").arg(title.process), QDir::homePath(),
                                                QStringLiteral("%1 (%1);;Programs (*.exe)").arg(title.process));
            if (file.isEmpty()) {
                home->Notify(QStringLiteral("Start %1 yourself and Furoshiki will read it.").arg(title.process));
                end(true);
                return;
            }
        }
        KeepPcPath(SharedFolder(), title.id, file);
#ifndef _WIN32
        if (title.engine == Hooks::KeyOf(Hooks::Engine::Agent) && Hooks::FridaInjectForWine(SharedFolder()).isEmpty()) {
            // A hook script meets a Windows game from inside its Proton, with Windows' frida-inject:
            // fetched once (20 MB), as the other hook engines are at first use; then the game starts.
            FetchForPc(title.id, QStringLiteral("frida-wine"));
            end(false);
            return;
        }
#endif
        struct Started {
            std::optional<PcLaunch::Plan> plan;
            bool no_proton{}, ok{};
            QString error;
        };
        Aside(this, [file, shared = SharedFolder()] {
            Started started;
            started.plan = PcLaunch::PlanFor(file, shared, QDir::homePath(), QProcessEnvironment::systemEnvironment(), started.error);
            if (started.plan) {
                started.ok = PcLaunch::Start(*started.plan, started.error);
            } else {
#ifndef _WIN32
                started.no_proton = PcLaunch::Protons(shared, QDir::homePath()).isEmpty();
#endif
            }
            return started;
        }, [this, title, file, end](const Started& started) {
            if (started.no_proton) {
                // Once: GE-Proton into Furoshiki's folder, after asking (600 MB).
                const Hooks::Kit kit = Hooks::KitOf(QStringLiteral("proton"));
                home->Ask(QStringLiteral("%1 NEEDS PROTON").arg(title.title.toUpper()),
                          {QStringLiteral("Download %1 · %2").arg(kit.name, kit.size), QStringLiteral("Not now")}, [this, id = title.id](int index) {
                              if (index != 0) {
                                  home->Notify(QStringLiteral("Install Proton in Steam, or start the game yourself"));
                                  return;
                              }
                              FetchForPc(id, QStringLiteral("proton"));
                          });
                end(false);
                return;
            }
            if (!started.ok) {
                home->Notify(started.error);
            } else {
                const QString with = started.plan->with;
                qInfo("pc: started %s%s", qPrintable(file), with.isEmpty() ? "" : qPrintable(QStringLiteral(" with ") + with));
                home->Notify(with.isEmpty() ? QStringLiteral("Starting %1").arg(title.title) : QStringLiteral("Starting %1 with %2").arg(title.title, with));
            }
            end(true);
        });
    });
}

void MainWindow::FetchForPc(const QString& id, const QString& key) {
    auto* fetch = qobject_cast<Hooks::Fetch*>(proton_fetch);
    if (fetch == nullptr) {
        fetch = new Hooks::Fetch(this);
        proton_fetch = fetch;
        connect(fetch, &Hooks::Fetch::Done, this, [this](const QString&, bool ok, const QString& said) {
            game_open ? ReaderUi::Notify(said) : home->Notify(said);
            qInfo("pc: %s", qPrintable(said));
            const QString waiting = pc_waiting;
            pc_waiting.clear();
            if (!ok || waiting.isEmpty()) {
                return;
            }
            if (game_open || (lines != nullptr && lines->Running()) || (ocr != nullptr && ocr->Running()) ||
                (hook != nullptr && hook->Running() && hook->GameId() != waiting)) {
                return; // something else is played by now
            }
            for (const Lines::Title& known : Lines::Load(SharedFolder()).titles) {
                if (known.id == waiting) {
                    QString error;
                    if (!ReadHook(known, error)) {
                        home->Notify(error);
                    }
                    return;
                }
            }
        });
    }
    pc_waiting = id;
    if (fetch->Busy()) {
        return;
    }
    const Hooks::Kit kit = Hooks::KitOf(key);
    if (!fetch->Start(key, SharedFolder())) {
        home->Notify(QStringLiteral("Couldn't download %1 here").arg(kit.name));
        return;
    }
    qInfo("pc: downloading %s from %s", qPrintable(kit.name), qPrintable(kit.from));
    home->Notify(QStringLiteral("Downloading %1 (%2). The game will start once it finishes.").arg(kit.name, kit.size));
}

void MainWindow::RememberPcProgram() {
    if (hook == nullptr || !hook->Running() || pc_remembered.contains(hook->GameId())) {
        return;
    }
    const Lines::Title title = hook->Of();
    const std::optional<Hooks::Program>& program = hook->SeenProgram();
    if (!program) {
        return;
    }
    pc_remembered.insert(hook->GameId());
    QString file = program->path;
#ifndef _WIN32
    if (program->wine) {
        file = PcLaunch::RunningFile(program->pid, title.process);
    }
#endif
    if (file.isEmpty() || !QFileInfo(file).isFile()) {
        return;
    }
    KeepPcPath(SharedFolder(), title.id, QFileInfo(file).absoluteFilePath());
}

bool MainWindow::ReadsHere() const {
    return (current != nullptr && current->session && current->session->Running()) || (lines != nullptr && lines->Running()) ||
           (ocr != nullptr && ocr->Running()) || (hook != nullptr && hook->Running()) || home->Adding();
}

void MainWindow::WatchHooks() {
    // A title read by a hook is read by itself when its program is seen running (once each
    // time the program starts: closing the strip does not bring it back).
    if (ReadsHere()) {
        return;
    }
    const Lines::Sources sources = Lines::Load(SharedFolder());
    if (std::none_of(sources.titles.cbegin(), sources.titles.cend(),
                     [](const Lines::Title& title) { return title.by == QStringLiteral("hook"); })) {
        hooks_seen.clear();
        return;
    }
    if (hooks_looked) {
        return;
    }
    hooks_looked = true;
    Hooks::ProgramsAside(this, [this](const QList<Hooks::Program>& programs) { // listed once for all the titles
        hooks_looked = false;
        HookSeen(programs);
    });
}

void MainWindow::HookSeen(const QList<Hooks::Program>& programs) {
    if (ReadsHere()) {
        return; // something was opened while they were listed
    }
    const Lines::Sources sources = Lines::Load(SharedFolder());
    QSet<QString> running;
    for (const Lines::Title& title : sources.titles) {
        const QString process = title.process.toLower();
        if (title.by != QStringLiteral("hook") || running.contains(process) || !Hooks::ProgramNamed(title.process, programs)) {
            continue;
        }
        running.insert(process);
        if (hooks_seen.contains(process)) {
            continue;
        }
        for (const Lines::Title& one : Lines::HookedIn(sources, title.process)) {
            QString error;
            if (!ReadHook(one, error)) {
                home->Notify(error);
            }
            hooks_seen = running;
            return;
        }
    }
    hooks_seen = running;
}

void MainWindow::GameWindowAside(std::function<void(const Windows::Entry& window)> done) {
    if (ocr != nullptr && ocr->Running()) {
        done(Windows::Find(ocr->WindowTitle()));
        return;
    }
    if (hook == nullptr || !hook->Running()) {
        done({});
        return;
    }
    Hooks::ProgramsAside(this, [process = hook->Of().process, done = std::move(done)](const QList<Hooks::Program>& programs) {
        const auto program = Hooks::ProgramNamed(process, programs);
        done(program && !program->window.isEmpty() ? Windows::Find(program->window) : Windows::Entry{});
    });
}

void MainWindow::CardsFromWindow() {
    auto& session = ReaderUi::ReaderSession::Instance();
    ReaderUi::MediaCapture* media = session.Media();
    if (media == nullptr) {
        return;
    }
    media->frame_source = [this](int max_width, std::function<void(const QImage&)> callback) {
        // The game's window as it is now (the reader asks a moment after a line came).
        const int width = std::max(max_width, 320);
        // Under gamescope, screenshots include overlay windows. When capturing a card image while
        // the popup is open, reuse the cached clean frame for this line so the popup stays visible.
        // If no clean frame is cached yet, briefly hide the popup and highlight without flashing a
        // capture outline around the window.
        QPointer<OcrOverlay> layer = overlay;
        const bool clear = layer != nullptr && X11::Gamescope() && layer->PopupShown();
        if (clear) {
            QImage kept = layer->CleanPicture();
            if (!kept.isNull()) {
                if (kept.width() > width) {
                    kept = kept.scaledToWidth(width, Qt::SmoothTransformation);
                }
                callback(kept);
                return;
            }
        }
        const auto grab = [this, width, callback, layer, clear] {
            const auto hand = [width, callback, layer, clear](const QImage& got) {
                if (clear && layer != nullptr) {
                    layer->OutOfSight(false);
                }
                QImage picture = got;
                if (!picture.isNull() && picture.width() > width) {
                    picture = picture.scaledToWidth(width, Qt::SmoothTransformation);
                }
                callback(picture);
            };
            GameWindowAside([this, hand](const Windows::Entry& window) {
                if (window.title.isEmpty()) {
                    hand({});
                } else {
                    Windows::GrabLater(window, this, hand);
                }
            });
        };
        if (clear) {
            QTimer::singleShot(150, this, [layer, grab] {
                if (layer != nullptr) {
                    layer->OutOfSight(true);
                }
                QTimer::singleShot(120, grab); // gamescope has drawn a frame without them
            });
        } else {
            grab();
        }
    };
    // The cards' files are named after the program, not the core that was loaded last.
    Reader::ConsoleTraits::MediaPrefix = "reader_home_";
    if (session.Settings().CaptureAudio()) {
        Loopback::Instance().Start();
    }
}

// ---- A core's game without a script, read by OCR ----

bool MainWindow::HasScript(const QString& id) {
    return ReaderUi::ReaderBridge::HasBundledProfile(id) || ReaderUi::ReaderBridge::HasUserProfile(id);
}

bool MainWindow::EveryGameRead(const QString& console) {
    const QString bundled = QStringLiteral(":/reader/profiles"), own = ReaderUi::ReaderBridge::UserProfileDirectory();
    const QStringList engines{QStringLiteral("engine-*.lua")};
    for (const QString& folder : {own, bundled}) {
        for (const QFileInfo& info : QDir(folder).entryInfoList(engines, QDir::Files)) {
            // The user's file of a name stands for the program's own.
            if (folder == bundled && QFile::exists(own + QLatin1Char('/') + info.fileName())) {
                continue;
            }
            QFile file(info.filePath());
            if (file.open(QIODevice::ReadOnly) && QString::fromStdString(ScriptStore::ConsoleReadBy(file.read(4096).toStdString())) == console) {
                return true;
            }
        }
    }
    return false;
}

bool MainWindow::PlayingHasScript() const {
    if (HasScript(playing_id)) {
        return true;
    }
    const auto& engine = Reader::Engine::Instance();
    return current != nullptr && !playing_id.isEmpty() && engine.HasProfile() && engine.GameId() == playing_id.toStdString();
}

bool MainWindow::AddCoreOcrGame(const QString& console, const QString& path) {
    QString error;
    ocr_pending = path;
    // The game's listener (Play) adds it once the core has said which game the file is.
    if (!Play(path, console.isEmpty() ? QString() : QStringLiteral("reader-home-") + console, error)) {
        ocr_pending.clear();
        home->Notify(error);
        return false;
    }
    return true;
}

Lines::CoreGame MainWindow::PlayingCoreGame() const {
    const Lines::Sources sources = Lines::Load(SharedFolder());
    if (const Lines::CoreGame* known = Lines::GameOf(sources, playing_id)) {
        return *known;
    }
    Lines::CoreGame game;
    game.id = playing_id;
    game.path = playing;
    if (current != nullptr) {
        game.console = QString::fromUtf8(current->core.info->key);
        game.title = QString::fromStdString(current->session->Title());
    }
    if (game.title.isEmpty()) {
        game.title = QFileInfo(playing).completeBaseName();
    }
    return game;
}

void MainWindow::ShelveOcrGames() {
    const Lines::Sources sources = Lines::Load(SharedFolder());
    QSet<QString> ids, changed;
    for (const Lines::CoreGame& game : sources.games) {
        ids.insert(game.id);
        if (game.console.isEmpty() || HasScript(game.id) || EveryGameRead(game.console)) {
            continue;
        }
        QList<OwnGame>& games = own_games[game.console];
        if (std::none_of(games.cbegin(), games.cend(), [&](const OwnGame& other) { return other.id == game.id; })) {
            games.append({game.id, game.title, game.path, false});
            changed.insert(game.console);
        }
    }
    for (const QString& key : std::as_const(changed)) {
        WriteOwnFile(key, false);
        ShowConsoleGames(key);
    }
    home->SetOcrGames(ids);
    if (!changed.isEmpty()) {
        home->Refresh();
    }
}

void MainWindow::StopCoreOcr() {
    if (core_ocr != nullptr && core_ocr->Running()) {
        core_ocr->Stop();
    }
    ocr_said.clear();
}

namespace {
/// The games whose text area was asked for once (a setting).
bool AreaAsked(const QString& id) {
    return QSettings().value(QStringLiteral("ocr/area_asked")).toStringList().contains(id);
}
} // namespace

void MainWindow::StartCoreOcr() {
    StopCoreOcr();
    if (!ReadingMode() || !game_open || playing_id.isEmpty()) {
        return;
    }
    // A game a script reads is read by OCR only in the text areas drawn for it, beside the script.
    const bool scripted = PlayingHasScript();
    Lines::Sources sources = Lines::Load(SharedFolder());
    const Lines::CoreGame* game = Lines::GameOf(sources, playing_id);
    if (game == nullptr && scripted) {
        return;
    }
    if (game == nullptr) {
        // A game no script reads: read by the built-in engine from its lower third, once the
        // engine is downloaded, unless that was turned off. It is then listed on the OCR page.
        if (!sources.ocr.auto_games || OcrWhere(sources.ocr) != Lines::OcrBuiltIn) {
            return;
        }
        if (!LocalOcr::Ready()) {
            // Asked about in the game the first time (ShowWhereText).
            if (AreaAsked(playing_id) && ocr_download == nullptr) {
                ReaderUi::Notify(QStringLiteral("No game script found. To read this game, download OCR from Game menu › Reading."));
            }
            return;
        }
        Lines::CoreGame found = PlayingCoreGame();
        found.on = true;
        Lines::SetGame(sources, found);
        Lines::Save(SharedFolder(), sources);
        game = Lines::GameOf(sources, playing_id);
        if (game == nullptr) {
            return;
        }
    }
    if (!game->on || (scripted && !Lines::HasAreas(*game))) {
        return;
    }
    if (!Lines::HasAreas(*game) && OcrWhere(sources.ocr) != Lines::OcrBuiltIn) {
        ReaderUi::Notify(QStringLiteral("OCR is on. When text is on the screen, choose Game menu › Reading › Set OCR text area."));
        return;
    }
    if (core_ocr == nullptr) {
        core_ocr = new CoreOcr(this);
        connect(&ReaderUi::ReaderSession::Instance(), &ReaderUi::ReaderSession::LinePresented, this,
                [this](const ReaderApp::PresentedLine& presented) { AreaAtFirstLine(presented.line.text); });
        connect(core_ocr, &CoreOcr::StatusChanged, this, [this] {
            // What OCR says, over the game, each state once ("reading · http://…").
            const QString status = core_ocr->Status();
            const QString state = status.section(QStringLiteral(" · "), 0, 0);
            if (core_ocr->Running() && !state.isEmpty() && state != ocr_said && state != QStringLiteral("idle") && state != QStringLiteral("answers")) {
                ocr_said = state;
                if (state == QStringLiteral("reading") && PlayingHasScript()) {
                    return; // the game script reads it; its text areas need no word over the game
                }
                ReaderUi::Notify(state == QStringLiteral("reading") ? QStringLiteral("OCR active") : core_ocr->Said());
            }
        });
    }
    QString error;
    if (!core_ocr->Start(*game, OcrInUse(sources.ocr), error)) {
        ReaderUi::Notify(error);
    }
}

void MainWindow::SetCoreOcrOn(bool on) {
    if (current == nullptr || playing_id.isEmpty()) {
        return;
    }
    Lines::Sources sources = Lines::Load(SharedFolder());
    Lines::CoreGame game = PlayingCoreGame();
    const bool known = Lines::GameOf(sources, playing_id) != nullptr;
    game.on = on;
    if (!known && !on) {
        return;
    }
    Lines::SetGame(sources, game);
    Lines::Save(SharedFolder(), sources);
    ShelveOcrGames();
    if (!on) {
        StopCoreOcr();
        ReaderUi::Notify(QStringLiteral("OCR off"));
    } else if (Lines::HasAreas(game)) {
        StartCoreOcr();
    } else {
        // Its text's area first, over the picture as it stands (after the menu has closed).
        QTimer::singleShot(0, this, [this] { AskCoreArea(); });
    }
}

namespace {
/// A picture with nothing on it: none at all, or one colour all over (a game still starting).
bool Plain(const QImage& picture) {
    int darkest = 255, lightest = 0;
    for (int y = 0; y < picture.height(); y += 4) {
        for (int x = 0; x < picture.width(); x += 4) {
            const int grey = qGray(picture.pixel(x, y));
            darkest = std::min(darkest, grey);
            lightest = std::max(lightest, grey);
        }
    }
    return lightest - darkest < 24;
}
void KeepAreaAsked(const QString& id) {
    QSettings settings;
    QStringList asked = settings.value(QStringLiteral("ocr/area_asked")).toStringList();
    if (!asked.contains(id)) {
        settings.setValue(QStringLiteral("ocr/area_asked"), asked << id);
    }
}
} // namespace

void MainWindow::AskWhereText(bool added) {
    area_on_text.clear();
    if (!ReadingMode() || !game_open || playing_id.isEmpty() || PlayingHasScript() || (!added && AreaAsked(playing_id))) {
        return;
    }
    const Lines::Sources sources = Lines::Load(SharedFolder());
    const Lines::CoreGame* known = Lines::GameOf(sources, playing_id);
    if (known != nullptr ? !known->on || Lines::HasAreas(*known) : !sources.ocr.auto_games) {
        return; // it has its areas, or the player wants no OCR for it
    }
    // Once the game shows something (not a black or plain screen), and nothing else is open over it.
    auto* wait = new QTimer(this);
    wait->setInterval(1500);
    auto looking = std::make_shared<bool>(false);
    connect(wait, &QTimer::timeout, this, [this, wait, looking, id = playing_id] {
        if (!game_open || playing_id != id || PlayingHasScript()) { // a script may come in after the start
            wait->deleteLater();
            return;
        }
        if (*looking || pages->currentWidget() != screen || MenuOverGame()) {
            return;
        }
        *looking = true;
        ReaderUi::GrabPicture(160, [this, looking, id, waiting = QPointer<QTimer>(wait)](const QImage& picture) {
            *looking = false;
            if (!waiting || current == nullptr || playing_id != id || pages->currentWidget() != screen || MenuOverGame() || Plain(picture)) {
                return;
            }
            waiting->stop();
            waiting->deleteLater();
            ShowWhereText(id);
        });
    });
    wait->start();
}

std::optional<OcrEngines::Engine> MainWindow::EngineToGet() {
    const Lines::OcrSettings ocr = Lines::Load(SharedFolder()).ocr;
    if (OcrWhere(ocr) != Lines::OcrBuiltIn || LocalOcr::Ready()) {
        return std::nullopt;
    }
    const QList<OcrEngines::Engine> engines = OcrEngines::List();
    const OcrEngines::Engine* engine = OcrEngines::Find(engines, OcrEngines::Chosen(ocr.builtin_engine));
    return engine != nullptr ? std::optional(*engine) : std::nullopt;
}

void MainWindow::GetOcrEngine() {
    const std::optional<OcrEngines::Engine> engine = EngineToGet();
    if (!engine || ocr_download != nullptr) {
        return;
    }
    const auto say = [this](const QString& text) { game_open ? ReaderUi::Notify(text) : home->Notify(text); };
    ocr_download = new OcrEngines::Download(*engine, this);
    connect(ocr_download, &OcrEngines::Download::Progress, this,
            [say, name = engine->name, told = std::make_shared<qint64>(0)](qint64 done, qint64 total) {
                // Said at each quarter: the game goes on meanwhile.
                const qint64 quarter = total > 0 ? done * 4 / total : 0;
                if (quarter > *told && quarter < 4) {
                    *told = quarter;
                    say(QStringLiteral("Downloading %1: %2%").arg(name).arg(quarter * 25));
                }
            });
    connect(ocr_download, &OcrEngines::Download::Finished, this, [this, say, name = engine->name, id = playing_id](bool ok, const QString& error) {
        ocr_download->deleteLater();
        ocr_download = nullptr;
        if (!ok) {
            say(error.isEmpty() ? QStringLiteral("Couldn't download %1").arg(name) : error);
            return;
        }
        LocalOcr::Reset();
        say(QStringLiteral("%1 is ready").arg(name));
        if (current != nullptr && !id.isEmpty() && playing_id == id && !PlayingHasScript()) {
            // It was asked for in this game, so OCR is on for it whatever the general setting is.
            Lines::Sources sources = Lines::Load(SharedFolder());
            if (Lines::GameOf(sources, id) == nullptr) {
                Lines::CoreGame game = PlayingCoreGame();
                game.on = true;
                Lines::SetGame(sources, game);
                Lines::Save(SharedFolder(), sources);
                ShelveOcrGames();
            }
            StartCoreOcr();
            AskWhereText(true);
        }
    });
    say(QStringLiteral("Downloading %1. You can keep playing").arg(engine->name));
    ocr_download->Start();
}

void MainWindow::ShowWhereText(const QString& id) {
    if (const std::optional<OcrEngines::Engine> engine = EngineToGet()) {
        if (ocr_download != nullptr) {
            return; // asked again once it is here
        }
        OpenPickerOverlay(QStringLiteral("Read this game with OCR?"),
                          {QStringLiteral("Download %1 · %2 MB").arg(engine->name).arg(std::max<qint64>(1, engine->Size() / 1000000)),
                           QStringLiteral("Choose another engine"), QStringLiteral("Not now")},
                          0,
                          [this, id](int index) {
                              KeepAreaAsked(id);
                              if (playing_id != id) {
                                  return;
                              }
                              if (index == 0) {
                                  GetOcrEngine();
                              } else if (index == 1) {
                                  AskCoreArea(); // its engine step comes first
                              }
                          },
                          QStringLiteral("This game has no game script."));
        connect(game_picker, &QObject::destroyed, this, [id] { KeepAreaAsked(id); });
        qInfo("ocr: %s has no script and no engine is here: the download is offered", qPrintable(id));
        return;
    }
    const Lines::OcrSettings use = OcrInUse(Lines::Load(SharedFolder()).ocr);
    const bool engine = !use.address.isEmpty() && (use.address != Lines::BuiltInAddress || LocalOcr::Ready());
    const bool reads = engine && core_ocr != nullptr && core_ocr->Running();
    // Text is seldom on the screen this early: waiting for it comes first where OCR can see it.
    QStringList choices;
    if (reads) {
        choices.append(QStringLiteral("Choose it when text appears"));
    }
    choices.append(QStringLiteral("Choose it now"));
    choices.append(QStringLiteral("Not now"));
    const auto later = std::make_shared<bool>(false); // asked for again should the game end before any text
    OpenPickerOverlay(QStringLiteral("Where is the game's text?"), choices, -1, [this, id, reads, later](int index) {
        if (playing_id != id) {
            return;
        }
        const int choice = reads ? index : index + 1;
        if (choice == 0) {
            area_on_text = id;
            *later = true;
            if (const auto& line = ReaderUi::ReaderSession::Instance().Current(); line && core_ocr != nullptr && core_ocr->Handed() > 0) {
                AreaAtFirstLine(line->line.text); // some stands there already
            }
        } else if (choice == 1) {
            KeepAreaAsked(id);
            AskCoreArea();
        } else {
            KeepAreaAsked(id);
            ReaderUi::Notify(QStringLiteral("To set it later: Game menu › Reading › Set OCR text area"));
        }
    }, reads    ? QStringLiteral("OCR reads the lower third of the picture until you choose a text area.")
       : engine ? QStringLiteral("This game has no game script. OCR can read it once you choose a text area.")
                : QStringLiteral("This game has no game script. OCR can read it once you choose an engine and a text area."));
    // Closed without an answer: not asked again by itself.
    connect(game_picker, &QObject::destroyed, this, [id, later] {
        if (!*later) {
            KeepAreaAsked(id);
        }
    });
    qInfo("ocr: asked where %s's text is", qPrintable(id));
}

void MainWindow::AskCoreArea() {
    if (current == nullptr || playing_id.isEmpty() || pages->currentWidget() != screen) {
        return;
    }
    const QString id = playing_id;
    ReaderUi::GrabPicture(1920, [this, id](const QImage& picture) {
        if (current == nullptr || playing_id != id || pages->currentWidget() != screen) {
            return;
        }
        if (picture.isNull()) {
            ReaderUi::Notify(QStringLiteral("Couldn't take a picture of the game. Try again once it shows something"));
            return;
        }
        StopCoreOcr();
        const Lines::CoreGame game = PlayingCoreGame();
        const QList<Lines::Box> boxes = Lines::AreasForEditor(game);
        // Furoshiki's page over the game, which stands still meanwhile (as its settings pages do).
        ReaderUi::ProgramPaused(true);
        ReaderUi::SetScreenShown(false);
        pages->setCurrentWidget(home);
        home->SetPlaying(false);
        home->setFocus();
        home->AskCoreArea(game.title, picture, boxes, PlayingHasScript(), [this, id](bool taken, const QList<Lines::Box>& drawn) {
            if (current == nullptr || playing_id != id) {
                return;
            }
            if (taken && !drawn.isEmpty()) {
                Lines::Sources sources = Lines::Load(SharedFolder());
                Lines::CoreGame game = PlayingCoreGame();
                Lines::SetAreas(game, drawn);
                game.on = true;
                Lines::SetGame(sources, game);
                Lines::Save(SharedFolder(), sources);
                ShelveOcrGames();
            }
            pages->setCurrentWidget(screen);
            home->SetPlaying(true);
            ReaderUi::SetScreenShown(true);
            screen->setFocus();
            ReaderUi::ProgramPaused(false);
            StartCoreOcr();
        });
    });
}

void MainWindow::AreaAtFirstLine(const QString& text) {
    if (area_on_text.isEmpty() || area_on_text != playing_id || text.trimmed().size() < 4) {
        return;
    }
    if (pages->currentWidget() != screen || MenuOverGame()) {
        // Something is over the game (the question itself, closing): once it has gone.
        QTimer::singleShot(500, this, [this, text] { AreaAtFirstLine(text); });
        return;
    }
    KeepAreaAsked(area_on_text);
    area_on_text.clear();
    AskCoreArea(); // the text is on the screen: pictured as it stands
}

void MainWindow::ReadAskedBoxes() {
    if (core_ocr == nullptr || !core_ocr->Running()) {
        if (current != nullptr) {
            // The Game menu's row that starts it: OpenMenu has the same two cases.
            ReaderUi::Notify(HasScript(playing_id) ? QStringLiteral("OCR is off for this game. Open Game menu › Reading › Set OCR text area to turn it on.")
                                                   : QStringLiteral("OCR is off. Open Game menu › Reading and turn on Use OCR for this game."));
        }
        return;
    }
    core_ocr->ReadAsked([](bool ok, const QString& what) {
        if (!ok) {
            ReaderUi::Notify(what.isEmpty() ? QStringLiteral("No text found in the text areas") : what);
        }
    });
}

void MainWindow::MakeStrip() {
    if (strip != nullptr) {
        return;
    }
    strip = new TextStrip(this);
    connect(&strip->Lookups(), &ReaderUi::LookupFlow::Opened, this, [this] { companion_lookups_last = false; });
    strip->close_wanted = [this] { EndLines(); };
    connect(&ReaderUi::ReaderSession::Instance(), &ReaderUi::ReaderSession::LinePresented, strip, [this](const ReaderApp::PresentedLine& presented) {
        if (presented.line.IsChoice()) {
            return;
        }
        if (lines != nullptr && lines->Running()) {
            strip->SetLine(presented);
        } else if (hook != nullptr && hook->Running()) {
            strip->SetLine(presented);
            PlaceHooked(presented);
        } else if (ocr != nullptr && ocr->Running()) {
            // In the strip, and where OCR says its characters are over the game's window.
            strip->SetLine(presented);
            overlay->SetLine(presented, ocr->Boxes());
            PlaceOverlay();
        }
    });
}

void MainWindow::PlaceHooked(const ReaderApp::PresentedLine& presented) {
    if (placer == nullptr || !placer->Configured() || overlay == nullptr) {
        return;
    }
    overlay->SetPlace({}, false); // the line before is no longer where it was
    const int generation = ++place_generation;
    // A moment for the game to draw it, then its window's picture, then OCR's reading.
    QTimer::singleShot(350, this, [this, presented, generation] {
        if (generation != place_generation || hook == nullptr || !hook->Running()) {
            return;
        }
        GameWindowAside([this, presented, generation](const Windows::Entry& window) {
            if (window.title.isEmpty() || generation != place_generation) {
                return;
            }
            Windows::GrabAside(window, this, [this, presented, generation](const QImage& picture) {
                if (generation == place_generation && !picture.isNull() && placer->Push(picture)) {
                    PlaceSeen(presented, generation);
                }
            });
        });
    });
}

void MainWindow::PlaceSeen(const ReaderApp::PresentedLine& presented, int generation) {
    QTimer::singleShot(250, this, [this, presented, generation] {
        if (generation != place_generation) {
            return;
        }
        auto* once = new QObject(this);
        connect(placer, &OcrClient::Placed, once, [this, presented, generation, once](bool ok, const QString& seen, const QList<QRectF>& layout) {
            once->deleteLater();
            if (generation == place_generation) {
                HookedPlaced(presented, ok, seen, layout);
            }
        });
        placer->Test(place_area);
    });
}

void MainWindow::HookedPlaced(const ReaderApp::PresentedLine& presented, bool ok, const QString& seen, const QList<QRectF>& layout) {
    if (!ok || hook == nullptr || !hook->Running()) {
        return;
    }
    int matched = 0;
    const QList<QRectF> boxes = Lines::PlaceAlong(presented.line.text, seen, layout, &matched);
    const int length = static_cast<int>(presented.line.text.toUcs4().size());
    if (length == 0 || matched * 2 < length) {
        // Not there as the hook has it: the whole window is read next time.
        if (place_area != QRectF(0, 0, 1, 1)) {
            place_area = QRectF(0, 0, 1, 1);
            PlaceHooked(presented);
        }
        return;
    }
    // Where it stood, a little round it, is read first next time: quicker than the whole window.
    QRectF found;
    for (const QRectF& box : boxes) {
        if (!box.isEmpty()) {
            found = found.isNull() ? box : found.united(box);
        }
    }
    place_area = found.adjusted(-0.08, -0.12, 0.08, 0.12).intersected(QRectF(0, 0, 1, 1));
    overlay->SetLine(presented, boxes);
    GameWindowAside([this, generation = place_generation](const Windows::Entry& window) {
        if (generation == place_generation && overlay != nullptr) {
            overlay->SetPlace(Windows::Place(window), !window.title.isEmpty());
        }
    });
}

void MainWindow::PlaceOverlay() {
    if (overlay != nullptr && ocr != nullptr) {
        overlay->SetPlace(ocr->Place(), ocr->Running() && ocr->OnScreen());
    }
}

// ---- The companion (companion_window.h) ----

void MainWindow::UndoLastCard() {
    // The last card is the last one of any window. The one read in says how it went.
    ReaderUi::LookupFlow* flow = ReadingFlow();
    if (flow == nullptr) {
        flow = ReaderUi::GameLookups();
    }
    if (flow != nullptr) {
        flow->UndoLast();
    }
}

ReaderUi::LookupFlow* MainWindow::ReadingFlow() {
    // The companion's line was where a word was looked up last: its cards are made and taken
    // back there.
    if (companion_lookups_last && companion != nullptr && companion_on) {
        return &companion->Lookups();
    }
    if (companion_core) {
        return ReaderUi::GameLookups(); // a console's game: the reader's over its picture
    }
    const bool on_layer = overlay != nullptr && ocr != nullptr && ocr->Running();
    if (on_layer) {
        return &overlay->Lookups();
    }
    return strip != nullptr ? &strip->Lookups() : nullptr;
}

void MainWindow::MakeCompanion() {
    if (companion != nullptr) {
        return;
    }
    companion = new CompanionWindow;
    connect(&companion->Lookups(), &ReaderUi::LookupFlow::Opened, this, [this] { companion_lookups_last = true; });
    // What the popup's card says, in the companion's bar too.
    connect(&ReaderUi::ReaderSession::Instance(), &ReaderUi::ReaderSession::LinePresented, companion, [this](const ReaderApp::PresentedLine& presented) {
        if (companion_on && !presented.line.IsChoice()) {
            companion->AddLine(presented);
        }
    });
    connect(&ReaderUi::ReaderSession::Instance(), &ReaderUi::ReaderSession::CardAdded, companion,
            [this](const QString& sentence, const QString& expression, const QString& reading, int first, int length,
                   const QByteArray& picture) {
                if (companion_on) {
                    companion->AddCard(sentence, expression, reading, first, length, picture);
                }
            });
    connect(&ReaderUi::ReaderSession::Instance(), &ReaderUi::ReaderSession::CardUndone, companion, [this] { companion->TakeCard(); });
    companion_watch = new QTimer(this);
    companion_watch->setInterval(1500);
    connect(companion_watch, &QTimer::timeout, this, [this] {
        // The hooked game closed after it was read: the reading ends with it, and the library
        // comes back (WatchHooks hooks it again when it next starts).
        if (hook == nullptr || !hook->Running() || companion == nullptr || !companion_on) {
            return;
        }
        if (hook->Engine().Attached()) {
            companion_attached = true;
        } else if (companion_attached && !companion_looks) {
            companion_looks = true;
            Hooks::ProgramsAside(this, [this, id = hook->GameId()](const QList<Hooks::Program>& programs) {
                companion_looks = false;
                if (!companion_on || !companion_attached || !hook->Running() || hook->GameId() != id || hook->Engine().Attached() ||
                    Hooks::ProgramNamed(hook->Of().process, programs)) {
                    return;
                }
                qInfo("companion: %s closed, the reading ends", qUtf8Printable(hook->Of().process));
                EndLines();
            });
        }
    });
}

void MainWindow::CompanionFigures(CompanionWindow::Info& info) {
    // The figures of the game's statistics line: paused and idle time are not counted.
    auto& session = ReaderUi::ReaderSession::Instance();
    if (const auto& counters = session.SessionActivity()) {
        info.active_ms = counters->active_ms;
        info.characters = counters->characters;
        const std::optional<double> speed = counters->CharactersPerHour();
        if (speed && counters->active_ms >= ReaderApp::SessionSummary::SpeedAfterMs) {
            info.per_hour = *speed;
        }
    } else {
        info.active_ms = 0;
    }
    info.paused = session.Settings().StatsPaused();
}

QWidget* MainWindow::CompanionBacklog(QWidget* parent, double text, const QColor& ground) {
    // The Backlog tab: the backlog list of the game's screen, in the companion's ground.
    Home::ChoicePicker::Colours colours = OverlayColours();
    colours.scale = 0.78 * text;
    colours.card = ground;
    colours.blur = false;
    auto* list = Home::GameBacklogOverlay::Embed(parent, colours, [this](const QString& said) {
        if (companion != nullptr && companion_on) {
            companion->Say(said);
        }
    }, Home::CompanionWindow::PauseInk(ground));
    companion_backlog = list;
    return list;
}

void MainWindow::OpenCoreCompanion() {
    // Opened again: closed. A title of this computer being read has the companion already.
    if (companion_on) {
        if (companion_core) {
            EndCompanion();
        }
        return;
    }
    if (current == nullptr || playing_id.isEmpty()) {
        return;
    }
    MakeCompanion();
    const PageTheme screen_look = home->LookOfScreen();
    companion->SetLook({screen_look, home->LookOfStrip().text});
    auto& session = ReaderUi::ReaderSession::Instance();
    CompanionWindow::Actions actions;
    actions.info = [this]() {
        CompanionWindow::Info info;
        info.state = CompanionWindow::Info::Reading;
        info.words = ReaderUi::ReaderSession::Instance().ConsoleName().toUpper();
        CompanionFigures(info);
        return info;
    };
    // The game's own lookups make and take back its cards (ReadingFlow), as its Quick menu does.
    actions.card = [this] {
        const auto& current_line = ReaderUi::ReaderSession::Instance().Current();
        ReaderUi::LookupFlow* flow = ReadingFlow();
        if (!current_line || flow == nullptr) {
            companion->Say(QStringLiteral("No line yet"));
            return;
        }
        flow->MineSentence(*current_line);
    };
    actions.undo = [this] { UndoLastCard(); };
    // Its cross closes it; the game goes on in the program's window, which never gives way to it.
    actions.stop = [this] { EndCompanion(); };
#ifndef READER_NO_EXPLAIN
    actions.explain = [this] { ReaderUi::RunExplainDialog(companion); };
#endif
    actions.title_id = playing_id;
    actions.guide_service = Home::Services::Of(QStringLiteral("furochibi"));
    actions.game_id = playing_id;
    actions.game_title = session.GameTitle();
    if (const QString entry = GuideEntry(playing_id); !entry.isEmpty()) {
        actions.guide = [this, entry] { return &OpenGuide(entry); };
    }
    actions.pause = [this] { ToggleReadingClock(); };
    actions.menu = [this] { return CompanionMenu(); };
    actions.backlog = [this, ground = screen_look.ground](QWidget* parent, double text) { return CompanionBacklog(parent, text, ground); };
    // Its cover as the shelf shows it: the library's file for the game, else the built-in or found ones.
    QString cover;
    for (const Game& game : Load(SharedFolder()).games) {
        if (game.id == playing_id && !game.cover.isEmpty()) {
            cover = game.cover;
            break;
        }
    }
    companion->Begin(home->ShelfNameOf(playing_id, session.GameTitle()), home->TitleCoverOf(playing_id, cover), QString(), actions);
    if (const auto& current_line = session.Current()) {
        companion->AddLine(*current_line);
    }
    companion_on = true;
    companion_core = true;
    companion_lookups_last = false;
    companion->Place();
    companion->show();
    companion->raise();
    qInfo("companion: opened beside %s", qUtf8Printable(playing_id));
}

void MainWindow::StartCompanion(const Lines::Title& title) {
    const bool by_hook = hook != nullptr && hook->Running() && hook->GameId() == title.id;
    const bool by_ocr = !by_hook && ocr != nullptr && ocr->Running() && ocr->GameId() == title.id;
    const bool by_lines = !by_hook && !by_ocr && lines != nullptr && lines->Running() && lines->GameId() == title.id;
    if (!by_hook && !by_ocr && !by_lines) {
        return;
    }
    MakeCompanion();
    companion_core = false;
    companion_lookups_last = false;
    // How a card ended (and other words of the lookups) shows in the companion's bar too.
    if (strip != nullptr) {
        strip->Lookups().notify = [this](const QString& text) {
            strip->Say(text);
            if (companion != nullptr && companion_on) {
                companion->Say(text);
            }
        };
    }
    if (overlay != nullptr) {
        overlay->Lookups().notify = [this](const QString& text) {
            if (companion != nullptr && companion_on) {
                companion->Say(text);
            } else {
                home->Notify(text);
            }
        };
    }
    const PageTheme screen_look = home->LookOfScreen();
    const StripTheme strip_look = home->LookOfStrip();
    companion->SetLook({screen_look, strip_look.text});

    if (by_hook || by_ocr) {
        read_title = title;
    }
    CompanionWindow::Actions actions;
    const QString source = by_hook || by_ocr ? QStringLiteral("SOURCE") : QStringLiteral("LINES");
    actions.info = [this, by_hook, by_ocr]() {
        CompanionWindow::Info info;
        if (by_hook && hook != nullptr && hook->Running()) {
            const Hooks::Runner& runner = hook->Engine();
            const QString program = hook->Of().process;
            info.state = runner.Running() && runner.Attached() ? CompanionWindow::Info::Reading
                         : !runner.Fault().isEmpty()            ? CompanionWindow::Info::Fault
                                                                : CompanionWindow::Info::Waiting;
            info.words = info.state == CompanionWindow::Info::Reading ? QStringLiteral("HOOKED")
                         : info.state == CompanionWindow::Info::Fault ? QStringLiteral("STOPPED")
                                                                      : QStringLiteral("WAITING FOR %1").arg(program.toUpper());
            const QString script = hook->Of().script;
            const auto engine = Hooks::EngineOf(hook->Of().engine);
            info.rows = {{QStringLiteral("Text hook"), engine ? Hooks::NameOf(*engine) : hook->Label()},
                         {QStringLiteral("Text position"), OcrEngineShown()},
                         {QStringLiteral("Program"), program},
                         {QStringLiteral("Clean up"), CleanUpShown()}};
            if (!script.isEmpty()) {
                info.rows.append({QStringLiteral("Script"), script});
            }
            info.said = runner.Said();
            if (!runner.Fault().isEmpty() && !info.said.contains(runner.Fault())) {
                info.said.append(runner.Fault());
            }
            CompanionWays(info);
        } else if (by_ocr && ocr != nullptr && ocr->Running()) {
            const QString said = ocr->Said();
            const bool waiting = said.startsWith(QStringLiteral("Waiting"));
            info.state = waiting ? CompanionWindow::Info::Waiting : CompanionWindow::Info::Reading;
            info.words = waiting ? QStringLiteral("WAITING FOR THE WINDOW") : QStringLiteral("READING BY OCR");
            const auto areas = 1 + ocr->Of().more.size();
            info.rows = {{QStringLiteral("Window"), ocr->WindowTitle()},
                         {QStringLiteral("OCR engine"), OcrEngineShown()},
                         {QStringLiteral("Text areas"), QString::number(areas)}};
            info.said = {said};
            CompanionWays(info);
        } else if (lines != nullptr && lines->Running()) {
            info.state = CompanionWindow::Info::Reading;
            info.words = lines->Describe().label.toUpper();
            info.rows = {{QStringLiteral("From"), lines->Describe().label}, {QStringLiteral("Status"), lines->Status()}};
            info.said = {lines->Said()};
        }
        CompanionFigures(info);
        return info;
    };
    actions.card = [this] {
        const auto& current_line = ReaderUi::ReaderSession::Instance().Current();
        ReaderUi::LookupFlow* flow = ReadingFlow();
        if (!current_line || flow == nullptr) {
            companion->Say(QStringLiteral("No line yet"));
            return;
        }
        flow->MineSentence(*current_line);
    };
    actions.undo = [this] { UndoLastCard(); };
    actions.library = [this] {
        pages->setCurrentWidget(home);
        home->ShowAsSet();
        raise();
        activateWindow();
        // The companion stays over the library, with the way back to the game.
        QTimer::singleShot(150, this, [this] {
            if (companion != nullptr && companion_on && !X11::Gamescope()) {
                companion->raise();
                companion->update();
            }
        });
        qInfo("companion: the library opened from it");
    };
    actions.library_shown = [this] { return isVisible() && !isMinimized(); };
    actions.back_to_game = [this] {
        if (companion_step) {
            home->LeaveStep(); // an OCR step opened from the companion; leaving it comes back here
            return;
        }
        // The library gives way and the game, the window under it, is in front again.
        hide();
        if (companion != nullptr && companion_on) {
            companion->raise();
        }
        qInfo("companion: back to the game from the library");
    };
    actions.stop = [this] { EndLines(); };
    actions.stop_label = by_hook ? QStringLiteral("STOP HOOK") : QStringLiteral("STOP READING");
    actions.restart_label = by_hook ? QStringLiteral("RELOAD SCRIPT") : by_ocr ? QStringLiteral("RESTART") : QStringLiteral("RECONNECT");
    if (by_hook) {
        const auto use = [this](const Lines::OcrSettings& now) {
            if (!now.address.isEmpty() && (now.address != Lines::BuiltInAddress || LocalOcr::Ready())) {
                if (overlay == nullptr) {
                    overlay = new OcrOverlay(this);
                    connect(&overlay->Lookups(), &ReaderUi::LookupFlow::Opened, this, [this] { companion_lookups_last = false; });
                    overlay->SetAccent(home->LookOfStrip().accent);
                }
                if (placer == nullptr) {
                    placer = new OcrClient(this);
                }
                placer->Set(now);
                placer->Choose();
                place_area = QRectF(0, 0, 1, 1);
                if (const auto& line = ReaderUi::ReaderSession::Instance().Current()) {
                    PlaceHooked(*line);
                }
            } else if (placer != nullptr) {
                placer->Set({});
            }
        };
        actions.changes = {{QStringLiteral("Text hook"), QStringLiteral("CHANGE"), {}, [this] { ChooseTextHook(); }, {}, {}},
                           {QStringLiteral("Text position"), QStringLiteral("CHANGE"), [this, use] { return CompanionEngines(use); }, {}, {}, {}},
                           {QStringLiteral("Clean up"), QStringLiteral("EDIT"), [this] { return CompanionCleanUp(); }, {}, {}, {}}};
    } else if (by_ocr) {
        actions.changes = {
            {QStringLiteral("Window"), QStringLiteral("CHANGE"), [this] { return CompanionWindows(); }, {}, QStringLiteral("No windows are open"), QStringLiteral("CHOOSE WINDOW")},
            {QStringLiteral("OCR engine"), QStringLiteral("CHANGE"),
             [this] {
                 return CompanionEngines([this](const Lines::OcrSettings& now) {
                     if (ocr != nullptr && ocr->Running()) {
                         ocr->Change(ocr->Of(), now);
                     }
                 });
             },
             {}, {}, {}},
            {QStringLiteral("Text areas"), QStringLiteral("EDIT"), {}, [this] { AskWindowArea(); }, {}, {}},
        };
    }
    actions.read_by = [this](bool by_hook) { QTimer::singleShot(0, this, [this, by_hook] { ReadOnBy(by_hook); }); };
    actions.answer = [this](bool yes) {
        if (yes) {
            QTimer::singleShot(0, this, [this] { ReadOnBy(true); });
        } else if (ChangeReadTitle([](Lines::Title& known) { known.hooks = QStringLiteral("kept"); })) {
            qInfo("hook try: the user stays with OCR");
        }
    };
    actions.restart = [this, title] {
        // Stopped and read again: the script and the program's bytes are read afresh.
        EndLines();
        QString error;
        if (!ReadLines(Lines::PathOf(title), error)) {
            home->Notify(error);
            if (companion != nullptr && companion_on) {
                companion->Say(error);
            }
        }
    };
#ifndef READER_NO_EXPLAIN
    actions.explain = [this] { ReaderUi::RunExplainDialog(companion); };
#endif
    actions.title_id = title.id;
    actions.guide_service = Home::Services::Of(QStringLiteral("furochibi"));
    actions.game_id = title.id;
    actions.game_title = title.title;
    if (const QString entry = GuideEntry(title.id); !entry.isEmpty()) {
        actions.guide = [this, entry] { return &OpenGuide(entry); };
    }
    if (overlay != nullptr && by_ocr) {
        actions.layer_label = QStringLiteral("LAYER");
        actions.layer_on = [this] { return overlay != nullptr && !overlay->Hidden(); };
        actions.set_layer = [this](bool on) {
            overlay->SetHidden(!on);
            PlaceOverlay();
        };
    } else if (strip != nullptr) {
        actions.layer_label = QStringLiteral("TEXT PANEL");
        actions.layer_on = [this] { return strip != nullptr && strip->isVisible(); };
        actions.set_layer = [this](bool on) { strip->setVisible(on); };
    }
    actions.pause = [this] { ToggleReadingClock(); };
    actions.menu = [this] { return CompanionMenu(); };
    actions.backlog = [this, ground = screen_look.ground](QWidget* parent, double text) { return CompanionBacklog(parent, text, ground); };
    if (overlay != nullptr) {
        overlay->SetHidden(false); // a new reading shows its layer
    }
    const bool shown = companion_on;
    companion->Begin(home->ShelfNameOf(title.id, title.title), home->TitleCoverOf(title.id, Lines::CoverOf(SharedFolder(), title.id)), source, actions);
    if (const auto& current_line = ReaderUi::ReaderSession::Instance().Current()) {
        companion->AddLine(*current_line);
    }
    companion_attached = false;
    companion_watch->start();
    companion_on = true;
    WatchReadingKeys(true);
    // A controller's shortcuts while a game of this computer is read: no emulator runs, so the
    // reader would refuse them; those that make sense beside such a game are done here.
    ReaderUi::ReaderController::ActionTaker() = [this](const QString& name) {
        if (companion == nullptr || !companion_on) {
            return false;
        }
        if (name == QStringLiteral("reader_pause_stats")) {
            ToggleReadingClock();
        } else if (name == QStringLiteral("reader_backlog")) {
            ShowHiddenCompanion();
            companion->SetOpen(true);
            companion->SetTab(CompanionWindow::Backlog);
        } else if (name == QStringLiteral("reader_sentence_card")) {
            companion->Press(QStringLiteral("card"));
        } else if (name == QStringLiteral("reader_menu")) {
            ShowHiddenCompanion();
            companion->SetOpen(true);
            companion->SetTab(CompanionWindow::Menu);
        } else {
            return false;
        }
        return true;
    };
    // gamescope (the Steam Deck's Game Mode) shows one window at a time: a companion shown there
    // would take the game's place on the screen. It is kept out of sight and goes on keeping
    // the reading's lines and cards; the layer and the popup go over the game as elsewhere.
    // A PC game started without its companion keeps it out of sight the same way: the reading,
    // its shortcuts and the end of the reading when the game closes still go through it.
    const bool unseen = X11::Gamescope() || (by_hook && !companion_wanted);
    if (!unseen && (!shown || !companion->isVisible())) {
        companion->Place();
        companion->show();
    }
    if (!unseen) {
        companion->raise();
    }
    // The program's own window gives way: the game is another program's window.
    hide();
    qInfo("companion: %s read by %s%s", qUtf8Printable(title.title), qUtf8Printable(source),
          !unseen ? "" : X11::Gamescope() ? ", out of sight (gamescope shows one window)" : ", out of sight (started without it)");
}

/// A PC game's companion kept out of sight (started without it) is shown; never under
/// gamescope, which shows one window at a time.
void MainWindow::ShowHiddenCompanion() {
    if (companion == nullptr || X11::Gamescope() || companion->isVisible()) {
        return;
    }
    companion_wanted = true;
    companion->Place();
    companion->show();
    companion->raise();
}

QList<CompanionWindow::Actions::Row> MainWindow::CompanionMenu() {
    QList<CompanionWindow::Actions::Row> rows;
    // The newest line read, counted or taken out of the statistics, as in the Game menu.
    auto& reader = ReaderUi::ReaderSession::Instance();
    if (const std::optional<ReaderApp::PresentedLine>& last = reader.Current(); last && last->backlog_id > 0) {
        std::optional<ReaderApp::BacklogEntry> entry;
        try {
            entry = reader.Database().LineById(last->backlog_id);
        } catch (...) {
        }
        if (entry) {
            const qint64 id = entry->id;
            const bool counted = entry->counted;
            rows.append({counted ? QStringLiteral("Uncount last line") : QStringLiteral("Count last line"), [this, id, counted] {
                             ReaderUi::ReaderSession::Instance().SetLineCountedLater(id, !counted, this, [this, counted](std::optional<bool> changed) {
                                 if (companion != nullptr) {
                                     companion->Say(LineCountedSaid(changed, !counted));
                                 }
                             });
                         }});
        }
    }
    if (guides != nullptr && guides->Ready() && !GuideEntry(companion_core ? playing_id : read_title.id).isEmpty()) {
        // The guide tab shows one route: this goes to the next one.
        const QList<Home::VnGuides::RouteRow> routes = guides->Routes();
        for (int i = 0; i < routes.size() && routes.size() > 1; ++i) {
            if (routes[i].id == guides->Route()) {
                rows.append({QStringLiteral("Guide route: %1").arg(routes[i].title),
                             [this, next = routes[(i + 1) % routes.size()].id] { guides->SetRoute(next); }});
            }
        }
    }
    rows.append({QStringLiteral("Popup"), [this] { PagesFromCompanion([this] { home->ShowSettingsSection(QStringLiteral("Popup")); }); }, true});
    rows.append({QStringLiteral("Anki"), [this] {
                     PagesFromCompanion([this] {
                         home->ShowSettingsSection(QStringLiteral("Anki"));
                         // The Anki setup over its page, as from the Game menu: putting it away
                         // goes back to the game (anki_box->closed).
                         QTimer::singleShot(0, this, [this] {
                             if (anki_box && anki_box->Open()) {
                                 anki_from_menu = true;
                             }
                         });
                     });
                 },
                 true});
    rows.append({QStringLiteral("Dictionaries"), [this] { PagesFromCompanion([this] { home->ShowDictionaries(); }); }, true});
    rows.append({QStringLiteral("More settings"), [this] { PagesFromCompanion([] {}); }, true});
    return rows;
}

void MainWindow::PagesFromCompanion(const std::function<void()>& open) {
    if (companion == nullptr || !companion_on) {
        return;
    }
    if (companion_core) {
        // Beside a console's game: the pages over it, which stands still meanwhile, as from the
        // Game menu; leaving them goes back to the game, the companion as it was.
        ShowSettingsPages();
        open();
        return;
    }
    pages->setCurrentWidget(home);
    // A game of this computer goes on under the pages, but no reading time is counted while they
    // are up, as over a console's game, which stands still under them.
    ReadingHeld(true);
    home->OpenPages([this] {
        anki_from_menu = false;
        ReadingHeld(false);
        // The reading ended meanwhile: the library stays.
        if (companion == nullptr || !companion_on) {
            return;
        }
        hide();
        companion->SetOpen(true);
        companion->SetTab(CompanionWindow::Menu);
        companion->raise();
        qInfo("companion: back from the settings pages");
    });
    open();
    home->ShowAsSet();
    raise();
    activateWindow();
    qInfo("companion: the settings pages opened from its menu");
}

QString MainWindow::OcrEngineShown() const {
    const Lines::OcrSettings ocr_now = Lines::Load(SharedFolder()).ocr;
    if (OcrWhere(ocr_now) == Lines::OcrOnService) {
        const QString address = OcrInUse(ocr_now).address;
        return address.isEmpty() ? QStringLiteral("OCR service (no address set)") : QStringLiteral("OCR service (%1)").arg(QUrl(address).authority());
    }
    const QString name = LocalOcr::EngineName(ocr_now.builtin_engine);
    return LocalOcr::Ready(nullptr, ocr_now.builtin_engine) ? name : QStringLiteral("%1 (not installed)").arg(name);
}

QList<CompanionWindow::Actions::Option> MainWindow::CompanionEngines(const std::function<void(const Lines::OcrSettings& now)>& use) {
    const Lines::OcrSettings ocr_now = Lines::Load(SharedFolder()).ocr;
    const bool on_service = OcrWhere(ocr_now) == Lines::OcrOnService;
    const QString chosen = OcrEngines::Chosen(ocr_now.builtin_engine);
    // Saved, then read with at once.
    const auto take = [this, use](const Lines::OcrSettings& wanted, const QString& said) {
        Lines::Sources sources = Lines::Load(SharedFolder());
        sources.ocr = wanted;
        if (!Lines::Save(SharedFolder(), sources)) {
            companion->Say(QStringLiteral("Couldn't save the OCR settings"));
            return;
        }
        const Lines::OcrSettings now = OcrInUse(sources.ocr);
        if (now.address == Lines::BuiltInAddress) {
            LocalOcr::UseReader(sources.ocr.builtin_engine);
        }
        use(now);
        companion->Say(QStringLiteral("OCR reads with %1").arg(said));
        qInfo("companion: OCR reads with %s", qUtf8Printable(said));
    };
    QList<CompanionWindow::Actions::Option> options;
    for (const QString& id : {OcrEngines::MeikiOcr, OcrEngines::Vocr, OcrEngines::ScreenAi, OcrEngines::OneOcr, OcrEngines::GoogleLens}) {
        if (!OcrEngines::Offered(id)) {
            continue;
        }
        const QString name = LocalOcr::EngineName(id), needs = HomeWindow::EngineNeeds(id);
        const QString side = !needs.isEmpty() ? needs : id == OcrEngines::GoogleLens ? QStringLiteral("Sends each text area to Google") : QString();
        options.append({name, side, !on_service && chosen == id, [this, take, id, name, needs, before = ocr_now] {
                            Lines::OcrSettings wanted = Lines::Load(SharedFolder()).ocr;
                            wanted.where = Lines::OcrBuiltIn;
                            wanted.builtin_engine = id;
                            if (needs.isEmpty()) {
                                take(wanted, name);
                                return;
                            }
                            // Downloaded on the library's own step, then back here.
                            StepFromCompanion([this, take, id, name, wanted, before] {
                                home->AskEngine(id, [this, take, id, name, wanted, before] {
                                    if (!BackToCompanion()) {
                                        return;
                                    }
                                    if (LocalOcr::Ready(nullptr, id)) {
                                        take(wanted, name);
                                        return;
                                    }
                                    // Left before it was there: the engine used until now stays.
                                    take(before, OcrWhere(before) == Lines::OcrOnService ? QStringLiteral("the OCR service")
                                                                                        : LocalOcr::EngineName(before.builtin_engine));
                                });
                            });
                        }});
    }
    const QString service = !ocr_now.service_address.isEmpty() ? ocr_now.service_address : KnownOcrService();
    if (!service.isEmpty()) {
        options.append({QStringLiteral("OCR service"), QUrl(service).authority(), on_service, [take] {
                            Lines::OcrSettings wanted = Lines::Load(SharedFolder()).ocr;
                            wanted.where = Lines::OcrOnService;
                            take(wanted, QStringLiteral("the OCR service"));
                        }});
    }
    return options;
}

bool MainWindow::ChangeReadTitle(const std::function<void(Lines::Title& title)>& change) {
    Lines::Sources sources = Lines::Load(SharedFolder());
    for (Lines::Title& known : sources.titles) {
        if (known.id == read_title.id) {
            change(known);
            if (!Lines::Save(SharedFolder(), sources)) {
                companion->Say(QStringLiteral("Couldn't save the change. Check that Furoshiki's data folder is writable"));
                return false;
            }
            read_title = known;
            companion->update();
            return true;
        }
    }
    return false;
}

QString MainWindow::CleanUpShown() const {
    const Lines::Cleaning& clean = read_title.clean;
    QStringList names;
    for (const QString& kind : Lines::Kinds()) {
        if (clean.Has(kind)) {
            names.append(names.isEmpty() ? Lines::KindName(kind) : Lines::KindName(kind).toLower().replace(QStringLiteral("english"), QStringLiteral("English")));
        }
    }
    if (const auto own = std::count_if(clean.own.cbegin(), clean.own.cend(), [](const Lines::Replacement& one) { return one.on; }); own > 0) {
        names.append(own == 1 ? QStringLiteral("1 replacement") : QStringLiteral("%1 replacements").arg(own));
    }
    return names.isEmpty() ? QStringLiteral("Off") : names.join(QStringLiteral(", "));
}

bool MainWindow::SetCleanUp(const Lines::Cleaning& clean) {
    if (!ChangeReadTitle([&clean](Lines::Title& known) { known.clean = clean; })) {
        return false;
    }
    if (hook != nullptr && hook->Running() && hook->GameId() == read_title.id) {
        hook->SetClean(clean);
    }
    qInfo("companion: lines are cleaned of: %s", qUtf8Printable(CleanUpShown()));
    return true;
}

QList<CompanionWindow::Actions::Option> MainWindow::CompanionCleanUp() {
    QList<CompanionWindow::Actions::Option> options;
    if (hook == nullptr || !hook->Running()) {
        return options;
    }
    const QStringList raws = hook->Raws(), offered = Lines::Offered(raws);
    const Lines::Cleaning now = read_title.clean;
    for (const QString& kind : Lines::Kinds()) {
        if (offered.contains(kind) || now.Has(kind)) {
            options.append({Lines::KindName(kind), Lines::Example(kind, raws), now.Has(kind), [this, kind] {
                                Lines::Cleaning clean = read_title.clean;
                                clean.Turn(kind);
                                SetCleanUp(clean);
                            }, true});
        }
    }
    for (int i = 0; i < now.own.size(); ++i) {
        const Lines::Replacement& own = now.own[i];
        options.append({QStringLiteral("Replace"), own.with.isEmpty() ? own.find : own.find + QStringLiteral(" → ") + own.with, own.on, [this, i] {
                            Lines::Cleaning clean = read_title.clean;
                            if (i < clean.own.size()) {
                                clean.own[i].on = !clean.own[i].on;
                                SetCleanUp(clean);
                            }
                        }, true});
    }
    options.append({now.own.isEmpty() ? QStringLiteral("Add replacement") : QStringLiteral("Edit replacements"), QString(), false, [this] {
                        StepFromCompanion([this] {
                            home->AskClean(read_title, hook != nullptr ? hook->Raws() : QStringList(), [this, id = read_title.id](const Lines::Cleaning* clean) {
                                if (BackToCompanion() && clean != nullptr && read_title.id == id) {
                                    SetCleanUp(*clean);
                                }
                            });
                        });
                    }});
    return options;
}

void MainWindow::CompanionWays(CompanionWindow::Info& info) {
    using Info = CompanionWindow::Info;
    const Lines::Title& title = read_title;
    const bool by_hook = title.by == QStringLiteral("hook"), has_hook = Lines::CanRead(title, QStringLiteral("hook"));
    if (by_hook) {
        info.way = Info::ByHook;
        return;
    }
    if (!has_hook && !HookTry::CanTry(title)) {
        return; // an emulator's or a browser's window: there is no program to hook
    }
    info.way = Info::ByOcr;
    const QString row = QStringLiteral("Text hooks");
    if (hook_try != nullptr && hook_try->On()) {
        info.rows.append({row, hook_try->Said()});
        info.presses.append({row, QStringLiteral("STOP"), [this] { StopTryingHooks(); }});
        return;
    }
    if (has_hook) {
        const auto engine = Hooks::EngineOf(title.engine);
        const QString name = engine ? Hooks::NameOf(*engine) : title.engine;
        info.rows.append({row, QStringLiteral("%1 found").arg(name)});
        info.presses.append({row, QStringLiteral("SWITCH"), [this] { QTimer::singleShot(0, this, [this] { ReadOnBy(true); }); }});
        if (title.hooks == QStringLiteral("found")) {
            info.notice = QStringLiteral("Text hook found: %1").arg(name);
            info.notice_yes = QStringLiteral("SWITCH");
            info.notice_no = QStringLiteral("KEEP OCR");
        }
        return;
    }
    const bool none = title.hooks == QStringLiteral("none");
    info.rows.append({row, none ? QStringLiteral("None found") : QStringLiteral("Not tried")});
    info.presses.append({row, none ? QStringLiteral("TRY AGAIN") : QStringLiteral("TRY"), [this] { TryHooks(); }});
    // A row of its own under it, for the button alone.
    info.rows.append({QStringLiteral("Choose"), QString()});
    info.presses.append({QStringLiteral("Choose"), QStringLiteral("CHOOSE TEXT HOOK"), [this] { ChooseTextHook(); }});
}

void MainWindow::TryHooks() {
    if (ocr == nullptr || !ocr->Running() || ocr->GameId() != read_title.id) {
        return;
    }
    if (hook_try == nullptr) {
        hook_try = new HookTry(this);
        connect(ocr, &OcrSource::Took, hook_try, &HookTry::Read);
        connect(hook_try, &HookTry::Learned, this, [this] {
            const Lines::Title learned = hook_try->Of();
            if (learned.id != read_title.id) {
                return;
            }
            ChangeReadTitle([&learned](Lines::Title& known) {
                known.hooks = learned.hooks;
                known.tried = learned.tried;
                if (learned.hooks == QStringLiteral("found")) {
                    known.engine = learned.engine;
                    known.script.clear();
                    known.codes.clear();
                    known.threads = learned.threads;
                    known.clean = learned.clean;
                }
            });
        });
    }
    if (hook_try->On()) {
        return;
    }
    // Asked for by hand after the search ended: every engine again.
    if (read_title.hooks != QStringLiteral("try") && !ChangeReadTitle([](Lines::Title& known) {
            known.hooks = QStringLiteral("try");
            known.tried.clear();
        })) {
        return;
    }
    hook_try->Start(read_title, SharedFolder());
    companion->update();
}

void MainWindow::StopTryingHooks() {
    if (hook_try != nullptr) {
        hook_try->Stop();
    }
    ChangeReadTitle([](Lines::Title& known) { known.hooks = QStringLiteral("stopped"); });
}

void MainWindow::ReadOnBy(bool by_hook) {
    const bool reads = (ocr != nullptr && ocr->Running() && ocr->GameId() == read_title.id) || (hook != nullptr && hook->Running() && hook->GameId() == read_title.id);
    if (!reads || !companion_on || (read_title.by == QStringLiteral("hook")) == by_hook) {
        return;
    }
    if (by_hook && !Lines::CanRead(read_title, QStringLiteral("hook"))) {
        TryHooks(); // none is known: they are looked for
        return;
    }
    const QString to = by_hook ? QStringLiteral("hook") : QStringLiteral("ocr"), from = by_hook ? QStringLiteral("ocr") : QStringLiteral("hook");
    const auto turn = [this](const QString& way) {
        Lines::Sources sources = Lines::Load(SharedFolder());
        for (Lines::Title& known : sources.titles) {
            if (known.id == read_title.id && way == QStringLiteral("ocr") && !Lines::CanRead(known, way)) {
                // Never read by OCR: its program's window, and the lower third of it.
                const auto program = Hooks::ProgramNamed(known.process);
                known.window = program && !program->window.isEmpty() ? program->window : known.title;
                known.area = Lines::LowerThird;
            }
        }
        if (!Lines::ReadBy(sources, read_title.id, way) || !Lines::Save(SharedFolder(), sources)) {
            companion->Say(QStringLiteral("Couldn't save the change. Check that Furoshiki's data folder is writable"));
            return QString();
        }
        for (const Lines::Title& known : sources.titles) {
            if (known.id == read_title.id) {
                read_title = known;
            }
        }
        return Lines::PathOf(read_title);
    };
    const QString path = turn(to);
    if (path.isEmpty()) {
        return;
    }
    reading_on = true; // the companion stays, with its lines, cards and time
    EndLines();
    QString error;
    bool now = ReadLines(path, error);
    if (!now) {
        const QString why = error;
        const QString back = turn(from);
        if (!back.isEmpty() && ReadLines(back, error)) {
            now = true;
        }
        companion->Say(why);
    }
    reading_on = false;
    if (!now) {
        EndCompanion();
        return;
    }
    companion->SetTab(CompanionWindow::Source);
    home->RefreshSoon();
    qInfo("companion: reading on by %s", qUtf8Printable(read_title.by));
}

void MainWindow::ChooseTextHook() {
    const Lines::Title title = read_title;
    const auto program = Hooks::ProgramNamed(title.process);
    if (!program) {
        companion->Say(QStringLiteral("Start the game first"));
        return;
    }
    Windows::Entry window;
    for (const Windows::Entry& each : Windows::List()) {
        if (each.title == program->window) {
            window = each;
        }
    }
    if (hook_try != nullptr) {
        hook_try->Stop();
    }
    StepFromCompanion([this, title, window, program] {
        // The hook that reads now goes while another is tried, and with it the reading: it is
        // begun again in any case.
        home->AskHook(title, window, *program, QImage(), [this, title](const Lines::Title* chosen) {
            companion_step = false;
            ReadingHeld(false);
            Lines::Sources sources = Lines::Load(SharedFolder());
            QString path;
            for (Lines::Title& known : sources.titles) {
                if (known.id != title.id) {
                    continue;
                }
                if (chosen != nullptr) {
                    known.engine = chosen->engine;
                    known.script = chosen->script;
                    known.codes.clear();
                    known.threads = chosen->threads;
                    known.process = chosen->process;
                    known.path = chosen->path;
                    known.hooks.clear();
                    known.by = QStringLiteral("hook");
                }
                path = Lines::PathOf(known);
            }
            if (path.isEmpty() || !Lines::Save(SharedFolder(), sources)) {
                return;
            }
            // Out of the step that is closing.
            QTimer::singleShot(0, this, [this, path, changed = chosen != nullptr] {
                const bool reads = (ocr != nullptr && ocr->Running()) || (hook != nullptr && hook->Running());
                QString error;
                if (changed || !reads) {
                    reading_on = companion_on;
                    EndLines();
                    if (!ReadLines(path, error)) {
                        home->Notify(error);
                    }
                    reading_on = false;
                    home->RefreshSoon();
                }
                if (companion_on) {
                    hide();
                    companion->SetOpen(true);
                    companion->SetTab(CompanionWindow::Source);
                    companion->raise();
                }
            });
        });
    });
}

bool MainWindow::ChangeReadWindow(const std::function<void(Lines::Title& title)>& change) {
    if (ocr == nullptr || !ocr->Running()) {
        return false;
    }
    Lines::Sources sources = Lines::Load(SharedFolder());
    for (Lines::Title& known : sources.titles) {
        if (known.id != ocr->GameId()) {
            continue;
        }
        change(known);
        if (!Lines::Save(SharedFolder(), sources)) {
            companion->Say(QStringLiteral("Couldn't save the game's OCR settings"));
            return false;
        }
        read_title = known;
        ocr->Change(known, OcrInUse(sources.ocr));
        return true;
    }
    return false;
}

QList<CompanionWindow::Actions::Option> MainWindow::CompanionWindows() {
    QList<CompanionWindow::Actions::Option> options;
    if (ocr == nullptr || !ocr->Running()) {
        return options;
    }
    const QList<Hooks::Program> programs = Hooks::Programs();
    const Windows::Entry& read = ocr->Window();
    for (const Windows::Entry& window : Windows::List()) {
        const Hooks::Program program = Hooks::ProgramOfWindow(programs, window.handle, window.title);
        const bool chosen = ocr->WindowThere() && window.handle == read.handle && window.title == read.title;
        options.append({window.title, program.name, chosen, [this, window, program] {
                            const bool changed = ChangeReadWindow([&](Lines::Title& title) {
                                title.window = window.title;
                                // An emulator is no game's program: its window goes by its title alone.
                                const bool game = Lines::EmulatorConsole(window.title, true).isEmpty() && Lines::EmulatorConsole(program.name, false).isEmpty();
                                title.process = game ? program.name : QString();
                                title.path = game ? program.path : QString();
                            });
                            if (changed) {
                                companion->Say(QStringLiteral("Reading %1").arg(window.title));
                                qInfo("ocr: the window to read was chosen: \"%s\" (%s)", qUtf8Printable(window.title), qUtf8Printable(program.name));
                            }
                        }});
    }
    return options;
}

void MainWindow::AskWindowArea() {
    if (ocr == nullptr || !ocr->Running() || companion == nullptr) {
        return;
    }
    const Windows::Entry window = ocr->Window();
    if (!ocr->WindowThere()) {
        companion->Say(QStringLiteral("Open the game's window first"));
        return;
    }
    Windows::GrabAside(window, this, [this, window, id = ocr->GameId()](const QImage& picture) {
        if (!companion_on || !ocr->Running() || ocr->GameId() != id) {
            return;
        }
        if (picture.isNull()) {
            companion->Say(QStringLiteral("Open the game's window first"));
            return;
        }
        DrawWindowArea(window, picture);
    });
}

void MainWindow::DrawWindowArea(const Windows::Entry& window, const QImage& picture) {
    QList<Lines::Box> boxes{{ocr->Of().area, false}};
    boxes += ocr->Of().more;
    const QString id = ocr->GameId();
    StepFromCompanion([this, window, picture, boxes, id] {
        home->AskWindowArea(window, picture, boxes, [this, id](bool taken, const QList<Lines::Box>& drawn) {
            if (!BackToCompanion() || ocr == nullptr || !ocr->Running() || ocr->GameId() != id) {
                return;
            }
            if (!taken || drawn.isEmpty()) {
                // The step asked the OCR service to read its own test area: the game's again.
                ocr->Change(ocr->Of(), OcrInUse(Lines::Load(SharedFolder()).ocr));
                return;
            }
            const bool changed = ChangeReadWindow([&drawn](Lines::Title& title) {
                title.area = Lines::CleanArea(drawn.first().rect);
                title.more.clear();
                for (const Lines::Box& box : drawn.mid(1)) {
                    if (const QRectF clean = Lines::CleanArea(box.rect); clean.isValid()) {
                        title.more.append({clean, box.ask});
                    }
                }
            });
            if (changed) {
                companion->Say(drawn.size() == 1 ? QStringLiteral("Text area saved") : QStringLiteral("Text areas saved"));
            }
        });
    });
}

void MainWindow::StepFromCompanion(const std::function<void()>& open) {
    if (companion == nullptr || !companion_on) {
        return;
    }
    if (companion_step || home->Adding()) {
        raise(); // a step is open already: that one first
        activateWindow();
        return;
    }
    pages->setCurrentWidget(home);
    ReadingHeld(true); // no reading time while the step stands over the game
    companion_step = true;
    open();
    if (!companion_step) {
        return; // done at once: nothing to show
    }
    home->ShowAsSet();
    raise();
    activateWindow();
    qInfo("companion: an OCR step opened from it");
}

bool MainWindow::BackToCompanion() {
    companion_step = false;
    ReadingHeld(false);
    // The reading ended meanwhile: the library stays.
    if (companion == nullptr || !companion_on) {
        return false;
    }
    hide();
    companion->SetOpen(true);
    companion->SetTab(CompanionWindow::Source);
    companion->raise();
    qInfo("companion: back from an OCR step");
    return true;
}

void MainWindow::ReadingHeld(bool held) {
    // The reader counts reading time only while the program is in use (ReaderController::
    // UpdateReading); the program says it is not while its own pages stand over the game.
    if (ReaderUi::ReaderController* reader = ReaderUi::GameController()) {
        reader->OnApplicationActive(!held);
    }
}

bool MainWindow::ReadGameInFront() const {
    if (hook != nullptr && hook->Running()) {
        return Home::PcKeys::InFront(hook->Engine().Current().pid);
    }
    if (ocr != nullptr && ocr->Running()) {
        return Home::PcKeys::WindowInFront(ocr->WindowHandle());
    }
    return false;
}

void MainWindow::ToggleReadingClock() {
    auto& session = ReaderUi::ReaderSession::Instance();
    const bool paused = !session.Settings().StatsPaused();
    session.Settings().SetStatsPaused(paused);
    session.Settings().Sync();
    session.OnSettingsChanged();
    const QString said = paused ? QStringLiteral("Stats paused") : QStringLiteral("Stats resumed");
    qInfo("reading clock: %s", paused ? "paused" : "going again");
    if (companion != nullptr && companion_on) {
        companion->Say(said);
    } else {
        home->Notify(said);
    }
}

void MainWindow::WatchReadingKeys(bool on) {
    if (reading_keys_watch == nullptr) {
        reading_keys_watch = new QTimer(this);
        reading_keys_watch->setInterval(250);
        // The reader's keys over a game of a console, here for a game of this computer, which has
        // the keyboard: the system hands them to Furoshiki while that game is in front.
        const auto flow = [this] { return ReadingFlow(); };
        const struct {
            char letter;
            bool shift;
            std::function<void()> act;
        } keys[] = {
            {'T', false, [this] { ToggleReadingClock(); }},
            {'D', false, [this] {
                 if (companion != nullptr) {
                     companion->Press(QStringLiteral("card"));
                 }
             }},
            {'W', false, [this, flow] {
                 ReaderUi::LookupFlow* lookups = flow();
                 if ((lookups == nullptr || !lookups->MineShown()) && companion != nullptr) {
                     companion->Say(QStringLiteral("Look up a word first"));
                 }
             }},
            {'Z', false, [this] { UndoLastCard(); }},
            {'P', false, [this, flow] {
                 ReaderUi::LookupFlow* lookups = flow();
                 if ((lookups == nullptr || !lookups->OnPad(ReaderUi::LookupFlow::PadKey::Say)) && companion != nullptr) {
                     companion->Say(QStringLiteral("Look up a word first"));
                 }
             }},
            {'H', false, [this] {
                 if (companion != nullptr) {
                     companion->SetOpen(true);
                     companion->SetTab(CompanionWindow::Backlog);
                 }
             }},
            {'G', true, [this] { ToggleGuide(); }},
            {'N', true, [this] { GuideDone(); }},
            {'B', true, [this] { GuideBack(); }},
        };
        for (const auto& one : keys) {
            auto* key = new GlobalKey(this);
            connect(key, &GlobalKey::Pressed, this, one.act);
            reading_keys.append({key, one.letter, one.shift});
        }
        connect(reading_keys_watch, &QTimer::timeout, this, [this] {
            const bool front = companion_on && ReadGameInFront();
            if (front == reading_keys_held) {
                return;
            }
            reading_keys_held = front;
            int taken = 0;
            for (const ReadingKey& one : reading_keys) {
                if (front) {
                    taken += one.key->Set(one.letter, one.shift) ? 1 : 0;
                } else {
                    one.key->Clear();
                }
            }
            if (front) {
                qInfo("reading keys: the game is in front, %d of %d keys taken", taken, static_cast<int>(reading_keys.size()));
            } else {
                qInfo("reading keys: the game is not in front, the keys let go");
            }
        });
    }
    if (on) {
        reading_keys_watch->start();
        return;
    }
    reading_keys_watch->stop();
    for (const ReadingKey& one : reading_keys) {
        one.key->Clear();
    }
    reading_keys_held = false;
}

void MainWindow::EndCompanion() {
    if (companion == nullptr || !companion_on || reading_on) {
        return;
    }
    companion_on = false;
    companion_core = false;
    companion_lookups_last = false;
    companion_watch->stop();
    WatchReadingKeys(false);
    ReaderUi::ReaderController::ActionTaker() = nullptr;
    companion->hide();
    // The library comes back, unless another title is being read already (a restart, another
    // title of the same program).
    QTimer::singleShot(0, this, [this] {
        const bool reading = (hook != nullptr && hook->Running()) || (ocr != nullptr && ocr->Running()) || (lines != nullptr && lines->Running());
        if (!reading && !isVisible() && !quitting) {
            home->ShowAsSet();
            raise();
            activateWindow();
        }
    });
}

void MainWindow::EndLines() {
    const bool from_lines = lines != nullptr && lines->Running(), from_window = ocr != nullptr && ocr->Running();
    const bool from_hook = hook != nullptr && hook->Running();
    if (!from_lines && !from_window && !from_hook) {
        EndCompanion();
        return;
    }
    if (from_hook) {
        hook->Stop();
        ++place_generation;
        if (overlay != nullptr) {
            overlay->SetPlace({}, false);
        }
    }
    Loopback::Instance().Stop();
    if (from_lines) {
        lines->Stop();
    }
    if (from_window) {
        if (hook_try != nullptr) {
            hook_try->Stop();
        }
        ocr->Stop();
        PlaceOverlay();
    }
    strip->hide();
    EndCompanion();
    WriteLinesFile();
    SendStats();
}

void MainWindow::RefreshLater(const QPointer<MainWindow>& window) {
    QCoreApplication* const app = QCoreApplication::instance();
    if (app == nullptr) {
        return;
    }
    QMetaObject::invokeMethod(app, [window] {
        if (window) {
            window->home->RefreshSoon();
        }
    }, Qt::QueuedConnection);
}

void MainWindow::WriteLinesFile(bool stats) {
    const QString folder = SharedFolder();
    const QString program = QCoreApplication::applicationFilePath();
    const Lines::Sources sources = Lines::Load(folder);
    if (!reader_installed && !stats) {
        Lines::WriteApp(folder, sources, program, nullptr);
        return;
    }
    // What was read of these titles, out of the program's one record (as WriteOwnFile).
    QSet<QString> ids;
    for (const Lines::Title& title : sources.titles) {
        ids.insert(title.id);
    }
    auto& session = ReaderUi::ReaderSession::Instance();
    ReaderApp::ReaderDatabase* database = &session.Database();
    session.AfterWrites([self = QPointer<MainWindow>(this), folder, program, sources, ids, database] {
        const QJsonObject all = database->StatsRecord();
        QJsonObject record = all;
        QJsonObject games;
        const QJsonObject all_games = all.value(QStringLiteral("games")).toObject();
        for (auto it = all_games.begin(); it != all_games.end(); ++it) {
            if (ids.contains(it.key())) {
                games.insert(it.key(), it.value());
            }
        }
        QJsonArray days;
        for (const QJsonValue& day : all.value(QStringLiteral("days")).toArray()) {
            if (ids.contains(day.toObject().value(QStringLiteral("game")).toString())) {
                days.append(day);
            }
        }
        record.insert(QStringLiteral("games"), games);
        record.insert(QStringLiteral("days"), days);
        Lines::WriteApp(folder, sources, program, &record);
        RefreshLater(self);
    });
}

bool MainWindow::LinesCommand(const QString& word, const QString& rest) {
    if (word == QStringLiteral("lines-say")) {
        // lines-say TEXT: text as if the source had sent it.
        if (lines != nullptr) {
            lines->Arrived(Lines::MessageText(rest));
        }
    } else if (word == QStringLiteral("hook-say")) {
        // What the hook does, for a test to read in the log.
        if (hook != nullptr) {
            qInfo("hook: %s; %lld lines handed over; %lld threads; said: %s", qPrintable(hook->Status()), static_cast<long long>(hook->Handed()),
                  static_cast<long long>(hook->Engine().Threads().size()), qPrintable(hook->Engine().Said().join(QStringLiteral(" / "))));
        } else {
            qInfo("hook: none");
        }
    } else if (word == QStringLiteral("lines-stop")) {
        EndLines();
    } else if (word == QStringLiteral("companion-say")) {
        // What the companion shows, for a test to read in the log.
        if (companion != nullptr) {
            qInfo("companion: %s, %s; library %s, strip %s, layer %s", companion->isVisible() ? "shown" : "hidden", qUtf8Printable(companion->Describe()),
                  isVisible() ? "shown" : "hidden", strip != nullptr && strip->isVisible() ? "shown" : "hidden",
                  overlay != nullptr && overlay->isVisible() ? "shown" : "hidden");
        } else {
            qInfo("companion: none; library %s", isVisible() ? "shown" : "hidden");
        }
    } else if (word == QStringLiteral("companion-press")) {
        // companion-press NAME: a click on that control of the companion.
        if (companion == nullptr || !companion->Press(rest.trimmed())) {
            qWarning("companion-press: no control \"%s\"", qUtf8Printable(rest.trimmed()));
        }
    } else if (word == QStringLiteral("companion-add-card")) {
        // companion-add-card WORD: a card of the newest line as if Anki had taken it, its word
        // marked where it stands, the companion itself as its picture (no Anki in a test).
        if (companion != nullptr) {
            const auto& current_line = ReaderUi::ReaderSession::Instance().Current();
            const QString sentence = current_line ? current_line->line.text : QString();
            const QString wanted = rest.trimmed();
            QByteArray picture;
            QBuffer buffer(&picture);
            buffer.open(QIODevice::WriteOnly);
            companion->grab().toImage().save(&buffer, "JPEG", 80);
            const int first = static_cast<int>(sentence.indexOf(wanted));
            companion->AddCard(sentence, wanted, QString(), first, first >= 0 ? static_cast<int>(wanted.size()) : 0, picture);
        }
    } else if (word == QStringLiteral("companion-backlog-lookup")) {
        // companion-backlog-lookup TEXT: the companion's backlog looks TEXT up in its newest line
        // that has it, as a click on it.
        if (companion_backlog == nullptr || !companion_backlog->LookUpText(rest.trimmed())) {
            qWarning("companion-backlog-lookup: no line with \"%s\"", qUtf8Printable(rest.trimmed()));
        }
    } else if (word == QStringLiteral("companion-line-lookup")) {
        // companion-line-lookup TEXT: the companion's bar looks TEXT up in its line, as a click on it.
        if (companion == nullptr || !companion->LookUpText(rest.trimmed())) {
            qWarning("companion-line-lookup: \"%s\" is not in the line", qUtf8Printable(rest.trimmed()));
        }
    } else if (word == QStringLiteral("reader-setting")) {
        // reader-setting KEY VALUE: one of the reader's settings set, as its row would.
        ReaderUi::ReaderSession::Instance().Settings().SetValue(rest.section(QLatin1Char(' '), 0, 0),
                                                                rest.section(QLatin1Char(' '), 1).trimmed());
    } else if (word == QStringLiteral("reader-action")) {
        // reader-action NAME: the reader's action of that name, as a controller's shortcut does it.
        ReaderUi::RunAction(rest.trimmed());
    } else if (word == QStringLiteral("companion-fold")) {
        // companion-fold open|bar: unfolded or folded at once, without the movement.
        if (companion != nullptr) {
            companion->SetOpen(rest.trimmed() == QStringLiteral("open"), false);
        }
    } else if (word == QStringLiteral("companion-picture")) {
        // companion-picture FILE: the companion as it is drawn now.
        if (companion != nullptr && !companion->grab().save(rest.trimmed())) {
            qWarning("companion-picture: couldn't write %s", qUtf8Printable(rest.trimmed()));
        }
    } else if (word == QStringLiteral("clipboard")) {
        QGuiApplication::clipboard()->setText(rest);
    } else if (word == QStringLiteral("strip-lookup")) {
        // strip-lookup OFFSET: the word at that place of the strip's line, as a click on it.
        if (strip != nullptr && !strip->LookUpAt(rest.toInt())) {
            qWarning("strip-lookup: no character %d in the strip's line", rest.toInt());
        }
    } else if (word == QStringLiteral("ocr-say")) {
        // What the window read by OCR does, for a test to read in the log.
        if (ocr != nullptr) {
            qInfo("ocr: %s; pictures sent %d, taken %d; %lld boxes, %s the screen, overlay %s, popup %s", qPrintable(ocr->Status()),
                  ocr->Client().Sent(), ocr->Client().Taken(), static_cast<long long>(ocr->Boxes().size()), ocr->OnScreen() ? "on" : "off",
                  overlay->isVisible() ? "shown" : "hidden", overlay->Lookups().IsOpen() ? "open" : "closed");
        }
    } else if (word == QStringLiteral("layer-say")) {
        // What the layer over the game's window holds, for a test to read in the log.
        if (overlay != nullptr) {
            qInfo("layer: %s", qUtf8Printable(overlay->Describe()));
        } else {
            qInfo("layer: none");
        }
    } else if (word == QStringLiteral("layer-picture")) {
        // layer-picture FILE: what the layer itself draws now (see-through but for the word's mark).
        if (overlay != nullptr && !overlay->grab().save(rest.trimmed())) {
            qWarning("layer-picture: couldn't write %s", qUtf8Printable(rest.trimmed()));
        }
    } else if (word == QStringLiteral("overlay-lookup")) {
        // overlay-lookup OFFSET: the word at that character of the line over the window, the
        // pointer put on that character first (the layer follows the pointer, and closes a popup
        // whose word the pointer is not on).
        if (overlay != nullptr && !overlay->PointOf(rest.toInt()).isNull()) {
            ReaderUi::SetPointerPositionForTests(overlay->PointOf(rest.toInt()));
        }
        if (overlay != nullptr && !overlay->LookUpAt(rest.toInt())) {
            qWarning("overlay-lookup: character %d has no place over the window", rest.toInt());
        }
    } else if (word == QStringLiteral("core-ocr-add")) {
        // core-ocr-add CONSOLE|- PATH: what the wizard's "one game, read by OCR" does.
        AddCoreOcrGame(rest.section(QLatin1Char(' '), 0, 0) == QStringLiteral("-") ? QString() : rest.section(QLatin1Char(' '), 0, 0), rest.section(QLatin1Char(' '), 1));
    } else if (word == QStringLiteral("strip-scroll")) {
        // strip-scroll DY: the strip's open popup scrolled by that much, to picture its later headwords.
        if (strip != nullptr && strip->Lookups().IsOpen()) {
            strip->Lookups().Popup()->ScrollBy(rest.toInt());
        }
    } else if (word == QStringLiteral("strip-popup-picture")) {
        // strip-popup-picture FILE: the strip's open popup alone ("screen" stacks the windows in no set order).
        if (strip != nullptr && strip->Lookups().IsOpen() && !strip->Lookups().Popup()->grab(strip->Lookups().Popup()->BoxInWindow()).save(rest.trimmed())) {
            qWarning("strip-popup-picture: couldn't write %s", qUtf8Printable(rest.trimmed()));
        }
    } else if (word == QStringLiteral("popup-copy")) {
        // popup-copy: copies from the popup that is open, as Ctrl+C does; the page answers a moment
        // later, and the log then has what is on the clipboard.
        const bool open = ReaderUi::LookupFlow::CopyFromOpen();
        QTimer::singleShot(500, this, [open] {
            const QClipboard* clipboard = QGuiApplication::clipboard();
            qInfo("popup-copy: %s, clipboard \"%s\"%s", open ? "copied" : "no popup is open", qPrintable(clipboard->text()),
                  clipboard->mimeData() != nullptr && clipboard->mimeData()->hasFormat(QLatin1String(ReaderUi::CopiedFormat)) ? " from a popup" : "");
        });
    } else if (word == QStringLiteral("strip-say")) {
        // What the strip and its lookup hold, for a test to read in the log.
        if (strip != nullptr) {
            qInfo("strip: line %lld \"%s\", popup %s", static_cast<long long>(strip->Line().backlog_id),
                  qPrintable(strip->Line().line.text), strip->Lookups().IsOpen() ? "open" : "closed");
        }
    } else {
        return false;
    }
    return true;
}

Home::ControllerMap::Store MainWindow::ControllerStore() {
    Home::ControllerMap::Store store;
    store.get = [this](const QString& key, const QString& console) -> QString {
        if (!console.isEmpty()) {
            return play_settings.Raw(QStringLiteral("controller.") + key, console);
        }
        // All consoles': the reader's own settings, as they are kept (not a game's layer).
        return ReaderUi::ReaderSession::Instance().Settings().FileValue(key).toString();
    };
    store.set = [this](const QString& key, const QString& value, const QString& console) {
        if (!console.isEmpty()) {
            play_settings.Set(QStringLiteral("controller.") + key, value, console);
            return;
        }
        auto& settings = ReaderUi::ReaderSession::Instance().Settings();
        if (value.isEmpty()) {
            settings.Remove(key);
        } else {
            bool number = false;
            const int as_number = value.toInt(&number);
            settings.SetValue(key, number ? QVariant(as_number) : QVariant(value));
        }
    };
    store.save = [this] {
        play_settings.Save();
        auto& session = ReaderUi::ReaderSession::Instance();
        session.Settings().Sync();
        session.OnSettingsChanged();
        button_actions_known = false;
    };
    return store;
}

void MainWindow::OpenControllerMap(bool shortcuts) {
    if (controller_screen != nullptr) {
        return;
    }
    const PageTheme look = home->LookOfScreen();
    QList<ControllerScreen::Console> tabs{{QString(), QStringLiteral("All consoles")}};
    for (const PlayConsole& console : consoles) {
        tabs.append({console.key, console.name});
    }
    controller_screen = new ControllerScreen(home, look,
                                             ControllerStore(), tabs, [this] {
                                                 // The Steam Controller's buttons work the page again, its grips their actions.
                                                 home->Steam().SetGameMode(current != nullptr && pages->currentWidget() == screen);
                                                 ReaderUi::CaptureBackButtons({});
                                                 button_actions_known = false;
                                                 home->setFocus();
                                                 home->Refresh();
                                             });
    controller_screen->read_start = [] {
        static const QHash<QString, QString> inputs{{QStringLiteral("select"), QStringLiteral("select")},
                                                    {QStringLiteral("l3"), QStringLiteral("l3")},
                                                    {QStringLiteral("r3"), QStringLiteral("r3")},
                                                    {QStringLiteral("select+a"), QStringLiteral("select+south")},
                                                    {QStringLiteral("l3+r3"), QStringLiteral("l3+r3")},
                                                    {QStringLiteral("lb+rb"), QStringLiteral("l1+r1")}};
        const QString start = ReaderUi::ReaderSession::Instance().Settings().ReadStart();
        return start == QStringLiteral("always") ? QString() : inputs.value(start, QStringLiteral("select"));
    };
    controller_screen->set_read_start = [this](const QString& input) {
        const QString start = Home::PadShortcuts::ReadStartOf(input);
        if (start.isEmpty()) {
            return false;
        }
        auto& settings = ReaderUi::ReaderSession::Instance().Settings();
        settings.SetValue(ReaderApp::ReaderSettings::KeyReadStart, start);
        settings.Sync();
        button_actions_known = false;
        return true;
    };
    if (shortcuts) {
        controller_screen->ShowShortcuts();
    }
    // While it is open every button comes to it as it is: the Steam Controller's too, and its back.
    home->Steam().SetGameMode(true);
    ReaderUi::CaptureBackButtons([this](int back) {
        if (controller_screen == nullptr) {
            return false;
        }
        if (home->Steam().Connected()) {
            return true; // heard from the Steam Controller itself (SteamPad::BackChanged)
        }
        for (const Home::ControllerMap::Input& input : Home::ControllerMap::Load().inputs) {
            if (input.back == back) {
                controller_screen->Pressed(input.id, true);
                QTimer::singleShot(120, controller_screen, [this, id = input.id] {
                    if (controller_screen != nullptr) {
                        controller_screen->Pressed(id, false, false);
                    }
                });
            }
        }
        return true;
    });
}

void MainWindow::MakeGuideKeys() {
    // The keys work over the game too, where the menu is not open.
    auto* toggle_key = new QAction(this);
    toggle_key->setObjectName(QStringLiteral("furoshiki_guide"));
    toggle_key->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+G")));
    toggle_key->setShortcutContext(Qt::ApplicationShortcut);
    connect(toggle_key, &QAction::triggered, this, [this] { ToggleGuide(); });
    addAction(toggle_key);
    auto* done_key = new QAction(this);
    done_key->setObjectName(QStringLiteral("furoshiki_guide_done"));
    done_key->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));
    done_key->setShortcutContext(Qt::ApplicationShortcut);
    connect(done_key, &QAction::triggered, this, [this] { GuideDone(); });
    addAction(done_key);
    auto* back_key = new QAction(this);
    back_key->setObjectName(QStringLiteral("furoshiki_guide_back"));
    back_key->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+B")));
    back_key->setShortcutContext(Qt::ApplicationShortcut);
    connect(back_key, &QAction::triggered, this, [this] { GuideBack(); });
    addAction(back_key);
    // What a controller's back button may do besides the reader's own (reader_rows.cpp): the
    // keys of the program, found by these names (ReaderController::OnBackButton).
    auto* menu_key = new QAction(this);
    menu_key->setObjectName(QStringLiteral("furoshiki_game_menu"));
    connect(menu_key, &QAction::triggered, this, [this] { OpenMenu(); });
    // The Game menu at Reading (OpenReadingMenu): what the reader's "reader_menu" action opens.
    auto* quick_key = new QAction(this);
    quick_key->setObjectName(QStringLiteral("furoshiki_quick_menu"));
    connect(quick_key, &QAction::triggered, this, [this] { OpenReadingMenu(); });
    auto* full_key = new QAction(this);
    full_key->setObjectName(QStringLiteral("furoshiki_full_screen"));
    connect(full_key, &QAction::triggered, this, [this] { ToggleFullScreen(); });
    auto* read_key = new QAction(this);
    read_key->setObjectName(QStringLiteral("furoshiki_read"));
    connect(read_key, &QAction::triggered, this, [this] { ReadCommand(QStringLiteral("toggle")); });
    // The text panel (the strip of lines from a hook, OCR or the clipboard) shown or hidden.
    auto* panel_key = new QAction(this);
    panel_key->setObjectName(QStringLiteral("furoshiki_text_panel"));
    connect(panel_key, &QAction::triggered, this, [this] { ToggleTextPanel(); });
    addAction(panel_key);
    auto* settings_key = new QAction(this);
    settings_key->setObjectName(QStringLiteral("furoshiki_settings"));
    connect(settings_key, &QAction::triggered, this, [this] { OpenSettings(); });
    // Ctrl+Q quits from anywhere: the library, a page, over a game (as Quit Furoshiki in its menu).
    auto* quit_key = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q), this);
    quit_key->setContext(Qt::ApplicationShortcut);
    connect(quit_key, &QShortcut::activated, this, [this] {
        qInfo("quitting: Ctrl+Q");
        close();
    });
}

void MainWindow::ToggleTextPanel() {
    if (strip == nullptr) {
        return; // no text panel: nothing is read from lines, a window or a hook now
    }
    strip->setVisible(!strip->isVisible());
}

QString MainWindow::GuideEntry(const QString& id) {
    const QString& game = id.isEmpty() ? playing_id : id;
    if (game != guide_game) {
        guide_game = game;
        const QString vndb = HomeWindow::VndbOf(game);
        guide_entry = Home::Services::Of(QStringLiteral("furochibi")).isEmpty() && Home::VnGuides::Has(vndb) ? vndb : QString();
        guide_known = !guide_entry.isEmpty() && Home::VnGuides(nullptr, ProgramFolder() + QStringLiteral("/guides")).Opened(guide_entry);
    }
    return guide_entry;
}

bool MainWindow::HasGuide() {
    return !GuideEntry().isEmpty() || !Home::Services::Of(QStringLiteral("furochibi")).isEmpty();
}

namespace {
/// The title of the guide's list in the Game menu, by which its being up is known.
QString GuideTitle() {
    return QStringLiteral("Guide");
}
} // namespace

Home::VnGuides& MainWindow::OpenGuide(const QString& entry) {
    if (guides == nullptr) {
        guides = new Home::VnGuides(this, ProgramFolder() + QStringLiteral("/guides"));
        guides->changed = [this] {
            guide_known = guide_known || guides->Begun();
            if (guide_overlay != nullptr) {
                guide_overlay->Refresh();
            }
            if (companion != nullptr) {
                companion->GuideChanged();
            }
            if (guide_list != nullptr) {
                guide_list->Refresh();
            }
            if (const Home::SectionMenu* menu = GameMenuUp();
                guide_menu != nullptr && menu != nullptr && !menu->Leaving() && menu->Title() == GuideTitle()) {
                OpenGuideMenu();
            }
        };
    }
    guides->Open(entry);
    return *guides;
}

void MainWindow::GuideBack() {
    if (guides == nullptr || GuideEntry().isEmpty()) {
        return;
    }
    if ((guide_overlay != nullptr && guide_overlay->Shown()) || (companion != nullptr && companion->isVisible())) {
        guides->Move(-1);
    }
}

void MainWindow::OpenGuideMenu() {
    const QString entry = GuideEntry();
    if (current == nullptr || entry.isEmpty()) {
        return;
    }
    guide_menu = nullptr; // the files that come in at once do not open it again
    Home::VnGuides& guide = OpenGuide(entry);
    QStringList labels{QStringLiteral("‹ Game")};
    std::vector<std::function<void()>> actions{[this] { OpenMenu(QStringLiteral("Guide")); }};
    const auto add = [&](const QString& label, std::function<void()> fn) {
        labels.append(label);
        actions.push_back(std::move(fn));
    };
    QString note = guide.Said();
    if (guide.Ready()) {
        const Home::GuidePlace place = guide.Place();
        const QList<Home::VnGuides::RouteRow> routes = guide.Routes();
        const bool shown = guide_overlay != nullptr && guide_overlay->Shown();
        add(shown ? QStringLiteral("Hide guide step") : QStringLiteral("Show guide step"), [this] {
            // Which route is the player's to say, once.
            if (guides != nullptr && !guides->Begun() && guides->Routes().size() > 1) {
                OpenGuideRoutes();
                return;
            }
            ToggleGuide();
        });
        add(QStringLiteral("All guide steps…"), [this] { OpenGuideSteps(); });
        if (place.done > 0) {
            add(QStringLiteral("Previous guide step"), [this] {
                guides->Move(-1);
                OpenGuideMenu();
            });
        }
        if (routes.size() > 1) {
            for (const Home::VnGuides::RouteRow& route : routes) {
                if (route.id == guide.Route()) {
                    add(QStringLiteral("Route  ·  %1").arg(route.title), [this] { OpenGuideRoutes(); });
                }
            }
        }
        note = guide.Edition().isEmpty() ? QStringLiteral("From VN Guide") : QStringLiteral("From VN Guide, written for %1").arg(guide.Edition());
    }
    add(QStringLiteral("Open on VN Guide"), [this] { QDesktopServices::openUrl(QUrl(guides->Page())); });
    const bool loading = !guide.Ready();
    OpenMenuList(GuideTitle(), labels, guide.Ready() ? 1 : 0, [actions = std::move(actions)](int index) {
        if (index >= 0 && index < static_cast<int>(actions.size())) {
            actions[static_cast<size_t>(index)]();
        }
    }, note);
    if (loading) {
        guide_menu = game_picker;
    }
}

void MainWindow::OpenGuideSteps() {
    if (current == nullptr) {
        return;
    }
    if (const QString entry = GuideEntry(); !entry.isEmpty()) {
        // Which route is the player's to say, once; until the guide is here, its menu waits for it.
        if (Home::VnGuides& guide = OpenGuide(entry); !guide.Ready()) {
            OpenGuideMenu();
            return;
        } else if (!guide.Begun() && guide.Routes().size() > 1) {
            OpenGuideRoutes(true);
            return;
        }
        ShowPicker([this] { return guide_list = Home::GuideList::Open(screen, OverlayColours(), guides); });
        return;
    }
    if (const QString service = Home::Services::Of(QStringLiteral("furochibi")); !service.isEmpty()) {
        ShowPicker([this, service] {
            return guide_list = Home::GuideList::Open(screen, OverlayColours(), service, playing_id, [self = QPointer(this)] {
                if (self != nullptr && self->guide_overlay != nullptr) {
                    self->guide_overlay->Refresh();
                }
            });
        });
    }
}

void MainWindow::OpenGuideRoutes(bool steps) {
    if (guides == nullptr || !guides->Ready()) {
        return;
    }
    QStringList labels{QStringLiteral("‹ Guide")}, ids{QString()};
    int now = 1;
    for (const Home::VnGuides::RouteRow& route : guides->Routes()) {
        QString label = route.title;
        if (route.total > 0 && route.done > 0) {
            label += QStringLiteral("  ·  %1 / %2").arg(route.done).arg(route.total);
        } else if (!route.after.isEmpty()) {
            label += QStringLiteral("  ·  after %1").arg(route.after);
        }
        if (route.id == guides->Route()) {
            now = static_cast<int>(labels.size());
        }
        labels.append(label);
        ids.append(route.id);
    }
    OpenMenuList(QStringLiteral("Guide route"), labels, now, [this, ids, steps](int index) {
        if (index <= 0 || index >= ids.size()) {
            OpenGuideMenu();
            return;
        }
        guides->SetRoute(ids[index]);
        if (steps) {
            OpenGuideSteps();
        } else if (guide_overlay == nullptr || !guide_overlay->Shown()) {
            ToggleGuide();
        }
    });
}

void MainWindow::ToggleGuide() {
    if (!HasGuide()) {
        return;
    }
    if (companion != nullptr && companion->isVisible()) {
        // A title of this computer: the guide is the companion's tab, and the button goes back
        // to the backlog from it.
        if (companion->IsOpen() && companion->CurrentTab() == CompanionWindow::Guide) {
            companion->SetTab(CompanionWindow::Backlog);
        } else {
            companion->SetOpen(true);
            companion->SetTab(CompanionWindow::Guide);
        }
        return;
    }
    if (current == nullptr || pages->currentWidget() != screen) {
        return;
    }
    if (guide_overlay == nullptr) {
        guide_overlay = new GuideOverlay;
        connect(this, &QObject::destroyed, guide_overlay, &QObject::deleteLater);
    }
    if (const QString entry = GuideEntry(); !entry.isEmpty()) {
        guide_overlay->Toggle(screen, &OpenGuide(entry));
        return;
    }
    guide_overlay->Toggle(screen, Home::Services::Of(QStringLiteral("furochibi")), playing_id);
}

void MainWindow::GuideDone() {
    if (companion != nullptr && companion->isVisible()) {
        companion->GuideTick();
        return;
    }
    if (guide_overlay != nullptr) {
        guide_overlay->Done();
    }
}

void MainWindow::BackFromOwnWindow() {
    home->ShowAsSet();
    raise();
    activateWindow();
    home->setFocus();
    home->Refresh();
}

void MainWindow::EndGame() {
    const bool own_window = OwnWindowGame();
    NormalSpeed(); // the next game starts at the console's own speed
    if (guide_overlay != nullptr) {
        guide_overlay->Close();
    }
    StopCoreOcr();
    if (current != nullptr) {
        NoteSession();
        StopGame();
    }
    SendJitenCharacters();
    ReaderUi::ReaderSession::Instance().SetConsoleName(QString());
    for (uint32_t port = 0; port < MaxPorts; ++port) {
        Rumble(port, 0, 0);
    }
    ShowGame(false);
    if (own_window) {
        BackFromOwnWindow();
    }
    if (ReaderUi::ReaderSession::Instance().Settings().SessionAudio()) {
        SaveSessionVoices();
    }
    if (std::exchange(find_after_game, false)) {
        FindGames();
    }
}

void MainWindow::NoteSession() {
    ended = {};
    if (Home::ReadingLog::Session session = Home::ReadingLog::OfRun(); session.first >= 0) {
        ended = {playing_id, std::move(session)};
    }
}

void MainWindow::SaveSessionLog() {
    if (ended.log_saved) {
        if (!Home::ReadingLog::OpenList()) {
            home->Say(QStringLiteral("Couldn't open reading logs. Open them from the Furoshiki folder"));
        }
        return;
    }
    if (ended.session.first < 0 || saving_log) {
        return;
    }
    const auto ask = [this](const QString& title, const QStringList& choices, std::function<void(int)> picked) {
        home->Choose(title, choices, std::move(picked), -1);
    };
    Home::ReadingLog::WithColours(ask, [this] {
        saving_log = true;
        home->Say(QStringLiteral("Saving reading log…"));
        Home::ReadingLog::Save(this, ended.session, [this, id = ended.id, first = ended.session.first](const Home::ReadingLog::Saved& saved) {
            saving_log = false;
            // Another game may have been played and quit since.
            if (!saved.path.isEmpty() && ended.id == id && ended.session.first == first) {
                ended.log_saved = true;
            }
            home->Say(Home::ReadingLog::Said(saved));
        });
    });
}

void MainWindow::SaveOrOpenSessionVoices() {
    if (!ended.voices_saved) {
        SaveSessionVoices();
    } else if (const QString failed = Home::SavedPages::OpenAudioFolder(); !failed.isEmpty()) {
        home->Say(failed);
    }
}

void MainWindow::SaveSessionVoices() {
    if (ended.session.kept.voices.isEmpty() || joining_voices) {
        return;
    }
    joining_voices = true;
    home->Say(QStringLiteral("Saving condensed audio…"));
    Home::SaveVoices(this, ended.session.title.isEmpty() ? ended.session.game : ended.session.title,
                     [of = ended.session, database = &ReaderUi::ReaderSession::Instance().Database()] {
                         return Home::VoicedLinesOf(database->LinesAfter(of.game, of.first - 1, std::numeric_limits<int>::max()), of.kept.voices);
                     },
                     [this, id = ended.id, first = ended.session.first](const Home::SavedVoices& saved) {
                         joining_voices = false;
                         // Another game may have been played and quit since.
                         if (!saved.path.isEmpty() && ended.id == id && ended.session.first == first) {
                             ended.voices_saved = true;
                         }
                         home->Say(Home::SavedVoicesSaid(saved));
                         // A game played and quit meanwhile waited for this.
                         if (ended.session.first != first && !ended.voices_saved && ReaderUi::ReaderSession::Instance().Settings().SessionAudio()) {
                             SaveSessionVoices();
                         }
                     });
}

void MainWindow::LeaveSessionVoices() {
    if (!ReaderUi::ReaderSession::Instance().Settings().SessionAudio()) {
        return;
    }
    NoteSession();
    LeaveVoicesOf(ended.session);
}

void MainWindow::LeaveVoicesOf(const Home::ReadingLog::Session& session) {
    if (!session.kept.voices.isEmpty()) {
        const QJsonObject note{{QStringLiteral("key"), session.game},
                               {QStringLiteral("title"), session.title},
                               {QStringLiteral("first"), session.first}};
        ReaderUi::MediaCapture::LeaveClips(QJsonDocument(note).toJson(QJsonDocument::Compact));
    }
}

void MainWindow::SaveLeftVoices() {
    ReaderUi::MediaCapture::HoldLeftClips();
    // The files are listed on the saving thread, with everything else that waits on a disk.
    Home::SaveVoices(this, [database = &ReaderUi::ReaderSession::Instance().Database()]() -> Home::VoicesToSave {
                         const auto [bytes, files] = ReaderUi::MediaCapture::LeftClips();
                         const QJsonObject note = QJsonDocument::fromJson(bytes).object();
                         const QString key = note.value(QStringLiteral("key")).toString(), title = note.value(QStringLiteral("title")).toString();
                         if (key.isEmpty() || files.isEmpty()) {
                             return {};
                         }
                         const qint64 first = note.value(QStringLiteral("first")).toInteger();
                         return {title.isEmpty() ? key : title,
                                 Home::VoicedLinesOf(database->LinesAfter(key, first - 1, std::numeric_limits<int>::max()), files)};
                     },
                     [this](const Home::SavedVoices& saved) {
                         // Kept when they could not be saved: tried again at the next start.
                         if (!saved.path.isEmpty() || saved.lines == 0) {
                             QThreadPool::globalInstance()->start([] { ReaderUi::MediaCapture::RemoveLeftClips(); });
                         }
                         if (saved.lines > 0) {
                             home->Say(Home::SavedVoicesSaid(saved));
                         }
                     });
}

void MainWindow::SendJitenCharacters() {
    const qint64 deck = Home::HomeWindow::JitenDeckOf(playing_id);
    if (deck <= 0 || !Home::JitenList::HasKey() || !Home::JitenList::SendsCharacters()) {
        return;
    }
    auto& session = ReaderUi::ReaderSession::Instance();
    session.AfterWrites([self = QPointer<MainWindow>(this), database = &session.Database(), deck, game = playing_id] {
        // Text read again is left out: this is how far the player has come.
        const qint64 read = database->Totals(game).unique_characters;
        QMetaObject::invokeMethod(qApp, [self, deck, read] {
            if (self) {
                self->jiten.SendCharacters(deck, read);
            }
        }, Qt::QueuedConnection);
    });
}

void MainWindow::AskJitenStatus(qint64 deck, const QString& title) {
    home->Say(QStringLiteral("Checking Jiten…"));
    jiten.Status(deck, [this, deck, title](std::optional<JitenAccount::Status> now, const QString& error) {
        if (!now) {
            home->Say(error);
            return;
        }
        home->Say(QString());
        using JitenAccount::Status;
        static const std::vector<std::pair<Status, QString>> all{{Status::Planning, QStringLiteral("Planning")},
                                                                 {Status::Ongoing, QStringLiteral("Ongoing")},
                                                                 {Status::Paused, QStringLiteral("Paused")},
                                                                 {Status::Completed, QStringLiteral("Completed")},
                                                                 {Status::Dropped, QStringLiteral("Dropped")}};
        QStringList names;
        int at = -1;
        for (const auto& [status, name] : all) {
            at = status == *now ? static_cast<int>(names.size()) : at;
            names.append(name);
        }
        home->Choose(QStringLiteral("Status on Jiten"), names, [this, deck, title, before = *now](int index) {
            if (index < 0 || index >= static_cast<int>(all.size()) || all[index].first == before) {
                return;
            }
            jiten.SetStatus(deck, all[index].first, before, [this, title, name = all[index].second](const QString& failed) {
                home->Say(failed.isEmpty() ? QStringLiteral("%1 set to %2 on Jiten").arg(title, name.toLower()) : failed);
            });
        }, at);
    });
}

void MainWindow::RememberGame(const QString& key, const QString& id, const QString& path) {
    if (id.isEmpty() || path.isEmpty()) {
        return;
    }
    const QString file = ProgramFolder() + QStringLiteral("/games.json");
    QJsonObject root = JsonFile::Read(file);
    QJsonArray list = root.value(key).toArray();
    for (const QJsonValue& value : std::as_const(list)) {
        if (value.toObject().value(QStringLiteral("path")).toString() == path) {
            return;
        }
    }
    list.append(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("path"), path}});
    root.insert(key, list);
    JsonFile::Write(file, root);
    QList<OwnGame>& games = own_games[key];
    // The same game by its ID, or the same file however it was spelt (\\host\share and
    // //host/share on Windows).
    const auto same_file = [](const QString& a, const QString& b) {
        return QDir::cleanPath(QDir::fromNativeSeparators(a)).compare(QDir::cleanPath(QDir::fromNativeSeparators(b)),
                                                                      Qt::CaseInsensitive) == 0;
    };
    bool known = false;
    for (const OwnGame& game : std::as_const(games)) {
        known = known || game.id == id || same_file(game.path, path);
    }
    if (!known) {
        // A game played from a file is in the library from then on, with a script or without.
        const QString title = ProfileTitle(id);
        games.append({id, title.isEmpty() ? QFileInfo(path).completeBaseName() : title, path, HasScript(id) || EveryGameRead(key)});
        WriteOwnFile(key, false);
        ShowConsoleGames(key);
    }
}

bool MainWindow::OfferLocate(const QString& app, const QString& path) {
    if (QFileInfo::exists(path)) {
        return false;
    }
    missing_file = {};
    const QString prefix = QStringLiteral("reader-home-");
    for (const Game& game : home->Listed().games) {
        if (game.app.startsWith(prefix) && QDir::cleanPath(game.path) == QDir::cleanPath(path)) {
            missing_file = {game.app.mid(prefix.size()), app, game.id, game.title, game.path};
        }
    }
    if (missing_file.key.isEmpty() || missing_file.id.isEmpty()) {
        return false;
    }
    home->Ask(QStringLiteral("Couldn't find %1").arg(missing_file.title),
              {QStringLiteral("Locate game file…"), QStringLiteral("Search game folders again"), QStringLiteral("Remove from library"),
               QStringLiteral("Cancel")},
              [this](int choice) {
                  if (choice == 1) {
                      home->Say(QStringLiteral("Searching the game folders…"));
                      announce_console = missing_file.key;
                      FindGames();
                  }
                  if (choice == 2) {
                      home->RemoveMissing(missing_file.id, missing_file.path);
                  }
                  if (choice != 0) {
                      return;
                  }
                  QStringList types;
                  if (const CoreManifest* manifest = ManifestOf(missing_file.key)) {
                      for (const QString& type : manifest->types) {
                          types.append(QStringLiteral("*.") + type);
                      }
                  }
                  const QString file = QFileDialog::getOpenFileName(
                      this, QStringLiteral("Locate %1").arg(missing_file.title), QFileInfo(missing_file.path).path(),
                      types.isEmpty() ? QString() : QStringLiteral("Games (%1)").arg(types.join(QLatin1Char(' '))));
                  home->setFocus();
                  if (!file.isEmpty()) {
                      LocateAt(file);
                  }
              },
              QDir::toNativeSeparators(missing_file.path));
    return true;
}

void MainWindow::LocateAt(const QString& file) {
    if (missing_file.key.isEmpty()) {
        return;
    }
    // Read off the window's thread: the file may be on a slow card.
    const QPointer<MainWindow> self(this);
    QThreadPool::globalInstance()->start([self, file, id = missing_file.id] {
        Identify::Game game;
        const Identify::Result result = Identify::IdentifyFile(file.toUtf8().toStdString(), game);
        QObject* app = QCoreApplication::instance();
        if (app == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(app, [self, file, id, result, game] {
            if (!self || self->missing_file.id != id || self->game_open) {
                return;
            }
            const MissingFile& missing = self->missing_file;
            QString is = QString::fromStdString(game.id), title = QString::fromStdString(game.title);
            if (result == Identify::Result::Unknown) {
                // Only its core can read it.
                QString error;
                char said_id[128] = {}, said_title[256] = {};
                if (Loaded* entry = self->CoreFor(missing.app, file, error);
                    entry != nullptr && entry->core.api->identify(QDir::toNativeSeparators(file).toUtf8().constData(), said_id, sizeof(said_id), said_title,
                                                                  sizeof(said_title)) == 0) {
                    is = QString::fromUtf8(said_id);
                    title = QString::fromUtf8(said_title);
                }
            }
            if (is == missing.id) {
                self->MoveGame(file);
                return;
            }
            const QString name = title.isEmpty() ? QFileInfo(file).fileName() : title;
            self->home->Say(is.isEmpty() ? QStringLiteral("Couldn't read %1 as a game. Choose the game's disc or ROM file").arg(name)
                                         : QStringLiteral("%1 (%2) doesn't match %3 (%4). Choose the right game file").arg(name, is, missing.title, missing.id));
        }, Qt::QueuedConnection);
    });
}

void MainWindow::CarryPlace(const QString& key, const QString& id, const QString& from, const QString& to) {
    const auto clean = [](const QString& path) { return QDir::cleanPath(QDir::fromNativeSeparators(path)); };
    const QString note = ProgramFolder() + QStringLiteral("/consoles/%1/states/resume/%2.json").arg(key, id);
    if (QJsonObject resume = JsonFile::Read(note); clean(resume.value(QStringLiteral("path")).toString()) == clean(from)) {
        resume.insert(QStringLiteral("path"), to);
        JsonFile::Write(note, resume);
    }
    QSettings settings;
    if (const QString disc = settings.value(Home::ResumeNote::KeptDiscKey(from)).toString(); !disc.isEmpty()) {
        settings.setValue(Home::ResumeNote::KeptDiscKey(to), QFileInfo(to).path() + QLatin1Char('/') + QFileInfo(disc).fileName());
        settings.remove(Home::ResumeNote::KeptDiscKey(from));
    }
    MovePlayed(from, to);
}

void MainWindow::MoveGame(const QString& file) {
    const MissingFile moved = std::exchange(missing_file, {});
    for (OwnGame& game : own_games[moved.key]) {
        if (game.id == moved.id) {
            game.path = file;
        }
    }
    const QString remembered = ProgramFolder() + QStringLiteral("/games.json");
    QJsonObject root = JsonFile::Read(remembered);
    QJsonArray kept;
    for (const QJsonValue& value : root.value(moved.key).toArray()) {
        const QString path = value.toObject().value(QStringLiteral("path")).toString();
        if (path != moved.path && path != file) {
            kept.append(value);
        }
    }
    kept.append(QJsonObject{{QStringLiteral("id"), moved.id}, {QStringLiteral("path"), file}});
    root.insert(moved.key, kept);
    JsonFile::Write(remembered, root);
    CarryPlace(moved.key, moved.id, moved.path, file);
    WriteOwnFile(moved.key, false);
    ShowConsoleGames(moved.key);
    home->Refresh();
    qInfo("games: %s is at %s now", qPrintable(moved.id), qPrintable(file));
    QString error;
    if (Play(file, moved.app, error)) {
        find_after_game = true;
    } else {
        home->Notify(error);
        FindGames(); // the games moved with it are found in its new folder
    }
}

void MainWindow::FindGames() {
    // The scan before this one is given up: what it found is of older folders and cores.
    const int mine = ++*scan_number;
    const auto given_up = [number = scan_number, mine] { return number->load() != mine; };
    game_lists = {}; // read again: the front end may have written them since
    // What each core said of each file is kept (identified.json, by the file's size and time),
    // so that a core is loaded only for files it has not been asked about: a start with the
    // same games as the last loads none. A console whose folders were just changed is asked
    // again about the files it said were no games of its.
    const QString again = announce_console;
    ::Cores::IdentifiedCache identified;
    (void)identified.Load((ProgramFolder() + QStringLiteral("/identified.json")).toStdString());
    QList<GameSearch> searches;
    const Library library = home->Listed();
    const QJsonObject remembered = JsonFile::Read(ProgramFolder() + QStringLiteral("/games.json"));
    for (const InstalledCore& core : std::as_const(installed_cores)) {
        const CoreManifest& manifest = manifests.at(core.id);
        if (!manifest.identifies) {
            continue;
        }
        GameSearch search{manifest.key, core.id, FileStamp(QFileInfo(core.binary)), play_settings.Folders(manifest.key),
                          manifest.types, {}, {}, {}, false, {}, {}};
        if (!search.core_stamp.isEmpty()) {
            search.known = identified.FilesOf(core.id.toStdString(), search.core_stamp.toStdString());
            if (search.key == again || again == QStringLiteral("all")) {
                std::erase_if(search.known, [](const auto& entry) { return entry.second.id.empty(); });
            }
        }
        // Collect game directories from existing app libraries and previously played titles.
        for (const Game& game : library.games) {
            const App* app = nullptr;
            for (const App& candidate : library.apps) {
                app = candidate.app == game.app ? &candidate : app;
            }
            if (app != nullptr && app->app == manifest.app && !game.path.isEmpty()) {
                search.folders.append(QFileInfo(game.path).absolutePath());
            }
        }
        for (const QJsonValue& value : remembered.value(search.key).toArray()) {
            const QString path = value.toObject().value(QStringLiteral("path")).toString();
            search.folders.append(QFileInfo(path).absolutePath());
            search.played.append(path);
        }
        search.folders.removeDuplicates();
        for (const Game& game : library.games) {
            if (game.app == QStringLiteral("reader-home-") + search.key) {
                search.listed.append(game);
            }
        }
        // A Vita's memory card copied as it is keeps its games in app/<ID>, one folder deeper
        // than the search goes.
        if (search.key == QStringLiteral("psvita")) {
            for (const QString& folder : QStringList(search.folders)) {
                search.folders.append(folder + QStringLiteral("/app"));
            }
        }
        searches.append(search);
    }
    // The shared reader can identify these formats even before a core is installed. A search
    // without a core only adds confirmed games. Other formats may still need the core.
    for (const std::string& console : ::Library::ConsolesWithoutCore()) {
        const QString key = QString::fromStdString(console);
        if (!ManifestOf(key)) {
            QStringList types;
            for (const std::string& type : ::Library::GameTypes(console)) {
                types.append(QString::fromStdString(type));
            }
            searches.append(GameSearch{key, {}, {}, play_settings.Folders(key), types, {}, {}, {}, false, {}, {}});
        }
    }
    // Programs that are no game's, kept as well: each is read only once. The answer also depends on
    // the files beside a program, so the folder's time is in its stamp; and on this program's own
    // rules, so its file's stamp stands where a core's does.
    const std::string rules = FileStamp(QFileInfo(QCoreApplication::applicationFilePath())).toStdString();
    const auto no_games = std::make_shared<std::map<std::string, ::Cores::Identified>>(
        again.isEmpty() ? identified.FilesOf(NoGamePrograms, rules) : std::map<std::string, ::Cores::Identified>{});
    // What was found, once every file is known: kept for the next time, and on the page.
    const auto finish = [this, given_up, rules, no_games](const QList<GameSearch>& done) {
        if (given_up()) {
            return;
        }
        core_names.clear();
        QSet<QString> missing;
        ::Cores::IdentifiedCache kept;
        const std::string cache = (ProgramFolder() + QStringLiteral("/identified.json")).toStdString();
        (void)kept.Load(cache);
        std::map<QString, QList<OwnGame>> found;
        QSet<QString> hints;
        for (const GameSearch& search : done) {
            if (search.needs_engine && !ManifestOf(search.key)) {
                hints.insert(search.key);
            }
            std::map<std::string, ::Cores::Identified> files;
            if (search.core.isEmpty()) {
                if (search.files.isEmpty() || ManifestOf(search.key)) {
                    continue; // the core was installed while the folders were being read
                }
                QList<OwnGame> games;
                QSet<QString> ids;
                const QString app = QStringLiteral("reader-home-") + search.key;
                for (const Game& game : home->Listed().games) {
                    if (game.app == app) {
                        ids.insert(game.id);
                        games.append({game.id, game.title, game.path, game.script, game.core});
                    }
                }
                for (const GameFile& file : search.files) {
                    if (!ids.contains(file.id)) {
                        ids.insert(file.id);
                        games.append({file.id, file.title.isEmpty() ? QFileInfo(file.path).completeBaseName() : file.title, file.path, true});
                    }
                }
                // Shown again with nothing new in the folders too: a script may have been installed or
                // removed since, which changes a game's mark. An unchanged list is not written.
                found[search.key] = std::move(games);
                continue;
            }
            if (!ManifestOf(search.key)) {
                continue; // the core was removed during the scan
            }
            QList<OwnGame>& games = found[search.key];
            for (const GameFile& file : search.files) {
                if (!file.known) {
                    continue; // its core did not load: asked again next time
                }
                files[file.canonical.toStdString()] = {file.stamp.toStdString(), file.id.toStdString(), file.title.toStdString()};
                if (!file.id.isEmpty()) {
                    // The core that took it is kept with its library entry.
                    games.append({file.id, file.title.isEmpty() ? QFileInfo(file.path).completeBaseName() : file.title,
                                  file.path, true, search.core});
                }
            }
            for (const Game& game : search.listed) {
                if (std::none_of(games.cbegin(), games.cend(), [&](const OwnGame& other) { return other.id == game.id; })) {
                    games.append({game.id, game.title, game.path, true, game.core});
                    missing.insert(game.path);
                }
            }
            // `known` holds only the files on that drive by now: they are not asked about again.
            files.insert(search.known.begin(), search.known.end());
            kept.Set(search.core.toStdString(), search.core_stamp.toStdString(), std::move(files));
        }
        kept.Set(NoGamePrograms, rules, *no_games);
        if (!kept.Save(cache)) {
            qWarning("Couldn't write %s", cache.c_str());
        }
        home->SetCoreHints(hints);
        home->SetMissingFiles(std::move(missing));
        std::map<QString, PictureFolders> pictures;
        for (const GameSearch& search : done) {
            pictures[search.key].Add(search.pictures);
        }
        ShowFoundGames(found, pictures);
    };
    // In a thread of Qt's pool: the folders are looked through while the window goes on.
    QStringList roots = play_settings.Folders(QStringLiteral("all"));
    // Settings › Library › Find game folders: "Games" in the home folder and on each drive, and
    // other front ends' game folders, looked through as every console's folders are.
    const bool find_folders = QSettings().value(QStringLiteral("library/find_folders"), true).toBool();
    // The folders of the settings, and those found by themselves before: a drive that is not
    // connected now is no longer found, and its games stay (OnMissingDrive).
    std::vector<std::string> game_folders;
    const auto add_folders = [&](const QStringList& folders) {
        for (const QString& folder : folders) {
            game_folders.push_back(QDir::cleanPath(QDir::fromNativeSeparators(folder)).toStdString());
        }
    };
    add_folders(roots);
    for (const auto& [id, manifest] : manifests) {
        add_folders(play_settings.Folders(manifest.key));
    }
    if (find_folders) {
        add_folders(QSettings().value(QStringLiteral("library/found_folders")).toStringList());
    }
    const QPointer<MainWindow> self(this);
    QThreadPool::globalInstance()->start([self, searches, roots, finish, find_folders, given_up, game_folders, no_games]() mutable {
        // The folders found by themselves that the user did not also add.
        QSet<QString> found_roots;
        if (find_folders) {
            const QStringList found = FoundGameFolders();
            for (const QString& folder : found) {
                qInfo("games: looking in %s (found by itself)", qPrintable(folder));
                if (!roots.contains(folder)) {
                    roots.append(folder);
                    found_roots.insert(folder);
                }
            }
            if (QObject* app = QCoreApplication::instance(); app != nullptr) {
                QMetaObject::invokeMethod(app, [self, found] {
                    if (self) {
                        self->home->SetFoundFolders(found);
                        self->KeepFoundFolders(found);
                    }
                });
            }
        }
        // The files of each folder, GameFolderDepth (4) levels down, as Furoshiki for Android
        // looks (root/console/game/disc).
        const auto files_in = [&given_up](const QString& folder) {
            QStringList paths;
            QStringList level{folder};
            for (int depth = 0; depth < ::Library::GameFolderDepth && !level.isEmpty(); ++depth) {
                QStringList next;
                for (const QString& here : std::as_const(level)) {
                    QDirIterator files(here, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
                    while (files.hasNext()) {
                        if (given_up()) {
                            return QStringList();
                        }
                        const QFileInfo info(files.next());
                        if (!info.isDir()) {
                            paths.append(info.filePath());
                        } else if (!info.isSymLink()) {
                            next.append(info.filePath());
                        }
                    }
                }
                level = next;
            }
            paths.sort();
            return paths;
        };
        // What the shared reader says of a file (game_id.h), once a file: the console and ID read
        // from the file itself, with no core. Unknown leaves it to the cores' identify.
        std::map<QString, std::pair<Identify::Result, Identify::Game>> read;
        const auto kept_no_games = std::exchange(*no_games, {}); // written again with the programs of this search
        const auto read_file = [&read, &kept_no_games, &no_games](const QString& canonical) -> const std::pair<Identify::Result, Identify::Game>& {
            auto it = read.find(canonical);
            if (it == read.end()) {
                Identify::Game game;
                Identify::Result result = Identify::Result::NotAGame;
                if (canonical.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
                    const QFileInfo info(canonical);
                    const std::string file = canonical.toStdString();
                    const std::string stamp = (FileStamp(info) + QLatin1Char('|') + FileStamp(QFileInfo(info.path()))).toStdString();
                    if (const auto before = kept_no_games.find(file); before == kept_no_games.end() || before->second.stamp != stamp) {
                        result = Identify::IdentifyFile(canonical.toUtf8().toStdString(), game);
                    }
                    if (result == Identify::Result::NotAGame) {
                        no_games->insert_or_assign(file, ::Cores::Identified{stamp, {}, {}});
                    }
                } else {
                    result = Identify::IdentifyFile(canonical.toUtf8().toStdString(), game);
                }
                it = read.emplace(canonical, std::make_pair(result, game)).first;
            }
            return it->second;
        };
        std::map<QString, QSet<QString>> seen; // by core: a console's cores each ask about a file
        const auto add = [&](GameSearch& search, const QString& path) {
            if (given_up()) {
                return;
            }
            const QFileInfo info(path);
            const QString canonical = info.canonicalFilePath();
            const QString group = search.core.isEmpty() ? QStringLiteral(".") + search.key : search.core;
            if (canonical.isEmpty() || seen[group].contains(canonical)) {
                return;
            }
            seen[group].insert(canonical);
            GameFile file{path, canonical, FileStamp(info), false, {}, {}};
            const auto known = search.known.find(canonical.toStdString());
            const bool kept = known != search.known.end() && QString::fromStdString(known->second.stamp) == file.stamp;
            if (kept &&
                // A core may have refused a .cso that the shared reader reads.
                (!known->second.id.empty() || info.suffix().compare(QStringLiteral("cso"), Qt::CaseInsensitive) != 0)) {
                file.known = true;
                file.id = QString::fromStdString(known->second.id);
                file.title = QString::fromStdString(known->second.title);
            } else if (const auto& [result, game] = read_file(canonical);
                       result != Identify::Result::Unknown && (!::Library::GameTypes(search.key.toStdString()).empty() || search.key == QStringLiteral("switch"))) {
                // Said only for the consoles the shared reader knows: another console's disc is no
                // game to it, and its core is asked.
                file.known = true;
                if (result == Identify::Result::Found && QString::fromStdString(game.console) == search.key) {
                    file.id = QString::fromStdString(game.id);
                    file.title = QString::fromStdString(game.title);
                }
            } else {
                file.known = kept; // the shared reader cannot tell, and this core has said that it is no game
            }
            if (search.core.isEmpty() && !file.known &&
                (search.key == QStringLiteral("system4") || search.key == QStringLiteral("bgi") || search.key == QStringLiteral("lucifen") ||
                 search.key == QStringLiteral("kirikiri") || search.key == QStringLiteral("nscripter") ||
                 search.key == QStringLiteral("catsystem2") || search.key == QStringLiteral("siglus") ||
                 QString::fromStdString(Identify::ConsoleOfExtension(info.suffix().toLower().toStdString())) == search.key)) {
                search.needs_engine = true;
            }
            if (!search.core.isEmpty() || !file.id.isEmpty()) {
                search.files.append(file);
            }
        };
        // A track of a disc whose sheet is beside it is the sheet's, where the core takes
        // sheets (Station's). One that does not (PCSX2's: a PS2 CD as .bin and .cue) is given
        // the .bin, else nobody would list the disc.
        const auto sheet_beside = [](const QString& path, const QStringList& types) {
            std::vector<std::string> taken;
            for (const QString& type : types) {
                taken.push_back(type.toStdString());
            }
            const std::vector<std::string> sheets = ::Library::SheetsFor(path.toStdString(), taken);
            return std::any_of(sheets.begin(), sheets.end(),
                               [](const std::string& sheet) { return QFileInfo::exists(QString::fromStdString(sheet)); });
        };
        for (GameSearch& search : searches) {
            for (const QString& path : std::as_const(search.played)) {
                if (QFileInfo::exists(path)) {
                    add(search, path);
                }
            }
            for (const QString& folder : search.folders) {
                for (const QString& path : files_in(folder)) {
                    const QFileInfo info(path);
                    const QString suffix = info.suffix().toLower();
                    if (!search.types.contains(suffix) || sheet_beside(path, search.types)) {
                        continue;
                    }
                    add(search, path);
                }
            }
        }
        // The game folders for every console (settings.json's "folders": "all"): each file goes
        // to the console the shared reader finds it is a game of. One it cannot read goes to the
        // console its type alone belongs to (.nsp), else to every core that takes its type, to be
        // asked as a console's own folder's are. A dictionary zip or a BIOS is passed by.
        for (const QString& root : roots) {
            for (const QString& path : files_in(root)) {
                if (given_up()) {
                    return;
                }
                const QFileInfo info(path);
                const QString suffix = info.suffix().toLower();
                QList<GameSearch*> takers;
                for (GameSearch& search : searches) {
                    if (search.types.contains(suffix)) {
                        takers.append(&search);
                    }
                }
                const QString canonical = info.canonicalFilePath();
                if (takers.isEmpty() || canonical.isEmpty()) {
                    continue;
                }
                const auto& [result, game] = read_file(canonical);
                if (result == Identify::Result::NotAGame) {
                    continue;
                }
                // The shared reader rejects ordinary executables. Only a recognised BGI
                // Lucifen, KiriKiri, NScripter, CatSystem2 or Siglus program, a System 4 file, or a console-specific extension may hint a missing core
                // in an automatic folder.
                const QString ext_console = QString::fromStdString(Identify::ConsoleOfExtension(suffix.toStdString()));
                const bool engine = result == Identify::Result::Unknown &&
                                    (suffix == QStringLiteral("ain") || suffix == QStringLiteral("exe"));
                if (!engine && ext_console.isEmpty() && result != Identify::Result::Found && found_roots.contains(root) &&
                    std::none_of(takers.cbegin(), takers.cend(), [&canonical](const GameSearch* search) {
                        return search->known.find(canonical.toStdString()) != search->known.end();
                    })) {
                    continue;
                }
                const QString console = engine ? (suffix == QStringLiteral("ain") ? QStringLiteral("system4")
                                                                                          : QString::fromStdString(Identify::EngineOfProgram(canonical.toStdString())))
                                         : result == Identify::Result::Found ? QString::fromStdString(game.console)
                                         : ext_console;
                for (GameSearch* search : std::as_const(takers)) {
                    if (!console.isEmpty() && search->key != console) {
                        continue;
                    }
                    if (sheet_beside(path, search->types)) {
                        continue;
                    }
                    add(*search, path);
                }
            }
        }
        for (GameSearch& search : searches) {
            const auto away = [&](const QString& path) {
                const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
                return !QFileInfo::exists(clean) &&
                       ::Library::OnMissingDrive(clean.toStdString(), game_folders,
                                                 [](const std::string& folder) { return QFileInfo::exists(QString::fromStdString(folder)); });
            };
            // A game that was played here stays too when only its file is gone: it was moved, and
            // its page offers to locate it (OfferLocate).
            const auto kept = [&](const Game& game) {
                return search.played.contains(QDir::fromNativeSeparators(game.path)) || search.played.contains(game.path);
            };
            search.listed.removeIf([&](const Game& game) {
                return game.path.isEmpty() || QFileInfo::exists(game.path) || !(kept(game) || away(game.path));
            });
            std::erase_if(search.known, [&](const auto& entry) { return !away(QString::fromStdString(entry.first)); });
            // The folders WriteOwnFile looks for pictures in, read here: a memory card takes long.
            for (const GameFile& file : std::as_const(search.files)) {
                const QString folder = QFileInfo(file.path).path();
                search.pictures.Read(folder);
                search.pictures.Read(folder + QStringLiteral("/covers"));
            }
        }
        // Back on the window's thread: the cores of the files not known yet are loaded and
        // started (a core tells a disc only then), and asked in the pool again.
        QObject* app = QCoreApplication::instance();
        if (app == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(app, [self, searches = std::move(searches), finish, given_up]() mutable {
            if (!self || given_up()) {
                return;
            }
            std::map<QString, const reader_core_api*> asked; // by core id
            for (const GameSearch& search : std::as_const(searches)) {
                if (std::all_of(search.files.cbegin(), search.files.cend(), [](const GameFile& file) { return file.known; })) {
                    continue;
                }
                const auto core = std::find_if(self->installed_cores.cbegin(), self->installed_cores.cend(),
                                               [&](const InstalledCore& candidate) { return candidate.id == search.core; });
                QString why;
                Loaded* entry = core != self->installed_cores.cend() ? self->LoadedCore(*core, true, why) : nullptr;
                if (entry == nullptr) {
                    qWarning("%s: %s", qPrintable(search.core), qPrintable(why));
                    continue;
                }
                asked[search.core] = entry->core.api;
            }
            if (asked.empty()) {
                finish(searches);
                return;
            }
            QThreadPool::globalInstance()->start([self, searches = std::move(searches), asked, finish, given_up]() mutable {
                for (GameSearch& search : searches) {
                    const auto api = asked.find(search.core);
                    if (api == asked.end()) {
                        continue;
                    }
                    for (GameFile& file : search.files) {
                        if (file.known || given_up()) {
                            continue;
                        }
                        char id[128] = {}, title[256] = {};
                        if (api->second->identify(QDir::toNativeSeparators(file.path).toUtf8().constData(), id, sizeof(id), title, sizeof(title)) == 0 &&
                            id[0] != '\0') {
                            file.id = QString::fromUtf8(id);
                            file.title = QString::fromUtf8(title);
                        }
                        file.known = true;
                    }
                }
                QObject* app_inner = QCoreApplication::instance();
                if (app_inner == nullptr) {
                    return;
                }
                QMetaObject::invokeMethod(app_inner, [self, searches = std::move(searches), finish] {
                    if (!self) {
                        return;
                    }
                    finish(searches);
                }, Qt::QueuedConnection);
            });
        }, Qt::QueuedConnection);
    });
}

void MainWindow::KeepFoundFolders(const QStringList& found) {
    // One found before stays while its drive is away; one that was deleted goes.
    QStringList kept = found;
    for (const QString& folder : QSettings().value(QStringLiteral("library/found_folders")).toStringList()) {
        if (!kept.contains(folder) && !QFileInfo::exists(folder) && !QFileInfo::exists(QFileInfo(folder).path())) {
            kept.append(folder);
        }
    }
    QSettings().setValue(QStringLiteral("library/found_folders"), kept);
}

void MainWindow::ShowFoundGames(const std::map<QString, QList<OwnGame>>& found, std::map<QString, PictureFolders>& pictures) {
    // At the start the page has just read the library: it is read again only if a file of it
    // is written here.
    const auto files = [] {
        QStringList out;
        for (const QFileInfo& file : QDir(SharedFolder() + QStringLiteral("/apps")).entryInfoList(QDir::Files, QDir::Name)) {
            out.append(file.fileName() + QLatin1Char('\n') + FileStamp(file));
        }
        return out;
    };
    const QStringList files_before = std::exchange(games_shown, true) ? QStringList() : files();
    // The games no script reads: what the wizard offers to read by OCR, and those
    // already read that way, which stand on the shelf as the others do.
    const Lines::Sources sources = Lines::Load(SharedFolder());
    QList<HomeWindow::UnreadGame> unread;
    for (const auto& [key, games] : found) {
        QList<OwnGame> readable;
        QString console_name = key.toUpper();
        for (const PlayConsole& console : std::as_const(consoles)) {
            console_name = console.key == key ? console.name : console_name;
        }
        unscripted[key].clear();
        const bool every = EveryGameRead(key);
        for (OwnGame game : games) {
            if (TheEdition().gamelists) {
                // Named as the front end's own list has it, where it does.
                if (const ListedGame listed = game_lists.Of(game.path); !listed.name.isEmpty()) {
                    game.title = listed.name;
                }
            }
            // Offered to be read by hook (wizard_core_hooks.inc), once a game.
            if (!every && !HasScript(game.id) &&
                std::none_of(unscripted[key].cbegin(), unscripted[key].cend(), [&](const OwnGame& other) { return other.id == game.id; })) {
                unscripted[key].append(game);
            }
            if (every || HasScript(game.id)) {
                // A game of a console without a core comes from the list written before, which may
                // still say that it has no script: one installed since then reads it.
                game.script = true;
                // The game's own name, as its profile writes it, where the disc has none.
                if (const QString title = ProfileTitle(game.id); !title.isEmpty()) {
                    game.title = title;
                }
                readable.append(game);
                continue;
            }
            // Include games without a script in the library to match Furoshiki for Android,
            // flagged with a missing-script indicator unless OCR is configured for them.
            game.script = false;
            if (const Lines::CoreGame* read = Lines::GameOf(sources, game.id)) {
                game.title = read->title.isEmpty() ? game.title : read->title;
            } else if (std::none_of(unread.cbegin(), unread.cend(), [&](const HomeWindow::UnreadGame& other) { return other.id == game.id; })) {
                // Still offered to be read by OCR (the wizard), and its published script looked for.
                unread.append({key, console_name, game.id, game.title, game.path});
            }
            readable.append(game);
        }
        // One row a game: a game found under two spellings of its folder, or found and
        // played, is listed once; a game on several discs too (Discs), as its first disc,
        // even where its discs have IDs of their own (Final Fantasy IX).
        std::vector<::Library::FoundDisc> files;
        for (const OwnGame& game : std::as_const(readable)) {
            files.push_back({QDir::cleanPath(game.path).toStdString(), HomeWindow::TitleRecordKey(game.id).toStdString()});
        }
        QList<OwnGame> once;
        for (const std::vector<std::size_t>& discs : ::Library::JoinDiscs(files)) {
            OwnGame game = readable[static_cast<qsizetype>(discs.front())];
            if (::Library::DiscNumber(QFileInfo(game.path).fileName().toStdString()) > 0) {
                game.title = QString::fromStdString(::Library::WithoutDisc(game.title.toStdString()));
            }
            if (std::none_of(once.cbegin(), once.cend(), [&](const OwnGame& other) { return other.id == game.id; })) {
                once.append(game);
            }
        }
        // A game found in another place than before.
        for (const Game& before : home->Listed().games) {
            if (before.app != QStringLiteral("reader-home-") + key || before.path.isEmpty()) {
                continue;
            }
            for (const OwnGame& game : std::as_const(once)) {
                if (game.id == before.id && QDir::cleanPath(QDir::fromNativeSeparators(before.path)) != QDir::cleanPath(QDir::fromNativeSeparators(game.path)) &&
                    !QFileInfo::exists(before.path)) {
                    CarryPlace(key, game.id, before.path, game.path);
                }
            }
        }
        own_games[key] = once;
        WriteOwnFile(key, false, true, &pictures[key]);
        ShowConsoleGames(key);
    }
    home->SetUnreadGames(ReadingMode() ? unread : QList<HomeWindow::UnreadGame>());
    ShelveOcrGames(); // one read by OCR whose file is in no folder looked through
    if (files_before.isEmpty() || files_before != files()) {
        home->Refresh();
    } else {
        home->Redraw();
    }
    // The games found that no script reads: the published scripts of those that have
    // one are installed without being asked (ScriptShelf::InstallFound), and the games
    // are looked for again once they are here.
    bool looking = false;
    if (!ReadingMode()) {
        unread.clear();
    }
    if (script_shelf && !unread.isEmpty()) {
        QStringList ids;
        for (const HomeWindow::UnreadGame& game : std::as_const(unread)) {
            ids.append(game.id);
        }
        looking = script_shelf->InstallFound(ids);
    }
    if (looking) {
        if (!announce_console.isEmpty()) {
            home->Say(unread.size() == 1 ? QStringLiteral("Looking for a game script for 1 game")
                                         : QStringLiteral("Looking for game scripts for %1 games").arg(unread.size()));
        }
        // What the console has is said once its scripts are here (the games are found again).
    } else if (!announce_console.isEmpty()) {
        // A folder was added or a game script installed: what the library has of that console now.
        const QString key = std::exchange(announce_console, QString());
        if (key == QStringLiteral("all")) {
            // The game folders for every console: what the library has in all.
            qsizetype have = 0;
            for (const auto& [console, games] : own_games) {
                have += games.size();
            }
            home->Say(have == 0   ? QStringLiteral("No games found in the game folders")
                      : have == 1 ? QStringLiteral("1 game in the library")
                                  : QStringLiteral("%1 games in the library").arg(have));
            return;
        }
        const QString name = ConsoleFull(key, key.toUpper());
        const qsizetype have = own_games[key].size();
        const qsizetype without = std::count_if(unread.cbegin(), unread.cend(), [&](const HomeWindow::UnreadGame& game) { return game.console == key; });
        const QString count = have == 1 ? QStringLiteral("1 %1 game in the library").arg(name)
                                        : QStringLiteral("%1 %2 games in the library").arg(have).arg(name);
        home->Say(have == 0     ? QStringLiteral("No %1 games found in the game folders").arg(name)
                  : without > 0 ? QStringLiteral("%1 · %2 without a game script").arg(count).arg(without)
                                : count);
    }
}

void MainWindow::StatsChanged() {
    WriteOwnStats();
    SendStats();
}

void MainWindow::WriteOwnStats() {
    // Every console's file, whether or not its core is installed or its games have been looked for yet.
    // The files say which games are whose, so no game folder is read here.
    auto& session = ReaderUi::ReaderSession::Instance();
    session.AfterWrites([self = QPointer<MainWindow>(this), database = &session.Database()] {
        ReaderUi::HomeLink::WriteStats(QStringLiteral("reader-home-"), Lines::AppKey, database->StatsRecord());
        RefreshLater(self);
    });
}

void MainWindow::TakeOthersStats() {
#ifndef READER_NO_SAVE_SYNC
    QStringList addresses;
    QString code;
    PairedService(&addresses, &code);
    if (addresses.isEmpty() || code.isEmpty()) {
        return;
    }
    const QString own = ReaderUi::ReaderSession::Instance().Settings().StatsInstall();
    // This device's own file names its install, so that no other device counts it twice.
    Home::SharedStats::SetOwnInstall(own);
    Home::Services::AskSync(this, addresses, code, QStringLiteral("/v1/stats"), [this, own](const Home::Services::Answer& answer) {
        if (!answer.Ok()) {
            return;
        }
        // Beside the window's thread: the answer can be more than a megabyte. Which device last
        // read each game comes from the same answer.
        QThreadPool::globalInstance()->start([self = QPointer<MainWindow>(this), body = answer.body, own] {
            QHash<QString, QPair<QString, QString>> read;
            const auto found = Home::Services::ReadElsewhere(body, own);
            for (auto it = found.constBegin(); it != found.constEnd(); ++it) {
                read.insert(it.key(), {it->device, it->day});
            }
            const bool changed = Home::SharedStats::TakeFromService(Home::SharedStats::Folder(), body, own) > 0;
            QMetaObject::invokeMethod(qApp, [self, read, changed] {
                if (!self) {
                    return;
                }
                self->home->SetElsewhere(read);
                if (changed) {
                    self->home->Refresh();
                }
            }, Qt::QueuedConnection);
        });
    }, 30); // 30 s timeout: the combined stats payload can exceed 1 MB over Wi-Fi
#endif
}

void MainWindow::SendStats() {
#ifndef READER_NO_SAVE_SYNC
    // The reading statistics go along with the saves, as the apps send theirs: every reading
    // day of every game read here, whole each time, under this install's own ID.
    if (!SaveSync::Host::Started() || !SaveSync::Host::Get().enabled) {
        return;
    }
    auto& session = ReaderUi::ReaderSession::Instance();
    const std::string install = session.Settings().StatsInstall().toStdString();
    const QString device = QString::fromStdString(SaveSync::Host::Get().device);
    ReaderApp::ReaderDatabase* database = &session.Database();
    session.AfterWrites([install, device, database] {
        QJsonObject record = database->StatsRecord();
        // The words looked up here, which Furochibi adds up with every device's.
        record.insert(QStringLiteral("lookups"), database->LookupsRecord());
        record.insert(QStringLiteral("app"), QStringLiteral("reader-home"));
#ifdef _WIN32
        record.insert(QStringLiteral("platform"), QStringLiteral("windows"));
#else
        record.insert(QStringLiteral("platform"), QStringLiteral("linux"));
#endif
        record.insert(QStringLiteral("device"), device);
        record.insert(QStringLiteral("sent"), QDateTime::currentMSecsSinceEpoch());
        SaveSync::Host::SendStats(install, QJsonDocument(record).toJson(QJsonDocument::Compact).toStdString());
    });
#endif
}

void MainWindow::ShowConsoleGames(const QString& key) {
    QList<HomeWindow::ConsoleGame> list;
    for (const OwnGame& game : own_games[key]) {
        list.append({game.id, game.title});
    }
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.title < b.title; });
    home->SetConsoleGames(key, list);
}

HomeWindow::ConsoleSetup MainWindow::SetupOf(const QString& key) const {
    HomeWindow::ConsoleSetup setup;
    // The folder as the settings have it now (a folder chosen there, or the program's own), which
    // the core is handed at its next start; then the one it was handed.
    const auto found = system_folders.find(key);
    const CoreManifest* manifest = ManifestOf(key);
    setup.system_folder = manifest != nullptr ? QDir::fromNativeSeparators(FoldersOf(key, manifest->app).system)
                        : found != system_folders.end()
                              ? QDir::fromNativeSeparators(found->second)
                              : ProgramFolder() + QStringLiteral("/consoles/") + key + QStringLiteral("/system");
    const QDir folder(setup.system_folder);
    // What each console's core looks for there (the cores' own lookups: a BIOS of the
    // console's by its contents, Eden's keys by name).
    const auto files = [&folder](const QStringList& patterns, qint64 least) {
        QStringList out;
        for (const QFileInfo& file : folder.entryInfoList(patterns, QDir::Files)) {
            if (file.size() >= least) {
                out.append(file.fileName());
            }
        }
        return out;
    };
    const auto is_archive = [](const QFileInfo& file) {
        const QString ext = file.suffix().toLower();
        return ext == QStringLiteral("zip") || ext == QStringLiteral("7z") || ext == QStringLiteral("rar");
    };
    const auto has_archive = [&folder, &is_archive] {
        for (const QFileInfo& file : folder.entryInfoList(QDir::Files)) {
            if (is_archive(file)) {
                return true;
            }
        }
        return false;
    };
    if (key == QStringLiteral("ps1") || key == QStringLiteral("saturn")) {
        // Both cores take a BIOS by its size alone: 512 KB; DuckStation also a PS2/PS3 copy of it.
        const bool station = key == QStringLiteral("ps1");
        QStringList bios;
        for (const QFileInfo& file : folder.entryInfoList(QDir::Files)) {
            const qint64 n = file.size();
            if (!is_archive(file) && (n == 0x80000 || (station && (n == 0x400000 || n == 0x3E66F0)))) {
                bios.append(file.fileName());
            }
        }
        setup.ready = !bios.isEmpty();
        setup.zipped = !setup.ready && has_archive();
        setup.status = setup.ready ? QStringLiteral("BIOS %1").arg(bios.join(QStringLiteral(", ")))
                       : setup.zipped ? QStringLiteral("BIOS STILL ZIPPED")
                                      : QStringLiteral("BIOS MISSING");
    } else if (key == QStringLiteral("ps2")) {
        // PCSX2 checks non-archive files of 256 KB to 8 MB.
        QStringList bios;
        for (const QFileInfo& file : folder.entryInfoList(QDir::Files)) {
            const qint64 n = file.size();
            if (!is_archive(file) && n >= 256 * 1024 && n <= 8 * 1024 * 1024) {
                bios.append(file.fileName());
            }
        }
        setup.ready = !bios.isEmpty();
        setup.zipped = !setup.ready && has_archive();
        setup.status = setup.ready ? QStringLiteral("BIOS %1").arg(bios.join(QStringLiteral(", ")))
                       : setup.zipped ? QStringLiteral("BIOS STILL ZIPPED")
                                      : QStringLiteral("BIOS MISSING");
    } else if (key == QStringLiteral("psvita")) {
        // Vita3K installs .PUP files from system_folder into consoles/psvita/data/fs/vs0.
        const bool installed = QFileInfo::exists(ProgramFolder() + QStringLiteral("/consoles/psvita/data/fs/vs0/sys/external/libc.suprx"));
        const QStringList pups = files({QStringLiteral("*.pup"), QStringLiteral("*.PUP")}, 1);
        setup.ready = installed || !pups.isEmpty();
        setup.zipped = !setup.ready && has_archive();
        setup.status = installed ? QStringLiteral("FIRMWARE INSTALLED")
                       : !pups.isEmpty() ? QStringLiteral("FIRMWARE %1").arg(pups.join(QStringLiteral(", ")))
                       : setup.zipped ? QStringLiteral("FIRMWARE STILL ZIPPED")
                                      : QStringLiteral("FIRMWARE MISSING");
    } else if (key == QStringLiteral("switch")) {
        setup.ready = folder.exists(QStringLiteral("prod.keys"));
        const bool firmware = QDir(setup.system_folder + QStringLiteral("/nand/system/Contents/registered")).isEmpty() == false;
        setup.status = setup.ready ? QStringLiteral("KEYS FOUND%1").arg(firmware ? QStringLiteral(", FIRMWARE INSTALLED") : QStringLiteral(", NO FIRMWARE"))
                                   : QStringLiteral("PROD.KEYS MISSING");
    } else if (key == QStringLiteral("dc")) {
        const QStringList bios = files({QStringLiteral("dc_boot.bin"), QStringLiteral("dc/dc_boot.bin")}, 0);
        setup.status = bios.isEmpty() && !folder.exists(QStringLiteral("dc/dc_boot.bin"))
                           ? QStringLiteral("NO BIOS (OPTIONAL)")
                           : QStringLiteral("BIOS FOUND");
    } else if (key == QStringLiteral("3ds")) {
        setup.status = folder.exists(QStringLiteral("sysdata/aes_keys.txt")) || folder.exists(QStringLiteral("aes_keys.txt"))
                           ? QStringLiteral("AES KEYS FOUND")
                           : QStringLiteral("NOT NEEDED FOR DECRYPTED GAMES");
    } else {
        setup.status = QStringLiteral("NOT NEEDED");
    }
    return setup;
}

void MainWindow::WriteOwnFile(const QString& key, bool stats, bool scanned, PictureFolders* read) {
    const PlayConsole* console = nullptr;
    for (const PlayConsole& candidate : std::as_const(consoles)) {
        console = candidate.key == key ? &candidate : console;
    }
    const CoreManifest* manifest = ManifestOf(key);
    if (!scanned && (console == nullptr || manifest == nullptr)) {
        return;
    }
    const QList<OwnGame>& games = own_games[key];
    // The console under the name its own app gives it, where that app has written its file:
    // the page groups games by that name ("PlayStation Portable" and "PSP" were two consoles).
    // A PC engine's games are listed under the engine ("System 4"), each engine a place of its own.
    const Library& library = home->Listed();
    // Without a core, by the name its core would give, which the spines and the art go by.
    const QString named = QString::fromStdString(::Library::ConsoleName(key.toStdString()));
    QString system = manifest == nullptr && !IsPcEngine(key) ? (named.isEmpty() ? ConsoleFull(key, key.toUpper()) : named) : IsPcEngine(key) ? PcEngineSystem(key) : manifest->system;
    for (const App& app : library.apps) {
        if (console && app.app == console->app && !app.system.isEmpty()) {
            system = app.system;
        }
    }
    const ReaderUi::HomeLink::About about{QStringLiteral("reader-home-") + key, QStringLiteral("Furoshiki"),
                                          system, {QStringLiteral("--play"), QStringLiteral("%ROM%")},
                                          {}, {}, console ? console->name : ShortSystem(library, system), -1};
    QList<ReaderUi::HomeLink::Game> list;
    QSet<QString> ids;
    for (const OwnGame& game : games) {
        ids.insert(game.id);
    }
    // Resolve cover art in order: custom cover in program/consoles/<key>/covers/<ID>.{png,jpg,jpeg},
    // an image beside the game file (or in a sibling "covers" directory), or a cover listed by
    // another reader app for the same game ID.
    PictureFolders pictures = read != nullptr ? *read : PictureFolders();
    QHash<QString, QString> listed_covers; // by game ID: the first other app's that is there
    for (const Game& listed : library.games) {
        if (ids.contains(listed.id) && !listed.cover.isEmpty() && !listed_covers.contains(listed.id) &&
            (!manifest || !listed.app.startsWith(QStringLiteral("reader-home-"))) && QFileInfo::exists(listed.cover)) {
            listed_covers.insert(listed.id, listed.cover);
        }
    }
    const auto cover_of = [&](const OwnGame& game) {
        const QFileInfo file(game.path);
        for (const QString& type : {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg")}) {
            const QString by_file = file.completeBaseName() + QLatin1Char('.') + type, by_id = game.id + QLatin1Char('.') + type;
            for (const auto& [folder, name] : {std::pair{ProgramFolder() + QStringLiteral("/consoles/%1/covers").arg(key), by_id},
                                               std::pair{file.path(), by_file}, std::pair{file.path() + QStringLiteral("/covers"), by_file},
                                               std::pair{file.path() + QStringLiteral("/covers"), by_id}}) {
                if (pictures.Has(folder, name)) {
                    return QDir::toNativeSeparators(folder + QLatin1Char('/') + name);
                }
            }
        }
        if (TheEdition().gamelists) {
            if (const ListedGame listed = game_lists.Of(game.path); !listed.cover.isEmpty()) {
                return listed.cover;
            }
        }
        return listed_covers.value(game.id);
    };
    for (const OwnGame& game : games) {
        list.append({game.id, game.title, QDir::toNativeSeparators(game.path), cover_of(game), game.script, game.core});
    }
    if (!stats) {
        ReaderUi::HomeLink::Write(about, &list, nullptr);
        return;
    }
    // What was read in the program, of this console's games (the program keeps every
    // console's in one record).
    auto& session = ReaderUi::ReaderSession::Instance();
    ReaderApp::ReaderDatabase* database = &session.Database();
    session.AfterWrites([self = QPointer<MainWindow>(this), about, list, ids, database] {
        const QJsonObject all = database->StatsRecord();
        QJsonObject record = all;
        QJsonObject games;
        const QJsonObject all_games = all.value(QStringLiteral("games")).toObject();
        for (auto it = all_games.begin(); it != all_games.end(); ++it) {
            if (ids.contains(it.key())) {
                games.insert(it.key(), it.value());
            }
        }
        QJsonArray days;
        for (const QJsonValue& day : all.value(QStringLiteral("days")).toArray()) {
            if (ids.contains(day.toObject().value(QStringLiteral("game")).toString())) {
                days.append(day);
            }
        }
        record.insert(QStringLiteral("games"), games);
        record.insert(QStringLiteral("days"), days);
        // The file on the reader's worker (as the apps write theirs), the page on the main thread.
        ReaderUi::HomeLink::Write(about, &list, &record);
        RefreshLater(self);
    });
}

void MainWindow::ShowGame(bool shown) {
    if (!shown) {
        home->Sizing().EndGame();
        if (std::exchange(game_open, false)) {
            // The CRT values kept in memory were the game's: all consoles' again.
            ReaderCrtPage::Load(ReaderUi::ReaderSession::Instance().Settings());
        }
    }
    pages->setCurrentWidget(shown ? static_cast<QWidget*>(screen) : static_cast<QWidget*>(home));
    // The page under the game takes no keys while it plays; the Steam Controller is the game's.
    home->SetPlaying(shown);
    steam_buttons = 0;
    std::fill(std::begin(steam_axes), std::end(steam_axes), 0);
    ReaderUi::SetScreenShown(shown);
    (shown ? static_cast<QWidget*>(screen) : static_cast<QWidget*>(home))->setFocus();
    // A game shown for any reason but leaving the pages (ShowSettingsPages) does not bring the
    // Game menu back; a game that ended forgets the row it would have come back to.
    menu_return_row.clear();
    anki_from_menu = false;
    if (!shown) {
        ReaderUi::ProgramPaused(false);
    }
}

void MainWindow::SendWindow() {
    if (current == nullptr || !current->session) {
        return;
    }
    reader_core_window window{};
    window.struct_size = sizeof(window);
    const qreal scale = screen->devicePixelRatioF();
    window.width = static_cast<uint32_t>(screen->width() * scale);
    window.height = static_cast<uint32_t>(screen->height() * scale);
    window.scale = static_cast<float>(scale);
    window.handle = reinterpret_cast<void*>(screen->winId());
#if defined(_WIN32)
    window.kind = READER_CORE_WINDOW_WIN32;
#elif defined(__APPLE__)
    window.kind = READER_CORE_WINDOW_COCOA;
#else
    if (QGuiApplication::platformName() == QStringLiteral("xcb")) {
        window.kind = READER_CORE_WINDOW_X11;
#if QT_CONFIG(xcb)
        if (auto* x11 = qApp->nativeInterface<QNativeInterface::QX11Application>()) {
            window.display = x11->display();
        }
#endif
    } else {
        window.kind = READER_CORE_WINDOW_NONE; // Wayland's own surfaces: not yet
    }
#endif
    current->session->SetWindow(window);
}

void MainWindow::PlacePopupPreview(const QRect& place) {
    popup_preview_place = place;
    if (place.isEmpty() || (popup_editor && popup_editor->IsOpen())) { // under the editor it waits for it to close
        popup_preview_trying.reset();
        if (popup_preview != nullptr) {
            popup_preview->hide();
        }
        if (popup_preview_timer != nullptr) {
            popup_preview_timer->stop();
        }
        return;
    }
    if (popup_preview == nullptr) {
        popup_preview = ReaderUi::PopupWeb::Create(home, ReaderUi::ReaderSession::DataDirectory() + QStringLiteral("/webview2"));
        if (popup_preview == nullptr) {
            return; // no web engine here: the classic popup has no page to show
        }
        // As tall as the popup would be over a game: its entry, or the height set.
        connect(popup_preview, &ReaderUi::PopupWeb::Message, this, [this](const QJsonObject& message) {
            const QString type = message.value(QStringLiteral("type")).toString();
            if (type == QStringLiteral("gone")) {
                // The engine ended: the next time the page shows a preview makes another.
                popup_preview->hide();
                popup_preview->deleteLater();
                popup_preview = nullptr;
                popup_preview_timer->stop();
                return;
            }
            if (type == QStringLiteral("ready")) {
                popup_preview_shown.clear();
                ShowPopupPreview();
                return;
            }
            if (type != QStringLiteral("size") || popup_preview_place.isEmpty()) {
                return;
            }
            const auto& settings = ReaderUi::ReaderSession::Instance().Settings();
            const int tall = PopupStyle::TallOf(message, height(), settings.PopupFitEntry(), settings.PopupHeightPercent());
            // Resize asynchronously after returning from the message handler: resizing
            // WebView2 from inside its own message callback can cause it to freeze.
            const int wanted = std::clamp(tall, 40, popup_preview_place.height());
            QTimer::singleShot(0, this, [this, wanted] {
                if (popup_preview != nullptr && popup_preview->height() != wanted) {
                    popup_preview->resize(popup_preview->width(), wanted);
                }
            });
        });
        if (popup_preview_timer == nullptr) {
            popup_preview_timer = new QTimer(this);
            popup_preview_timer->setInterval(350);
            connect(popup_preview_timer, &QTimer::timeout, this, &MainWindow::ShowPopupPreview);
        }
    }
    popup_preview->setGeometry(place.x(), place.y(), std::min(place.width(), std::max(360, place.width() * 62 / 100)), popup_preview->isVisible() ? popup_preview->height() : 60);
    popup_preview->show();
    popup_preview->raise();
    popup_preview_shown.clear();
    ShowPopupPreview();
    popup_preview_timer->start();
}

void MainWindow::ShowPopupPreviewSoon() {
    // Steps a key held down makes come faster than the page can draw a theme: only the last of
    // them in a moment is shown, so that the page is not sent the whole look many times over.
    if (popup_preview_soon == nullptr) {
        popup_preview_soon = new QTimer(this);
        popup_preview_soon->setSingleShot(true);
        popup_preview_soon->setInterval(70);
        connect(popup_preview_soon, &QTimer::timeout, this, &MainWindow::ShowPopupPreview);
    }
    popup_preview_soon->start();
}

PopupStyle::Drawn MainWindow::PopupSample(const std::optional<PopupStyle::Choice>& trying) const {
    const auto& settings = ReaderUi::ReaderSession::Instance().Settings();
    const auto value = [&](const QString& key) { return settings.Value(key).toString(); };
    const QString raw_theme = trying ? trying->theme : value(QStringLiteral("reader_popup_theme"));
    QString theme = ReaderApp::ReaderSettings::ResolvePopupTheme(raw_theme);
    if (theme == QStringLiteral("classic")) {
        theme = QStringLiteral("console");
    }
    const QString mark = value(QStringLiteral("reader_popup_mark_unknown"));
    const QJsonObject model{{QStringLiteral("entries"), ReaderApp::PopupModel::Sample()},
                            {QStringLiteral("corner"), settings.CardCorner()},
                            {QStringLiteral("duplicates"), false},
                            {QStringLiteral("markUnknown"), mark != QStringLiteral("false") && mark != QStringLiteral("0")},
                            {QStringLiteral("scale"), settings.PopupScale()},
                            {QStringLiteral("look"), PopupStyle::LookOf(value)},
                            {QStringLiteral("labels"), QJsonObject{{QStringLiteral("forms"), QStringLiteral("forms")},
                                                                   {QStringLiteral("more"), QStringLiteral("more")}}}};
    QString css = trying ? QString() : settings.PopupCss();
    if (trying) {
        if (const auto design = PopupDesign::Load(popup_folder, trying->design)) {
            css = PopupDesign::Css(*design);
        }
    }
    return {theme, css, model};
}

void MainWindow::ShowPopupPreview() {
    if (popup_preview == nullptr || popup_preview_place.isEmpty()) {
        return;
    }
    const auto& settings = ReaderUi::ReaderSession::Instance().Settings();
    const auto [theme, css, model] = PopupSample(popup_preview_trying);
    const QString now = theme + QLatin1Char('\n') + css + QLatin1Char('\n') + QString::number(settings.PopupFitEntry()) +
                        QString::number(settings.PopupHeightPercent()) + QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact));
    if (now == popup_preview_shown) {
        return; // nothing changed since it was last drawn
    }
    popup_preview_shown = now;
    const auto text = [](const QString& said) {
        return QString::fromUtf8(QJsonDocument(QJsonArray{said}).toJson(QJsonDocument::Compact)).mid(1).chopped(1);
    };
    popup_preview->Call(QStringLiteral("Reader.setStyle(\"console\", %1)").arg(text(ReaderUi::LookupPopup::ConsoleStyle())));
    popup_preview->Call(QStringLiteral("Reader.setStyle(\"theme\", %1)").arg(text(ReaderUi::LookupPopup::ThemeStyle(theme))));
    popup_preview->SetUserStyle(css);
    popup_preview->Call(QStringLiteral("Reader.show(%1)").arg(QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact))));
}

#ifndef _WIN32
namespace {
/// Asked by another program (the box's exit shortcut) to end the running game, or to quit.
volatile std::sig_atomic_t end_game_asked = 0;
volatile std::sig_atomic_t quit_asked = 0;
} // namespace

void MainWindow::ListenForSignals() {
    std::signal(SIGUSR1, [](int) { end_game_asked = 1; });
    std::signal(SIGTERM, [](int) { quit_asked = 1; });
}

void MainWindow::AnswerSignals() {
    if (quit_asked != 0) {
        quit_asked = 0;
        qInfo("quitting: asked to by the system");
        quit_answered = true; // nobody is asked: a game that can keeps its place
        close();
        return;
    }
    if (end_game_asked == 0) {
        return;
    }
    end_game_asked = 0;
    if (home->StopOther() || current == nullptr || !current->session || !current->session->Running() ||
        pages->currentWidget() != screen) {
        return;
    }
    qInfo("game: asked to end from outside");
    if (game_picker != nullptr && game_picker->isVisible()) {
        CloseGamePicker();
    }
    EndGame();
}
#else
void MainWindow::ListenForSignals() {}
void MainWindow::AnswerSignals() {}
#endif

bool MainWindow::OwnWindowGame() const {
    return current != nullptr && current->session && pages->currentWidget() == screen &&
           (current->session->Features() & READER_CORE_HAS_OWN_WINDOW) != 0;
}

void MainWindow::NotePlayEnd() {
    TellPlaying({});
    if (play_started > 0) {
        AddPlayTime(playing_chosen, QDateTime::currentMSecsSinceEpoch() - play_started);
        play_started = 0;
    }
}

void MainWindow::HidePointer() {
    // A wait pointer that is up stays.
    if (pointer_hiding.Hidden() || QGuiApplication::overrideCursor() != nullptr) {
        return;
    }
    pointer_hiding.Hide(QCursor::pos());
    QGuiApplication::setOverrideCursor(Qt::BlankCursor);
    ReaderUi::LookupPopup::SetPointerHidden(true);
}

void MainWindow::LookAtPointer() {
    const ReaderUi::ReaderController* const reader = ReaderUi::GameController();
    const bool reading = reader != nullptr && reader->Reading();
    if (reading && !pointer_reading) {
        HidePointer();
    }
    pointer_reading = reading;
    if (!pointer_hiding.Hidden()) {
        return;
    }
    // Another pointer put over this one (a wait) is taken away first, by whoever put it there.
    const QCursor* const over = QGuiApplication::overrideCursor();
    if (over != nullptr && over->shape() != Qt::BlankCursor) {
        return;
    }
    pointer_hiding.Look(QCursor::pos(), QGuiApplication::mouseButtons() != Qt::NoButton);
    if (pointer_hiding.Hidden()) {
        return;
    }
    QGuiApplication::restoreOverrideCursor();
    ReaderUi::LookupPopup::SetPointerHidden(false);
}

void MainWindow::PollPads() {
    AnswerSignals();
    LookAtPointer();
    if (OwnWindowGame() && !current->session->Ended()) {
        // Its controllers and its window are its own. This window goes once the game's had time to
        // come up, so that nothing but the game is seen.
        if (isVisible() && play_started > 0 && QDateTime::currentMSecsSinceEpoch() - play_started > 1500) {
            hide();
        }
        return;
    }
    // The game ended (by itself, or it never started): Furoshiki's page again.
    if (current != nullptr && current->session && current->session->Ended() && pages->currentWidget() == screen) {
        NormalSpeed();
        NotePlayEnd();
        const bool own_window = OwnWindowGame();
        ShowGame(false);
        if (own_window) {
            BackFromOwnWindow();
        }
        // A start the core gave up on (keys missing, a file it cannot read) is said on the page:
        // without this the window came back to the library with nothing said.
        if (const std::string problem = current->session->TakeStartProblem(); !problem.empty()) {
            qWarning("game: it did not start: %s", problem.c_str());
            home->Say(QStringLiteral("Couldn't start the game. %1").arg(QString::fromStdString(problem)));
        } else if (const std::string reason = current->session->TakeStopProblem(); !reason.empty()) {
            qWarning("game: it stopped: %s", reason.c_str());
            home->Say(QStringLiteral("The game stopped. %1").arg(QString::fromStdString(reason)));
        }
    }

    // A pause of the window that a person can see is named in the log (its time, and the lines
    // round it, say what ran).
    if (const qint64 since = polled.isValid() ? polled.restart() : (polled.start(), 0); since >= 250) {
        qInfo("window: nothing moved for %lld ms", static_cast<long long>(since));
    }
    if (pads_ready) {
        SDL_GameControllerUpdate();
        OpenPads();
    }
    // The controller in use is the one last pressed (a button, a trigger or a stick pushed past
    // halfway): any of SDL's, or the Steam Controller through the bridge.
    for (SDL_GameController* each : sdl_pads) {
        uint64_t now_in = 0;
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b) {
            if (SDL_GameControllerGetButton(each, static_cast<SDL_GameControllerButton>(b)) != 0) {
                now_in |= uint64_t{1} << b;
            }
        }
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; ++a) {
            const int value = SDL_GameControllerGetAxis(each, static_cast<SDL_GameControllerAxis>(a));
            if (value > 16000) {
                now_in |= uint64_t{1} << (32 + 2 * a);
            } else if (value < -16000) {
                now_in |= uint64_t{1} << (33 + 2 * a);
            }
        }
        const int id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(each));
        uint64_t& before = pad_input_held[id];
        // A button or a trigger, not a stick; a touchpad's own click is the mouse's.
        constexpr uint64_t PressedInputs = (0xFFFFFFFFULL & ~(uint64_t{1} << SDL_CONTROLLER_BUTTON_TOUCHPAD)) |
                                           uint64_t{1} << (32 + 2 * SDL_CONTROLLER_AXIS_TRIGGERLEFT) |
                                           uint64_t{1} << (32 + 2 * SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
        if ((now_in & ~before & PressedInputs) != 0) {
            HidePointer();
        }
        if ((now_in & ~before) != 0) {
            if (!pads_pressed.contains(id)) {
                pads_pressed.insert(id); // the log says that its presses arrive, once
                qInfo("controllers: first press from %s", qPrintable(PadName(each)));
            }
            if (active_pad != id) {
                qInfo("controllers: in use now: %s", SDL_GameControllerName(each) != nullptr ? SDL_GameControllerName(each) : "(no name)");
            }
            active_pad = id;
            steam_last = false;
        }
        before = now_in;
    }
    SDL_GameController* pad = ActivePad();
    // What its buttons are called, wherever they are shown: said again when it changes.
    const Home::PadNames::Names names = NamesInUse(), names_over = NamesOverGame(names);
    if (!(names == pad_names) || !(names_over == game_names)) {
        pad_names = names;
        game_names = names_over;
        pad_style = names.family;
        Home::PadNames::SetCurrent(names);
        SetPopupKeys();
        if (ReaderUi::LookupFlow* open = OpenPopup(); open != nullptr && open->Popup() != nullptr) {
            open->Popup()->RefreshPad();
        }
        home->update();
    }
    if (controller_screen != nullptr) {
        // Back grips the reader hears (a Steam Controller on Linux, the Steam Deck's own) are drawn
        // and learnt there too.
        const ReaderUi::ReaderController* const reader_now = ReaderUi::GameController();
        const bool grips = reader_now != nullptr && reader_now->Pad() != nullptr && reader_now->Pad()->Sources() > 0;
        controller_screen->SetHand(PadInUseName(), pad_names, home->Steam().Connected(), grips);
    }
    // A controller's button by SDL's number: SDL's controller or the Steam Controller.
    const auto button = [this, pad](int sdl) {
        return (pad != nullptr && SDL_GameControllerGetButton(pad, static_cast<SDL_GameControllerButton>(sdl)) != 0) ||
               (steam_buttons & (1U << sdl)) != 0;
    };
    // A controller used for the first time is asked which letters it has (pad_setup.h), once,
    // before it does anything else; the Steam Controller has its own and is not asked.
    if (pad != nullptr && !steam_last && pad_setup == nullptr && controller_screen == nullptr && active_pad >= 0) {
        const QString key = PadKey(pad);
        if (StoredLayout(key) < 0 && !pad_setup_skipped.contains(key)) {
            OpenPadSetup(key, PadInUseName(), ReportedLayout());
        }
    }
    if (pad_setup != nullptr) {
        // Every button is the setup's while it is open, by place; what was held as it opened says
        // nothing until it is let go. The game and the page hear nothing.
        // Every button by its input's id ("south", "l3", "select"), pressed and let go, so that a
        // shortcut can be learnt from one button or two held together.
        uint32_t now_held = 0;
        for (std::size_t i = 0; i < std::size(Roles); ++i) {
            const Role& role = Roles[i];
            const bool down = role.sdl >= 0 ? button(role.sdl)
                                            : (pad != nullptr && SDL_GameControllerGetAxis(pad, role.filter == 104 ? SDL_CONTROLLER_AXIS_TRIGGERLEFT
                                                                                                                     : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) ||
                                                  steam_axes[role.filter == 104 ? ReaderApp::SteamBridge::LeftTrigger : ReaderApp::SteamBridge::RightTrigger] > 16000;
            if (down) {
                now_held |= 1U << i;
            }
        }
        const uint32_t pressed = now_held & ~pad_setup_held;
        const uint32_t released = pad_setup_held & ~now_held & ~pad_setup_ignored;
        pad_setup_ignored &= now_held; // held as it opened: nothing until let go
        pad_setup_held = now_held;
        for (std::size_t i = 0; i < std::size(Roles); ++i) {
            const Home::ControllerMap::Input* input = Home::ControllerMap::InputByNumber(Roles[i].filter);
            if (input == nullptr || pad_setup == nullptr) {
                continue;
            }
            auto* setup = static_cast<Home::PadSetup*>(pad_setup.data());
            if ((pressed & (1U << i)) != 0) {
                setup->Pressed(input->id);
            } else if ((released & (1U << i)) != 0) {
                setup->Released(input->id);
            }
        }
        std::scoped_lock lock{pads_mutex};
        std::fill(std::begin(gamepads), std::end(gamepads), reader_core_pad{});
        ReleasePcFaceClick();
        return;
    }
    // The controller map (controller_screen.h) has every button as it is while it is open:
    // learnt, lit on its drawing, or its own keys. What was held as it opened does nothing.
    if (controller_screen != nullptr) {
        static uint32_t map_held = 0;
        static const ControllerScreen* map_seen = nullptr;
        uint32_t now_held = 0;
        for (std::size_t i = 0; i < std::size(Roles); ++i) {
            const Role& role = Roles[i];
            bool down = false;
            if (role.sdl >= 0) {
                down = button(role.sdl);
            } else {
                const bool left = role.filter == 104;
                down = (pad != nullptr && SDL_GameControllerGetAxis(pad, left ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) ||
                       steam_axes[left ? ReaderApp::SteamBridge::LeftTrigger : ReaderApp::SteamBridge::RightTrigger] > 16000;
            }
            if (down) {
                now_held |= 1U << i;
            }
        }
        if (map_seen != controller_screen) {
            map_seen = controller_screen;
            map_held = now_held;
        }
        for (std::size_t i = 0; i < std::size(Roles); ++i) {
            const uint32_t mask = 1U << i;
            if ((now_held & mask) != (map_held & mask)) {
                if (const Home::ControllerMap::Input* input = Home::ControllerMap::InputByNumber(Roles[i].filter)) {
                    controller_screen->Pressed(input->id, (now_held & mask) != 0);
                }
            }
        }
        map_held = now_held;
        std::scoped_lock lock{pads_mutex};
        std::fill(std::begin(gamepads), std::end(gamepads), reader_core_pad{});
        ReleasePcFaceClick();
        return;
    }
    // The program's menu from the controller while a game plays (Resume, the Reader menu, a
    // savestate, back to Furoshiki): its Guide button (the Steam button), or Select and Start
    // held together a moment where the system keeps the Guide button; again, and it closes.
    const bool game_shown = current != nullptr && pages->currentWidget() == screen;
    static bool guide_held = false;
    static qint64 both_since = 0; // Select and Start held since (ms), 0: not both
    static bool both_used = false;
    // A press that opens or drives a menu makes the controller the input, so that the menu's foot
    // says the controller's buttons; the game's own presses are marked further down.
    const auto pad_used = [this] {
        if (ReaderUi::LookupPopup::PadInUse()) {
            return;
        }
        SetPopupKeys();
        ReaderUi::LookupPopup::SetPadInUse(true);
        if (game_picker != nullptr) {
            game_picker->update();
        }
    };
    const bool guide = game_shown && button(SDL_CONTROLLER_BUTTON_GUIDE);
    if (guide && !guide_held) {
        pad_used();
        OpenMenu();
    }
    guide_held = guide;
    const bool both = game_shown && button(SDL_CONTROLLER_BUTTON_BACK) && button(SDL_CONTROLLER_BUTTON_START);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!both) {
        both_since = 0;
        both_used = false;
    } else if (both_since == 0) {
        both_since = now;
    } else if (!both_used && now - both_since >= 700) {
        both_used = true;
        pad_used();
        OpenMenu();
    }
    // The guide's next step: Select and L1 show or hide it, Select and R1 tick it. With VN Guide's
    // guide they are the game's until its guide was opened, and Select and R1 while it is hidden.
    static bool guide_toggle_held = false, guide_done_held = false;
    // A combo the controller map put on the same two buttons is done instead (the chords below).
    const auto mapped = [this](int x, int y) {
        for (const Home::ControllerMap::ChordBinding& chord : std::as_const(chord_actions)) {
            if ((chord.a == x && chord.b == y) || (chord.a == y && chord.b == x)) {
                return true;
            }
        }
        return false;
    };
    const bool select_held = ReadingMode() && game_shown && button(SDL_CONTROLLER_BUTTON_BACK) && !button(SDL_CONTROLLER_BUTTON_START);
    const bool own_guide = select_held && !GuideEntry().isEmpty();
    const bool guide_shown = guide_overlay != nullptr && guide_overlay->Shown();
    const bool any_guide = select_held && (own_guide ? guide_known || guide_shown : HasGuide());
    const bool guide_toggle = any_guide && button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) && !mapped(109, 102);
    const bool guide_done = any_guide && (guide_shown || !own_guide) && button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) && !mapped(109, 103);
    if (guide_toggle && !guide_toggle_held) {
        ToggleGuide();
    }
    if (guide_done && !guide_done_held) {
        GuideDone();
    }
    guide_toggle_held = guide_toggle;
    guide_done_held = guide_done;
    const bool guide_combo = guide_toggle || guide_done;
    static uint32_t popup_swallow = 0; // by SDL's number; bits 30 and 31 the triggers
    static uint32_t line_swallow = 0;  // the same for presses that closed an opened line
    // While the Game menu or another picker, Backlog or Explain Line is open, the controller drives it and the game gets nothing.
    const bool explain_open =
#ifndef READER_NO_EXPLAIN
        (explain_overlay != nullptr && explain_overlay->isVisible());
#else
        false;
#endif
    // Over the library the buttons are the Backlog's only while this program is in front.
    const bool backlog_open = backlog_overlay != nullptr && backlog_overlay->isVisible() &&
                              (!LibraryBacklog() || QApplication::activeWindow() == this || !OtherProgramRead());
    const bool menu_open = explain_open || backlog_open || (game_picker != nullptr && game_picker->isVisible());
    static bool menu_was_open = false;
    static uint32_t menu_held = 0;
    static int menu_stick_x = 0;
    static int menu_stick_y = 0;
    static int menu_repeat_key = 0;
    static qint64 menu_repeat_at = 0;
    static uint32_t page_held = 0; // the page's buttons as they were (below)
    if (menu_open) {
        const std::pair<int, int> keys[] = {
            {SDL_CONTROLLER_BUTTON_DPAD_UP, Qt::Key_Up},       {SDL_CONTROLLER_BUTTON_DPAD_DOWN, Qt::Key_Down},
            {SDL_CONTROLLER_BUTTON_DPAD_LEFT, Qt::Key_Left},   {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, Qt::Key_Right},
            {SDL_CONTROLLER_BUTTON_A, Qt::Key_Return},         {SDL_CONTROLLER_BUTTON_B, Qt::Key_Escape},
            {SDL_CONTROLLER_BUTTON_X, Qt::Key_X},              {SDL_CONTROLLER_BUTTON_Y, Qt::Key_Y},
            {SDL_CONTROLLER_BUTTON_BACK, Qt::Key_Delete},          {SDL_CONTROLLER_BUTTON_START, Qt::Key_MediaPlay},
            {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, Qt::Key_PageUp}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, Qt::Key_PageDown},
            {SDL_CONTROLLER_BUTTON_LEFTSTICK, Qt::Key_S},         {SDL_CONTROLLER_BUTTON_RIGHTSTICK, Qt::Key_O},
        };
        const auto axis_dir = [&](SDL_GameControllerAxis sdl_axis, int steam_axis, int prev) {
            const int from_sdl = pad != nullptr ? SDL_GameControllerGetAxis(pad, sdl_axis) : 0;
            const int from_steam = steam_axes[steam_axis];
            const int value = std::abs(from_steam) > std::abs(from_sdl) ? from_steam : from_sdl;
            return value > 18000 ? 1 : value < -18000 ? -1 : (std::abs(value) < 9000 ? 0 : prev);
        };
        // The backlog has the triggers too (bits 30 and 31): select a line, make the card.
        const auto trigger = [&](bool left) {
            return (pad != nullptr && SDL_GameControllerGetAxis(pad, left ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) ||
                   steam_axes[left ? ReaderApp::SteamBridge::LeftTrigger : ReaderApp::SteamBridge::RightTrigger] > 16000;
        };
        if (!menu_was_open) {
            menu_held = (trigger(true) ? 1U << 30 : 0) | (trigger(false) ? 1U << 31 : 0);
            for (const auto& [sdl, key] : keys) {
                if (button(sdl)) {
                    menu_held |= 1U << sdl;
                }
            }
            menu_stick_x = axis_dir(SDL_CONTROLLER_AXIS_LEFTX, ReaderApp::SteamBridge::LeftX, 0);
            menu_stick_y = axis_dir(SDL_CONTROLLER_AXIS_LEFTY, ReaderApp::SteamBridge::LeftY, 0);
            menu_repeat_key = 0;
            menu_was_open = true;
        }
        const auto send_menu_key = [&](int key) {
            pad_used();
#ifndef READER_NO_EXPLAIN
            if (explain_overlay != nullptr && explain_overlay->isVisible()) {
                explain_overlay->Key(key);
                return;
            }
#endif
            if (backlog_overlay != nullptr && backlog_overlay->isVisible()) {
                // With its popup open south (A) collapses, goes back and closes (Backspace there)
                // and east (B) opens or closes "more", as over the game; the keyboard's Enter and
                // Escape stay as they are.
                if (backlog_overlay->PopupOpen() && (key == Qt::Key_Return || key == Qt::Key_Escape)) {
                    key = key == Qt::Key_Return ? Qt::Key_Backspace : Qt::Key_Return;
                }
                backlog_overlay->Key(key);
                return;
            }
            if (game_picker != nullptr && game_picker->isVisible()) {
                game_picker->Key(key);
            } else if (QWidget* target = QApplication::activePopupWidget()) {
                QApplication::postEvent(target, new QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier));
                QApplication::postEvent(target, new QKeyEvent(QEvent::KeyRelease, key, Qt::NoModifier));
            }
        };
        for (const auto& [sdl, key] : keys) {
            const bool down = button(sdl);
            const uint32_t mask = 1U << sdl;
            if (sdl == SDL_CONTROLLER_BUTTON_B && backlog_open && !explain_open && backlog_overlay->PopupOpen()) {
                // East goes to the popup as it is pressed and let go, for a tap or a hold.
                if (down != ((menu_held & mask) != 0)) {
                    backlog_overlay->PadMore(down);
                }
            } else if (down && (menu_held & mask) == 0) {
                send_menu_key(key);
                if (key == Qt::Key_Up || key == Qt::Key_Down) {
                    menu_repeat_key = key;
                    menu_repeat_at = now + 340;
                }
            } else if (down && menu_repeat_key == key && now >= menu_repeat_at) {
                send_menu_key(key);
                menu_repeat_at = now + 85;
            } else if (!down && menu_repeat_key == key) {
                menu_repeat_key = 0;
            }
            menu_held = down ? menu_held | mask : menu_held & ~mask;
            if (down) {
                popup_swallow |= mask;
            }
        }
        for (const bool left : {true, false}) {
            const bool down = trigger(left);
            const uint32_t mask = 1U << (left ? 30 : 31);
            if (down && (menu_held & mask) == 0 && backlog_open) {
                send_menu_key(left ? Qt::Key_M : Qt::Key_D);
            }
            menu_held = down ? menu_held | mask : menu_held & ~mask;
            if (down) {
                popup_swallow |= mask;
            }
        }
        const int next_x = axis_dir(SDL_CONTROLLER_AXIS_LEFTX, ReaderApp::SteamBridge::LeftX, menu_stick_x);
        if (next_x != menu_stick_x && next_x != 0) {
            send_menu_key(next_x > 0 ? Qt::Key_Right : Qt::Key_Left);
        }
        menu_stick_x = next_x;
        const int next_y = axis_dir(SDL_CONTROLLER_AXIS_LEFTY, ReaderApp::SteamBridge::LeftY, menu_stick_y);
        if (next_y != menu_stick_y && next_y != 0) {
            const int k = next_y > 0 ? Qt::Key_Down : Qt::Key_Up;
            send_menu_key(k);
            menu_repeat_key = k;
            menu_repeat_at = now + 340;
        } else if (next_y != 0 && menu_repeat_key == (next_y > 0 ? Qt::Key_Down : Qt::Key_Up) && now >= menu_repeat_at) {
            send_menu_key(menu_repeat_key);
            menu_repeat_at = now + 85;
        }
        menu_stick_y = next_y;
        page_held = menu_held; // the press that closed it is not the page's
        std::scoped_lock lock{pads_mutex};
        std::fill(std::begin(gamepads), std::end(gamepads), reader_core_pad{});
        ReleasePcFaceClick();
        return;
    }
    // The step that draws an OCR text area has the controller to itself (HomeWindow::AreaPad). The
    // Steam Controller then gives its buttons and sticks instead of the page's keys.
    static bool area_was_on = false;
    const bool try_on = popup_editor && popup_editor->IsOpen() && popup_editor->Trying();
    const bool area_on = (home->AreaPadOn() || try_on) && pages->currentWidget() == home && QApplication::activePopupWidget() == nullptr &&
                         QApplication::activeModalWidget() == nullptr &&
                         (QApplication::activeWindow() == this || !OtherProgramRead());
    if (area_on != area_was_on) {
        area_was_on = area_on;
        steam_buttons = 0;
        std::fill(std::begin(steam_axes), std::end(steam_axes), 0);
        home->Steam().SetGameMode(area_on || (current != nullptr && pages->currentWidget() == screen));
    }
    if (area_on) {
        uint32_t down = 0;
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b) {
            down |= button(b) ? 1U << b : 0;
        }
        const auto stick = [&](SDL_GameControllerAxis sdl_axis, int steam_axis) {
            const int from_sdl = pad != nullptr ? SDL_GameControllerGetAxis(pad, sdl_axis) : 0;
            const int from_steam = steam_axes[steam_axis];
            return static_cast<float>(std::abs(from_steam) > std::abs(from_sdl) ? from_steam : from_sdl) / 32767.0F;
        };
        const float left_x = stick(SDL_CONTROLLER_AXIS_LEFTX, ReaderApp::SteamBridge::LeftX), left_y = stick(SDL_CONTROLLER_AXIS_LEFTY, ReaderApp::SteamBridge::LeftY);
        const float right_x = stick(SDL_CONTROLLER_AXIS_RIGHTX, ReaderApp::SteamBridge::RightX), right_y = stick(SDL_CONTROLLER_AXIS_RIGHTY, ReaderApp::SteamBridge::RightY);
        if ((down != 0 || std::max({std::abs(left_x), std::abs(left_y), std::abs(right_x), std::abs(right_y)}) > 0.5F) &&
            !ReaderUi::LookupPopup::PadInUse()) {
            SetPopupKeys();
            ReaderUi::LookupPopup::SetPadInUse(true);
            home->update(); // its foot shows the controller's buttons now
        }
        if (try_on) {
            const auto trigger = [&](SDL_GameControllerAxis sdl_axis, int steam_axis) { return stick(sdl_axis, steam_axis) > 0.5F; };
            const uint32_t triggers = (trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, ReaderApp::SteamBridge::LeftTrigger) ? Home::PopupEditor::LeftTrigger : 0) |
                                      (trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, ReaderApp::SteamBridge::RightTrigger) ? Home::PopupEditor::RightTrigger : 0);
            popup_editor->TakePad(down | triggers | popup_pad_script, left_y, right_x, right_y);
        } else {
            home->AreaPad(down, left_x, left_y, right_x, right_y);
        }
        // What is held as the step ends is neither the page's nor the game's until it is let go.
        page_held = down;
        popup_swallow |= down;
        std::scoped_lock lock{pads_mutex};
        std::fill(std::begin(gamepads), std::end(gamepads), reader_core_pad{});
        ReleasePcFaceClick();
        return;
    }
    if (menu_was_open) {
        menu_was_open = false;
        menu_held = 0;
        menu_stick_x = 0;
        menu_stick_y = 0;
        menu_repeat_key = 0;
    }
    // While a line's voice is played again (LineVoice) the button that asked for it starts it over and any
    // other button ends it. That press is not the game's until it is let go. In Lookup mode what moves about the text ends it and does what it does; a popup opened with
    // a pointer keeps its buttons.
    {
        static uint32_t voice_held = 0; // by SDL's number; bits 30 and 31 the triggers
        uint32_t voice_down = 0;
        for (const Role& role : Roles) {
            const bool left = role.filter == 104;
            const bool down = role.sdl >= 0 ? button(role.sdl)
                                            : (pad != nullptr && SDL_GameControllerGetAxis(pad, left ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) ||
                                                  steam_axes[left ? ReaderApp::SteamBridge::LeftTrigger : ReaderApp::SteamBridge::RightTrigger] > 16000;
            voice_down |= down ? 1U << (role.sdl >= 0 ? role.sdl : left ? 30 : 31) : 0;
        }
        const uint32_t pressed = voice_down & ~voice_held;
        voice_held = voice_down;
        ReaderUi::ReaderController* const reader = ReaderUi::GameController();
        const bool lookup_mode = reader != nullptr && reader->Reading();
        const QString again = QStringLiteral("reader_line_audio");
        // Lookup mode has the triggers for the popup's tabs, but not one that the player gave this.
        for (const auto& [filter, mask] : {std::pair{104, 1U << 30}, std::pair{105, 1U << 31}}) {
            if (lookup_mode && (pressed & ~popup_swallow & mask) != 0 && button_actions.value(filter) == again) {
                popup_swallow |= mask;
                ReaderUi::RunAction(again);
            }
        }
        if (pressed != 0 && reader != nullptr && reader->Voice().On() && (OpenPopup() == nullptr || lookup_mode)) {
            const int cursor = ReaderUi::ReaderSession::Instance().Settings().CursorButton();
            for (const Role& role : Roles) {
                const uint32_t mask = 1U << (role.sdl >= 0 ? role.sdl : role.filter == 104 ? 30 : 31);
                if ((pressed & mask) == 0 || role.filter == cursor) {
                    continue;
                }
                const QString action = button_actions.value(role.filter);
                const bool in_combo = std::any_of(chord_actions.cbegin(), chord_actions.cend(), [&](const Home::ControllerMap::ChordBinding& chord) {
                    return chord.action == again && (chord.a == role.filter || chord.b == role.filter);
                });
                if (action == again || in_combo) {
                    continue;
                }
                reader->Voice().End();
                if (action.isEmpty() && (!lookup_mode || role.sdl == SDL_CONTROLLER_BUTTON_A)) {
                    popup_swallow |= mask;
                }
            }
        }
    }
    // An open dictionary popup is modal, matching Android (PopupKeys): d-pad moves between entries,
    // L1/R1 switch tabs (words, grammar, kanji, names), north creates a card without line audio,
    // west creates one with audio (matching the left-to-right order of the two plus buttons), east
    // toggles the selected entry's "more" section, south collapses what was opened and then closes
    // the popup, and the left stick
    // scrolls. Buttons are addressed by physical position per SDL (on Steam/Xbox layouts: Y=north,
    // B=east, A=south, X=west). Controller input is withheld from the game while open and until
    // pressed buttons are released, except for the cursor, menu (Guide, Select+Start), and back grips.
    ReaderUi::LookupFlow* const open_popup = OpenPopup();
    // Reading with the d-pad (below): buttons kept from the game for now (what starts reading,
    // and a button of a two-button start for a moment), ones it has a moment late, and whether
    // the text has the buttons (an open popup is then not modal: the left stick is the game's).
    uint32_t read_hide = 0;
    uint32_t read_ghost = 0;
    uint32_t read_start_recent = 0; // the buttons of a two-button start down at any time in the last 70 ms
    uint32_t read_start_late = 0;   // the buttons of a two-button start, which come a moment late
    // The buttons of the user's combos as SDL's (below, where combos are run), and those of them
    // the reading may have now: down 70 ms ago with no combo made. From the last poll, a few ms old.
    static uint32_t read_combo_buttons = 0;
    static uint32_t read_combo_late = 0;
    bool read_text = false;
    static uint32_t read_keep = 0;   // buttons down on the text, not the game's until let go; an action's still
    static bool read_sticks = false; // the sticks are not the game's: the text has them, or had them when pushed
    {
        const int cursor = ReaderUi::ReaderSession::Instance().Settings().CursorButton();
        const auto trigger_down = [&](bool left) {
            return (pad != nullptr && SDL_GameControllerGetAxis(pad, left ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) ||
                   steam_axes[left ? ReaderApp::SteamBridge::LeftTrigger : ReaderApp::SteamBridge::RightTrigger] > 16000;
        };
        uint32_t down_now = 0;
        for (const Role& role : Roles) {
            if (role.filter == cursor || role.sdl == SDL_CONTROLLER_BUTTON_GUIDE) {
                continue;
            }
            if (role.sdl >= 0 ? button(role.sdl) : trigger_down(role.filter == 104)) {
                down_now |= 1U << (role.sdl >= 0 ? role.sdl : role.filter == 104 ? 30 : 31);
            }
        }
        // A line opened up closes with the next press of anything, and that press does nothing
        // else, for as long as it is down. While the line's own button is held, others do nothing.
        {
            static uint32_t line_before = 0;
            const uint32_t fresh = down_now & ~line_before;
            line_before = down_now;
            ReaderUi::ReaderController* const reader = ReaderUi::GameController();
            if (fresh != 0 && open_popup == nullptr && reader != nullptr && reader->OpenedLine().IsOpen()) {
                line_swallow |= fresh;
                if (!reader->OpenedLine().IsHeld()) {
                    reader->OpenedLine().Close();
                }
            } else if (fresh != 0 && reader != nullptr) {
                reader->OpenedLine().Forget();
            }
            line_swallow &= down_now;
            down_now &= ~line_swallow;
        }
        // Switch to controller input mode on the first button press or stick movement, even when no
        // popup is open, so the popup displays controller button badges immediately on opening.
        bool pushed = false;
        if (pad != nullptr) {
            for (const SDL_GameControllerAxis axis : {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
                                                      SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY}) {
                pushed = pushed || std::abs(SDL_GameControllerGetAxis(pad, axis)) > 16000;
            }
        }
        for (const int axis : steam_axes) {
            pushed = pushed || std::abs(axis) > 16000;
        }
        if ((down_now != 0 || pushed) && !ReaderUi::LookupPopup::PadInUse()) {
            // A controller is the input: the popup marks its buttons, by the letters on them
            // (pad_names, set above for the controller in use).
            SetPopupKeys();
            ReaderUi::LookupPopup::SetPadInUse(true);
            home->update(); // its feet show the controller's buttons now
        }
        // ReaderController owns the reading cursor. The d-pad moves between words and lines, the
        // bumpers to the next word not in Anki, the right stick makes the match shorter or longer
        // and scrolls the popup, north and west make cards (west's with the line's audio), east opens
        // or closes the chosen entry's "more", R3 goes into the popup (L3 where R3 starts reading;
        // the modal layer below, where that button or south comes back). The left stick moves the
        // match's start, and up and down go to the popup's entry before and after. South closes an
        // open popup, and with none open it is the game's, so the game is advanced without leaving.
        // Nothing else reaches the game while there is text to read; what a button was given in the
        // controller map still runs. While a choice is up every button is the game's, and with no text
        // up so are Start and the left stick. What the reader takes stays from the game until let go.
        using ReadState = ReaderUi::ReaderController::ReadState;
        using ReadKey = ReaderUi::ReaderController::ReadKey;
        ReaderUi::ReaderController* const reader = ReaderUi::GameController();
        static bool more_held = false; // east went down for the popup (MoreDown): its release is told too
        const auto bit = [](int sdl) { return 1U << sdl; };
        const QString read_start = ReaderUi::ReaderSession::Instance().Settings().ReadStart();
        const bool read_always = ReadingMode() && read_start == QStringLiteral("always");
        const uint32_t start_mask =
            read_always || !ReadingMode()                ? 0
            : read_start == QStringLiteral("l3")         ? bit(SDL_CONTROLLER_BUTTON_LEFTSTICK)
            : read_start == QStringLiteral("r3")         ? bit(SDL_CONTROLLER_BUTTON_RIGHTSTICK)
            : read_start == QStringLiteral("select+a")   ? bit(SDL_CONTROLLER_BUTTON_BACK) | bit(SDL_CONTROLLER_BUTTON_A)
            : read_start == QStringLiteral("l3+r3")      ? bit(SDL_CONTROLLER_BUTTON_LEFTSTICK) | bit(SDL_CONTROLLER_BUTTON_RIGHTSTICK)
            : read_start == QStringLiteral("lb+rb")      ? bit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) | bit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
                                                         : bit(SDL_CONTROLLER_BUTTON_BACK);
        // The button that goes into the popup and back to the text: R3, else L3 where R3 starts reading.
        const int into_popup = (start_mask & bit(SDL_CONTROLLER_BUTTON_RIGHTSTICK)) == 0 ? SDL_CONTROLLER_BUTTON_RIGHTSTICK
                               : (start_mask & bit(SDL_CONTROLLER_BUTTON_LEFTSTICK)) == 0 ? SDL_CONTROLLER_BUTTON_LEFTSTICK
                                                                                          : -1;
        const uint32_t into_bit = into_popup >= 0 ? bit(into_popup) : 0;
        // The button that says the popup's word aloud: the stick click that neither starts reading
        // nor goes into the popup (L3 as a rule), in the popup only.
        const int say_button = say_pad_button = SayButton(start_mask);
        const uint32_t say_bit = say_button >= 0 ? bit(say_button) : 0;
        const bool can_read = ReadingMode() && reader != nullptr && game_shown && ReaderUi::ReaderSession::Instance().IsActive();
        static uint32_t start_held = 0;
        static bool start_tap = false;
        static qint64 start_since = 0;
        static bool start_fired = false;
        static std::deque<std::pair<qint64, uint32_t>> start_history;
        const uint32_t start_down = down_now & start_mask;
        // A pointer really used ended reading (ReaderController::ReadPointerUsed): with "Always"
        // it does not start again by itself.
        static int pointer_ends = 0;
        static bool always_waits = false;
        static uint32_t always_held = 0;
        if (reader != nullptr && reader->ReadPointerEnds() != pointer_ends) {
            pointer_ends = reader->ReadPointerEnds();
            always_waits = true;
        }
        if (!read_always || reader == nullptr || !game_shown) {
            always_waits = false;
        }
        static bool was_always = false;
        if (was_always && !read_always && reader != nullptr && reader->Reading()) {
            reader->SetReading(false); // "Always" was just switched off in the settings
        }
        was_always = read_always;
        if (!can_read) {
            if (start_mask != 0 && (start_down & ~start_held) != 0) {
                // Said in the log, so that a press that does nothing can be told apart from one
                // that never arrived.
                qInfo("lookup mode: start pressed but not possible now (game %s, page %s, session %s)",
                      current != nullptr ? "running" : "none", pages->currentWidget() == screen ? "game" : "settings or library",
                      ReaderUi::ReaderSession::Instance().IsActive() ? "active" : "not active");
            }
            if (reader != nullptr && reader->Reading()) {
                reader->SetReading(false);
            }
            start_history.clear();
            start_fired = false;
        } else if (read_always) {
            // After a pointer ended it, "Always" waits for the d-pad or a bumper (with a line
            // up): a pointer in use is not fought. That press starts reading and does no more.
            const uint32_t wakes = bit(SDL_CONTROLLER_BUTTON_DPAD_UP) | bit(SDL_CONTROLLER_BUTTON_DPAD_DOWN) |
                                   bit(SDL_CONTROLLER_BUTTON_DPAD_LEFT) | bit(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) |
                                   bit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) | bit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
            const uint32_t woke = down_now & ~always_held & wakes;
            if (!reader->Reading() && always_waits && woke != 0 && !ReaderUi::ReaderSession::Instance().OnScreen().isEmpty()) {
                always_waits = false;
                popup_swallow |= woke;
            }
            if (!reader->Reading() && !always_waits) {
                reader->SetReading(true);
            }
            start_history.clear();
        } else if ((start_mask & (start_mask - 1)) == 0) {
            // One button: a tap of it alone, counted as it is let go (held with Start it is the
            // menu's, with a bumper the guide's). The game never has it.
            if ((start_down & ~start_held) != 0) {
                start_tap = (down_now & ~start_mask) == 0;
                start_since = now;
            }
            if (start_down != 0 && ((down_now & ~start_mask) != 0 || both)) {
                start_tap = false;
            }
            if (start_down == 0 && start_held != 0 && start_tap && now - start_since < 700) {
                reader->SetReading(!reader->Reading());
            }
            read_hide = start_down;
            start_history.clear();
        } else {
            // Two buttons together: the game hears neither. Each alone is the game's, a moment
            // late (the game has them as they were 70 ms ago), so that the second can still come.
            if (start_down == start_mask && !start_fired) {
                start_fired = true;
                start_history.clear();
                reader->SetReading(!reader->Reading());
            }
            if (start_fired) {
                read_hide = start_down;
                start_fired = start_down != 0;
            } else {
                start_history.emplace_back(now, start_down);
                while (start_history.size() > 1 && start_history[1].first <= now - 70) {
                    start_history.pop_front();
                }
                const uint32_t late = start_history.front().first <= now - 70 ? start_history.front().second : 0;
                read_hide = start_down & ~late;
                read_ghost = late & ~start_down;
                read_start_late = start_mask;
                for (const auto& [when, buttons] : start_history) {
                    read_start_recent |= buttons;
                }
            }
        }
        start_held = start_down;
        always_held = down_now;
        // The buttons as the reading has them: without what starts it, with what comes late.
        // A button of a combo reaches the reading a moment late, as it reaches the game (as it was
        // 70 ms ago, so a quick tap still comes), so that a combo (Lookup mode on L3 and R3, say) is
        // not the first button's own key there first.
        const uint32_t seen = (((down_now & ~read_hide) | read_ghost) & ~read_combo_buttons) |
                              (read_combo_buttons & read_combo_late & ~read_hide);
        static uint32_t seen_held = 0;
        // A button of a combo or of a two-button start is kept from the game as it goes down (below,
        // `taken`) but comes here only a moment later, so that keeping is not a reason to drop its
        // late press.
        const uint32_t late_combo = read_combo_buttons | read_start_late;
        const uint32_t seen_pressed = seen & ~seen_held & ~(popup_swallow & ~late_combo);
        seen_held = seen;
        const ReadState read_state = reader != nullptr ? reader->ReadingState() : ReadState::Off;
        static ReadState read_was = ReadState::Off;
        if (read_state == ReadState::Game && read_was != ReadState::Game && read_was != ReadState::Off) {
            reader->Lookups().Close(); // a choice is up: the buttons are the game's until the next line
        }
        read_was = read_state;
        uint32_t popup_skip = 0;
        const auto stick_at = [&](SDL_GameControllerAxis sdl_axis, int steam_axis) {
            const int from_sdl = pad != nullptr ? SDL_GameControllerGetAxis(pad, sdl_axis) : 0;
            const int from_steam = steam_axes[steam_axis];
            return std::abs(from_steam) > std::abs(from_sdl) ? from_steam : from_sdl;
        };
        // The left stick's push on the text: 1 left, 2 right, 3 up, 4 down; -1: held since before, no push.
        static int left_push = -1;
        if (read_state == ReadState::Text) {
            read_keep |= down_now & ~bit(SDL_CONTROLLER_BUTTON_A);
            read_sticks = true;
            const int x = stick_at(SDL_CONTROLLER_AXIS_LEFTX, ReaderApp::SteamBridge::LeftX);
            const int y = stick_at(SDL_CONTROLLER_AXIS_LEFTY, ReaderApp::SteamBridge::LeftY);
            const int push = std::max(std::abs(x), std::abs(y));
            if (push < 10000) {
                left_push = 0;
            } else if (left_push == 0 && push > 20000) {
                left_push = std::abs(x) >= std::abs(y) ? (x < 0 ? 1 : 2) : (y < 0 ? 3 : 4);
                if (left_push <= 2) {
                    reader->ReadKeyPressed(left_push == 1 ? ReadKey::StartBefore : ReadKey::StartAfter);
                } else if (open_popup != nullptr && open_popup == &reader->Lookups()) {
                    open_popup->OnPad(left_push == 3 ? ReaderUi::LookupFlow::PadKey::EntryBefore : ReaderUi::LookupFlow::PadKey::EntryNext);
                }
            }
        } else {
            left_push = -1;
            // A stick still held as the text goes is not a push in the game.
            read_sticks = read_sticks && std::max({std::abs(stick_at(SDL_CONTROLLER_AXIS_LEFTX, ReaderApp::SteamBridge::LeftX)),
                                                   std::abs(stick_at(SDL_CONTROLLER_AXIS_LEFTY, ReaderApp::SteamBridge::LeftY)),
                                                   std::abs(stick_at(SDL_CONTROLLER_AXIS_RIGHTX, ReaderApp::SteamBridge::RightX)),
                                                   std::abs(stick_at(SDL_CONTROLLER_AXIS_RIGHTY, ReaderApp::SteamBridge::RightY))}) > 8000;
        }
        read_keep &= down_now;
        if (read_state == ReadState::Text || (read_state == ReadState::Idle && !read_always)) {
            read_text = true;
            uint32_t taken = bit(SDL_CONTROLLER_BUTTON_DPAD_UP) | bit(SDL_CONTROLLER_BUTTON_DPAD_DOWN) | bit(SDL_CONTROLLER_BUTTON_DPAD_LEFT) |
                             bit(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) | bit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) |
                             bit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) | bit(SDL_CONTROLLER_BUTTON_X) | bit(SDL_CONTROLLER_BUTTON_Y) |
                             bit(SDL_CONTROLLER_BUTTON_B) | into_bit;
            // The d-pad and the bumpers repeat while held, faster as they go.
            static const std::pair<int, ReadKey> repeating[] = {
                {SDL_CONTROLLER_BUTTON_DPAD_LEFT, ReadKey::Left},             {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, ReadKey::Right},
                {SDL_CONTROLLER_BUTTON_DPAD_UP, ReadKey::Up},                 {SDL_CONTROLLER_BUTTON_DPAD_DOWN, ReadKey::Down},
                {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, ReadKey::UnknownBefore}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, ReadKey::UnknownNext},
            };
            static int repeat_button = -1;
            static qint64 repeat_at = 0;
            static int repeats = 0;
            for (const auto& [sdl, key] : repeating) {
                if ((seen_pressed & bit(sdl)) != 0) {
                    // An inflected word's parts, while they are open, have the bumpers first.
                    if ((sdl == SDL_CONTROLLER_BUTTON_LEFTSHOULDER || sdl == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) &&
                        open_popup != nullptr && open_popup == &reader->Lookups() &&
                        open_popup->OnPad(sdl == SDL_CONTROLLER_BUTTON_LEFTSHOULDER ? ReaderUi::LookupFlow::PadKey::PartBefore
                                                                                    : ReaderUi::LookupFlow::PadKey::PartNext)) {
                        repeat_button = -1;
                        continue;
                    }
                    reader->ReadKeyPressed(key);
                    repeat_button = sdl;
                    repeat_at = now + 380;
                    repeats = 0;
                } else if (repeat_button == sdl) {
                    if ((seen & bit(sdl)) == 0) {
                        repeat_button = -1;
                    } else if (now >= repeat_at) {
                        reader->ReadKeyPressed(key);
                        repeat_at = now + std::max(60, 170 - 18 * ++repeats);
                    }
                }
            }
            if (read_state == ReadState::Text) {
                if ((seen_pressed & into_bit) != 0) {
                    reader->ReadKeyPressed(ReadKey::Popup);
                }
                if (open_popup != nullptr && open_popup == &reader->Lookups()) {
                    if ((seen_pressed & bit(SDL_CONTROLLER_BUTTON_Y)) != 0) {
                        open_popup->OnPad(ReaderUi::LookupFlow::PadKey::Card);
                    }
                    if ((seen_pressed & bit(SDL_CONTROLLER_BUTTON_X)) != 0) {
                        open_popup->OnPad(ReaderUi::LookupFlow::PadKey::CardWithAudio);
                    }
                    if ((seen_pressed & bit(SDL_CONTROLLER_BUTTON_B)) != 0) {
                        open_popup->OnPad(ReaderUi::LookupFlow::PadKey::MoreDown);
                        more_held = true;
                    }
                    // The stick's click is the game's but while a popup is up.
                    taken |= say_bit;
                    if ((seen_pressed & say_bit) != 0) {
                        open_popup->OnPad(ReaderUi::LookupFlow::PadKey::Say);
                    }
                }
                // The right stick: across, the match a character shorter or longer (once a
                // flick); up and down scroll the popup.
                static int flick = 0;
                const int across = stick_at(SDL_CONTROLLER_AXIS_RIGHTX, ReaderApp::SteamBridge::RightX);
                const int flick_now = across > 20000 ? 1 : across < -20000 ? -1 : std::abs(across) < 10000 ? 0 : flick;
                if (flick_now != flick && flick_now != 0) {
                    reader->ReadKeyPressed(flick_now > 0 ? ReadKey::Longer : ReadKey::Shorter);
                }
                flick = flick_now;
                if (open_popup != nullptr) {
                    open_popup->PadScroll(static_cast<float>(stick_at(SDL_CONTROLLER_AXIS_RIGHTY, ReaderApp::SteamBridge::RightY)) / 32767.0F);
                }
            }
            if (open_popup != nullptr) {
                // South is the popup's while one is open: it answers "neither" to a card's
                // question, collapses what was opened, goes back or closes. The press that closes
                // it stays from the game until let go; the next one advances the game.
                taken |= bit(SDL_CONTROLLER_BUTTON_A);
                if ((seen_pressed & bit(SDL_CONTROLLER_BUTTON_A)) != 0) {
                    open_popup->OnPad(ReaderUi::LookupFlow::PadKey::Close);
                }
            }
            popup_swallow |= down_now & taken;
        } else if (read_state == ReadState::Popup) {
            // In the popup the same button goes back to the text; south collapses what was opened,
            // goes back from a word looked up inside a meaning, then closes the popup, and the text
            // has the buttons again (the modal table below has east and the cards).
            popup_skip = bit(SDL_CONTROLLER_BUTTON_A) | into_bit;
            if ((seen_pressed & into_bit) != 0) {
                reader->ReadKeyPressed(ReadKey::Text);
            } else if ((seen_pressed & bit(SDL_CONTROLLER_BUTTON_A)) != 0 && open_popup != nullptr) {
                open_popup->OnPad(ReaderUi::LookupFlow::PadKey::Close);
                if (!open_popup->IsOpen()) {
                    reader->ReadKeyPressed(ReadKey::Text);
                }
            }
        }
        if (read_state == ReadState::Text || read_state == ReadState::Popup || (read_state == ReadState::Idle && !read_always)) {
            // While reading the triggers go from tab to tab of the popup (the bumpers are the
            // words not in Anki on the text), and are kept from the game as long as they are held.
            const uint32_t triggers = (1U << 30) | (1U << 31);
            if (open_popup != nullptr && open_popup == &reader->Lookups()) {
                if ((seen_pressed & (1U << 30)) != 0) {
                    open_popup->OnPad(ReaderUi::LookupFlow::PadKey::TabBefore);
                }
                if ((seen_pressed & (1U << 31)) != 0) {
                    open_popup->OnPad(ReaderUi::LookupFlow::PadKey::TabNext);
                }
            }
            popup_swallow |= down_now & triggers;
        }
        // The popup's marks at the ends of its tabs: the triggers while reading, else the bumpers.
        static int keys_reading = -1;
        if (const int now_reading = read_state != ReadState::Off ? 1 : 0; now_reading != keys_reading) {
            keys_reading = now_reading;
            SetPopupKeys();
            if (open_popup != nullptr && open_popup->Popup() != nullptr) {
                open_popup->Popup()->RefreshPad();
            }
        }
        // The popup is outlined while it has the buttons and not the text.
        static bool was_inside = false;
        if (const bool in_popup = read_state == ReadState::Popup; in_popup != was_inside) {
            was_inside = in_popup;
            ReaderUi::LookupPopup::SetPadInside(in_popup);
            if (open_popup != nullptr && open_popup->Popup() != nullptr) {
                open_popup->Popup()->RefreshPad();
            }
        }
        // What the controller does now, for the input drawn in Lookup mode (ShowReadHud).
        read_input_buttons = 0;
        for (int sdl = 0; sdl <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT; ++sdl) {
            read_input_buttons |= button(sdl) ? 1U << sdl : 0;
        }
        static constexpr SDL_GameControllerAxis input_axes[] = {
            SDL_CONTROLLER_AXIS_LEFTX,  SDL_CONTROLLER_AXIS_LEFTY,        SDL_CONTROLLER_AXIS_RIGHTX,
            SDL_CONTROLLER_AXIS_RIGHTY, SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT};
        for (int i = 0; i < 6; ++i) {
            const int from_pad = pad != nullptr ? SDL_GameControllerGetAxis(pad, input_axes[i]) : 0;
            const int from_steam = steam_axes[i];
            read_input_axes[i] = static_cast<float>(std::abs(from_steam) > std::abs(from_pad) ? from_steam : from_pad) / 32767.0F;
        }
        ShowReadHud();
        static uint32_t popup_held = 0;
        // While reading, a button of a combo comes to the popup a moment late too (L3, its audio,
        // is half of L3 and R3), and its late press is not kept back as the popup's own.
        const uint32_t combo_wait = read_state != ReadState::Off ? read_combo_buttons : 0;
        const uint32_t popup_down = (down_now & ~combo_wait) | (combo_wait & read_combo_late);
        if (open_popup != nullptr && !read_text) {
            using Key = ReaderUi::LookupFlow::PadKey;
            const std::pair<int, Key> popup_keys[] = {
                {SDL_CONTROLLER_BUTTON_DPAD_UP, Key::EntryBefore},   {SDL_CONTROLLER_BUTTON_DPAD_DOWN, Key::EntryNext},
                {SDL_CONTROLLER_BUTTON_DPAD_LEFT, Key::KanjiBefore}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, Key::KanjiNext},
                {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, Key::TabBefore}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, Key::TabNext},
                {SDL_CONTROLLER_BUTTON_Y, Key::Card},                {SDL_CONTROLLER_BUTTON_X, Key::CardWithAudio},
                {SDL_CONTROLLER_BUTTON_B, Key::MoreDown},            {SDL_CONTROLLER_BUTTON_A, Key::Close},
                {say_button, Key::Say},                              {SDL_CONTROLLER_BUTTON_START, Key::Pick},
            };
            // Select held: its chords with L1 and R1 are the guide's, not the tabs'.
            const uint32_t pressed = button(SDL_CONTROLLER_BUTTON_BACK) ? 0 : popup_down & ~popup_held & ~(popup_swallow & ~combo_wait) & ~popup_skip;
            for (const auto& [sdl, key] : popup_keys) {
                if (sdl >= 0 && (pressed & (1U << sdl)) != 0) {
                    if ((key == Key::TabBefore && open_popup->OnPad(Key::PartBefore)) || (key == Key::TabNext && open_popup->OnPad(Key::PartNext))) {
                        continue;
                    }
                    more_held = more_held || key == Key::MoreDown;
                    open_popup->OnPad(key);
                    if (key == Key::Close) {
                        break;
                    }
                }
            }
            const int stick_y = pad != nullptr ? SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) : 0;
            const int steam_y = steam_axes[ReaderApp::SteamBridge::LeftY]; // as SDL has it: down positive
            const int y = std::abs(steam_y) > std::abs(stick_y) ? steam_y : stick_y;
            if (!Reader::InputFilter::Instance().SticksHeld()) {
                open_popup->PadScroll(static_cast<float>(y) / 32767.0F);
                const auto right = [&](SDL_GameControllerAxis sdl_axis, int steam_axis) {
                    const int from_sdl = pad != nullptr ? SDL_GameControllerGetAxis(pad, sdl_axis) : 0;
                    const int from_steam = steam_axes[steam_axis];
                    return static_cast<float>(std::abs(from_steam) > std::abs(from_sdl) ? from_steam : from_sdl) / 32767.0F;
                };
                open_popup->PadStick(right(SDL_CONTROLLER_AXIS_RIGHTX, ReaderApp::SteamBridge::RightX),
                                     right(SDL_CONTROLLER_AXIS_RIGHTY, ReaderApp::SteamBridge::RightY));
            }
            popup_swallow |= down_now;
        }
        if (more_held && (down_now & bit(SDL_CONTROLLER_BUTTON_B)) == 0) {
            more_held = false;
            if (open_popup != nullptr) {
                open_popup->OnPad(ReaderUi::LookupFlow::PadKey::MoreUp);
            }
        }
        popup_held = popup_down;
        popup_swallow &= down_now;
        popup_swallow |= line_swallow;
        // Hooked PC games read controllers directly (DirectInput/XInput), so popup navigation would
        // also pass through to the game. While the popup owns controller input, and until all
        // buttons are released and sticks return to center, report a neutral controller state to
        // the game (hooks/agent_host.js, keepPadFromGame) and suppress Steam Controller keys.
        static bool kept = false;
        bool moved = false;
        if (pad != nullptr) {
            for (const SDL_GameControllerAxis axis : {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
                                                      SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY}) {
                moved = moved || std::abs(SDL_GameControllerGetAxis(pad, axis)) > 8000;
            }
        }
        for (const int axis : {ReaderApp::SteamBridge::LeftX, ReaderApp::SteamBridge::LeftY, ReaderApp::SteamBridge::RightX,
                               ReaderApp::SteamBridge::RightY}) {
            moved = moved || std::abs(steam_axes[axis]) > 8000;
        }
        if (open_popup != nullptr && !read_text) {
            kept = true;
        } else if (kept && down_now == 0 && !moved) {
            kept = false;
        }
        pc_pad_kept = kept;
    }
    if (hook != nullptr) {
        hook->SetPadHeld(pc_pad_kept);
    }
    // The Steam Controller beside a PC game Furoshiki reads, on Windows (pc_keys.h): Furoshiki's
    // while the game is in front, its buttons the game's keys unless the popup has them.
    {
        const bool pc_front = hook != nullptr && hook->Running() && Home::PcKeys::InFront(hook->Engine().Current().pid);
        if (pc_front != pc_was_front) {
            pc_was_front = pc_front;
            if (home->Steam().Connected()) {
                qInfo("controllers: %s", pc_front ? "a PC game Furoshiki reads is in front: the Steam Controller is Furoshiki's"
                                                  : "the PC game is no longer in front");
            }
            // What the controller held as the game came or went is not held now.
            steam_buttons = 0;
            std::fill(std::begin(steam_axes), std::end(steam_axes), 0);
        }
        home->SetPcGameInFront(pc_front);
        pc_keys.Play(steam_buttons, steam_axes, pc_front && home->Steam().Connected() && !pc_pad_kept);
    }
    // Furoshiki's page (and a window over it, such as Save sync) from SDL's controller, as the
    // Steam Controller works it on Windows (SteamPad): the d-pad or the left stick go along, A or
    // Start take, B goes back, the bumpers change page, Y reads the apps again. A press counts
    // when it comes, so what was held as a game ended does nothing here.
    {
        static int stick_x = 0;
        static int stick_y = 0;
        const std::pair<int, int> page_keys[] = {
            {SDL_CONTROLLER_BUTTON_DPAD_UP, Qt::Key_Up},       {SDL_CONTROLLER_BUTTON_DPAD_DOWN, Qt::Key_Down},
            {SDL_CONTROLLER_BUTTON_DPAD_LEFT, Qt::Key_Left},   {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, Qt::Key_Right},
            {SDL_CONTROLLER_BUTTON_A, Qt::Key_Return},         {SDL_CONTROLLER_BUTTON_START, Qt::Key_Return},
            {SDL_CONTROLLER_BUTTON_B, Qt::Key_Escape},         {SDL_CONTROLLER_BUTTON_Y, Qt::Key_F5},
            {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, Qt::Key_Q},   {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, Qt::Key_E},
            // The music program's key in the library, where the edition has one (edition.h).
            {SDL_CONTROLLER_BUTTON_X, TheEdition().music.command.isEmpty() ? 0 : Qt::Key_M},
        };
        // Where a key goes: an open popup or dialog's focused widget, else the page.
        const auto send = [this](int key) {
            QWidget* target = QApplication::activePopupWidget();
            if (target == nullptr && QApplication::activeModalWidget() != nullptr) {
                target = QApplication::focusWidget() != nullptr ? QApplication::focusWidget() : QApplication::activeModalWidget();
            }
            if (target == nullptr) {
                target = pages->currentWidget() == home ? static_cast<QWidget*>(home) : QApplication::focusWidget();
            }
            if (target != nullptr) {
                QApplication::postEvent(target, new QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier));
                QApplication::postEvent(target, new QKeyEvent(QEvent::KeyRelease, key, Qt::NoModifier));
            }
        };
        // On Windows the Steam Controller drives the page directly, though SDL may also see it.
        // Because SDL background joystick events stay enabled for emulator cores, an active external
        // PC game would otherwise trigger library navigation in the background. Only route SDL
        // input to the page while this window or one of its dialogs is active.
        const bool page_in_front = QApplication::activeWindow() == this || QApplication::activeModalWidget() != nullptr;
        const bool page_shown = !game_shown && isVisible() && pad != nullptr && !steam_last && open_popup == nullptr && (page_in_front || !OtherProgramRead());
        uint32_t now_held = 0;
        for (const auto& [sdl, key] : page_keys) {
            const uint32_t mask = 1U << sdl;
            if (button(sdl)) {
                now_held |= mask;
                if (page_shown && key != 0 && (page_held & mask) == 0) {
                    send(key);
                }
            }
        }
        page_held = now_held;
        // The left stick as the d-pad: over halfway is a press, once.
        const auto stick = [&](SDL_GameControllerAxis axis, int& held, int less, int more) {
            const int value = pad != nullptr ? SDL_GameControllerGetAxis(pad, axis) : 0;
            const int now = value > 18000 ? 1 : value < -18000 ? -1 : (std::abs(value) < 9000 ? 0 : held);
            if (now != held && now != 0 && page_shown) {
                send(now > 0 ? more : less);
            }
            held = now;
        };
        stick(SDL_CONTROLLER_AXIS_LEFTX, stick_x, Qt::Key_Left, Qt::Key_Right);
        stick(SDL_CONTROLLER_AXIS_LEFTY, stick_y, Qt::Key_Up, Qt::Key_Down);
    }
    reader_core_pad state{};
    if ((pad != nullptr || steam_seen) && current != nullptr) {
        const void* device = pad != nullptr ? static_cast<const void*>(pad) : static_cast<const void*>(&steam_buttons);
        const reader_core_info& info = *current->core.info;
        static uint64_t held = 0;  // by role, for the reader's input filter
        static uint64_t taken = 0; // those of them the filter kept from the game
        bool trigger_taken[2]{};
        Reader::InputFilter& filter = Reader::InputFilter::Instance();
        // The buttons the controller map gives an action (the console's own first): theirs, not the game's.
        if (!button_actions_known) {
            button_actions.clear();
            const auto& settings = ReaderUi::ReaderSession::Instance().Settings();
            for (const Home::ControllerMap::Input& input : Home::ControllerMap::Load().inputs) {
                if (input.number >= 0) {
                    const QString action = settings.Value(QStringLiteral("reader_button_action_") + QString::number(input.number),
                                                          QStringLiteral("none")).toString();
                    if (!action.isEmpty() && action != QStringLiteral("none")) {
                        button_actions.insert(input.number, action);
                    }
                }
            }
            // The console's buttons, each on the controller's button the map gave it.
            for (std::size_t t = 0; t < std::size(Roles); ++t) {
                game_source[t] = static_cast<int>(t);
                const Home::ControllerMap::Input* own = Home::ControllerMap::InputByNumber(Roles[t].filter);
                if (own == nullptr) {
                    continue;
                }
                const QString source = settings.Value(QStringLiteral("pad_button_") + own->id, own->id).toString();
                const Home::ControllerMap::Input* from = Home::ControllerMap::InputById(source);
                game_source[t] = from != nullptr && from->back > 0 ? -1 - from->back : -1;
                for (std::size_t r = 0; from != nullptr && r < std::size(Roles); ++r) {
                    if (Roles[r].filter == from->number) {
                        game_source[t] = static_cast<int>(r);
                    }
                }
            }
            chord_actions = Home::ControllerMap::Chords(ControllerStore(), QString::fromUtf8(info.key));
            button_actions_known = true;
        }
        // Two buttons held together that do an action: it is done as the second goes down (a
        // held one, the pointer, is held while both are), and neither reaches the game until it
        // is let go. A button of a combo alone is the game's a moment late (it has it as it was
        // 70 ms ago, as with a two-button reading start), so that the second can still come.
        static uint64_t chord_kept = 0;  // by role
        static uint64_t popup_taken = 0; // by role: taken by the popup, so its late press is not the game's
        static QSet<QString> chords_held;
        static std::deque<std::pair<qint64, uint64_t>> chord_history;
        uint64_t chord_members = 0; // by role: the buttons of any combo
        uint64_t chord_late = 0;    // by role: those of them down 70 ms ago, no combo made
        uint64_t chord_recent = 0;  // by role: those down at any time since
        {
            uint64_t raw = 0;
            for (std::size_t i = 0; i < std::size(Roles); ++i) {
                const Role& role = Roles[i];
                const bool down = role.sdl >= 0 ? button(role.sdl)
                                                : (pad != nullptr && SDL_GameControllerGetAxis(pad, role.filter == 104 ? SDL_CONTROLLER_AXIS_TRIGGERLEFT
                                                                                                                         : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) ||
                                                      steam_axes[role.filter == 104 ? ReaderApp::SteamBridge::LeftTrigger : ReaderApp::SteamBridge::RightTrigger] > 16000;
                raw |= down ? uint64_t{1} << i : 0;
            }
            const auto index_of = [](int filter) {
                for (std::size_t i = 0; i < std::size(Roles); ++i) {
                    if (Roles[i].filter == filter) {
                        return static_cast<int>(i);
                    }
                }
                return -1;
            };
            for (const Home::ControllerMap::ChordBinding& chord : std::as_const(chord_actions)) {
                const int a = index_of(chord.a), b = index_of(chord.b);
                if (a < 0 || b < 0) {
                    continue;
                }
                const uint64_t both = (uint64_t{1} << a) | (uint64_t{1} << b);
                chord_members |= both;
                const bool pointer = chord.action == QStringLiteral("pointer");
                if ((raw & both) == both) {
                    if (!chords_held.contains(chord.id)) {
                        if (pointer) {
                            Reader::InputFilter::Instance().HoldCursor(true);
                        } else if (open_popup == nullptr || (ReaderUi::GameController() != nullptr && ReaderUi::GameController()->Reading())) {
                            // While reading, the popup of the word in hand is no reason to
                            // refuse a combo (the one that turns Lookup mode off, above all).
                            // Its first button may just have closed the line that it opens.
                            if (line_swallow == 0 && !ReaderUi::HoldAction(chord.action, true)) {
                                ReaderUi::RunAction(chord.action);
                            }
                        }
                        chord_history.clear(); // what was waiting is the combo's, not the game's
                    }
                    chords_held.insert(chord.id);
                    chord_kept |= both;
                } else if (chords_held.remove(chord.id)) {
                    if (pointer) {
                        Reader::InputFilter::Instance().HoldCursor(false);
                    } else {
                        ReaderUi::HoldAction(chord.action, false);
                    }
                }
            }
            chord_kept &= raw;
            const uint64_t waiting = raw & chord_members & ~chord_kept;
            const qint64 at = QDateTime::currentMSecsSinceEpoch();
            chord_history.emplace_back(at, waiting);
            while (chord_history.size() > 1 && chord_history[1].first <= at - 70) {
                chord_history.pop_front();
            }
            chord_late = chord_history.front().first <= at - 70 ? chord_history.front().second : 0;
            for (const auto& [when, buttons] : chord_history) {
                chord_recent |= buttons;
            }
            read_combo_buttons = 0;
            read_combo_late = 0;
            for (std::size_t i = 0; i < std::size(Roles); ++i) {
                if (Roles[i].sdl >= 0 && ((chord_members >> i) & 1) != 0) {
                    read_combo_buttons |= 1U << Roles[i].sdl;
                    read_combo_late |= ((chord_late >> i) & 1) != 0 ? 1U << Roles[i].sdl : 0;
                }
            }
        }
        uint64_t usable = 0; // the controller's buttons down that the game may have
        for (std::size_t i = 0; i < std::size(Roles); ++i) {
            const Role& role = Roles[i];
            bool down = false;
            const uint32_t role_bit = 1U << (role.sdl >= 0 ? role.sdl : role.filter == 104 ? 30 : 31);
            if ((popup_swallow & role_bit) != 0) {
                popup_taken |= uint64_t{1} << i;
            } else if (((chord_recent >> i) & 1) == 0 && (read_start_recent & role_bit) == 0) {
                popup_taken &= ~(uint64_t{1} << i);
            }
            static uint64_t text_kept = 0; // read_keep by role, for as long as a late press may come
            if ((read_keep & role_bit) != 0) {
                text_kept |= uint64_t{1} << i;
            } else if (((chord_recent >> i) & 1) == 0 && (read_start_recent & role_bit) == 0) {
                text_kept &= ~(uint64_t{1} << i);
            }
            if (((popup_swallow | read_hide) & role_bit) != 0 || ((chord_kept >> i) & 1) != 0) {
                // The open popup's (or it was when it went down), or the reading's: not the
                // game's, nor an action's.
            } else if (role.sdl >= 0) {
                // Select and Start held together are the menu's, not the game's.
                down = button(role.sdl) && !(both && (role.sdl == SDL_CONTROLLER_BUTTON_BACK || role.sdl == SDL_CONTROLLER_BUTTON_START)) &&
                       !(guide_combo && (role.sdl == SDL_CONTROLLER_BUTTON_BACK || role.sdl == SDL_CONTROLLER_BUTTON_LEFTSHOULDER ||
                                         role.sdl == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
            } else {
                const bool left = role.filter == 104;
                const auto axis = left ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
                down = (pad != nullptr && SDL_GameControllerGetAxis(pad, axis) > 16000) ||
                       steam_axes[left ? ReaderApp::SteamBridge::LeftTrigger : ReaderApp::SteamBridge::RightTrigger] > 16000;
            }
            if (((chord_members >> i) & 1) != 0 && ((chord_kept >> i) & 1) == 0 && ((popup_swallow | read_hide) & role_bit) == 0) {
                // A button of a combo: as it was a moment ago (above), unless Select and Start or
                // the guide's two have it.
                const bool menus = role.sdl >= 0 &&
                                   ((both && (role.sdl == SDL_CONTROLLER_BUTTON_BACK || role.sdl == SDL_CONTROLLER_BUTTON_START)) ||
                                    (guide_combo && (role.sdl == SDL_CONTROLLER_BUTTON_BACK || role.sdl == SDL_CONTROLLER_BUTTON_LEFTSHOULDER ||
                                                     role.sdl == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)));
                down = ((chord_late >> i) & 1) != 0 && !menus && ((popup_taken >> i) & 1) == 0;
            }
            if ((read_ghost & role_bit) != 0 && ((popup_taken >> i) & 1) == 0) {
                down = true; // a button of a two-button start, let go within the moment it is kept back
            }
            const uint64_t mask = uint64_t{1} << i;
            if (down != ((held & mask) != 0)) {
                held = down ? held | mask : held & ~mask;
                const QString action = role.filter >= 0 ? button_actions.value(role.filter) : QString();
                if (!action.isEmpty()) {
                    // A button given an action does it as it goes down, and the game never has it.
                    if (!ReaderUi::HoldAction(action, down) && down) {
                        ReaderUi::RunAction(action);
                    }
                    taken = down ? taken | mask : taken & ~mask;
                } else {
                    // The reader's own buttons (its cursor's, its menu's) never reach the game,
                    // for as long as they are held.
                    const bool kept = ReadingMode() && role.filter >= 0 && filter.OnButton(device, static_cast<std::size_t>(role.filter), down);
                    taken = kept ? taken | mask : taken & ~mask;
                }
            }
            if (down && (taken & mask) == 0 && (text_kept & mask) == 0) {
                usable |= mask;
            }
            if (role.sdl < 0 && down && (taken & mask) != 0) {
                trigger_taken[role.filter == 104 ? 0 : 1] = true;
            }
        }
        // PC engine games (System 4, BGI, etc.) are mouse-driven and do not use face buttons
        // outside of popups, lookup mode, and user shortcuts: turn game-bound face buttons
        // (south, east, west, north: Roles[4..7]) into left mouse clicks so text can be advanced
        // easily on a controller.
        static_assert(Home::PcFaceClick::LeftPressed == READER_CORE_POINTER_PRESSED);
        constexpr uint64_t PcFaceRoles = (uint64_t{1} << 4) | (uint64_t{1} << 5) | (uint64_t{1} << 6) | (uint64_t{1} << 7);
        // A back button given one of the console's buttons, unless a popup or Lookup mode has the controller.
        const auto from_back = [this, free = open_popup == nullptr && !read_text](int source) {
            return free && source < -1 && (steam_back & (1U << (-1 - source))) != 0;
        };
        const bool pc_pointer = game_shown && IsPcEngine(QString::fromUtf8(info.key)) &&
                                (current->session->Features() & READER_CORE_HAS_POINTER) != 0;
        if (pc_pointer) {
            const bool face_down = (usable & PcFaceRoles) != 0 || std::any_of(game_source + 4, game_source + 8, from_back);
            usable &= ~PcFaceRoles;
            if (const auto flags = pc_face_click.Update(face_down, now)) {
                current->session->Pointer(0, 0, *flags, pc_face_click.X(), pc_face_click.Y());
            }
        } else {
            ReleasePcFaceClick();
        }
        // Each button of the console, from the controller's button it is on.
        std::optional<int> trigger_from[2]; // none: its own trigger, as far as it is pulled
        for (std::size_t t = 0; t < std::size(Roles); ++t) {
            const int source = game_source[t];
            if (Roles[t].sdl < 0 && source != static_cast<int>(t)) {
                trigger_from[Roles[t].filter == 104 ? 0 : 1] = source;
            }
            const int bit = BitOf(info, Roles[t]);
            if (((source >= 0 && (usable & (uint64_t{1} << source)) != 0) || (from_back(source) && !pc_pointer)) && bit >= 0) {
                state.buttons |= uint64_t{1} << bit;
            }
        }
        // Reading with the d-pad: south goes on in the game, so where the console's "yes" is
        // another button (○ on a Japanese PlayStation or PSP game) south presses that one, as
        // Space does on the keyboard. East is the reader's there (a card with audio).
        if (read_text && info.button_yes >= 0) {
            const int south = BitOf(info, Roles[4]);
            if (south >= 0 && south != info.button_yes && (state.buttons & (uint64_t{1} << south)) != 0) {
                state.buttons = (state.buttons & ~(uint64_t{1} << south)) | (uint64_t{1} << info.button_yes);
            }
        }
        // SDL's controller and the Steam Controller together: the one pushed further counts.
        const auto axis = [this, pad](SDL_GameControllerAxis sdl_axis, int steam_axis) {
            const int from_sdl = pad != nullptr ? SDL_GameControllerGetAxis(pad, sdl_axis) : 0;
            const int from_steam = steam_axes[steam_axis];
            return std::abs(from_steam) > std::abs(from_sdl) ? from_steam : from_sdl;
        };
        namespace Steam = ReaderApp::SteamBridge;
        if (!filter.SticksHeld() && !read_sticks && (open_popup == nullptr || read_text)) {
            state.sticks[0] = static_cast<int16_t>(axis(SDL_CONTROLLER_AXIS_LEFTX, Steam::LeftX));
            state.sticks[1] = static_cast<int16_t>(axis(SDL_CONTROLLER_AXIS_LEFTY, Steam::LeftY));
            if (!read_text) { // reading: the right stick is the reader's
                state.sticks[2] = static_cast<int16_t>(axis(SDL_CONTROLLER_AXIS_RIGHTX, Steam::RightX));
                state.sticks[3] = static_cast<int16_t>(axis(SDL_CONTROLLER_AXIS_RIGHTY, Steam::RightY));
            }
        }
        // A trigger put on another button is all or nothing; on its own, as far as it is pulled.
        for (int side = 0; side < 2; ++side) {
            if (const auto from = trigger_from[side]) {
                state.triggers[side] = (*from >= 0 && (usable & (uint64_t{1} << *from)) != 0) || from_back(*from) ? 255 : 0;
            } else if (!trigger_taken[side] && (popup_swallow & (1U << (side == 0 ? 30 : 31))) == 0) {
                state.triggers[side] = static_cast<uint8_t>(std::max(
                    0, axis(side == 0 ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT,
                            side == 0 ? Steam::LeftTrigger : Steam::RightTrigger) >> 7));
            }
        }
    } else if (pc_face_click.Active()) {
        ReleasePcFaceClick();
    }
    // The other ports: SDL's other controllers, each as it is (the reader's buttons are the
    // first controller's only). The Steam Controller's own gamepad, where SDL sees it too, is
    // the first controller already. While a popup is open or the d-pad reads, the game hears
    // none of them: a second pad must not play the game under the popup either.
    reader_core_pad others[MaxPorts]{};
    std::fill(std::begin(port_pads), std::end(port_pads), nullptr);
    port_pads[0] = pad;
    const ReaderUi::ReaderController* const reading_now = ReaderUi::GameController();
    const bool others_quiet = open_popup != nullptr || (reading_now != nullptr && reading_now->Reading());
    const uint32_t ports = current != nullptr ? std::min<uint32_t>(PortCount(*current->core.info), MaxPorts) : 1;
    for (uint32_t port = 1, next = 0; port < ports && next < sdl_pads.size(); ++next) {
        SDL_GameController* other = sdl_pads[next];
        if (other == pad) {
            continue;
        }
        const char* name = SDL_GameControllerName(other);
        if (steam_seen && name != nullptr && QString::fromUtf8(name).contains(QStringLiteral("Steam"), Qt::CaseInsensitive)) {
            continue;
        }
        port_pads[port] = other;
        reader_core_pad& to = others[port++];
        to.connected = 1;
        if (others_quiet) {
            continue;
        }
        for (const Role& role : Roles) {
            const int bit = BitOf(*current->core.info, role);
            bool down = false;
            if (role.sdl >= 0) {
                down = SDL_GameControllerGetButton(other, static_cast<SDL_GameControllerButton>(role.sdl)) != 0;
            } else {
                down = SDL_GameControllerGetAxis(other, role.filter == 104 ? SDL_CONTROLLER_AXIS_TRIGGERLEFT
                                                                         : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
            }
            if (down && bit >= 0) {
                to.buttons |= uint64_t{1} << bit;
            }
        }
        to.sticks[0] = SDL_GameControllerGetAxis(other, SDL_CONTROLLER_AXIS_LEFTX);
        to.sticks[1] = SDL_GameControllerGetAxis(other, SDL_CONTROLLER_AXIS_LEFTY);
        to.sticks[2] = SDL_GameControllerGetAxis(other, SDL_CONTROLLER_AXIS_RIGHTX);
        to.sticks[3] = SDL_GameControllerGetAxis(other, SDL_CONTROLLER_AXIS_RIGHTY);
        to.triggers[0] = static_cast<uint8_t>(std::max(0, SDL_GameControllerGetAxis(other, SDL_CONTROLLER_AXIS_TRIGGERLEFT) >> 7));
        to.triggers[1] = static_cast<uint8_t>(std::max(0, SDL_GameControllerGetAxis(other, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) >> 7));
    }
    std::scoped_lock lock{pads_mutex};
    gamepads[0] = state;
    std::copy(std::begin(others) + 1, std::end(others), std::begin(gamepads) + 1);
}

void MainWindow::SetPopupKeys() {
    const ReaderUi::ReaderController* reader = ReaderUi::GameController();
    ReaderUi::LookupPopup::SetPadKeys(PopupKeys(game_names, reader != nullptr && reader->Reading(), say_pad_button));
}

QJsonObject MainWindow::PopupKeys(const Home::PadNames::Names& names, bool reading, int say) {
    return QJsonObject{
        {QStringLiteral("add"), names.north},
        {QStringLiteral("addAudio"), names.west},
        {QStringLiteral("more"), names.east},
        {QStringLiteral("pick"), names.start},
        {QStringLiteral("say"), say == SDL_CONTROLLER_BUTTON_LEFTSTICK    ? names.l3
                                : say == SDL_CONTROLLER_BUTTON_RIGHTSTICK ? names.r3
                                                                                     : QString()},
        {QStringLiteral("partLeft"), names.l1},
        {QStringLiteral("partRight"), names.r1},
        {QStringLiteral("left"), reading ? names.l2 : names.l1},
        {QStringLiteral("right"), reading ? names.r2 : names.r1}};
}

int MainWindow::SayButton(uint32_t start_mask) {
    const auto free = [start_mask](int sdl) { return (start_mask & (1U << sdl)) == 0; };
    // R3 goes into the popup where it is free (into_popup in PollPads), else L3.
    const int into = free(SDL_CONTROLLER_BUTTON_RIGHTSTICK) ? SDL_CONTROLLER_BUTTON_RIGHTSTICK
                     : free(SDL_CONTROLLER_BUTTON_LEFTSTICK) ? SDL_CONTROLLER_BUTTON_LEFTSTICK
                                                             : -1;
    for (const int sdl : {SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK}) {
        if (free(sdl) && sdl != into) {
            return sdl;
        }
    }
    return -1;
}

QStringList MainWindow::ReadStartCaps(const Home::PadNames::Names& names) {
    const QString start = ReaderUi::ReaderSession::Instance().Settings().ReadStart();
    if (start == QStringLiteral("always")) {
        return {};
    }
    if (start == QStringLiteral("l3")) {
        return {names.l3};
    }
    if (start == QStringLiteral("r3")) {
        return {names.r3};
    }
    if (start == QStringLiteral("select+a")) {
        return {names.select, names.south};
    }
    if (start == QStringLiteral("l3+r3")) {
        return {names.l3, names.r3};
    }
    if (start == QStringLiteral("lb+rb")) {
        return {names.l1, names.r1};
    }
    return {names.select};
}

SDL_GameController* MainWindow::ActivePad() const {
    for (SDL_GameController* each : sdl_pads) {
        if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(each)) == active_pad) {
            return each;
        }
    }
    return sdl_pads.empty() ? nullptr : sdl_pads.front();
}

bool MainWindow::SteamInHand() const {
    return home->Steam().Connected() && (steam_last || sdl_pads.empty());
}

std::optional<MainWindow::PadHeld> MainWindow::InHand() const {
    if (SteamInHand()) {
        return PadHeld{SteamPadKey, PadInUseName(), Home::PadNames::Xbox};
    }
    if (SDL_GameController* pad = ActivePad(); pad != nullptr) {
        return PadHeld{PadKey(pad), PadInUseName(), ReportedLayout()};
    }
    return std::nullopt;
}

namespace {

Home::PadNames::Kind KindOf(SDL_GameControllerType type) {
    using Kind = Home::PadNames::Kind;
    switch (type) {
    case SDL_CONTROLLER_TYPE_XBOX360:
        return Kind::Xbox360;
    case SDL_CONTROLLER_TYPE_XBOXONE:
        return Kind::XboxOne;
    case SDL_CONTROLLER_TYPE_PS3:
        return Kind::PS3;
    case SDL_CONTROLLER_TYPE_PS4:
        return Kind::PS4;
    case SDL_CONTROLLER_TYPE_PS5:
        return Kind::PS5;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return Kind::SwitchPro;
    case SDL_CONTROLLER_TYPE_VIRTUAL:
        return Kind::Virtual;
    case SDL_CONTROLLER_TYPE_UNKNOWN:
        return Kind::Unknown;
    default:
        return Kind::Other;
    }
}

const char* TypeName(SDL_GameControllerType type) {
    switch (type) {
    case SDL_CONTROLLER_TYPE_XBOX360:
        return "Xbox 360";
    case SDL_CONTROLLER_TYPE_XBOXONE:
        return "Xbox One";
    case SDL_CONTROLLER_TYPE_PS3:
        return "PS3";
    case SDL_CONTROLLER_TYPE_PS4:
        return "PS4";
    case SDL_CONTROLLER_TYPE_PS5:
        return "PS5";
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
        return "Switch Pro";
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return "Joy-Con";
    case SDL_CONTROLLER_TYPE_VIRTUAL:
        return "virtual";
    case SDL_CONTROLLER_TYPE_UNKNOWN:
        return "unknown";
    default:
        return "other";
    }
}

} // namespace

namespace {

/// The layouts set up, by controller key, as read from or written to the program's QSettings.
QHash<QString, int>& LayoutCache() {
    static QHash<QString, int> known;
    return known;
}

/// Keeps a controller's layout (-1: none, so it is asked again).
void SetStoredLayout(const QString& key, int family) {
    if (key.isEmpty()) {
        return;
    }
    if (family < 0) {
        QSettings().remove(QStringLiteral("pad_layouts/") + key);
    } else {
        QSettings().setValue(QStringLiteral("pad_layouts/") + key, Home::PadNames::LayoutKey(family));
    }
    LayoutCache().insert(key, family);
}

} // namespace

bool MainWindow::OtherProgramRead() const {
    return (hook != nullptr && hook->Running()) || (ocr != nullptr && ocr->Running()) || (lines != nullptr && lines->Running());
}

Home::PadNames::Names MainWindow::NamesInUse() const {
    SDL_GameController* pad = ActivePad();
    if (pad == nullptr || steam_last) {
        // The Steam Controller, or none: Select and Start, A B X Y, or the letters its setup was
        // given; a PC game's own marks are always the Xbox ones.
        const Home::PadNames::Names steam = Home::PadNames::Of({});
        const int layout = SteamInHand() && !OtherProgramRead() ? StoredLayout(SteamPadKey) : -1;
        return layout >= 0 ? Home::PadNames::WithLayout(steam, layout) : steam;
    }
    const Home::PadNames::Names names = Home::PadNames::Of({KindOf(SDL_GameControllerGetType(pad)), SDL_GameControllerGetVendor(pad),
                                                            SDL_GameControllerGetProduct(pad), PadName(pad)});
    // For PC games played with Valve controllers (printed A/B/X/Y), always use Xbox face-button
    // labels (north = Y, west = X) regardless of any layout configured for emulated consoles.
    constexpr uint16_t Valve = 0x28DE;
    if (OtherProgramRead() && SDL_GameControllerGetVendor(pad) == Valve) {
        return Home::PadNames::WithLayout(names, Home::PadNames::Xbox);
    }
    // The letters its setup said are printed on it, where it was set up.
    const int layout = StoredLayout(PadKey(pad));
    return layout >= 0 ? Home::PadNames::WithLayout(names, layout) : names;
}

Home::PadNames::Names MainWindow::NamesOverGame(const Home::PadNames::Names& own) const {
    if (current == nullptr || pages->currentWidget() != screen || OtherProgramRead()) {
        return own;
    }
    const auto& settings = ReaderUi::ReaderSession::Instance().Settings();
    if (settings.PadMarks() != QLatin1String("console")) {
        return own;
    }
    // The button map: a console's button put on another button takes its mark there.
    Controllers::Moved moved;
    for (const Role& role : Roles) {
        if (const Home::ControllerMap::Input* button = Home::ControllerMap::InputByNumber(role.filter); button != nullptr) {
            const QString source = settings.Value(QStringLiteral("pad_button_") + button->id, button->id).toString();
            if (source != button->id) {
                moved.emplace_back(button->id.toStdString(), source.toStdString());
            }
        }
    }
    return Home::PadNames::OverGame(own, QString::fromUtf8(current->core.info->key), moved);
}

QString MainWindow::PadKey(SDL_GameController* pad) const {
    if (pad == nullptr) {
        return {};
    }
    // Pads that claim one id (an 8BitDo Pro 2, an SN30 Pro and a real Xbox One S all say
    // 045E:02E0 over Bluetooth, with one GUID and one name) are told apart by their address.
    const auto bluetooth = pad_bluetooth.find(SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)));
    if (bluetooth != pad_bluetooth.end() && !bluetooth->second.address.isEmpty()) {
        return QStringLiteral("bt-") + bluetooth->second.address;
    }
    return PadKeyBySdl(pad);
}

QString MainWindow::PadName(SDL_GameController* pad) const {
    if (pad == nullptr) {
        return {};
    }
    const auto bluetooth = pad_bluetooth.find(SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)));
    if (bluetooth != pad_bluetooth.end() && !bluetooth->second.name.isEmpty()) {
        return bluetooth->second.name;
    }
    const char* name = SDL_GameControllerName(pad);
    return QString::fromUtf8(name != nullptr ? name : "");
}

QString MainWindow::PadKeyBySdl(SDL_GameController* pad) {
    if (pad == nullptr) {
        return {};
    }
    char guid[64] = {};
    SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(SDL_GameControllerGetJoystick(pad)), guid, sizeof(guid));
    const char* name = SDL_GameControllerName(pad);
    const QByteArray both = QByteArray(guid) + '|' + QByteArray(name != nullptr ? name : "");
    return QString::fromLatin1(QCryptographicHash::hash(both, QCryptographicHash::Sha1).toHex().left(16));
}

int MainWindow::StoredLayout(const QString& key) {
    if (key.isEmpty()) {
        return -1;
    }
    // Asked many times a second: kept in memory once read; QSettings is written on a change.
    QHash<QString, int>& known = LayoutCache();
    if (const auto found = known.constFind(key); found != known.constEnd()) {
        return *found;
    }
    const int layout = Home::PadNames::LayoutOf(QSettings().value(QStringLiteral("pad_layouts/") + key).toString());
    known.insert(key, layout);
    return layout;
}

int MainWindow::ReportedLayout() const {
    SDL_GameController* pad = ActivePad();
    if (pad == nullptr) {
        return Home::PadNames::Xbox;
    }
    return Home::PadNames::Of({KindOf(SDL_GameControllerGetType(pad)), SDL_GameControllerGetVendor(pad), SDL_GameControllerGetProduct(pad),
                               PadName(pad)})
        .family;
}

void MainWindow::OpenPadSetup(const QString& key, const QString& name, int reported) {
    if (pad_setup != nullptr) {
        return;
    }
    pad_setup_key = key;
    // What is held now says nothing to it (the press that made the pad the one in use).
    pad_setup_held = ~0U;
    pad_setup_ignored = ~0U;
    const PageTheme look = home->LookOfScreen();
    // Over the page as the controller map is; over a game the whole window's, and a native
    // window of its own, as the game's picture is one.
    const bool over_game = current != nullptr && pages->currentWidget() == screen;
    QWidget* over = over_game ? static_cast<QWidget*>(pages) : static_cast<QWidget*>(home);
    // What its buttons are called by its kind (Select, LB); the setup sets the face letters.
    Home::PadNames::Names base = Home::PadNames::Of({Home::PadNames::Kind::XboxOne, 0x045E, 0x02E0, name});
    if (key == SteamPadKey) {
        base = Home::PadNames::Of({});
    } else if (SDL_GameController* pad = ActivePad(); pad != nullptr && !key.isEmpty()) {
        base = Home::PadNames::Of({KindOf(SDL_GameControllerGetType(pad)), SDL_GameControllerGetVendor(pad),
                                   SDL_GameControllerGetProduct(pad), PadName(pad)});
    }
    qInfo("controllers: setup opened for %s", qPrintable(name));
    // Its last step: the reading shortcuts, kept where the controller map keeps its Shortcuts,
    // for all consoles (pad_shortcuts.h), so both show the same.
    Home::PadSetup::Shortcuts shortcuts;
    shortcuts.actions = Home::PadShortcuts::Rows();
    shortcuts.label = [](const QString& action) {
        for (const Home::ControllerMap::Action& one : Home::ControllerMap::Load().actions) {
            if (one.id == action) {
                return one.label;
            }
        }
        return action;
    };
    const auto name_of = [](const QString& input, const Home::PadNames::Names& letters) {
        QStringList out;
        for (const QString& part : input.split(QLatin1Char('+'))) {
            const QString own = Home::PadNames::Label(letters, part);
            out.append(own.isEmpty() ? Home::ControllerMap::NameOf(Home::ControllerMap::PadOf({}), part) : own);
        }
        return out.join(QStringLiteral(" + "));
    };
    shortcuts.name = name_of;
    shortcuts.current = [this, name_of](const QString& action, const Home::PadNames::Names& letters) {
        QStringList said;
        if (action == QStringLiteral("furoshiki_read")) {
            // What "Lookup mode with" is now, in this controller's letters.
            const QString start = ReaderUi::ReaderSession::Instance().Settings().ReadStart();
            static const QHash<QString, QString> inputs{{QStringLiteral("select"), QStringLiteral("select")},
                                                        {QStringLiteral("l3"), QStringLiteral("l3")},
                                                        {QStringLiteral("r3"), QStringLiteral("r3")},
                                                        {QStringLiteral("select+a"), QStringLiteral("select+south")},
                                                        {QStringLiteral("l3+r3"), QStringLiteral("l3+r3")},
                                                        {QStringLiteral("lb+rb"), QStringLiteral("l1+r1")}};
            said.append(start == QStringLiteral("always") ? QStringLiteral("Always during dialogue") : name_of(inputs.value(start, QStringLiteral("select")), letters));
        }
        for (const Home::ControllerMap::Action& one : Home::ControllerMap::Load().actions) {
            if (one.id == action) {
                for (const Home::ControllerMap::Binding& binding : Home::ControllerMap::BindingsOf(ControllerStore(), one, {})) {
                    said.append(name_of(binding.input, letters));
                }
            }
        }
        return said.isEmpty() ? QStringLiteral("None") : said.join(QStringLiteral(" · "));
    };
    shortcuts.conflict = [](const QString& input) { return Home::PadShortcuts::Conflict(input); };
    shortcuts.assign = [this](const QString& action, const QString& input) {
        const bool ok = Home::PadShortcuts::Assign(ControllerStore(), action, input, [](const QString& start) {
            auto& settings = ReaderUi::ReaderSession::Instance().Settings();
            settings.SetValue(ReaderApp::ReaderSettings::KeyReadStart, start);
            settings.Sync();
        });
        button_actions_known = false;
        qInfo("controllers: shortcut %s on %s%s", qPrintable(action), qPrintable(input), ok ? "" : " refused");
        return ok;
    };
    const ReaderUi::ReaderController* const reader_now = ReaderUi::GameController();
    const bool grips = home->Steam().Connected() ||
                       (reader_now != nullptr && reader_now->Pad() != nullptr && reader_now->Pad()->Sources() > 0);
    shortcuts.free = grips ? QStringLiteral("L3, R3, Select with another button, the back grips")
                           : QStringLiteral("L3, R3, Select with another button");
    // The Steam Controller's grips are learnt here too while it is open.
    ReaderUi::CaptureBackButtons([this](int back) {
        if (pad_setup == nullptr) {
            return false;
        }
        if (home->Steam().Connected()) {
            return true; // heard from the Steam Controller itself (SteamPad::BackChanged)
        }
        for (const Home::ControllerMap::Input& input : Home::ControllerMap::Load().inputs) {
            if (input.back == back) {
                auto* setup = static_cast<Home::PadSetup*>(pad_setup.data());
                setup->Pressed(input.id);
                setup->Released(input.id);
            }
        }
        return true;
    });
    // The console's marks are selected first, unless the controller's were chosen before.
    const bool console_marks =
        ReaderUi::ReaderSession::Instance().Settings().Value(ReaderApp::ReaderSettings::KeyPadMarks).toString() != QStringLiteral("controller");
    auto* setup = new Home::PadSetup(
        over, look, name, base, reported, console_marks, shortcuts,
        [this, key](int family, bool console) {
            if (key.isEmpty()) {
                return; // a page script's: nothing kept
            }
            auto& settings = ReaderUi::ReaderSession::Instance().Settings();
            settings.SetValue(ReaderApp::ReaderSettings::KeyPadMarks, console ? QStringLiteral("console") : QStringLiteral("controller"));
            settings.Sync();
            SetStoredLayout(key, family);
            qInfo("controllers: layout %s set up for %s", qPrintable(Home::PadNames::LayoutKey(family)), qPrintable(PadInUseName()));
        },
        [this, key, over_game](bool set_up) {
            if (!key.isEmpty() && StoredLayout(key) < 0) {
                pad_setup_skipped.insert(key); // closed without an answer: asked again next time
            }
            ReaderUi::CaptureBackButtons({});
            if (over_game && screen) {
                screen->setFocus();
            } else {
                home->setFocus();
            }
            if (set_up) {
                OpenControllerMap(true); // on its Shortcuts
            }
        });
    if (over_game) {
        setup->setAttribute(Qt::WA_NativeWindow);
    }
    // Its In games step shows the popup as it is over a game, with a controller's marks.
    setup->SetPopup([this](const Home::PadNames::Names& marks) {
        PopupStyle::Drawn popup = PopupSample({});
        popup.model.insert(QStringLiteral("pad"), true);
        popup.model.insert(QStringLiteral("choose"), true);
        popup.model.insert(QStringLiteral("tellPress"), true);
        popup.model.insert(QStringLiteral("still"), ReaderUi::ReducedMotion());
        popup.model.insert(QStringLiteral("keys"), PopupKeys(marks, true, say_pad_button));
        return popup;
    });
    setup->raise();
    setup->setFocus();
    pad_setup = setup;
}

QString MainWindow::PadInUseName() const {
    if (SteamInHand()) {
        return QStringLiteral("Steam Controller");
    }
    SDL_GameController* pad = ActivePad();
    if (pad == nullptr) {
        return {};
    }
    const QString name = PadName(pad);
    return name.isEmpty() ? QStringLiteral("Controller") : name;
}

void MainWindow::OpenPads() {
    // One line for a pad in the log: SDL's name, GUID, vendor:product, type, where it was found
    // (XInput, HID, raw input: the path and the GUID's driver byte say) and its mapping.
    const auto said = [this](SDL_Joystick* joystick, SDL_GameController* pad, int index) {
        char guid[64] = {};
        const SDL_JoystickGUID id = joystick != nullptr ? SDL_JoystickGetGUID(joystick) : SDL_JoystickGetDeviceGUID(index);
        SDL_JoystickGetGUIDString(id, guid, sizeof(guid));
        const char* name = joystick != nullptr ? SDL_JoystickName(joystick) : SDL_JoystickNameForIndex(index);
        const char* path = joystick != nullptr ? SDL_JoystickPath(joystick) : SDL_JoystickPathForIndex(index);
        const unsigned vendor = joystick != nullptr ? SDL_JoystickGetVendor(joystick) : SDL_JoystickGetDeviceVendor(index);
        const unsigned product = joystick != nullptr ? SDL_JoystickGetProduct(joystick) : SDL_JoystickGetDeviceProduct(index);
        QString mapping = QStringLiteral("no mapping");
        if (char* text = SDL_GameControllerMappingForGUID(id)) {
            mapping = bundled_mappings.contains(QString::fromLatin1(guid).toLower()) ? QStringLiteral("mapped by the bundled database")
                                                                                     : QStringLiteral("mapped by SDL");
            SDL_free(text);
        } else if (pad != nullptr) {
            mapping = QStringLiteral("mapped by SDL");
        }
        const SDL_GameControllerType type = pad != nullptr ? SDL_GameControllerGetType(pad) : SDL_GameControllerTypeForIndex(index);
        return QStringLiteral("\"%1\", GUID %2, %3:%4, type %5, %6, path %7")
            .arg(QString::fromUtf8(name != nullptr ? name : "(no name)"), QString::fromLatin1(guid))
            .arg(vendor, 4, 16, QLatin1Char('0'))
            .arg(product, 4, 16, QLatin1Char('0'))
            .arg(QString::fromLatin1(TypeName(type)), mapping, QString::fromUtf8(path != nullptr ? path : "-"));
    };
    // Controllers gone are let go.
    std::erase_if(sdl_pads, [&](SDL_GameController* pad) {
        if (SDL_GameControllerGetAttached(pad)) {
            return false;
        }
        SDL_Joystick* joystick = SDL_GameControllerGetJoystick(pad);
        const int id = SDL_JoystickInstanceID(joystick);
        qInfo("controllers: removed %s", qPrintable(said(joystick, pad, -1)));
        pad_input_held.erase(id);
        pad_bluetooth.erase(id);
        if (active_pad == id) {
            active_pad = -1;
        }
        SDL_GameControllerClose(pad);
        return true;
    });
    // One that comes is opened: every joystick SDL has a mapping for, its own or the database's.
    QSet<int> present;
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
        present.insert(id);
        const bool open = std::any_of(sdl_pads.cbegin(), sdl_pads.cend(), [id](SDL_GameController* pad) {
            return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == id;
        });
        if (open) {
            continue;
        }
        if (!SDL_IsGameController(i)) {
            if (!pads_unmapped.contains(id)) {
                pads_unmapped.insert(id);
                qInfo("controllers: not used (SDL has no mapping for it; a line for it in gamecontrollerdb.txt in the "
                      "program's folder adds one): %s",
                      qPrintable(said(nullptr, nullptr, i)));
            }
            continue;
        }
        if (SDL_GameController* pad = SDL_GameControllerOpen(i)) {
            sdl_pads.push_back(pad);
            SDL_Joystick* joystick = SDL_GameControllerGetJoystick(pad);
            QString bluetooth;
#if defined(_WIN32)
            // Its Bluetooth device, once: the address tells alike pads apart, the name says what it is.
            const char* path = SDL_JoystickPath(joystick);
            const Home::PadBluetooth::Found found = Home::PadBluetooth::Find(QString::fromUtf8(path != nullptr ? path : ""),
                                                                             SDL_JoystickGetVendor(joystick), SDL_JoystickGetProduct(joystick));
            pad_bluetooth[id] = found;
            bluetooth = found.address.isEmpty() ? QStringLiteral(", Bluetooth address unknown")
                                                : QStringLiteral(", Bluetooth %1 \"%2\"").arg(found.address, found.name);
            // An answer kept under the old key (GUID and name) is taken over once by the address's.
            if (!found.address.isEmpty()) {
                const QString by_address = PadKey(pad);
                const int before = StoredLayout(PadKeyBySdl(pad));
                if (StoredLayout(by_address) < 0 && before >= 0) {
                    SetStoredLayout(by_address, before);
                }
            }
#endif
            qInfo("controllers: added %s%s", qPrintable(said(joystick, pad, i)), qPrintable(bluetooth));
        } else if (!pads_unmapped.contains(id)) {
            pads_unmapped.insert(id); // said once, tried again at every look
            qWarning("controllers: couldn't open %s: %s", qPrintable(said(nullptr, nullptr, i)), SDL_GetError());
        }
    }
    pads_unmapped.intersect(present);
}

void MainWindow::ShowReadHud() {
    using ReadState = ReaderUi::ReaderController::ReadState;
    ReaderUi::ReaderController* const reader = ReaderUi::GameController();
    if (reader == nullptr || reader->Overlay() == nullptr) {
        return;
    }
    const ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
    const ReadState state = reader->ReadingState();
    const QString start = settings.ReadStart();
    // With "Always" and nothing to read, nothing is said: the game is simply played.
    const bool said = state != ReadState::Off && !(state == ReadState::Idle && start == QStringLiteral("always"));
    QString mark;
    QList<QPair<QStringList, QString>> hints;
    if (said && settings.ReadMark()) {
        mark = state == ReadState::Game ? QStringLiteral("GAME · A CHOICE IS UP") : QStringLiteral("LOOKUP MODE");
    }
    if (said && settings.ReadHints() && (state == ReadState::Text || state == ReadState::Popup)) {
        // The buttons by the letters on them, where they are (SDL numbers them by position).
        const QString south = game_names.south;
        const QString east = game_names.east;
        const QString west = game_names.west;
        const QString north = game_names.north;
        const QStringList bumpers{game_names.l1, game_names.r1};
        // The button into the popup and back: R3, else L3 where R3 starts reading (PollPads).
        const QString into = start != QStringLiteral("r3") && start != QStringLiteral("l3+r3") ? game_names.r3
                             : start == QStringLiteral("r3")                                    ? game_names.l3
                                                                                                : QString();
        // The button that says the word, the stick click left over (SayButton).
        const QString say = say_pad_button == SDL_CONTROLLER_BUTTON_LEFTSTICK    ? game_names.l3
                            : say_pad_button == SDL_CONTROLLER_BUTTON_RIGHTSTICK ? game_names.r3
                                                                                 : QString();
        if (state == ReadState::Text) {
            hints = {{{QStringLiteral("←"), QStringLiteral("→")}, QStringLiteral("WORD")},
                     {{QStringLiteral("↑"), QStringLiteral("↓")}, QStringLiteral("LINE")},
                     {bumpers, QStringLiteral("NEXT NEW WORD")},
                     {{south}, OpenPopup() != nullptr ? QStringLiteral("CLOSE") : QStringLiteral("NEXT LINE")},
                     {{west}, QStringLiteral("CARD + AUDIO")},
                     {{north}, QStringLiteral("CARD")},
                     {{east}, QStringLiteral("MORE")}};
            if (!say.isEmpty() && reader->Lookups().IsOpen()) {
                hints.append({{say}, QStringLiteral("AUDIO")});
            }
            if (!into.isEmpty()) {
                hints.append({{into}, QStringLiteral("POPUP")});
            }
        } else {
            hints = {{{QStringLiteral("↑"), QStringLiteral("↓")}, QStringLiteral("ENTRY")},
                     {{west}, QStringLiteral("CARD + AUDIO")},
                     {{north}, QStringLiteral("CARD")},
                     {{east}, QStringLiteral("MORE")},
                     {{south}, QStringLiteral("CLOSE")}};
            if (!say.isEmpty()) {
                hints.append({{say}, QStringLiteral("AUDIO")});
            }
            if (!into.isEmpty()) {
                hints.append({{into}, QStringLiteral("TEXT")});
            }
        }
        // The triggers go from tab to tab, where the popup showing has more than one.
        if (const ReaderUi::LookupPopup* popup = reader->Lookups().Popup();
            popup != nullptr && reader->Lookups().IsOpen() && popup->Tabs() > 1) {
            hints.insert(state == ReadState::Text ? 3 : 1, {QStringList{game_names.l2, game_names.r2}, QStringLiteral("TAB")});
        }
        if (const QStringList caps = ReadStartCaps(game_names); !caps.isEmpty()) {
            QStringList upper;
            for (const QString& cap : caps) {
                upper.append(cap.toUpper());
            }
            hints.append({upper, QStringLiteral("STOP")});
        }
    }
    std::optional<HomeWindow::PadInput> input;
#ifndef HOME_PUBLIC
    if (said && settings.ReadInputShown()) {
        input = HomeWindow::PadInput{read_input_buttons,       read_input_axes[0], read_input_axes[1], read_input_axes[2],
                                     read_input_axes[3],       std::max(0.0F, read_input_axes[4]),
                                     std::max(0.0F, read_input_axes[5])};
    }
#endif
    QString shown = mark;
    for (const auto& [caps, action] : std::as_const(hints)) {
        shown += QLatin1Char('|') + caps.join(QLatin1Char(' ')) + QLatin1Char(' ') + action;
    }
    if (input) {
        // Drawn again when a button or a stick (to a tenth of its travel) changes.
        const auto tenth = [](float value) { return QString::number(std::lround(value * 10)); };
        shown += QStringLiteral("|input %1").arg(input->buttons);
        for (const float value : {input->left_x, input->left_y, input->right_x, input->right_y, input->left_trigger, input->right_trigger}) {
            shown += QLatin1Char(' ') + tenth(value);
        }
    }
    if (shown == read_hud_shown) {
        return;
    }
    read_hud_shown = shown;
    if (shown.isEmpty()) {
        reader->Overlay()->SetHud(nullptr);
        return;
    }
    reader->Overlay()->SetHud([this, reader, mark, hints, input](QPainter& painter, const QRect&) {
        home->PaintReadingHud(painter, reader->PictureArea(), mark, hints, input);
    });
}

QString MainWindow::ReadCommand(const QString& what) {
    using ReadState = ReaderUi::ReaderController::ReadState;
    using ReadKey = ReaderUi::ReaderController::ReadKey;
    ReaderUi::ReaderController* const reader = ReaderUi::GameController();
    if (reader == nullptr || current == nullptr || !ReaderUi::ReaderSession::Instance().IsActive()) {
        return QStringLiteral("no game is being read");
    }
    static const QHash<QString, ReadKey> keys{
        {QStringLiteral("left"), ReadKey::Left},        {QStringLiteral("right"), ReadKey::Right},
        {QStringLiteral("up"), ReadKey::Up},            {QStringLiteral("down"), ReadKey::Down},
        {QStringLiteral("lb"), ReadKey::UnknownBefore}, {QStringLiteral("rb"), ReadKey::UnknownNext},
        {QStringLiteral("shorter"), ReadKey::Shorter},  {QStringLiteral("longer"), ReadKey::Longer},
        {QStringLiteral("start-before"), ReadKey::StartBefore}, {QStringLiteral("start-after"), ReadKey::StartAfter},
    };
    const ReadState state = reader->ReadingState();
    if (what == QStringLiteral("start") || what == QStringLiteral("stop")) {
        reader->SetReading(what == QStringLiteral("start"));
    } else if (what == QStringLiteral("toggle")) {
        reader->SetReading(!reader->Reading());
    } else if (const auto key = keys.constFind(what); key != keys.constEnd()) {
        if (state == ReadState::Text) {
            reader->ReadKeyPressed(*key);
        } else if (state == ReadState::Popup && (what == QStringLiteral("up") || what == QStringLiteral("down"))) {
            reader->Lookups().OnPad(what == QStringLiteral("up") ? ReaderUi::LookupFlow::PadKey::EntryBefore : ReaderUi::LookupFlow::PadKey::EntryNext);
        } else if (state == ReadState::Popup && (what == QStringLiteral("lb") || what == QStringLiteral("rb"))) {
            reader->Lookups().OnPad(what == QStringLiteral("lb") ? ReaderUi::LookupFlow::PadKey::TabBefore : ReaderUi::LookupFlow::PadKey::TabNext);
        }
    } else if (what == QStringLiteral("lt") || what == QStringLiteral("rt")) {
        if (state == ReadState::Text || state == ReadState::Popup) {
            reader->Lookups().OnPad(what == QStringLiteral("lt") ? ReaderUi::LookupFlow::PadKey::TabBefore : ReaderUi::LookupFlow::PadKey::TabNext);
        }
    } else if (what == QStringLiteral("pointer")) {
        // A pointer really used: two places far apart, as the game's window would say them.
        reader->OnPointerMove(QPointF(40, 40));
        reader->OnPointerMove(QPointF(140, 120));
    } else if (what == QStringLiteral("into")) {
        reader->ReadKeyPressed(state == ReadState::Popup ? ReadKey::Text : ReadKey::Popup);
    } else if (what == QStringLiteral("y") || what == QStringLiteral("x") || what == QStringLiteral("b")) {
        if (state == ReadState::Text || state == ReadState::Popup) {
            using PK = ReaderUi::LookupFlow::PadKey;
            reader->Lookups().OnPad(what == QStringLiteral("y") ? PK::Card : what == QStringLiteral("x") ? PK::CardWithAudio : PK::ToggleMore);
        }
    } else if (what == QStringLiteral("b-down") || what == QStringLiteral("b-up")) {
        reader->Lookups().OnPad(what == QStringLiteral("b-down") ? ReaderUi::LookupFlow::PadKey::MoreDown : ReaderUi::LookupFlow::PadKey::MoreUp);
    } else if (what == QStringLiteral("part-before") || what == QStringLiteral("part-next")) {
        reader->Lookups().OnPad(what == QStringLiteral("part-next") ? ReaderUi::LookupFlow::PadKey::PartNext : ReaderUi::LookupFlow::PadKey::PartBefore);
    } else if (what == QStringLiteral("audio")) {
        reader->Lookups().OnPad(ReaderUi::LookupFlow::PadKey::Say);
    } else if (what == QStringLiteral("a")) {
        if (state == ReadState::Popup) {
            reader->ReadKeyPressed(ReadKey::Text);
        } else {
            // South closes an open popup, else it is the game's: its button held a moment, through
            // the controller's own way.
            steam_buttons |= 1U << SDL_CONTROLLER_BUTTON_A;
            steam_seen = true;
            QTimer::singleShot(120, this, [this] { steam_buttons &= ~(1U << SDL_CONTROLLER_BUTTON_A); });
        }
    } else if (what != QStringLiteral("say")) {
        return QStringLiteral("read: start, stop, toggle, left, right, up, down, lb, rb, lt, rt, shorter, longer, x, y, b, a, audio, pointer or say");
    }
    ShowReadHud();
    return reader->ReadingSaid();
}

ReaderUi::LookupFlow* MainWindow::OpenPopup() const {
    if (ReaderUi::LookupFlow* game = ReaderUi::GameLookups(); game != nullptr && game->IsOpen()) {
        return game;
    }
    if (overlay != nullptr && overlay->Lookups().IsOpen()) {
        return &overlay->Lookups();
    }
    if (strip != nullptr && strip->Lookups().IsOpen()) {
        return &strip->Lookups();
    }
    // The companion's backlog over a PC game: while its popup is up the controller is the
    // popup's, and the game is given a pad at rest (pc_pad_kept).
    if (companion_backlog != nullptr && companion_backlog->PopupOpen()) {
        return companion_backlog->Lookups();
    }
    return nullptr;
}

void MainWindow::CloseGamePicker() {
    if (game_picker != nullptr) {
        game_picker_replacing = true;
        game_picker->hide();
        delete game_picker;
        game_picker = nullptr;
        game_picker_replacing = false;
    }
}

Home::ChoicePicker::Colours MainWindow::OverlayColours() const {
    return home->ShelfThemeColours(width(), height());
}

bool MainWindow::MenuOverGame() const {
    return game_picker != nullptr || backlog_overlay != nullptr
#ifndef READER_NO_EXPLAIN
           || explain_overlay != nullptr
#endif
        ;
}

void MainWindow::PictureBehind(QWidget* over, bool paused, std::function<void(const QImage&, const QRectF&)> show) {
    if (paused) {
        // The game stands still under another menu, and a paused core may give no picture: the
        // one taken as the first menu opened. None was taken: a plain dark ground.
        ReaderUi::ProgramPaused(true);
        show(menu_picture, menu_picture_where);
        return;
    }
    menu_picture = QImage();
    menu_picture_where = QRectF();
    const QPointer<QWidget> owner = over;
    auto done = std::make_shared<bool>(false);
    // Paused once the picture is taken: a core that hands its picture over only with its next
    // frame (Vita3K) has none to give once paused. Not where the menu has closed meanwhile.
    const auto pause = [owner, done] {
        if (owner && !*done) {
            *done = true;
            ReaderUi::ProgramPaused(true);
        }
    };
    const QPointer<MainWindow> self(this);
    ReaderUi::GamePicture([self, owner, show = std::move(show), pause](const QImage& frame, const QRectF& where) {
        if (self && owner) {
            self->menu_picture = frame;
            self->menu_picture_where = where;
            show(frame, where);
        }
        pause();
    });
    QTimer::singleShot(200, this, pause); // a core that gives no picture: paused all the same
}

void MainWindow::OpenBacklogOverlay() {
    if (current == nullptr || pages->currentWidget() != screen) {
        ReaderUi::RunBacklogDialog(this);
        return;
    }
    if (backlog_overlay != nullptr) {
        CloseGamePicker();
        backlog_overlay->Key(Qt::Key_Escape);
        return;
    }
    const bool paused = MenuOverGame();
    CloseGamePicker();
    std::function<void(const ReaderApp::PresentedLine&)> on_explain;
#ifndef READER_NO_EXPLAIN
    on_explain = [this](const ReaderApp::PresentedLine& line) { OpenExplainOverlay(line); };
#endif
    backlog_overlay = Home::GameBacklogOverlay::Open(screen, OverlayColours(), std::move(on_explain));
    const QPointer<Home::GameBacklogOverlay> backlog = backlog_overlay;
    backlog_overlay->SetChoices([this] { return HostOfChoices(); });
    PictureBehind(backlog, paused, [backlog](const QImage& frame, const QRectF& where) {
        if (backlog) {
            backlog->SetGamePicture(frame, where);
        }
    });
    // It follows the window's size.
    connect(screen, &GameScreen::Resized, backlog_overlay, [this, backlog] {
        if (backlog) {
            backlog->setGeometry(screen->rect());
        }
    });
    connect(backlog_overlay, &QObject::destroyed, this, [this] {
        const bool other_open = (game_picker != nullptr && game_picker->isVisible())
#ifndef READER_NO_EXPLAIN
                                || (explain_overlay != nullptr && explain_overlay->isVisible())
#endif
                               ;
        if (!other_open && pages->currentWidget() == screen) {
            ReaderUi::ProgramPaused(false);
            screen->setFocus();
        }
    });
}

namespace {

/// Keeps a widget over the whole of another as that changes size.
class FollowSize : public QObject {
public:
    FollowSize(QWidget* over_, QWidget* under_) : QObject(over_), over(over_), under(under_) {
        under->installEventFilter(this);
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == under && event->type() == QEvent::Resize) {
            over->setGeometry(under->rect());
        }
        return false;
    }

private:
    QWidget* over;
    QWidget* under;
};

} // namespace

bool MainWindow::LibraryBacklog() const {
    return backlog_overlay != nullptr && backlog_overlay->parentWidget() == home;
}

void MainWindow::OpenLibraryBacklog(const QString& game, const QString& search) {
    if (backlog_overlay != nullptr || pages->currentWidget() != home) {
        return;
    }
    std::function<void(const ReaderApp::PresentedLine&)> on_explain;
#ifndef READER_NO_EXPLAIN
    on_explain = [this](const ReaderApp::PresentedLine& line) { OpenExplainOverlay(line); };
#endif
    const QImage page = home->grab().toImage();
    backlog_overlay = Home::GameBacklogOverlay::OpenAt(home, OverlayColours(), game, search, std::move(on_explain));
    const QPointer<Home::GameBacklogOverlay> backlog = backlog_overlay;
    backlog->SetGamePicture(page, home->rect());
    new FollowSize(backlog, home);
    // What was saved from here needs no saving from the game's page.
    backlog->run_saved = [this](bool log) {
        if (ended.session.first >= 0 && ended.session.game == ReaderUi::ReaderSession::Instance().RunOf()) {
            (log ? ended.log_saved : ended.voices_saved) = true;
        }
    };
#ifndef READER_NO_EXPLAIN
    // What becomes of a card is said where the player is: Explain covers the backlog's foot.
    backlog->Lookups()->notify = [this, backlog](const QString& text) {
        if (explain_overlay != nullptr && explain_overlay->isVisible()) {
            explain_overlay->Notify(text);
        } else if (backlog) {
            backlog->Notify(text);
        }
    };
#endif
    // The Steam Controller gives its buttons, as over a game, rather than the page's keys.
    std::fill(std::begin(steam_axes), std::end(steam_axes), 0);
    steam_buttons = 0;
    home->Steam().SetGameMode(true);
    connect(backlog, &QObject::destroyed, this, [this] {
        if (quitting) {
            return;
        }
        home->Steam().SetGameMode(current != nullptr && pages->currentWidget() == screen);
        home->ForgetReadings();
        if (pages->currentWidget() == home) {
            home->setFocus();
        }
    });
}

void MainWindow::CloseLibraryBacklog() {
#ifndef READER_NO_EXPLAIN
    if (explain_overlay != nullptr && explain_overlay->parentWidget() == home) {
        delete explain_overlay.data();
    }
#endif
    if (LibraryBacklog()) {
        delete backlog_overlay.data();
    }
}

void MainWindow::OpenBacklogAt(const QString& game, qint64 line) {
    if (current == nullptr || pages->currentWidget() != screen) {
        return;
    }
    if (backlog_overlay == nullptr) {
        OpenBacklogOverlay();
    }
    if (backlog_overlay != nullptr) {
        backlog_overlay->GoTo(game, line);
    }
}

#ifndef READER_NO_EXPLAIN
void MainWindow::OpenExplainOverlay(const ReaderApp::PresentedLine& presented) {
    if (LibraryBacklog()) {
        if (explain_overlay != nullptr) {
            return;
        }
        const QImage page = home->grab().toImage();
        explain_overlay = Home::GameExplainOverlay::Open(home, OverlayColours(), presented, [this](const ReaderApp::PresentedLine& line) {
            if (LibraryBacklog()) {
                backlog_overlay->Lookups()->MineSentence(line);
            }
        });
        explain_overlay->SetGamePicture(page, home->rect());
        new FollowSize(explain_overlay, home);
        connect(explain_overlay, &QObject::destroyed, this, [this] {
            if (!quitting && LibraryBacklog()) {
                backlog_overlay->setFocus();
            }
        });
        return;
    }
    if (current == nullptr || pages->currentWidget() != screen) {
        ReaderUi::RunExplainDialog(this);
        return;
    }
    if (explain_overlay != nullptr) {
        CloseGamePicker();
        explain_overlay->Key(Qt::Key_Escape);
        return;
    }
    const bool paused = MenuOverGame();
    CloseGamePicker();
    auto on_card = [this](const ReaderApp::PresentedLine& line) {
        if (ReaderUi::ReaderController* rc = ReaderUi::GameController()) {
            rc->Lookups().MineSentence(line);
        }
    };
    explain_overlay = Home::GameExplainOverlay::Open(screen, OverlayColours(), presented, std::move(on_card));
    const QPointer<Home::GameExplainOverlay> explain = explain_overlay;
    PictureBehind(explain, paused, [explain](const QImage& frame, const QRectF& where) {
        if (explain) {
            explain->SetGamePicture(frame, where);
        }
    });
    // It follows the window's size.
    connect(screen, &GameScreen::Resized, explain_overlay, [this, explain] {
        if (explain) {
            explain->setGeometry(screen->rect());
        }
    });
    connect(explain_overlay, &QObject::destroyed, this, [this] {
        const bool other_open = (game_picker != nullptr && game_picker->isVisible()) ||
                                (backlog_overlay != nullptr && backlog_overlay->isVisible());
        if (!other_open && pages->currentWidget() == screen) {
            ReaderUi::ProgramPaused(false);
            screen->setFocus();
        } else if (backlog_overlay != nullptr && backlog_overlay->isVisible()) {
            backlog_overlay->setFocus();
        }
    });
}
#endif

void MainWindow::OpenPickerOverlay(const QString& title, const QStringList& labels, int now, std::function<void(int)> picked,
                                   const QString& note) {
    if (labels.isEmpty()) {
        return;
    }
    ShowPicker([&] {
        return Home::ChoicePicker::Open(
            screen, title, labels, now, OverlayColours(),
            [this, fn = std::move(picked)](int index) {
                QTimer::singleShot(0, this, [this, fn, index] {
                    if (fn) {
                        fn(index);
                    }
                });
            },
            {}, note);
    });
}

void MainWindow::ShowPicker(const std::function<Home::ChoicePicker*()>& make) {
    // A sub-picker of the Game menu, or the menu opened again from one: the game is paused
    // already, and the picture the first one took is used again (PictureBehind).
    const bool paused = MenuOverGame() || menu_reopening;
    CloseGamePicker();
    // Over a game the game is paused once its picture is taken (below): a core that hands its
    // picture over only with its next frame (Vita3K) has none to give once paused.
    if (current == nullptr) {
        ReaderUi::ProgramPaused(true);
    }
    game_picker = make();
    if (current != nullptr) {
        // Blur a frame grabbed directly from the core instead of capturing the screen widget,
        // since widget grabs cannot read the core's native render surface cleanly.
        game_picker->ClearBehind();
        const QPointer<Home::ChoicePicker> picker = game_picker;
        PictureBehind(picker, paused, [picker](const QImage& frame, const QRectF& where) {
            if (picker) {
                picker->SetGamePicture(frame, where);
            }
        });
    }
    connect(game_picker, &QObject::destroyed, this, [this] {
        const bool other_open = (backlog_overlay != nullptr && backlog_overlay->isVisible())
#ifndef READER_NO_EXPLAIN
                                || (explain_overlay != nullptr && explain_overlay->isVisible())
#endif
                               ;
        if (!game_picker_replacing && !other_open && pages->currentWidget() == screen) {
            ReaderUi::ProgramPaused(false);
            screen->setFocus();
        }
    });
}

void MainWindow::FitPicker() {
    if (game_picker == nullptr || !game_picker->isVisible() || game_picker->size() == screen->size()) {
        return;
    }
    Home::SectionMenu* menu = GameMenuUp();
    game_picker->SetColours(menu != nullptr ? MenuColours() : OverlayColours());
    game_picker->setGeometry(screen->rect());
    // The game stands still and draws nothing in the new size: its picture as large as fits.
    QRectF where(QPointF(), menu_picture_where.size().scaled(QSizeF(screen->size()), Qt::KeepAspectRatio));
    where.moveCenter(QRectF(screen->rect()).center());
    game_picker->SetGamePicture(menu_picture, where);
    if (menu != nullptr) {
        menu->Refresh(GameMenu());
    }
}

void MainWindow::OnceGameGoesOn(std::function<void()> then) {
    if (game_picker == nullptr) {
        QTimer::singleShot(0, this, std::move(then));
        return;
    }
    // The picker's own handler, which has the game go on, was connected before this one.
    connect(game_picker, &QObject::destroyed, this, [this, then = std::move(then)] { QTimer::singleShot(0, this, then); });
}

Home::SectionMenu* MainWindow::GameMenuUp() const {
    auto* menu = dynamic_cast<Home::SectionMenu*>(game_picker.data());
    return menu != nullptr && menu->isVisible() ? menu : nullptr;
}

Home::ChoicePicker::Colours MainWindow::MenuColours() const {
    // A little larger on the Deck's small screen.
    const double larger = X11::Gamescope() ? 1.11 : 1.0;
    return home->ShelfThemeColours(qRound(width() * larger), qRound(height() * larger));
}

void MainWindow::ShowGameMenu(const QString& section, const QString& row) {
    if (Home::SectionMenu* menu = GameMenuUp()) {
        menu->SetSections(GameMenu(), section, row);
        return;
    }
    ShowPicker([&] { return Home::SectionMenu::Open(screen, MenuColours(), GameMenu(), section, row); });
}

void MainWindow::OpenMenuList(const QString& title, const QStringList& labels, int now, std::function<void(int)> picked, const QString& note) {
    if (GameMenuUp() == nullptr) {
        ShowGameMenu({}, {});
    }
    if (Home::SectionMenu* menu = GameMenuUp()) {
        menu->ShowList(title, labels, now, picked, note);
    }
}

void MainWindow::AskInMenu(const QString& title, const QString& yes, const QString& note, std::function<void()> then, std::function<void()> back) {
    OpenMenuList(title, {QStringLiteral("Cancel"), yes}, 0,
                 [this, then = std::move(then), back = std::move(back)](int index) {
                     if (index == 1) {
                         then();
                     } else if (back) {
                         back();
                     } else {
                         OpenMenu();
                     }
                 },
                 note);
}

void MainWindow::OpenStatePicker(bool load, int at) {
    if (current == nullptr) {
        return;
    }
    QStringList labels{QStringLiteral("‹ Game")};
    std::vector<std::function<void()>> actions{[this] { OpenMenu(); }};
    int now = 1;
    const int count = StateSlots(*current->core.info);
    for (int slot = 1; slot <= count; ++slot) {
        const std::optional<CoreSession::StateSlot> info = current->session->StateInfo(slot);
        if (load && info && !info->exists) {
            continue;
        }
        QString text = QStringLiteral("Slot %1").arg(slot);
        QString saved;
        if (info && info->exists) {
            saved = QDateTime::fromMSecsSinceEpoch(info->saved_ms).toString(QStringLiteral("yyyy/MM/dd HH:mm"));
            text += QStringLiteral("  ·  ") + saved;
        } else if (info) {
            text += QStringLiteral("  ·  Empty");
        }
        if (slot == state_slot) {
            text += load ? QStringLiteral("  ·  Quick load") : QStringLiteral("  ·  Quick save");
        }
        if (slot == at) {
            now = static_cast<int>(labels.size());
        }
        labels.append(text);
        // Loading leaves the place the game is at, and a used slot loses what was in it.
        const bool used = !info || info->exists;
        actions.push_back([this, slot, load, used, saved] {
            const auto back = [this, slot, load] { OpenStatePicker(load, slot); };
            if (load) {
                AskInMenu(QStringLiteral("Load slot %1?").arg(slot), QStringLiteral("Load state"),
                          saved.isEmpty() ? QStringLiteral("Any unsaved progress will be lost.")
                                          : QStringLiteral("This will load the save from %1. Any unsaved progress will be lost.").arg(saved),
                          [this, slot] { LoadStateFrom(slot); }, back);
            } else if (used) {
                AskInMenu(QStringLiteral("Save over slot %1?").arg(slot), QStringLiteral("Save state"),
                          saved.isEmpty() ? QStringLiteral("The save in this slot will be replaced.")
                                          : QStringLiteral("The save from %1 will be replaced.").arg(saved),
                          [this, slot] { SaveStateTo(slot); }, back);
            } else {
                SaveStateTo(slot);
            }
        });
    }
    OpenMenuList(load ? QStringLiteral("Load state") : QStringLiteral("Save state"), labels, now, [actions = std::move(actions)](int index) {
        if (index >= 0 && index < static_cast<int>(actions.size())) {
            actions[index]();
        }
    });
}

void MainWindow::OpenReadingMenu() {
    if (current == nullptr) {
        return;
    }
    const QString reading = QStringLiteral("Reading");
    Home::SectionMenu* menu = GameMenuUp();
    if (!ReadingMode() || (menu != nullptr && !menu->Leaving() && !menu->InList() && menu->Section() == reading)) {
        OpenMenu(); // nothing is read, or the same key closes it
        return;
    }
    if (ReaderUi::LookupFlow* popup = OpenPopup(); popup != nullptr) {
        popup->Close();
    }
    ShowGameMenu(reading, {});
}

void MainWindow::OpenMenu(const QString& at) {
    // Open: the same key closes it. One fading out was taken or left: what a row did opens the
    // menu again here.
    if (game_picker != nullptr && game_picker->isVisible() && !game_picker->Leaving()) {
        CloseGamePicker();
        ReaderUi::ProgramPaused(false);
        screen->setFocus();
        return;
    }
    if (current == nullptr) {
        return;
    }
    // The popup is a window above the game and would cover the menu.
    if (ReaderUi::LookupFlow* popup = OpenPopup(); popup != nullptr) {
        popup->Close();
    }
    ShowGameMenu({}, at);
}

std::vector<Home::MenuSection> MainWindow::GameMenu() {
    std::vector<Home::MenuSection> sections;
    if (current == nullptr) {
        return sections;
    }
    const auto section = [&](const char* name) { sections.push_back({QString::fromUtf8(name), {}}); };
    const auto add = [&](const QString& label, std::function<void()> fn) {
        sections.back().rows.push_back({label, {}, false, std::move(fn)});
    };
    // A row that opens a list in the menu.
    const auto add_list = [&](const QString& label, std::function<void()> fn) {
        sections.back().rows.push_back({label, {}, true, std::move(fn)});
    };
    const auto add_switch = [&](const QString& label, bool on, std::function<void()> fn) {
        sections.back().rows.push_back({label, on ? QStringLiteral("ON") : QStringLiteral("OFF"), false, std::move(fn)});
    };
    // A row that opens the settings pages over the game: leaving them opens this menu again at
    // that row (ShowSettingsPages).
    const auto add_page = [&](const QString& label, std::function<void()> fn) {
        add(label, [this, label, fn = std::move(fn)] {
            menu_return_row = label;
            fn();
        });
    };
    const auto trigger_reader = [](const char* name) {
        if (QMenu* reader = ReaderUi::Menu()) {
            if (auto* act = reader->findChild<QAction*>(QString::fromLatin1(name))) {
                act->trigger();
            }
        }
    };
    // What the running core cannot do, and what does not apply to this game, is not offered.
    const uint32_t features = current->session->Features();
    const reader_core_info& info = *current->core.info;
    const bool reading = ReadingMode();

    section("Game");
    add(QStringLiteral("Resume"), [] {});
    if (reading) {
        add(QStringLiteral("Backlog"), [this] { OpenBacklogOverlay(); });
    }
    if (CanFastForward()) {
        add_switch(QStringLiteral("Fast forward"), fast_forward, [this] {
            SetFastForward(!fast_forward);
            OpenMenu();
        });
    }
#ifdef READER_ROADMAP_FEATURES
    // Only while the line on the screen was read before: there is read text to run through.
    if (ReaderUi::ReaderController* controller = ReaderUi::GameController();
        reading && controller != nullptr && controller->LineReadBefore()) {
        add(QStringLiteral("Skip to unread text"), [this] {
            OnceGameGoesOn([] {
                if (ReaderUi::ReaderController* controller = ReaderUi::GameController()) {
                    controller->SkipToUnread();
                }
            });
        });
    }
#endif
    if ((features & READER_CORE_HAS_STATES) != 0) {
        add_list(QStringLiteral("Save state"), [this] { OpenStatePicker(false); });
        add_list(QStringLiteral("Load state"), [this] { OpenStatePicker(true); });
    }
    if ((features & READER_CORE_HAS_DISCS) != 0) {
        add_list(QStringLiteral("Change disc"), [this] { OpenDiscPicker(); });
    }
    // The game's playthrough guide where it stands: VN Guide's, or, where the device knows
    // Furochibi's service, the one there, ticked in its list (guide_window.h).
    if (reading && !GuideEntry().isEmpty()) {
        add_list(QStringLiteral("Guide"), [this] { OpenGuideMenu(); });
    } else if (reading) {
        if (HasGuide()) {
            const bool shown = guide_overlay != nullptr && guide_overlay->Shown();
            add_switch(QStringLiteral("Show guide step"), shown, [this] { ToggleGuide(); });
        }
        if (!Home::Services::Of(QStringLiteral("furochibi")).isEmpty()) {
            add(QStringLiteral("All guide steps…"), [this] { OpenGuideSteps(); });
        }
    }

    if (reading) {
        section("Reading");
#ifndef READER_NO_EXPLAIN
        add(QStringLiteral("Explain line"), [trigger_reader] { trigger_reader("reader_explain"); });
#endif
        const bool scripted = PlayingHasScript();
        const Lines::Sources sources = playing_id.isEmpty() ? Lines::Sources{} : Lines::Load(SharedFolder());
        const Lines::CoreGame* read = playing_id.isEmpty() ? nullptr : Lines::GameOf(sources, playing_id);
        const bool ocr_on = read != nullptr && read->on;
        if (ocr_on && std::any_of(read->more.cbegin(), read->more.cend(), [](const Lines::Box& box) { return box.ask; })) {
            add(QStringLiteral("Read text now"), [this] { ReadAskedBoxes(); });
        }
        add(QStringLiteral("Add sentence card"), [trigger_reader] { trigger_reader("reader_sentence_card"); });
        add(QStringLiteral("Undo last card"), [trigger_reader] { trigger_reader("reader_undo_card"); });
        // The newest line read since the game started, counted or taken out of the statistics as
        // the backlog's Counted does (ReaderSession::SetLineCounted keeps the tracker and `seen` right).
        auto& reader = ReaderUi::ReaderSession::Instance();
        if (const std::optional<ReaderApp::PresentedLine>& last = reader.Current(); last && last->backlog_id > 0) {
            std::optional<ReaderApp::BacklogEntry> entry;
            try {
                entry = reader.Database().LineById(last->backlog_id);
            } catch (...) {
            }
            if (entry) {
                const qint64 id = entry->id;
                const bool counted = entry->counted;
                add(counted ? QStringLiteral("Uncount last line") : QStringLiteral("Count last line"), [this, id, counted] {
                    ReaderUi::ReaderSession::Instance().SetLineCountedLater(
                        id, !counted, this, [counted](std::optional<bool> changed) { ReaderUi::Notify(LineCountedSaid(changed, !counted)); });
                });
            }
        }
        // Read by OCR from the core's own picture (core_ocr.h). A game no script reads: the game's
        // own switch, and where its text is. A game a script reads: only its text areas, for what
        // the script does not read, set in the same step; they are read once they are kept.
        if (!scripted && !playing_id.isEmpty()) {
            add_switch(QStringLiteral("Use OCR for this game"), ocr_on, [this, ocr_on] {
                SetCoreOcrOn(!ocr_on);
                if (ocr_on) {
                    OpenMenu(); // switching it on asks for the text area itself
                }
            });
            if (const std::optional<OcrEngines::Engine> engine = ocr_download == nullptr ? EngineToGet() : std::nullopt) {
                sections.back().rows.push_back({QStringLiteral("Download %1…").arg(engine->name),
                                                QStringLiteral("%1 MB").arg(std::max<qint64>(1, engine->Size() / 1000000)), false,
                                                [this] { GetOcrEngine(); }});
            }
        }
        if (scripted || ocr_on) {
            // Not before the menu has closed and let the game go on: the area step stops it itself.
            add(QStringLiteral("Set OCR text area…"), [this] { QTimer::singleShot(0, this, [this] { AskCoreArea(); }); });
        }
        // The session's figures in the corner over the game, the same switch as the setting.
        const bool stats_shown = reader.Settings().SessionHud();
        add_switch(QStringLiteral("Show stats"), stats_shown, [this, stats_shown] {
            auto& session = ReaderUi::ReaderSession::Instance();
            session.Settings().SetValue(ReaderApp::ReaderSettings::KeySessionHud, !stats_shown);
            session.Settings().Sync();
            session.OnSettingsChanged();
            OpenMenu();
        });
        add(QStringLiteral("Full statistics"), [trigger_reader] { trigger_reader("reader_statistics"); });
        // The page of the game's add-on's companion (addons.h), in the browser.
        if (const Addon* addon = PlayingCompanion()) {
            add(QStringLiteral("Open %1 companion").arg(addon->name), [this] {
                if (const Addon* now = PlayingCompanion()) {
                    QDesktopServices::openUrl(QUrl(now->url));
                }
            });
        }
        if (scripted) {
            add(QStringLiteral("Reload game script"), [trigger_reader] { trigger_reader("reader_reload_profile"); });
        }
    }

    // Not under gamescope, where a game always fills the screen and one window shows at a time.
    if (!X11::Gamescope()) {
        section("Window");
        add_switch(QStringLiteral("Full screen"), isFullScreen(), [this] {
            ToggleFullScreen();
            OpenMenu();
        });
        if (home->Sizing().CanFit()) {
            add(QStringLiteral("Fit window to game"), [this] { home->Sizing().Fit(); });
        }
        // The companion window beside the game (companion_window.h): its backlog, cards and figures.
        if (reading && !playing_id.isEmpty() && (!companion_on || companion_core)) {
            add(companion_core ? QStringLiteral("Close companion") : QStringLiteral("Open companion"), [this] { OpenCoreCompanion(); });
        }
    }

    section("Settings");
    // This game's own settings: the Consoles page at its console and game.
    if (!playing_id.isEmpty()) {
        add_page(QStringLiteral("Game settings"), [this] {
            if (current == nullptr) {
                return;
            }
            const QString key = QString::fromUtf8(current->core.info->key);
            ShowSettingsPages();
            home->ShowGameSettings(key, playing_id);
        });
    }
    if (reading) {
        add_page(QStringLiteral("Popup"), [this] {
            ShowSettingsPages();
            home->ShowSettingsSection(QStringLiteral("Popup"));
        });
        // The Anki setup (anki_box.h) over the Anki settings page; putting it away goes back to the game.
        add_page(QStringLiteral("Anki"), [this] {
            ShowSettingsPages();
            home->ShowSettingsSection(QStringLiteral("Anki"));
            OpenAnkiFromMenu(10);
        });
        add_page(QStringLiteral("Dictionaries"), [this] {
            ShowSettingsPages();
            home->ShowDictionaries();
        });
    }
    add_page(QStringLiteral("More settings"), [this] { ShowSettingsPages(); });
    if (PortCount(info) > 1 || !Devices(info).isEmpty()) {
        add_list(QStringLiteral("Controllers"), [this] { OpenPortPicker(); });
    }

    section("Quit");
    const bool resumes = (features & READER_CORE_HAS_STATES) != 0 && ResumeOn();
    const bool asks = resumes && ResumeAsks();
    const QString lost = QStringLiteral("Any unsaved game progress will be lost.");
    const QString note = resumes ? QStringLiteral("You will continue from here next time.") : lost;
    if (asks) {
        add(QStringLiteral("Save state and quit"), [this] { QuitKeepingPlace([this] { EndGame(); }); });
        add_list(QStringLiteral("Quit without saving"), [this, lost] {
            AskInMenu(QStringLiteral("Quit without saving?"), QStringLiteral("Quit without saving"), lost, [this] {
                resume_declined = true;
                EndGame();
            });
        });
    } else {
        add_list(QStringLiteral("Quit game"), [this, note] {
            AskInMenu(QStringLiteral("Quit game?"), QStringLiteral("Quit game"), note, [this] { EndGame(); });
        });
    }
    if (resumes) {
        add_list(QStringLiteral("Start from the beginning"), [this] {
            AskInMenu(QStringLiteral("Start from the beginning?"), QStringLiteral("Start from the beginning"),
                      QStringLiteral("The game restarts. Your saves are kept."), [this] { StartOver(); });
        });
    }
    // Out of the program altogether, the game stopped as on closing the window (its last save
    // sent): where a front end such as EmulationStation started the game, the way back to it
    // from the controller.
    // An edition that runs the machine has its ways out in the library.
    if (TheEdition().power.isEmpty()) {
        add_list(QStringLiteral("Quit Furoshiki"), [this, asks, note] {
            qInfo("quitting: Quit Furoshiki in the Game menu");
            const QString title = QStringLiteral("Quit Furoshiki?");
            if (!asks) {
                AskInMenu(title, QStringLiteral("Quit Furoshiki"), note, [this] { close(); });
                return;
            }
            OpenMenuList(title, QuitChoices(), 0, [this](int index) { index > 0 ? QuitAs(index) : OpenMenu(); });
        });
    }
    return sections;
}

QStringList MainWindow::QuitChoices() {
    return {QStringLiteral("Cancel"), QStringLiteral("Save state and quit"), QStringLiteral("Quit without saving")};
}

void MainWindow::QuitAs(int choice) {
    if (choice == 1) {
        QuitKeepingPlace([this] {
            quit_answered = true;
            close();
        });
    } else if (choice == 2) {
        resume_declined = true;
        quit_answered = true;
        close();
    }
}

bool MainWindow::CanFastForward() const {
    if (current == nullptr || current->core.info == nullptr) {
        return false;
    }
    const reader_core_info& info = *current->core.info;
    for (uint32_t i = 0; i < info.setting_count; ++i) {
        if (info.settings[i].key != nullptr && qstrcmp(info.settings[i].key, READER_CORE_SETTING_SPEED) == 0) {
            return true;
        }
    }
    return false;
}

void MainWindow::NormalSpeed() {
    // The core keeps its speed from one game to the next.
    Reader::Emu::SetFast(false);
    if (std::exchange(fast_forward, false) && current != nullptr && current->session) {
        current->session->ApplySettings({{READER_CORE_SETTING_SPEED, "100"}});
    }
}

void MainWindow::SetFastForward(bool on) {
    if (current == nullptr || !CanFastForward()) {
        fast_forward = false;
        Reader::Emu::SetFast(false);
        return;
    }
    fast_forward = on;
    Reader::Emu::SetFast(on);
    // 0: as fast as it goes; the console's own speed again at 100.
    current->session->ApplySettings({{READER_CORE_SETTING_SPEED, on ? "0" : "100"}});
    ReaderUi::Notify(on ? QStringLiteral("Fast forward") : QStringLiteral("Normal speed"));
}

bool MainWindow::ResumeOn() const {
    // A game opened at a card's scene leaves the place kept before alone.
    return !playing_scene && QSettings().value(QStringLiteral("resume/on"), true).toBool();
}

QString MainWindow::ResumeNote() const {
    return console_folder + QStringLiteral("/states/resume/%1.json").arg(playing_id);
}

QString MainWindow::PlayingDisc() const {
    // The next start is with the disc that was in (ResumeNote::KeptDiscKey), and its state is that disc's.
    // A floppy game starts from its first disk, whichever is in the second drive.
    if (current != nullptr && !StartsWithKeptDisc(QString::fromUtf8(current->core.info->key))) {
        return playing;
    }
    const int32_t in = current != nullptr && current->session ? current->session->DiscCurrent() : -1;
    return in >= 0 && in < playing_discs.size() ? playing_discs[in] : playing;
}

std::vector<Saves::SaveSpot> MainWindow::SaveSpots() const {
    std::vector<Saves::SaveSpot> spots;
    if (current == nullptr || !current->session || playing_id.isEmpty()) {
        return spots;
    }
    for (const CoreSession::SaveLocation& location : current->session->SaveLocations(playing_id.toStdString())) {
        Saves::SaveSpot spot;
        spot.kind = static_cast<int>(location.kind);
        spot.label = location.label;
        spot.path = std::filesystem::path(QString::fromStdString(location.path).toStdU16String());
        spots.push_back(std::move(spot));
    }
    return spots;
}

void MainWindow::GrabStatePicture(int slot, int size) {
    // Into a file beside the slot's picture: the old picture stays until the state this one
    // belongs to is written (PictureDone), and stays for good when it is not.
    const QString picture = StatePicture(slot);
    const auto file = std::make_shared<Home::StatePictureFile>(picture, picture + QStringLiteral(".new-%1").arg(++picture_request));
    staged_pictures[slot].append(file);
    const auto grabbed = [file, size](const uint8_t* rgba, uint32_t width, uint32_t height, uint32_t stride) {
        if (rgba != nullptr && width != 0 && height != 0) {
            // Without the alpha: a console may leave it at 0 (the PSP does), and the picture would be clear.
            const QImage image = QImage(rgba, static_cast<int>(width), static_cast<int>(height), static_cast<int>(stride),
                                        QImage::Format_RGBA8888)
                                     .convertToFormat(QImage::Format_RGB32)
                                     .scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            QDir().mkpath(QFileInfo(file->Staged()).path());
            image.save(file->Staged(), "PNG");
        }
        file->Grabbed();
    };
    if (!current->session->Grab(READER_CORE_GRAB_PICTURE, grabbed)) {
        file->Grabbed();
    }
}

void MainWindow::PictureDone(int slot, bool saved) {
    auto& waiting = staged_pictures[slot];
    if (!waiting.isEmpty()) {
        waiting.takeFirst()->StateDone(saved);
    }
}

bool MainWindow::SaveResume(int wait_ms) {
    resume_why.clear();
    if (current == nullptr || !current->session || !current->session->Running() || playing_id.isEmpty() ||
        (current->session->Features() & READER_CORE_HAS_STATES) == 0 || !ResumeOn()) {
        return false;
    }
    // The note and the picture of the place kept before stay until this state is written: a
    // save that fails leaves the old state in the slot, and they still describe it.
    GrabStatePicture(ResumeSlot, 512);
    // The core writes it on its own thread and says when: waited for, `wait_ms` at most.
    QEventLoop wait;
    bool done = false, written = false;
    resume_saved = [&](bool ok) {
        written = ok;
        done = true;
        wait.quit();
    };
    if (!current->session->SaveState(ResumeSlot)) {
        resume_saved = nullptr;
        PictureDone(ResumeSlot, false);
        resume_why = QStringLiteral("not supported right now");
        return false;
    }
    QTimer::singleShot(wait_ms, &wait, &QEventLoop::quit);
    if (!done) {
        wait.exec(QEventLoop::ExcludeUserInputEvents);
    }
    resume_saved = nullptr;
    if (!done) {
        resume_why = QStringLiteral("timed out");
        qInfo("resume: the core did not answer in time, no resume state kept");
    }
    return written;
}

void MainWindow::QuitKeepingPlace(std::function<void()> quit) {
    // Asked for by name ("Save state and quit"), so the game is not closed until the state is
    // written; a slow core is given longer than a stop that was not asked about.
    if (SaveResume(10000)) {
        resume_kept = true;
        quit();
        return;
    }
    if (current == nullptr || !current->session || !current->session->Running()) {
        quit();
        return;
    }
    OpenPickerOverlay(QStringLiteral("Couldn't save the state"),
                      {QStringLiteral("Try again"), QStringLiteral("Quit without saving"), QStringLiteral("Cancel")}, 0,
                      [this, quit](int idx) {
                          if (idx == 0) {
                              QTimer::singleShot(0, this, [this, quit] { QuitKeepingPlace(quit); });
                          } else if (idx == 1) {
                              resume_declined = true;
                              quit();
                          }
                      },
                      resume_why.isEmpty() ? QStringLiteral("The game is still running.")
                                           : QStringLiteral("The game is still running (%1).").arg(resume_why));
}

void MainWindow::LoadChosenState() {
    if (current == nullptr || chosen_slot < 0) {
        return;
    }
    // The file the Saves page listed must be the one the core has in that slot for the game
    // that is running: another revision of the game (a PS2 disc's other checksum) or another
    // game of the same file name has its own, and loading it here could hang the game.
    if (chosen_saved > 0) {
        const std::optional<CoreSession::StateSlot> slot = current->session->StateInfo(chosen_slot);
        if (slot && (!slot->exists || std::abs(slot->saved_ms - chosen_saved) > 2000)) {
            qInfo("state %d: the file chosen is not this game's slot (%lld, the core's %lld)", chosen_slot,
                  static_cast<long long>(chosen_saved), static_cast<long long>(slot->exists ? slot->saved_ms : 0));
            chosen_slot = -1;
            chosen_saved = 0;
            ReaderUi::Notify(QStringLiteral("Couldn't load that state: it was saved on a different version of the game"));
            return;
        }
    }
    if (chosen_slot == Scenes::Slot) {
        if (!current->session->LoadState(chosen_slot)) {
            chosen_slot = -1;
            ReaderUi::Notify(QStringLiteral("Couldn't open the scene"));
        }
    } else if (chosen_slot == ResumeSlot) {
        ReaderUi::ReaderSession::Instance().ExpectState(ReaderUi::ReaderSession::ChoicePlace{static_cast<int>(ChoiceMap::Came::Started), 0});
        if (!current->session->LoadState(chosen_slot)) {
            chosen_slot = -1;
            ReaderUi::ReaderSession::Instance().ExpectState({});
            ReaderUi::Notify(QStringLiteral("Couldn't load the resume state"));
        }
    } else {
        LoadStateFrom(chosen_slot);
    }
}

void MainWindow::StopGame() {
    NotePlayEnd();
    pc_face_click.Reset();
    choice_saving = {};
    place_left.clear();
    place_saving = {};
    place_loading.clear();
    slot_pending = -1;
    chosen_slot = -1;
    chosen_saved = 0;
    bool kept = false;
    if (std::exchange(resume_declined, false)) {
        // Quit without saving: no place is kept, an older one neither.
        resume_kept = false;
        if (!playing_id.isEmpty()) {
            QFile::remove(ResumeNote());
            QFile::remove(StatePicture(ResumeSlot));
            qInfo("resume: quit without saving, no resume state kept");
        }
    } else if (std::exchange(resume_kept, false)) {
        kept = true; // written before the stop was allowed (QuitKeepingPlace)
    } else {
        kept = SaveResume();
    }
    const std::vector<Saves::SaveSpot> spots = kept ? SaveSpots() : std::vector<Saves::SaveSpot>();
    const QString disc = PlayingDisc();
    current->session->Stop();
    if (kept) {
        // Written once the game has stopped, with its saves as the stop left them: a save that
        // changes after this (save sync, another program) means the state is no longer the
        // newest. It says where those saves are, so that the shelf can look without the core.
        if (!Home::ResumeNote::Write(ResumeNote(), disc, Saves::NewestSave(spots), spots)) {
            qInfo("resume: the note could not be written, the state is not offered by itself");
        }
    }
    // Pictures whose state was never answered for are not of any state.
    for (const auto& waiting : std::as_const(staged_pictures)) {
        for (const auto& file : waiting) {
            file->StateDone(false);
        }
    }
    staged_pictures.clear();
}

void MainWindow::AdoptOldStates(const QString& key, const QString& id, const QString& path) {
    if (id.isEmpty() || path.isEmpty()) {
        return;
    }
    // States written before their names had the game's ID are named after the game's file
    // alone. They are this game's only when no other game of the console has a file of that
    // name; with several, they stay as they are and the Saves page lists them without a game.
    const QString name = QFileInfo(path).fileName();
    const auto found = own_games.find(key);
    if (found != own_games.end()) {
        for (const OwnGame& game : found->second) {
            if (QFileInfo(game.path).fileName() == name && QDir::cleanPath(game.path) != QDir::cleanPath(path)) {
                return;
            }
        }
    }
    const QString states = ProgramFolder() + QStringLiteral("/consoles/") + key + QStringLiteral("/states");
    const int renamed = Saves::AdoptOldStates(std::filesystem::path(states.toStdU16String()), name.toStdString(), id.toStdString());
    if (renamed > 0) {
        qInfo("states: %d of %s renamed to carry its ID %s", renamed, qPrintable(name), qPrintable(id));
    }
}

bool MainWindow::ResumeAsks() const {
    // A test run (the development channel) is not asked: it saves and goes on by itself, as
    // before, unless the test is of the questions themselves.
    return ResumeOn() &&
           (qEnvironmentVariableIsEmpty("READER_DESKTOP_CONTROL") || !qEnvironmentVariableIsEmpty("READER_RESUME_ASK"));
}

qint64 MainWindow::ResumeReady() const {
    if (current == nullptr || !current->session || !current->session->Running() || playing_id.isEmpty() ||
        (current->session->Features() & READER_CORE_HAS_STATES) == 0 || !ResumeOn()) {
        return 0;
    }
    const Home::ResumeNote::Note note = Home::ResumeNote::Read(ResumeNote());
    const std::optional<CoreSession::StateSlot> slot = current->session->StateInfo(ResumeSlot);
    Saves::ResumeFacts facts = Home::ResumeNote::Facts(note, SaveSpots());
    facts.game_path = playing.toStdString();
    facts.state = slot && slot->exists;
    // The one rule, which the shelf's marks use too (Saves::DecideResume).
    switch (Saves::DecideResume(facts)) {
    case Saves::Resume::Offer:
        return std::max<qint64>(1, note.saved_ms);
    case Saves::Resume::Manual:
        qInfo("resume: a state is kept but is not offered (%s), starting as usual",
              !note.found ? "no note of it" : note.path != playing ? "it is another file's" : "the game's saves changed since");
        return 0;
    case Saves::Resume::None:
        break;
    }
    return 0;
}

void MainWindow::OfferScriptNote() {
    if (script_note.isEmpty() || current == nullptr) {
        return;
    }
    ReaderUi::Notify(QStringLiteral("Playing without the game script. ") + script_note);
    script_note.clear();
}

void MainWindow::OfferResume() {
    const qint64 saved = ResumeReady();
    if (saved == 0) {
        OfferScriptNote();
        return;
    }
    if (!ResumeAsks()) {
        LoadResume();
        OfferScriptNote();
        return;
    }
    // Ask whether to continue from the saved resume state. If declined, keep the saved state on
    // disk until the next quit overwrites or clears it.
    OpenPickerOverlay(QStringLiteral("Continue from saved state?"),
                      {QStringLiteral("Continue"), QStringLiteral("Start from the beginning")}, 0,
                      [this, started = playing](int idx) {
                          if (idx == 0 && playing == started) {
                              LoadResume();
                          } else {
                              qInfo("resume: the saved state was not taken");
                          }
                          if (playing == started) {
                              OfferScriptNote();
                          }
                      },
                      saved > 1 ? QStringLiteral("Saved %1").arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(saved), QLocale::ShortFormat))
                                : QString());
}

void MainWindow::LoadResume() {
    if (ResumeReady() == 0) {
        return;
    }
    // The note goes before the state is asked for: a state that stops the core is then not asked
    // for again at the next start. The next quit writes a new one.
    QFile::remove(ResumeNote());
    ReaderUi::ReaderSession::Instance().ExpectState(ReaderUi::ReaderSession::ChoicePlace{static_cast<int>(ChoiceMap::Came::Started), 0});
    if (!current->session->LoadState(ResumeSlot)) {
        ReaderUi::ReaderSession::Instance().ExpectState({});
        qInfo("resume: the core refused the state");
    }
}

void MainWindow::StartOver() {
    if (current == nullptr || !current->session || !current->session->Running()) {
        return;
    }
    // The game from its beginning: its resume state is given up, and none is made of this stop.
    QFile::remove(ResumeNote());
    QFile::remove(StatePicture(ResumeSlot));
    const QString path = playing, app = playing_app, chosen = playing_chosen;
    NotePlayEnd(); // the time played so far counts
    current->session->Stop();
    resume_skip = true;
    QString error;
    if (!Play(path, app, error)) {
        resume_skip = false;
        home->Notify(error);
        return;
    }
    playing_chosen = chosen; // still the entry it was started from, whichever disc is in
}

QString MainWindow::StatePicture(int slot) const {
    const QString game = playing_id.isEmpty() ? QFileInfo(playing).completeBaseName() : playing_id;
    return console_folder + QStringLiteral("/states/pictures/%1/%2.png").arg(game).arg(slot);
}

void MainWindow::SaveStateTo(int slot) {
    if (current == nullptr || !current->session->Running() || slot < 1 || slot > StateSlots(*current->core.info)) {
        return;
    }
    state_slot = slot;
    // Its picture first, from the frame the state will hold: the game's own size, made small.
    // It takes the slot's old picture's place only once the state is written (PictureDone).
    GrabStatePicture(slot, 256);
    const bool answers = (current->session->Features() & READER_CORE_HAS_STATES) != 0;
    const bool asked = current->session->SaveState(slot);
    if (!asked) {
        PictureDone(slot, false);
        ReaderUi::Notify(QStringLiteral("Couldn't save to slot %1").arg(slot));
    } else if (!answers) {
        // A core that does not say how the save went: the picture is taken a moment later, once
        // the grab has been written.
        QTimer::singleShot(1500, this, [this, slot] { PictureDone(slot, true); });
        ReaderUi::Notify(QStringLiteral("Saved to slot %1").arg(slot));
    }
}

static QString ScenesFolder() {
    return ProgramFolder() + QStringLiteral("/scenes");
}

static void TidyScenes() {
    QThreadPool::globalInstance()->start([folder = ScenesFolder()] { Scenes::Tidy(folder); });
}

QString MainWindow::KeepScene(const QString& line) {
    if (!ReaderUi::ReaderSession::Instance().Settings().AnkiScenes() || current == nullptr || !current->session ||
        !current->session->Running() || playing_id.isEmpty() || !scene_saving.id.isEmpty() ||
        (current->session->Features() & READER_CORE_HAS_STATES) == 0) {
        return {};
    }
    const QString key = QString::fromUtf8(current->core.info->key);
    if (!Scenes::Suits(key) || play_settings.Value(Home::AnkiSettings()[2], key, playing_id).value != QStringLiteral("1")) {
        return {};
    }
    Scenes::Clear(console_folder + QStringLiteral("/states"));
    const QString disc = PlayingDisc();
    scene_saving = {Scenes::NewId(), key, playing_app, playing_id, disc.isEmpty() ? playing : disc, {}, line, QDateTime::currentMSecsSinceEpoch()};
    scene_dropped = false;
    if (!current->session->SaveState(Scenes::Slot)) {
        scene_saving = {};
        ReaderUi::Notify(QStringLiteral("Couldn't save the scene for this card"));
        return {};
    }
    ListenForScenes();
    return Scenes::LinkOf(scene_saving.id);
}

void MainWindow::DropScene(const QString& link) {
    const QString id = Scenes::IdOf(link);
    if (!id.isEmpty() && id == scene_saving.id) {
        scene_dropped = true; // its state is still being written
    } else {
        Scenes::Drop(ScenesFolder(), id);
    }
}

void MainWindow::SceneSaved(bool written, const QString& why) {
    const Scenes::Scene scene = std::exchange(scene_saving, {});
    const QString states = console_folder + QStringLiteral("/states");
    if (scene.id.isEmpty() || scene_dropped) {
        Scenes::Clear(states);
        return;
    }
    const QString problem = written ? Scenes::Keep(ScenesFolder(), scene, states) : why;
    if (!written || !problem.isEmpty()) {
        Scenes::Clear(states);
        ReaderUi::Notify(QStringLiteral("Couldn't save the scene for this card") + (problem.isEmpty() ? QString() : QStringLiteral(": ") + problem));
        return;
    }
    TidyScenes();
}

bool MainWindow::ChoicesHaveStates() const {
    return current != nullptr && current->session && current->session->Running() && !playing_id.isEmpty() &&
           (current->session->Features() & READER_CORE_HAS_STATES) != 0 && Scenes::Suits(QString::fromUtf8(current->core.info->key));
}

Scenes::Scene MainWindow::SceneHere() const {
    const QString disc = PlayingDisc();
    return {Scenes::NewId(), QString::fromUtf8(current->core.info->key), playing_app, playing_id, disc.isEmpty() ? playing : disc, {}, {},
            QDateTime::currentMSecsSinceEpoch()};
}

void MainWindow::ChoiceShown(const ReaderApp::PresentedLine& presented) {
    if (!presented.line.IsChoice() || presented.answer_left || presented.backlog_id <= 0 || !ReaderUi::ReaderSession::Instance().Settings().ChoiceStates() || !ChoicesHaveStates()) {
        return;
    }
    // A moment later, once the whole list is up and the game waits at it: a list that comes up an
    // answer at a time is presented again with each.
    QTimer::singleShot(350, this, [this, line = presented.backlog_id] { KeepChoiceState(line); });
}

void MainWindow::KeepChoiceState(qint64 line) {
    const std::optional<ReaderApp::PresentedLine>& up = ReaderUi::ReaderSession::Instance().CurrentChoices();
    if (!up || up->backlog_id != line || !Reader::Engine::Instance().ChoiceShown() || !ChoicesHaveStates() || MenuOverGame() ||
        !choice_saving.id.isEmpty() || !place_saving.id.isEmpty()) {
        return;
    }
    choice_saving = SceneHere();
    choice_line = line;
    choice_clock.start();
    if (!current->session->SaveState(Scenes::ChoiceSlot)) {
        choice_saving = {};
        qInfo("choices: the core made no state");
    }
}

void MainWindow::BackToChoice(qint64 visit, const QString& state) {
    if (!ChoicesHaveStates() || !place_saving.id.isEmpty() || !choice_saving.id.isEmpty()) {
        ReaderUi::Notify(QStringLiteral("Couldn't go back to this choice"));
        return;
    }
    back_to = visit;
    back_state = state;
    place_saving = SceneHere();
    ReaderUi::ReaderSession::Instance().AskChoicePlace([this, id = place_saving.id](const ReaderUi::ReaderSession::ChoicePlace& place) {
        if (place_saving.id != id) {
            return;
        }
        place_saving.came = place.came;
        place_saving.origin = place.origin;
        if (!ChoicesHaveStates() || !current->session->SaveState(Scenes::PlaceSlot)) {
            ChoiceStateDone(true, Scenes::PlaceSlot, false, {});
        }
    });
}

void MainWindow::BackToPlace(const Scenes::Scene& place) {
    if (!ChoicesHaveStates() || place.game != playing_id || !place_loading.isEmpty()) {
        return;
    }
    place_loading = place.id;
    const QString states = console_folder + QStringLiteral("/states");
    QThreadPool::globalInstance()->start([this, place, states, started = playing] {
        const bool there = Scenes::Fetch(PlacesFolder(), place.id, states, Scenes::PlaceSlot);
        ReaderUi::PostToGui([this, place, there, started] {
            if (playing != started || !ChoicesHaveStates()) {
                place_loading.clear();
                return;
            }
            ReaderUi::ReaderSession::Instance().ExpectState(ReaderUi::ReaderSession::ChoicePlace{place.came, place.origin});
            if (!there || !current->session->LoadState(Scenes::PlaceSlot)) {
                ChoiceStateDone(false, Scenes::PlaceSlot, false, {});
            }
        });
    });
}

void MainWindow::ChoiceStateDone(bool saved, int slot, bool done, const QString& why) {
    const QString states = console_folder + QStringLiteral("/states");
    const auto clear = [states, slot] { QThreadPool::globalInstance()->start([states, slot] { Scenes::Clear(states, slot); }); };
    if (saved && slot == Scenes::ChoiceSlot) {
        qInfo("choices: a state %s after %lld ms%s", done ? "was made" : "was not made", static_cast<long long>(choice_clock.elapsed()),
              why.isEmpty() ? "" : qPrintable(QStringLiteral(": ") + why));
        if (!done) {
            choice_saving = {};
            clear();
            return;
        }
        QThreadPool::globalInstance()->start([this, scene = choice_saving, line = choice_line, states] {
            const QString problem = Scenes::Keep(ChoicesFolder(), scene, states, Scenes::ChoiceSlot);
            if (problem.isEmpty()) {
                try {
                    ReaderUi::ReaderSession::Instance().Database().SetChoiceState(line, scene.id);
                } catch (...) {
                }
            } else {
                Scenes::Clear(states, Scenes::ChoiceSlot);
                qInfo("choices: %s", qPrintable(problem));
            }
            ReaderUi::PostToGui([this] { choice_saving = {}; });
            Scenes::Tidy(ChoicesFolder(), Scenes::ChoiceLimit);
        });
        return;
    }
    if (saved) {
        // The place is kept: only now is it left.
        const Scenes::Scene place = std::exchange(place_saving, {});
        if (!done || !ChoicesHaveStates()) {
            clear();
            ReaderUi::Notify(QStringLiteral("Couldn't save your current place, so the game stays where it is"));
            return;
        }
        QThreadPool::globalInstance()->start([this, place, states, visit = back_to, state = back_state, started = playing] {
            const bool kept = Scenes::Keep(PlacesFolder(), place, states, Scenes::PlaceSlot).isEmpty();
            const bool there = kept && Scenes::Fetch(ChoicesFolder(), state, states, Scenes::ChoiceSlot);
            if (kept && !there) {
                Scenes::Drop(PlacesFolder(), place.id); // it was never left
            }
            ReaderUi::PostToGui([this, kept, there, visit, started, id = place.id] {
                if (playing != started || !ChoicesHaveStates()) {
                    if (there) {
                        QThreadPool::globalInstance()->start([id] { Scenes::Drop(PlacesFolder(), id); });
                    }
                    return;
                }
                if (!there) {
                    ReaderUi::Notify(kept ? QStringLiteral("Couldn't go back to this choice")
                                          : QStringLiteral("Couldn't save your current place, so the game stays where it is"));
                    return;
                }
                place_left = id;
                ReaderUi::ReaderSession::Instance().ExpectState(ReaderUi::ReaderSession::ChoicePlace{static_cast<int>(ChoiceMap::Came::Back), visit});
                if (!current->session->LoadState(Scenes::ChoiceSlot)) {
                    ChoiceStateDone(false, Scenes::ChoiceSlot, false, {});
                }
            });
            Scenes::Tidy(PlacesFolder(), Scenes::PlaceLimit);
        });
        return;
    }
    // Loaded, or not.
    clear();
    const QString place = slot == Scenes::PlaceSlot ? std::exchange(place_loading, {}) : QString();
    const QString left = slot == Scenes::ChoiceSlot ? std::exchange(place_left, {}) : QString();
    if (!done) {
        if (!left.isEmpty()) {
            QThreadPool::globalInstance()->start([left] { Scenes::Drop(PlacesFolder(), left); }); // it was never left
        }
        ReaderUi::ReaderSession::Instance().ExpectState({});
        ReaderUi::Notify((slot == Scenes::PlaceSlot ? QStringLiteral("Couldn't return to where you were") : QStringLiteral("Couldn't go back to this choice")) +
                         (why.isEmpty() ? QString() : QStringLiteral(": ") + why));
        return;
    }
    if (!place.isEmpty()) {
        QThreadPool::globalInstance()->start([place] { Scenes::Drop(PlacesFolder(), place); });
    }
    if (backlog_overlay != nullptr) {
        backlog_overlay->CloseAll();
    }
}

Home::ChoicesHost MainWindow::HostOfChoices() {
    if (!ChoicesHaveStates()) {
        return {};
    }
    Home::ChoicesHost host;
    host.states = ChoicesFolder();
    host.places = PlacesFolder();
    host.on = ReaderUi::ReaderSession::Instance().Settings().ChoiceStates();
    host.turn_on = [] { ReaderUi::ReaderSession::Instance().Settings().SetValue(ReaderApp::ReaderSettings::KeyChoiceStates, true); };
    host.back = [this](qint64 visit, const QString& state) { BackToChoice(visit, state); };
    host.to_place = [this](const Scenes::Scene& place) { BackToPlace(place); };
    return host;
}

void MainWindow::ListenForScenes() {
    if (std::exchange(scenes_heard, true)) {
        return;
    }
    Scenes::Register(true); // again at each start: the program may have been moved
    Scenes::Listen(this, [this](const QString& link) { OpenScene(link); });
}

void MainWindow::OpenScene(const QString& link) {
    setWindowState(windowState() & ~Qt::WindowMinimized);
    raise();
    activateWindow();
    // The question belongs to the page that shows: the game's, or Furoshiki's own, also with a game open behind it.
    const auto ask = [this](const QString& title, const QString& note, const QString& accept, bool can_cancel, std::function<void()> then) {
        if (pages->currentWidget() == screen) {
            OpenPickerOverlay(title, can_cancel ? QStringList{QStringLiteral("Cancel"), accept} : QStringList{accept}, 0,
                              [can_cancel, then = std::move(then)](int index) {
                                  if (index == (can_cancel ? 1 : 0) && then) {
                                      then();
                                  }
                              },
                              note);
            return;
        }
        Home::AskCard::Question question;
        question.title = title;
        question.body = note;
        question.accept = accept;
        if (!can_cancel) {
            question.cancel.clear();
        }
        question.careful = can_cancel;
        Home::AskCard::Open(home, question, [then = std::move(then)](const QString&) {
            if (then) {
                then();
            }
        });
    };
    const std::optional<Scenes::Scene> scene = Scenes::Find(ScenesFolder(), Scenes::IdOf(link));
    if (!scene) {
        const Scenes::Found found = Scenes::Look(ScenesFolder(), Scenes::IdOf(link));
        ask(found == Scenes::Found::Unknown ? QStringLiteral("Scene not found") : QStringLiteral("This scene was deleted"),
            found == Scenes::Found::Removed   ? QStringLiteral("Furoshiki keeps up to 5 GB of scenes and removes older ones first.")
            : found == Scenes::Found::Deleted ? QStringLiteral("The scene file was deleted outside Furoshiki.")
                                              : QStringLiteral("Scenes are only saved on the computer where the card was made."),
            QStringLiteral("OK"), false, {});
        return;
    }
    if (current == nullptr || !current->session || !current->session->Running()) {
        StartScene(*scene);
        return;
    }
    ask(QStringLiteral("Open this scene?"), QStringLiteral("The game you're playing will close."), QStringLiteral("Open scene"), true,
        [this, scene = *scene] { QTimer::singleShot(0, this, [this, scene] { StartScene(scene); }); });
}

void MainWindow::StartScene(const Scenes::Scene& scene) {
    QString path = scene.path, app = scene.app;
    if (!QFileInfo::exists(path)) {
        // The game was moved: where the library has it now.
        for (const Game& game : home->Listed().games) {
            if (game.id == scene.game && game.app == QStringLiteral("reader-home-") + scene.console) {
                path = game.path;
                app = game.app;
            }
        }
    }
    QString error;
    if (!Scenes::Fetch(ScenesFolder(), scene.id, ProgramFolder() + QStringLiteral("/consoles/") + scene.console + QStringLiteral("/states"))) {
        error = QStringLiteral("Couldn't open the scene");
    } else {
        resume_skip = true;
        slot_wanted = Scenes::Slot;
        slot_wanted_saved = 0; // the state's own name says which game and disc it is of
        if (Play(path, app, error)) {
            return;
        }
        resume_skip = false;
        slot_wanted = -1;
        slot_pending = -1;
    }
    current != nullptr && current->session && current->session->Running() ? ReaderUi::Notify(error) : home->Notify(error);
}

void MainWindow::LoadStateFrom(int slot) {
    if (current == nullptr || !current->session->Running() || slot < 1 || slot > StateSlots(*current->core.info)) {
        return;
    }
    state_slot = slot;
    if (!current->session->LoadState(slot) && (current->session->Features() & READER_CORE_HAS_STATES) == 0) {
        ReaderUi::Notify(QStringLiteral("Couldn't load slot %1").arg(slot));
    } else if ((current->session->Features() & READER_CORE_HAS_STATES) == 0) {
        ReaderUi::Notify(QStringLiteral("Loaded slot %1").arg(slot));
    }
}

void MainWindow::OpenDiscPicker() {
    if (current == nullptr) {
        return;
    }
    QStringList labels;
    std::vector<std::function<void()>> actions;
    const auto add = [&](const QString& label, std::function<void()> fn) {
        labels.append(label);
        actions.push_back(std::move(fn));
    };
    add(QStringLiteral("‹ Game"), [this] { OpenMenu(QStringLiteral("Change disc")); });
    CoreSession& session = *current->session;
    const int32_t now = session.DiscCurrent();
    int chosen = 1;
    for (uint32_t i = 0; i < session.DiscCount(); ++i) {
        const std::string label = session.DiscLabel(i);
        QString text = label.empty() ? QStringLiteral("Disc %1").arg(i + 1)
                                     : QStringLiteral("%1. %2").arg(i + 1).arg(QString::fromStdString(label));
        if (static_cast<int32_t>(i) == now) {
            text += QStringLiteral("  ·  Active");
            chosen = static_cast<int>(labels.size());
        }
        add(text, [this, i] {
            if (current != nullptr && !current->session->InsertDisc(static_cast<int32_t>(i))) {
                ReaderUi::Notify(QStringLiteral("Couldn't change disc"));
            } else if (i < static_cast<uint32_t>(playing_discs.size()) && current != nullptr &&
                       StartsWithKeptDisc(QString::fromUtf8(current->core.info->key))) {
                // Restore this disc on the next launch where the set allows it.
                QSettings().setValue(Home::ResumeNote::KeptDiscKey(playing_discs[i]), playing_discs[i]);
            }
        });
    }
    if (now >= 0) {
        add(QStringLiteral("Open disc tray"), [this] {
            if (current != nullptr) {
                current->session->InsertDisc(-1);
            }
        });
    }
    add(QStringLiteral("Choose disc file…"), [this] {
        if (current == nullptr) {
            return;
        }
        QStringList types;
        for (uint32_t i = 0; i < current->core.info->file_type_count; ++i) {
            types.append(QStringLiteral("*.") + QString::fromUtf8(current->core.info->file_types[i]));
        }
        ReaderUi::ProgramPaused(true);
        const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Choose disc file"), QFileInfo(playing).path(),
                                                          QStringLiteral("Discs (%1)").arg(types.join(QLatin1Char(' '))));
        ReaderUi::ProgramPaused(false);
        screen->setFocus();
        if (file.isEmpty() || current == nullptr) {
            return;
        }
        const int32_t index = current->session->AddDisc(QDir::toNativeSeparators(file).toStdString());
        if (index < 0 || !current->session->InsertDisc(index)) {
            ReaderUi::Notify(QStringLiteral("Couldn't insert disc"));
        }
    });
    OpenMenuList(QStringLiteral("Change disc"), labels, chosen, [actions = std::move(actions)](int index) {
        if (index >= 0 && index < static_cast<int>(actions.size())) {
            actions[index]();
        }
    });
}

void MainWindow::OpenPortPicker() {
    if (current == nullptr) {
        return;
    }
    const reader_core_info& info = *current->core.info;
    const QList<reader_core_device> devices = Devices(info);
    QStringList labels{QStringLiteral("‹ Settings")};
    std::vector<std::function<void()>> actions{[this] { OpenMenu(QStringLiteral("Controllers")); }};
    const uint32_t ports = std::min<uint32_t>(PortCount(info), MaxPorts);
    const QString key = QString::fromUtf8(info.key);
    for (uint32_t port = 0; port < ports; ++port) {
        // Who plays it: the keyboard (and the Steam Controller) with the first controller.
        QString who;
        if (port_pads[port] != nullptr) {
            who = QString::fromUtf8(SDL_GameControllerName(port_pads[port]));
        }
        if (port == 0) {
            who = who.isEmpty() ? QStringLiteral("Keyboard") : who + QStringLiteral(" + keyboard");
        }
        QString text = QStringLiteral("Port %1  ·  %2").arg(port + 1).arg(who.isEmpty() ? QStringLiteral("None") : who);
        // The kind of controller in it, where the port takes more than one.
        int fitting = 0;
        QString kind;
        const QString chosen = play_settings.Raw(QStringLiteral("ports.%1").arg(port + 1), key);
        for (const reader_core_device& device : devices) {
            if (((device.ports >> port) & 1) != 0) {
                if ((chosen.isEmpty() && fitting == 0) || (!chosen.isEmpty() && chosen.toUInt() == device.id)) {
                    kind = QString::fromUtf8(device.name);
                }
                ++fitting;
            }
        }
        if (fitting >= 2 && !kind.isEmpty()) {
            text += QStringLiteral("  ·  ") + kind;
        }
        labels.append(text);
        actions.push_back([this, port, fitting] {
            if (fitting >= 2) {
                OpenPortDevicePicker(port);
            } else {
                OpenPortPicker();
            }
        });
    }
    OpenMenuList(QStringLiteral("Controllers"), labels, labels.size() > 1 ? 1 : 0, [actions = std::move(actions)](int index) {
        if (index >= 0 && index < static_cast<int>(actions.size())) {
            actions[index]();
        }
    });
}

void MainWindow::OpenPortDevicePicker(uint32_t port) {
    if (current == nullptr) {
        return;
    }
    const reader_core_info& info = *current->core.info;
    const QString key = QString::fromUtf8(info.key);
    // The kind of controller in it, kept for its console (handed over at each start).
    const QString setting = QStringLiteral("ports.%1").arg(port + 1);
    const QString chosen = play_settings.Raw(setting, key);
    QStringList labels{QStringLiteral("‹ Controllers")};
    std::vector<std::function<void()>> actions{[this] { OpenPortPicker(); }};
    int now = 1;
    for (const reader_core_device& device : Devices(info)) {
        if (((device.ports >> port) & 1) == 0) {
            continue;
        }
        if ((chosen.isEmpty() && labels.size() == 1) || (!chosen.isEmpty() && chosen.toUInt() == device.id)) {
            now = static_cast<int>(labels.size());
        }
        labels.append(QString::fromUtf8(device.name));
        actions.push_back([this, port, setting, key, id = device.id] {
            play_settings.Set(setting, QString::number(id), key);
            play_settings.Save();
            if (current != nullptr && !current->session->SetPortDevice(port, id)) {
                ReaderUi::Notify(QStringLiteral("Port %1 takes effect on next launch").arg(port + 1));
            }
            OpenPortPicker();
        });
    }
    OpenMenuList(QStringLiteral("Port %1").arg(port + 1), labels, now, [actions = std::move(actions)](int index) {
        if (index >= 0 && index < static_cast<int>(actions.size())) {
            actions[index]();
        }
    });
}

void MainWindow::OpenPatchPicker(int row_now) {
    if (current == nullptr) {
        return;
    }
    const QString key = QString::fromUtf8(current->core.info->key);
    const QString game = playing_id;
    const uint32_t features = current->session->Features();
    QStringList labels{QStringLiteral("‹ Settings")};
    std::vector<std::function<void()>> actions{[this] { OpenMenu(); }};
    const auto open = [&](int now) {
        OpenMenuList(QStringLiteral("Patches and cheats"), labels, now, [actions = std::move(actions)](int index) {
            if (index >= 0 && index < static_cast<int>(actions.size())) {
                actions[index]();
            }
        });
    };
    if (game.isEmpty()) {
        labels.append(QStringLiteral("Game not identified yet"));
        actions.push_back([this] { OpenPatchPicker(); });
        open(0);
        return;
    }
    if ((features & READER_CORE_HAS_PATCHES) != 0) {
        const std::vector<CoreSession::Patch> patches = current->session->Patches(game.toStdString());
        // Turned on by name, one to a line; a game never set has the core's defaults.
        const QString setting = QString::fromLatin1(READER_CORE_SETTING_PATCHES);
        const bool set = play_settings.IsSet(setting, key, game);
        const QStringList on = play_settings.Raw(setting, key, game).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const CoreSession::Patch& patch : patches) {
            const QString name = QString::fromStdString(patch.name);
            const bool checked = set ? on.contains(name) : patch.on_by_default;
            labels.append(QStringLiteral("%1  ·  %2").arg(name, checked ? QStringLiteral("ON") : QStringLiteral("OFF")));
            const int row = static_cast<int>(labels.size()) - 1;
            actions.push_back([this, key, game, name, patches, setting, checked, row] {
                QStringList now;
                const bool was_set = play_settings.IsSet(setting, key, game);
                const QStringList before = play_settings.Raw(setting, key, game).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                for (const CoreSession::Patch& patch : patches) {
                    const QString other = QString::fromStdString(patch.name);
                    const bool other_on = other == name ? !checked : was_set ? before.contains(other) : patch.on_by_default;
                    if (other_on) {
                        now.append(other);
                    }
                }
                // Every patch off is still the game's own choice: a line nobody names.
                play_settings.Set(setting, now.isEmpty() ? QStringLiteral("-") : now.join(QLatin1Char('\n')), key, game);
                play_settings.Save();
                ApplyPlaySettings(game);
                ReaderUi::Notify(QStringLiteral("%1 %2").arg(name, !checked ? QStringLiteral("on") : QStringLiteral("off")));
                OpenPatchPicker(row);
            });
        }
        if (patches.empty()) {
            labels.append(QStringLiteral("No patches for this game"));
            actions.push_back([this] { OpenPatchPicker(); });
        }
    }
    if ((features & READER_CORE_HAS_CODES) != 0) {
        const int count = static_cast<int>(play_settings.Raw(QString::fromLatin1(READER_CORE_SETTING_CODES), key, game)
                                               .split(QLatin1Char('\n'), Qt::SkipEmptyParts)
                                               .size());
        labels.append(count > 0 ? QStringLiteral("Cheat codes…  ·  %1 lines").arg(count) : QStringLiteral("Cheat codes…"));
        actions.push_back([this] { EditCodes(); });
    }
    open(row_now > 0 && row_now < labels.size() ? row_now : labels.size() > 1 ? 1 : 0);
}

void MainWindow::EditCodes() {
    if (current == nullptr || playing_id.isEmpty()) {
        return;
    }
    const QString key = QString::fromUtf8(current->core.info->key);
    const QString setting = QString::fromLatin1(READER_CORE_SETTING_CODES);
    const QString game = playing_id;
    ReaderUi::ProgramPaused(true);
    bool ok = false;
    const QString codes = QInputDialog::getMultiLineText(
        this, QStringLiteral("Cheat codes"),
        QStringLiteral("Codes for %1, one per line:").arg(game),
        play_settings.Raw(setting, key, game), &ok);
    ReaderUi::ProgramPaused(false);
    screen->setFocus();
    if (!ok || current == nullptr) {
        return;
    }
    play_settings.Set(setting, codes.trimmed(), key, game);
    play_settings.Save();
    ApplyPlaySettings(game);
    ReaderUi::Notify(codes.trimmed().isEmpty() ? QStringLiteral("No cheat codes") : QStringLiteral("Cheat codes applied"));
}

void MainWindow::OpenSaveFolder() {
    if (current == nullptr) {
        return;
    }
    // The game's own folder where the core says it; else the console's saves folder.
    QString folder;
    if (!playing_id.isEmpty()) {
        for (const CoreSession::SaveLocation& location : current->session->SaveLocations(playing_id.toStdString())) {
            const QFileInfo info(QString::fromStdString(location.path));
            folder = info.isDir() ? info.filePath() : info.path();
            if (QFileInfo::exists(folder)) {
                break;
            }
        }
    }
    if (folder.isEmpty() || !QFileInfo::exists(folder)) {
        folder = console_folder + QStringLiteral("/saves");
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) {
        ReaderUi::Notify(QStringLiteral("Couldn't open the save folder. It is %1").arg(QDir::toNativeSeparators(folder)));
    }
}

void MainWindow::ToggleFullScreen() {
    isFullScreen() ? showNormal() : showFullScreen();
    QSettings().setValue(QStringLiteral("full_screen"), isFullScreen());
}

void MainWindow::ReleasePcFaceClick() {
    const auto flags = pc_face_click.Release();
    if (flags && current != nullptr && current->session && current->session->Running()) {
        current->session->Pointer(0, 0, *flags, pc_face_click.X(), pc_face_click.Y());
    }
}

bool MainWindow::PointerToGame(const QPointF& at, uint32_t flags) {
    if (current == nullptr || !current->session->Running() ||
        (current->session->Features() & READER_CORE_HAS_POINTER) == 0) {
        return false;
    }
    const uint32_t screens = PointerScreens(*current->core.info);
    const QPointF pixel = at * screen->devicePixelRatioF(); // the core's rectangles are in the window's pixels
    // Two screens: each where the core says; one: the picture.
    const auto rect_of = [this](uint32_t which) {
        CoreSession::Rect rect = current->session->ScreenRect(static_cast<int>(which));
        return rect.width <= 0 && which == 0 ? current->session->PictureRect() : rect;
    };
    for (uint32_t which = 0; which < 2; ++which) {
        const CoreSession::Rect rect = rect_of(which);
        if (((screens >> which) & 1) == 0 || rect.width <= 0 || rect.height <= 0) {
            continue;
        }
        const double x = (pixel.x() - rect.x) / rect.width, y = (pixel.y() - rect.y) / rect.height;
        if (x >= 0 && x <= 1 && y >= 0 && y <= 1) {
            pointer_screen = static_cast<int>(which);
            const uint32_t effective = which == 0 ? pc_face_click.OnPointer(static_cast<float>(x), static_cast<float>(y), flags) : flags;
            current->session->Pointer(which, 0, effective, static_cast<float>(x), static_cast<float>(y));
            return true;
        }
    }
    // Off the screens: a press there is not the game's; a finger let go (or moved without a
    // press) is told at the edge of the screen it was on, so that the game lets go too.
    if (flags == 0 && pointer_screen >= 0) {
        const CoreSession::Rect rect = rect_of(static_cast<uint32_t>(pointer_screen));
        if (rect.width > 0 && rect.height > 0) {
            const float cx = static_cast<float>(std::clamp((pixel.x() - rect.x) / rect.width, 0.0, 1.0));
            const float cy = static_cast<float>(std::clamp((pixel.y() - rect.y) / rect.height, 0.0, 1.0));
            const uint32_t effective = pointer_screen == 0 ? pc_face_click.OnPointer(cx, cy, 0) : 0u;
            current->session->Pointer(static_cast<uint32_t>(pointer_screen), 0, effective, cx, cy);
        }
    }
    return false;
}

bool MainWindow::ProgramCommand(const QString& name, const QStringList& parts,
                                const std::function<void(const QString&)>& reply) {
    if (name == QStringLiteral("quit")) {
        // quit: out of the program, as Quit Furoshiki in its menu (the game stopped first).
        qInfo("quitting: the control channel's quit");
        reply(QStringLiteral("OK"));
        QTimer::singleShot(0, this, [this] { close(); });
        return true;
    }
    if (name == QStringLiteral("page")) {
        // page WORD [ARGS]: a page script's word (pad-virtual, pad-virtual-axis 1 -32767, ...),
        // for a test driving a running game, where no script file is read.
        // Any other word is run as a line of a script file.
        if (!home->ScriptCommand(parts.value(1), parts.mid(2).join(QLatin1Char(' ')))) {
            home->RunScript({parts.mid(1).join(QLatin1Char(' '))});
        }
        reply(QStringLiteral("OK"));
        return true;
    }
#ifndef READER_NO_SAVE_SYNC
    if (name == QStringLiteral("sync")) {
        // sync: save sync's status and conflicts; sync check | all; sync resolve TITLE mine|theirs.
        const QString what = parts.value(1);
        if (what == QStringLiteral("check")) {
            SaveSync::Host::Check();
        } else if (what == QStringLiteral("all")) {
            SaveSync::Host::SyncAll();
        } else if (what == QStringLiteral("resolve")) {
            SaveSync::Host::Resolve(parts.value(2).toStdString(), parts.value(3) == QStringLiteral("mine"));
        }
        QStringList conflicts;
        for (const SaveSync::Host::Conflict& conflict : SaveSync::Host::Conflicts()) {
            conflicts.append(QString::fromStdString(conflict.title + " " + conflict.disc + ": " + conflict.message));
        }
        reply(QStringLiteral("OK %1 | %2 | conflicts: %3")
                  .arg(SaveSync::Host::Get().enabled ? QStringLiteral("on") : QStringLiteral("off"),
                       QString::fromStdString(SaveSync::Host::Status()).replace(QLatin1Char('\n'), QStringLiteral(" / ")),
                       conflicts.isEmpty() ? QStringLiteral("none") : conflicts.join(QStringLiteral(" / "))));
        return true;
    }
#endif
    if (name == QStringLiteral("read")) {
        // read WHAT: reading with the d-pad without a controller (ReadCommand says the words).
        reply(QStringLiteral("OK ") + ReadCommand(parts.value(1)));
        return true;
    }
    if (name == QStringLiteral("ocr")) {
        // The playing game read by OCR: ocr (what it does); ocr area X Y W H [X Y W H ask|always]...
        // (a first X of "-": no area read by itself, the next three numbers unused);
        // (its boxes, without the page that draws them); ocr on | off; ocr ask (that page);
        // ocr read (the boxes read on request); ocr add CONSOLE|- PATH.
        const QString what = parts.value(1);
        if (what == QStringLiteral("area") && parts.size() >= 6 && current != nullptr && !playing_id.isEmpty()) {
            Lines::Sources sources = Lines::Load(SharedFolder());
            Lines::CoreGame game = PlayingCoreGame();
            game.area = parts[2] == QStringLiteral("-") ? QRectF() : QRectF(parts[2].toDouble(), parts[3].toDouble(), parts[4].toDouble(), parts[5].toDouble());
            game.more.clear();
            for (int i = 6; i + 4 < parts.size(); i += 5) {
                game.more.append({QRectF(parts[i].toDouble(), parts[i + 1].toDouble(), parts[i + 2].toDouble(), parts[i + 3].toDouble()), parts[i + 4] == QStringLiteral("ask")});
            }
            game.on = true;
            Lines::SetGame(sources, game);
            Lines::Save(SharedFolder(), sources);
            ShelveOcrGames();
            StartCoreOcr();
        } else if (what == QStringLiteral("on") || what == QStringLiteral("off")) {
            SetCoreOcrOn(what == QStringLiteral("on"));
        } else if (what == QStringLiteral("ask")) {
            AskCoreArea();
        } else if (what == QStringLiteral("read")) {
            ReadAskedBoxes();
        } else if (what == QStringLiteral("add")) {
            AddCoreOcrGame(parts.value(2) == QStringLiteral("-") ? QString() : parts.value(2), QStringList(parts.mid(3)).join(QLatin1Char(' ')));
        }
        const Lines::Sources sources = Lines::Load(SharedFolder());
        const Lines::CoreGame* game = Lines::GameOf(sources, playing_id);
        const auto& session = ReaderUi::ReaderSession::Instance();
        reply(QStringLiteral("OK game %1 | %2 | %3 | pictures looked at %4, sent %5, taken %6 | lines %7, %8 | on screen %9 | session %10")
                  .arg(playing_id.isEmpty() ? QStringLiteral("none") : playing_id,
                       game == nullptr ? QStringLiteral("not read by OCR") : !game->on ? QStringLiteral("off") : Lines::HasAreas(*game) ? QStringLiteral("on") : QStringLiteral("no area yet"),
                       core_ocr != nullptr && core_ocr->Running() ? core_ocr->Status() : QStringLiteral("not running"))
                  .arg(core_ocr != nullptr ? core_ocr->Gate().Seen() : 0)
                  .arg(core_ocr != nullptr ? core_ocr->Client().Sent() : 0)
                  .arg(core_ocr != nullptr ? core_ocr->Client().Taken() : 0)
                  .arg(core_ocr != nullptr ? core_ocr->Handed() : 0)
                  .arg(core_ocr != nullptr && core_ocr->Placed() ? QStringLiteral("placed") : QStringLiteral("not placed"))
                  .arg(session.OnScreen().size())
                  .arg(session.Current() ? session.Current()->line.text : QStringLiteral("-")));
        return true;
    }
    if (name == QStringLiteral("steam-axis")) {
        // steam-axis N VALUE: as if the Steam Controller had moved axis N (SteamBridge::Axis;
        // 4 is LT, 32767 pulled all the way), through what plays the game.
        steam_axes[std::clamp(parts.value(1).toInt(), 0, static_cast<int>(std::size(steam_axes)) - 1)] = parts.value(2).toInt();
        steam_seen = true;
        reply(QStringLiteral("OK"));
        return true;
    }
    if (name == QStringLiteral("settings-window")) {
        // settings-window [TAB]: the settings window, at a tab by its name.
        OpenSettings(parts.mid(1).join(QLatin1Char(' ')));
        reply(QStringLiteral("OK"));
        return true;
    }
    if (name == QStringLiteral("pad-hold")) {
        // pad-hold N [N...]: the controller's buttons N (SDL's numbers) held, as the Steam Controller
        // would say it; -1 lets all go. For checking what the console is then handed (pad-sent).
        steam_buttons = 0;
        for (const QString& part : parts.mid(1)) {
            const int button = part.toInt();
            steam_buttons |= button >= 0 && button < 32 ? 1U << button : 0;
        }
        steam_seen = true;
        reply(QStringLiteral("OK"));
        return true;
    }
    if (name == QStringLiteral("back-hold")) {
        // back-hold N down|up: a back button of the Steam Controller (1 to 5), as it says it itself.
        emit home->Steam().BackChanged(parts.value(1).toInt(), parts.value(2) == QStringLiteral("down"));
        reply(QStringLiteral("OK"));
        return true;
    }
    if (name == QStringLiteral("pad-sent")) {
        // pad-sent: the first controller as the core is handed it, and which bit L2 is there.
        std::scoped_lock lock{pads_mutex};
        reply(QStringLiteral("OK buttons=0x%1 triggers=%2,%3 l2_bit=%4")
                  .arg(gamepads[0].buttons, 0, 16)
                  .arg(gamepads[0].triggers[0])
                  .arg(gamepads[0].triggers[1])
                  .arg(current != nullptr ? BitOf(*current->core.info, Roles[10]) : -1));
        return true;
    }
    if (current == nullptr) {
        return false;
    }
    CoreSession& session = *current->session;
    if (name == QStringLiteral("slot")) {
        // slot save|load N: as the menu does it (the save with its picture); slot list.
        if (parts.value(1) == QStringLiteral("list")) {
            QStringList out;
            for (int slot = 1; slot <= StateSlots(*current->core.info); ++slot) {
                const auto info = session.StateInfo(slot);
                out.append(QStringLiteral("%1:%2%3").arg(slot)
                               .arg(!info ? QStringLiteral("?") : info->exists ? QString::number(info->saved_ms) : QStringLiteral("-"))
                               .arg(QFileInfo::exists(StatePicture(slot)) ? QStringLiteral("+picture") : QString()));
            }
            reply(QStringLiteral("OK ") + out.join(QLatin1Char(' ')));
            return true;
        }
        const int slot = parts.value(2).toInt();
        parts.value(1) == QStringLiteral("load") ? LoadStateFrom(slot) : SaveStateTo(slot);
        reply(QStringLiteral("OK"));
    } else if (name == QStringLiteral("disc")) {
        // disc: the discs and the one in; disc N (from 1; 0 opens the tray); disc add FILE.
        if (parts.size() < 2) {
            QStringList out;
            for (uint32_t i = 0; i < session.DiscCount(); ++i) {
                out.append(QString::fromStdString(session.DiscLabel(i)));
            }
            reply(QStringLiteral("OK %1 in; %2").arg(session.DiscCurrent() + 1).arg(out.join(QStringLiteral(" | "))));
        } else if (parts.value(1) == QStringLiteral("add")) {
            const int32_t index = session.AddDisc(parts.mid(2).join(QLatin1Char(' ')).toStdString());
            reply(index >= 0 ? QStringLiteral("OK %1").arg(index + 1) : QStringLiteral("ERR not added"));
        } else {
            reply(session.InsertDisc(parts.value(1).toInt() - 1) ? QStringLiteral("OK") : QStringLiteral("ERR refused"));
        }
    } else if (name == QStringLiteral("port")) {
        // port N DEVICE: the kind of controller in port N (from 1), by the core's id.
        reply(session.SetPortDevice(parts.value(1).toUInt() - 1, parts.value(2).toUInt()) ? QStringLiteral("OK")
                                                                                         : QStringLiteral("ERR refused"));
    } else if (name == QStringLiteral("patches")) {
        // patches: the game's patches, with * before those on.
        QStringList out;
        const QString key = QString::fromUtf8(current->core.info->key);
        const QStringList on = play_settings.Raw(QString::fromLatin1(READER_CORE_SETTING_PATCHES), key, playing_id)
                                   .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const CoreSession::Patch& patch : session.Patches(playing_id.toStdString())) {
            const QString patch_name = QString::fromStdString(patch.name);
            out.append((on.contains(patch_name) ? QStringLiteral("*") : QString()) + patch_name);
        }
        reply(QStringLiteral("OK %1: %2").arg(playing_id, out.join(QStringLiteral(", "))));
    } else if (name == QStringLiteral("touch")) {
        // touch X Y [up]: the pointer at the screen widget's X, Y, pressed (or let go).
        const bool up = parts.value(3) == QStringLiteral("up");
        const bool taken = PointerToGame(QPointF(parts.value(1).toDouble(), parts.value(2).toDouble()),
                                         up ? 0u : READER_CORE_POINTER_PRESSED);
        reply(taken ? QStringLiteral("OK") : QStringLiteral("ERR not on a screen that takes it"));
    } else if (name == QStringLiteral("grab-program")) {
        // grab-program FILE: the program's whole window with what stands over the game (the Game
        // menu and its pickers, the backlog's popup), for pictures; the game's own picture is not in
        // a widget's grab.
        const QString file = parts.mid(1).join(QLatin1Char(' '));
        QPixmap picture = grab();
        // A lookup popup over the backlog is a window of its own: drawn where it was placed.
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            const auto* popup = qobject_cast<ReaderUi::LookupPopup*>(widget);
            if (popup != nullptr && popup->IsOpen() && popup->property("placed_at").isValid()) {
                const QRect box = popup->BoxInWindow();
                QPainter(&picture).drawPixmap(popup->property("placed_at").toPoint() + box.topLeft(), widget->grab(box));
            }
        }
        reply(picture.save(file) ? QStringLiteral("OK ") + file : QStringLiteral("ERR cannot write ") + file);
    } else if (name == QStringLiteral("picker-key")) {
        // picker-key KEY [COUNT]: a key (Up, Down, Return, Escape) given to the open Game menu or
        // picker, as a controller's would be.
        const QKeySequence sequence(parts.value(1));
        if (game_picker == nullptr || !game_picker->isVisible() || sequence.isEmpty()) {
            reply(QStringLiteral("ERR no picker open"));
            return true;
        }
        const int key = sequence[0].key();
        for (int i = 0; i < std::max(1, parts.value(2).toInt()); ++i) {
            if (game_picker != nullptr) {
                game_picker->Key(key);
            }
        }
        reply(QStringLiteral("OK"));
    } else if (name == QStringLiteral("pages-key")) {
        // pages-key KEY [COUNT]: a key (Up, Down, Return, Escape) given to the settings pages
        // standing over the game (and to a box over them, such as the Anki setup), as typed.
        const QKeySequence sequence(parts.value(1));
        if (pages->currentWidget() != home || sequence.isEmpty()) {
            reply(QStringLiteral("ERR no pages shown"));
            return true;
        }
        const int key = sequence[0].key();
        for (int i = 0; i < std::max(1, parts.value(2).toInt()); ++i) {
            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
            QCoreApplication::sendEvent(home, &press);
            QCoreApplication::sendEvent(home, &release);
        }
        reply(QStringLiteral("OK"));
    } else if (name == QStringLiteral("menu")) {
        // menu [reading|said]: the program's menu opened (or closed), as Escape does; with
        // `reading` as F1 does. `said` only answers with the section and row in hand.
        if (parts.value(1) == QStringLiteral("said")) {
            const Home::SectionMenu* menu = GameMenuUp();
            reply(menu != nullptr ? QStringLiteral("OK ") + menu->Said() : QStringLiteral("ERR not open"));
            return true;
        }
        parts.value(1) == QStringLiteral("reading") ? OpenReadingMenu() : OpenMenu();
        reply(QStringLiteral("OK %1").arg(game_picker != nullptr && game_picker->isVisible() ? QStringLiteral("open") : QStringLiteral("closed")));
    } else if (name == QStringLiteral("guide")) {
        // guide [toggle|done|back|grab FILE|steps]: the guide's step over the game, as its keys do;
        // the reply says whether it is shown, the step's place and its words. steps: the list of
        // every step, opened where it is not; the reply is how many are done and the one in hand.
        const QString what = parts.value(1);
        if (what == QStringLiteral("toggle")) {
            ToggleGuide();
        } else if (what == QStringLiteral("done")) {
            GuideDone();
        } else if (what == QStringLiteral("back")) {
            GuideBack();
        } else if (what == QStringLiteral("grab") && guide_overlay != nullptr) {
            guide_overlay->grab().save(parts.mid(2).join(QLatin1Char(' ')));
        } else if (what == QStringLiteral("steps")) {
            if (guide_list == nullptr) {
                OpenGuideSteps();
            }
            reply(guide_list != nullptr ? QStringLiteral("OK ") + guide_list->Said() : QStringLiteral("ERR no guide steps"));
            return true;
        }
        const Home::GuidePlace place = guides != nullptr ? guides->Place() : Home::GuidePlace{};
        reply(QStringLiteral("OK %1 %2/%3 %4: %5").arg(guide_overlay != nullptr && guide_overlay->Shown() ? QStringLiteral("shown") : QStringLiteral("hidden"))
                  .arg(place.done).arg(place.total)
                  .arg(place.section, place.done < place.steps.size() ? Home::GuidePlace::Line(place.steps[place.done]).simplified() : QString()));
    } else if (name == QStringLiteral("backlog-key")) {
        // backlog-key [KEY...]: the backlog over the game opened (if it is not), then each key
        // given to it as a controller's would be (Up, Down, R replays the chosen line, M selects
        // it, D makes a card, Escape). search=TEXT searches it.
        if (backlog_overlay == nullptr) {
            OpenBacklogOverlay();
        }
        for (int i = 1; i < parts.size() && backlog_overlay != nullptr; ++i) {
            if (parts.value(i).startsWith(QStringLiteral("search="))) {
                backlog_overlay->Search(parts.value(i).mid(7));
                continue;
            }
            const QKeySequence sequence(parts.value(i));
            if (!sequence.isEmpty()) {
                backlog_overlay->Key(sequence[0].key());
            }
        }
        reply(QStringLiteral("OK %1").arg(backlog_overlay != nullptr ? QStringLiteral("open") : QStringLiteral("closed")));
    } else if (name == QStringLiteral("import-settings")) {
        // import-settings FILE: Settings › About › Import settings with that file chosen.
        ImportSettings(parts.mid(1).join(QLatin1Char(' ')));
        reply(QStringLiteral("OK"));
    } else if (name == QStringLiteral("pads")) {
        // pads: SDL's controllers, by port, and what the game has of the first: its buttons and sticks.
        QStringList out;
        for (int port = 0; port < MaxPorts; ++port) {
            if (port_pads[port] != nullptr) {
                out.append(QStringLiteral("%1=%2").arg(port + 1).arg(QString::fromUtf8(SDL_GameControllerName(port_pads[port]))));
            }
        }
        std::scoped_lock lock{pads_mutex};
        const reader_core_pad& game = gamepads[0];
        reply(QStringLiteral("OK %1; game %2 sticks %3 %4 %5 %6").arg(out.join(QStringLiteral(", "))).arg(game.buttons, 0, 16)
                  .arg(game.sticks[0]).arg(game.sticks[1]).arg(game.sticks[2]).arg(game.sticks[3]));
    } else {
        return false;
    }
    return true;
}

void MainWindow::Rumble(uint32_t port, uint16_t strong, uint16_t weak) {
    if (port >= MaxPorts || port_pads[port] == nullptr) {
        return;
    }
    // Held until the core says otherwise (it tells each change); a long time at most.
    SDL_GameControllerRumble(port_pads[port], strong, weak, strong != 0 || weak != 0 ? 10000 : 0);
}

} // namespace Home
