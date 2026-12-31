// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <vector>
#include <limits>
#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>
#include <QCursor>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QBuffer>
#include <QComboBox>
#include <QKeyEvent>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QEvent>
#include <QGuiApplication>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QScreen>
#include <QPointer>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include "reader/qt/host.h"
#include "reader/qt/new_word_lines.h"
#include "reader/qt/open_line_flow.h"
#include "reader/qt/reader_controller.h"
#include "reader/qt/lookup_popup.h"
#include "reader/desktop/backdrop_blur.h"
#include "reader/desktop/popup_model.h"
#include "reader/qt/reader_pad.h"
#include "reader/qt/reader_steam.h"
#include "reader/qt/reader_dialogs.h"
#include "reader/qt/reader_word_mark.h"
#include "reader/core/console.h"
#include "reader/core/emulator.h"
#include "reader/core/engine.h"
#include "reader/core/input_filter.h"
#include "reader/qt/reader_games.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi {

using ReaderApp::PlacedText;
using ReaderApp::PresentedLine;

namespace {

/// How far the pointer may wander between going down and up and still have clicked.
constexpr qreal ClickSlop = 8.0;
// Touch play: a press held this long on an answer looks it up instead of picking it; how long a
// button of the game is held, and the steps of moving the cursor to an answer, are the console's
// (reader/core/console.h), as are its buttons.
constexpr qint64 LongPressMs = 500;
constexpr int MaxPickPresses = 48;
constexpr int CaptureRetryMs = 60;
constexpr int CaptureTimeoutMs = 2500;

} // namespace

ReaderController::ReaderController(QMainWindow* main_window_, QWidget* render_window_, Host host_)
    : QObject(main_window_), main_window{main_window_}, render_window{render_window_},
      host{std::move(host_)} {
    auto& session = ReaderSession::Instance();

    overlay = new ReaderOverlay(main_window);
    overlay->hide();
    connect(overlay, &ReaderOverlay::ContentChanged, this, [this] { sync_timer.start(); });

    voice = new LineVoice(this);
    connect(voice, &LineVoice::Began, this, [this] {
        opened->Close(true);
        voice_paused = host.pause && host.is_running && host.is_running();
        if (voice_paused) {
            host.pause();
        }
        UpdateReading();
        UpdateMarks();
    });
    connect(voice, &LineVoice::Ended, this, [this] {
        // A game that the user had paused stays paused.
        if (std::exchange(voice_paused, false) && !user_paused && host.resume) {
            host.resume();
        }
        UpdateReading();
        UpdateMarks();
    });
    connect(voice, &LineVoice::SaidChanged, this, &ReaderController::UpdateMarks);
    connect(voice, &LineVoice::Refused, this, &ReaderController::Notify);

    lookups = std::make_unique<LookupFlow>(main_window);
    lookups->SetHome(render_window);
    lookups->mark = [this](qint64 backlog_id, int first, int last) {
        mark_line = first < 0 ? -1 : backlog_id;
        mark_first = first;
        mark_last = last;
        UpdateMarks();
    };
    lookups->notify = [this](const QString& text) { Notify(text); };
    // A web link of a definition leaves the game for the browser: asked first while one runs.
    AddressAsk() = [this](const QString& address) {
        if (!running && !user_paused) {
            return true;
        }
        bool open = false;
        const auto ask = [&](QWidget* parent) {
            QMessageBox box{parent};
            box.setIcon(QMessageBox::Question);
            box.setWindowTitle(tr("Open web page"));
            box.setText(tr("Open this page in your browser?"));
            box.setInformativeText(address);
            QPushButton* yes = box.addButton(tr("Open"), QMessageBox::AcceptRole);
            box.addButton(tr("Cancel"), QMessageBox::RejectRole);
            box.setDefaultButton(yes);
            box.exec();
            open = box.clickedButton() == yes;
        };
        if (dialogs_open > 0) {
            ask(QApplication::activeWindow() != nullptr ? QApplication::activeWindow() : main_window);
        } else {
            RunDialog(ask);
        }
        return open;
    };
    lookups->pointer_inside_now = [this] { return PointerInsideNow(); };
    lookups->open_dictionaries = [] { DictionaryPages()(); };
    if (BacklogAtLine()) {
        lookups->open_line = [](const QString& game, qint64 id) { BacklogAtLine()(game, id); };
    }

    opened = new OpenLineFlow(this, &host, render_window);
    opened->pick = [this]() -> std::optional<OpenLineFlow::Pick> {
        RefreshPlaced();
        const QPointF pointer = cursor->IsActive() ? cursor->Position() : QPointF(render_window->mapFromGlobal(PointerPosition()));
        const PlacedText::Hit hit = HitAt(pointer);
        const bool walks = ReadingState() == ReadState::Text || ReadingState() == ReadState::Popup;
        int at = -1;
        // The text the player is at; else a choice, which is on top of the line before it; else the newest.
        for (int i = 0; i < placed.size(); ++i) {
            const auto newer = [&](const PlacedText& a, const PlacedText& b) {
                return a.presented.line.IsChoice() != b.presented.line.IsChoice() ? a.presented.line.IsChoice()
                                                                                 : a.presented.backlog_id > b.presented.backlog_id;
            };
            at = at < 0 || newer(placed.at(i), placed.at(at)) ? i : at;
        }
        OpenLineFlow::Pick out;
        if (walks) {
            at = read_words.at(read_at).text;
            out.at = read_words.at(read_at).span.first;
        } else if (hit.kind == PlacedText::HitKind::Character) {
            at = static_cast<int>(hit.text - placed.constData());
            out.at = hit.glyph->offset;
        }
        if (at < 0) {
            return std::nullopt;
        }
        out.text = placed.at(at);
        for (const ReaderApp::ScreenText& text : ReaderSession::Instance().OnScreen()) {
            if (text.presented.backlog_id == out.text.presented.backlog_id) {
                out.box_known = text.layout.box.has_value();
            }
        }
        return out;
    };
    connect(opened, &OpenLineFlow::Changed, this, [this] {
        RefreshPlaced();
        UpdateMarks();
        UpdateReading();
        if (!opened->IsActive()) {
            ReadLookup(); // Lookup mode's popup stands beside its word again
        }
    });

    // The core's text engine is the source every app has; an app's own are added with Use.
    Use(&CoreSource::Instance());

    connect(&session, &ReaderSession::ScreenTextsWanted, this, &ReaderController::PublishPlaced);
    connect(&session, &ReaderSession::ScreenTextChanged, this, [this] {
        RefreshPlaced();
        UpdateMarks();
        opened->LineCame();
        QList<qint64> lines;
        bool fresh = false;
        for (const PlacedText& text : std::as_const(placed)) {
            lines.append(text.presented.backlog_id);
            fresh = fresh || !placed_lines.contains(text.presented.backlog_id);
        }
        placed_lines = lines;
        if (cursor->IsActive()) {
            HomeCursor();
            if (fresh && !ReaderSession::Instance().Settings().CursorHome()) {
                // The cursor stayed where it was and a new text came under it: nobody
                // pointed at what is there now.
                cursor_pointed = false;
                hover_timer.stop();
                resting.reset();
                hovered_line = -1;
                hovered_offset = -1;
            }
            OnCursorMoved(false);
        }
    });
    connect(&session, &ReaderSession::LinePresented, this, [this](const PresentedLine& presented) {
        // The popup belongs to the line it was opened on: the next line takes it away.
        if (!presented.line.IsChoice()) {
            lookups->Close();
            const ReaderApp::LineAccounting& counted = presented.accounting;
            if (counted.reread || counted.counted) {
                line_read_before = counted.reread;
            }
        }
    });
    connect(&session, &ReaderSession::SessionActivityChanged, this,
            &ReaderController::UpdateSessionLine);
    connect(&session, &ReaderSession::ActivityChanged, this, &ReaderController::UpdateSessionLine);
    connect(&session, &ReaderSession::ProfileStatusChanged, this, [this] {
        const ProfileStatus& status = ReaderSession::Instance().Profile();
        if (!status.error.isEmpty()) {
            Notify(tr("Game script error: %1").arg(status.error));
        }
        cursor->SetArmed(ReaderSession::Instance().IsActive() && status.loaded);
        UpdateMenu();
    });

    cursor = new StickCursor(this);
    cursor->refresh_sticks = [this] { RefreshSticks(); };
    connect(cursor, &StickCursor::ActiveChanged, this, &ReaderController::OnCursorActive);
    connect(cursor, &StickCursor::Moved, this, &ReaderController::OnCursorMoved);
    connect(cursor, &StickCursor::Clicked, this, &ReaderController::CursorClick);

    // The overlay and the popup are windows of their own: they follow the game's picture.
    sync_timer.setSingleShot(true);
    sync_timer.setInterval(0);
    connect(&sync_timer, &QTimer::timeout, this, &ReaderController::SyncWindows);
    render_window->installEventFilter(this);
    main_window->installEventFilter(this);

    read_timer.setSingleShot(true);
    read_timer.setInterval(ReadFollowMs);
    connect(&read_timer, &QTimer::timeout, this, [this] { ReadLookup(); });
    // A see-through popup's ground: looked at often (the popup shown, moved, gone), the game's
    // picture itself asked for a few times a second at most.
    backdrop_timer.setInterval(80);
    connect(&backdrop_timer, &QTimer::timeout, this, &ReaderController::UpdateBackdrop);
    connect(lookups.get(), &LookupFlow::Opened, this, [this] {
        UpdateBackdrop();
        backdrop_timer.start();
    });
    connect(lookups.get(), &LookupFlow::Closed, this, [this] {
        backdrop_timer.stop();
        lookups->Popup()->SetBackdrop(QImage());
        backdrop_at = QRect();
        // With nothing else to show over the game either, no window stays there.
        QTimer::singleShot(150, this, [this] {
            if (!lookups->IsOpen() && !overlay->HasContent()) {
                lookups->Popup()->PutAway();
            }
        });
    });
    lookups->Popup()->SetKeepsWindow(true);
    if (qEnvironmentVariableIntValue("READER_OVERLAY_UNMANAGED") == 0) {
        // The layer is above every window, whatever program is in front: it goes when this one is left.
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state != Qt::ApplicationActive && lookups->Popup()->InLayer()) {
                lookups->Close();
                lookups->Popup()->PutAway();
            }
        });
    }
    if (qEnvironmentVariableIntValue("READER_OVERLAY_UNMANAGED") != 0) {
        // gamescope shows one window over the game, the uppermost: the popup's layer draws what the
        // overlay would, so that the word's mark and the hints stay while the popup is up.
        lookups->Popup()->SetUnderlay([this](QPainter& painter) {
            if (overlay && overlay->isVisible()) {
                overlay->Paint(painter);
            }
        });
        connect(overlay, &ReaderOverlay::Painted, this, [this] {
            if (LookupPopup* popup = lookups->Popup(); popup->isVisible() && popup->InLayer()) {
                popup->update();
            }
        });
    }
    read_worker.setMaxThreadCount(1);

    hover_timer.setSingleShot(true);
    connect(&hover_timer, &QTimer::timeout, this, [this] {
        if (resting && resting->kind == DownKind::Character) {
            // Quietly: a pointer resting on a comma is no reason to say that a comma is no
            // word.
            LookUp(resting->presented, resting->offset, resting->rows, resting->near_x, true);
        }
    });

    // Where the emulator's window hears of a mouse moving without a button held only under
    // settings of its own (host.watch_pointer), the reader looks where the pointer is itself:
    // over the game's picture, in the window in use, no button held, the controller's cursor
    // not in use, and not on the popup or the question about a card's audio, which are
    // windows of their own.
    if (host.watch_pointer) {
        pointer_watch.setInterval(16);
        connect(&pointer_watch, &QTimer::timeout, this, [this] {
            const QPoint global = PointerPosition();
            if (global == pointer_seen) {
                return;
            }
            pointer_seen = global;
            if (!ReaderSession::Instance().IsActive() || cursor->IsActive() ||
                QGuiApplication::mouseButtons() != Qt::NoButton || !render_window->isVisible()) {
                return;
            }
            const QWidget* top = render_window->window();
            if (top == nullptr || !top->isActiveWindow()) {
                return;
            }
            if (PointerOnOwnWindow()) {
                return;
            }
            const QPoint local = render_window->mapFromGlobal(global);
            if (render_window->rect().contains(local)) {
                OnPointerMove(QPointF(local));
            }
        });
        pointer_watch.start();
    }

    BuildMenu();
    host.set_pointer_filter(this);
}

ReaderController::~ReaderController() {
    Reader::Emu::SetNextChoiceCallback(nullptr);
    Reader::Emu::SetSkipToUnreadCallback(nullptr);
    Reader::InputFilter::Instance().SetMenuButton(-1, nullptr);
    Reader::InputFilter::Instance().CaptureButtons(nullptr);
    host.set_pointer_filter(nullptr);
    read_worker.clear();
    read_worker.waitForDone();
    lookups.reset();
    delete overlay.data();
}

// ---- The menu ----

void ReaderController::BuildMenu() {
    menu = new QMenu(tr("&Reader"), main_window);
    steam = new SteamControllerBridge(this);
    pad = new ReaderPad(this);
    // Queued: a button may open one of the reader's windows, which runs the events itself
    // until it is closed, and that must not happen inside the reading of the controller.
    connect(pad, &ReaderPad::Pressed, this, &ReaderController::OnBackButton, Qt::QueuedConnection);
    const auto add = [this](const QString& text, const QString& name, auto&& slot) {
        QAction* action = menu->addAction(text);
        action->setObjectName(name);
        connect(action, &QAction::triggered, this, std::forward<decltype(slot)>(slot));
        return action;
    };

    action_status = menu->addAction(QString());
    action_status->setEnabled(false);
    // Statistics come first: what was read today is said in the entry itself.
    action_statistics = add(tr("&Statistics…"), QStringLiteral("reader_statistics"), [this] {
        RunDialog([](QWidget* parent) { RunStatisticsDialog(parent); });
        UpdateMenu();
        UpdateSessionLine();
    });
    menu->addSeparator();
    action_sentence_card = add(tr("Add sentence &card"),
                               QStringLiteral("reader_sentence_card"), [this] { MineSentence(); });
    action_backlog = add(tr("&Backlog…"), QStringLiteral("reader_backlog"), [this] {
        if (BacklogPage()) {
            BacklogPage()();
            return;
        }
        RunDialog([](QWidget* parent) { RunBacklogDialog(parent); });
    });
    action_word_card = add(tr("Add &word card"), QStringLiteral("reader_word_card"), [this] {
        if (!lookups->MineShown()) {
            Notify(tr("Look up a word first"));
        }
    });
#ifdef READER_ROADMAP_FEATURES
    // Held on a button; from anywhere else it opens the line, and closes it the next time.
    add(tr("&Open up the line"), QStringLiteral("reader_open_line"), [this] {
        opened->Press();
        opened->Tap();
    });
#endif
    // Plays word audio for the active lookup entry (Ctrl+P on keyboard, L3 on controller).
    action_say_word = add(tr("&Play word audio"), QStringLiteral("reader_say_word"), [this] {
        if (!lookups->OnPad(LookupFlow::PadKey::Say)) {
            Notify(tr("Look up a word first"));
        }
    });
    // The newest line's voice again; pressed while it plays, from its start.
    add(tr("Play &line audio"), QStringLiteral("reader_line_audio"), [this] { voice->Press(); });
    // Copies the definition the cursor is on in the open popup, else its word (Ctrl+C, and any
    // button it is given in Button mapping).
    action_copy = add(tr("&Copy from the popup"), QStringLiteral("reader_copy"), [this] {
        if (!LookupFlow::CopyFromOpen() && ReaderSession::Instance().IsActive()) {
            Notify(tr("Look up a word first"));
        }
    });
    action_undo_card = add(tr("&Undo last card"), QStringLiteral("reader_undo_card"),
                           [this] { lookups->UndoLast(); });
#ifndef READER_NO_EXPLAIN // a published Furoshiki has no Explain
    action_explain = add(tr("&Explain line…"), QStringLiteral("reader_explain"), [this] {
        if (!ReaderSession::Instance().Current()) {
            Notify(tr("No lines read yet"));
            return;
        }
        if (ExplainPage()) {
            ExplainPage()();
            return;
        }
        RunDialog([](QWidget* parent) { RunExplainDialog(parent); });
    });
    action_explain->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_E));
    action_explain->setShortcutContext(Qt::WindowShortcut);
    render_window->addAction(action_explain);
#endif
    menu->addSeparator();
    // A game's own choice comes before the general one in the settings.
    menu_card_audio = menu->addMenu(tr("Card audi&o for this game"));
    auto* audio_group = new QActionGroup(menu_card_audio);
    const QStringList audio_names{QString(), tr("Always"), tr("Ask each time"),
                                  tr("Never")};
    for (int index = 0; index < audio_names.size(); ++index) {
        QAction* action = menu_card_audio->addAction(audio_names.at(index));
        action->setCheckable(true);
        action->setObjectName(QStringLiteral("reader_card_audio_%1").arg(index));
        audio_group->addAction(action);
        card_audio_actions.append(action);
        connect(action, &QAction::triggered, this, [this, index] {
            using CardAudio = ReaderApp::ReaderSettings::CardAudio;
            auto& session = ReaderSession::Instance();
            std::optional<CardAudio> choice;
            if (index == 1) {
                choice = CardAudio::Always;
            } else if (index == 2) {
                choice = CardAudio::Ask;
            } else if (index == 3) {
                choice = CardAudio::Never;
            }
            session.Settings().SetCardAudioOf(session.GameKey(), choice);
            session.Settings().Sync();
        });
    }
    // What the running game's profile offers to do in the game (reader.action).
    menu_game_actions = menu->addMenu(tr("Game ac&tions"));
    menu_game_actions->setObjectName(QStringLiteral("reader_game_actions"));
    menu->addSeparator();
    action_pause_stats = menu->addAction(tr("&Pause stats"));
    action_pause_stats->setObjectName(QStringLiteral("reader_pause_stats"));
    action_pause_stats->setCheckable(true);
    connect(action_pause_stats, &QAction::toggled, this, [this](bool paused) {
        auto& session = ReaderSession::Instance();
        if (session.Settings().StatsPaused() != paused) {
            session.Settings().SetStatsPaused(paused);
            session.OnSettingsChanged();
            UpdateSessionLine();
            Notify(paused ? tr("Stats paused") : tr("Stats resumed"));
        }
    });
    // The game stands still and what it shows stays up, with every word still to be looked
    // up: for text that does not wait (a cutscene's lines).
    action_pause_game = menu->addAction(tr("Pause ga&me"));
    action_pause_game->setObjectName(QStringLiteral("reader_pause_game"));
    action_pause_game->setCheckable(true);
    connect(action_pause_game, &QAction::triggered, this, [this](bool paused) {
        if (paused == user_paused) {
            return;
        }
        voice->End();
        if (paused) {
            if (!(host.is_running && host.is_running()) || !host.pause) {
                action_pause_game->setChecked(false);
                return;
            }
            user_paused = true;
            host.pause();
        } else {
            user_paused = false;
            lookups->Close();
            if (host.resume) {
                host.resume();
            }
        }
        UpdateReading();
    });
    // For someone who read this far on another copy of the game: the game is run at full
    // speed with ○ pressed over and over until its next choice, and what it shows on the way
    // is not read (reader/core/next_choice.h). Any press of the game's buttons stops it.
    action_next_choice = menu->addAction(tr("Skip to &next choice"));
    action_next_choice->setObjectName(QStringLiteral("reader_next_choice"));
    action_next_choice->setCheckable(true);
    connect(action_next_choice, &QAction::triggered, this, [this] {
        // The box says what is going on; the emulator says when it starts and ends.
        action_next_choice->setChecked(Reader::Emu::GoingToNextChoice());
        if (!(host.is_running && host.is_running())) {
            return;
        }
        lookups->Close();
        Reader::Emu::ToggleNextChoice();
    });
    Reader::Emu::SetNextChoiceCallback([this](bool going, int, std::uint64_t) {
        QMetaObject::invokeMethod(this, [this, going] {
            if (action_next_choice) {
                action_next_choice->setChecked(going);
            }
        }, Qt::QueuedConnection);
    });
#ifdef READER_ROADMAP_FEATURES
    // The same for text that was read before: on to the first line that was not
    // (reader/core/skip_read.h).
    action_skip_read = add(tr("Skip to &unread text"), QStringLiteral("reader_skip_read"), [this] { SkipToUnread(); });
    Reader::Emu::SetSkipToUnreadCallback([this](bool going, int end, std::uint64_t passed) {
        static const char* const ends[] = {"new line", "choice", "no text", "button", "stopped", "game gone"};
        if (going) {
            LOG_INFO(Frontend, "[Reader] Skipping to unread text");
        } else {
            LOG_INFO(Frontend, "[Reader] Skipping ended: {}, {} texts", ends[std::clamp(end, 0, 5)], passed);
        }
    });
#endif
    // Progress of the game's own set by hand (routes read elsewhere), when its script offers
    // it (reader.progress).
    action_progress = add(tr("&Routes and progress…"), QStringLiteral("reader_progress"), [this] {
        if (!(host.is_running && host.is_running()) && !user_paused) {
            return;
        }
        RunDialog([](QWidget* parent) { RunProgressDialog(parent); });
    });
    action_reload_profile =
        add(tr("Re&load game script"), QStringLiteral("reader_reload_profile"), [this] {
            ReaderBridge::ReloadProfile();
            Games::Forget();
            Notify(tr("Game script reloaded"));
        });
    add(tr("Open game scripts &folder"), QStringLiteral("reader_profiles_folder"), [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(ReaderBridge::UserProfileDirectory()));
    });
    // Not in the menu: for the development control channel, after it changed a setting.
    auto* apply = new QAction(menu);
    apply->setObjectName(QStringLiteral("reader_apply_settings"));
    connect(apply, &QAction::triggered, this, &ReaderController::OnSettingsChanged);
    auto* refresh = new QAction(menu);
    refresh->setObjectName(QStringLiteral("reader_refresh_menu"));
    connect(refresh, &QAction::triggered, this, &ReaderController::UpdateMenu);
    connect(menu, &QMenu::aboutToShow, this, &ReaderController::UpdateMenu);
    // In full screen there is no menu bar: the keys still work.
    action_sentence_card->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
    action_backlog->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));
    action_pause_stats->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_T));
    action_pause_game->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_G));
    action_next_choice->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_N));
    action_word_card->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_W));
    action_say_word->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_P));
    action_copy->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_C));
    action_undo_card->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Z));
    for (QAction* action : {action_sentence_card, action_backlog, action_pause_stats, action_pause_game,
                            action_next_choice, action_word_card, action_say_word, action_copy, action_undo_card}) {
        action->setShortcutContext(Qt::WindowShortcut);
        render_window->addAction(action);
    }
    UpdateMenu();
}

void ReaderController::UpdateMenu() {
    auto& session = ReaderSession::Instance();
    const bool active = session.IsActive();
    const ProfileStatus& status = session.Profile();
    QString text;
    if (!active) {
        text = tr("No game is running");
    } else if (status.loaded) {
        text = tr("Now playing: %1").arg(session.GameTitle());
    } else if (!status.error.isEmpty()) {
        text = tr("Game script error: %1").arg(status.error.left(80));
    } else {
        text = tr("No game script for this game");
    }
    action_status->setText(text);
    // What was read today, in the entry that opens the statistics.
    QString today;
    try {
        const ReaderApp::ReadingCounters counters = session.Database().DayTotals(
            ReaderApp::ReadingRules::ReadingDay(QDateTime::currentMSecsSinceEpoch()));
        if (!counters.IsEmpty()) {
            today = tr("   (today %1)").arg(ReaderApp::SessionSummary::Format(counters));
        }
    } catch (const std::exception&) {
        // The entry says less.
    }
    action_statistics->setText(tr("&Statistics…") + today);
    using CardAudio = ReaderApp::ReaderSettings::CardAudio;
    const auto audio_name = [](CardAudio choice) {
        switch (choice) {
        case CardAudio::Always:
            return tr("Always");
        case CardAudio::Never:
            return tr("Never");
        case CardAudio::Ask:
            break;
        }
        return tr("Ask each time");
    };
    menu_card_audio->setEnabled(active);
    const std::optional<CardAudio> said =
        ReaderApp::ReaderSettings::CardAudioOfValue(Games::AudioOf(session.GameKey()));
    card_audio_actions.at(0)->setText(
        said ? tr("This game (%1)").arg(audio_name(*said))
             : tr("Default (%1)").arg(audio_name(session.Settings().CardAudioGeneral())));
    const std::optional<CardAudio> own = session.Settings().CardAudioOf(session.GameKey());
    const int chosen =
        !own ? 0 : *own == CardAudio::Always ? 1 : *own == CardAudio::Ask ? 2 : 3;
    card_audio_actions.at(chosen)->setChecked(true);
    // The profile's actions, as it offers them now.
    menu_game_actions->clear();
    const std::vector<std::string> game_actions =
        active ? Reader::Engine::Instance().Actions() : std::vector<std::string>{};
    for (std::size_t index = 0; index < game_actions.size(); ++index) {
        const QString label = QString::fromStdString(game_actions[index]);
        QAction* action = menu_game_actions->addAction(label);
        action->setObjectName(QStringLiteral("reader_game_action_%1").arg(index));
        connect(action, &QAction::triggered, this, [this, index, label] {
            const auto said = Reader::Engine::Instance().RunAction(index);
            if (said && !said->empty()) {
                const QString text = QString::fromStdString(*said);
                RunDialog([label, text](QWidget* parent) {
                    QMessageBox::information(parent, label, text);
                });
            }
        });
    }
    menu_game_actions->menuAction()->setVisible(!game_actions.empty());
    // Not on whether a line has come: the menu's states are set when it opens or a game starts,
    // so Ctrl+D and a controller's shortcut found it off after the first line and did nothing.
    // MineSentence says "No lines read yet" itself.
    action_sentence_card->setEnabled(active);
    action_reload_profile->setEnabled(active);
    action_next_choice->setEnabled(active && session.Profile().loaded);
    action_next_choice->setVisible(Reader::ConsoleTraits::HasNextChoice);
#ifdef READER_ROADMAP_FEATURES
    action_skip_read->setEnabled(active && session.Profile().loaded);
    action_skip_read->setVisible(Reader::ConsoleTraits::HasNextChoice);
#endif
    action_progress->setEnabled(active && session.Profile().loaded && ProgressOffered());
    const bool paused = session.Settings().StatsPaused();
    if (action_pause_stats->isChecked() != paused) {
        action_pause_stats->setChecked(paused);
    }
}

std::function<bool(int)>& ReaderController::BackButtonCapture() {
    static std::function<bool(int)> capture;
    return capture;
}

std::function<bool(const QString&)>& ReaderController::ActionTaker() {
    static std::function<bool(const QString&)> taker;
    return taker;
}

void ReaderController::OnBackButton(int button) {
    // A screen that learns which button does what has it first (Furoshiki's controller map).
    if (const auto& capture = BackButtonCapture(); capture && capture(button)) {
        return;
    }
    RunAction(ReaderSession::Instance().Settings().BackButtonAction(button));
}

bool ReaderController::ActionsRun() const {
    return ReaderSession::Instance().IsActive() && dialogs_open == 0 &&
           (running || user_paused || opened->IsActive() || voice->On());
}

bool ReaderController::HoldAction([[maybe_unused]] const QString& name, [[maybe_unused]] bool down) {
#ifndef READER_ROADMAP_FEATURES
    return false;
#else
    if (name != QStringLiteral("reader_open_line")) {
        return false;
    }
    if (!down) {
        opened->Release();
    } else if (ActionsRun()) {
        opened->Press();
    }
    return true;
#endif
}

void ReaderController::RunAction(const QString& name) {
    if (name.isEmpty()) {
        return;
    }
    if (const auto& taker = ActionTaker(); taker && dialogs_open == 0 && taker(name)) {
        return;
    }
    // The program's own keys (Furoshiki's QActions named furoshiki_*: its menu over the game,
    // full screen, the guide, OCR on request) work wherever its keys do.
    if (name.startsWith(QStringLiteral("furoshiki_"))) {
        if (dialogs_open == 0) {
            if (QAction* action = main_window->findChild<QAction*>(name)) {
                action->trigger();
            }
        }
        return;
    }
    // The reader's are the reader's while a game is: not in the emulator's menus, and not
    // under one of the reader's own windows.
    if (!ActionsRun()) {
        return;
    }
    if (name == QStringLiteral("reader_menu")) {
        if (QAction* quick = main_window->findChild<QAction*>(QStringLiteral("furoshiki_quick_menu"))) {
            quick->trigger();
        }
    } else if (name == QStringLiteral("reader_close_popup")) {
        lookups->Close();
    } else {
        TriggerAction(name);
    }
}

void ReaderController::GamePauseEnded() {
    if (!user_paused) {
        return;
    }
    user_paused = false;
    if (action_pause_game) {
        action_pause_game->setChecked(false);
    }
}

void ReaderController::TriggerAction(const QString& name) {
    if (QAction* action = menu->findChild<QAction*>(name)) {
        action->trigger();
    }
}

// ---- From the main window ----

void ReaderController::OnGameBooted(const QString& title_id, const QString& title) {
    CoreSource::Instance().Begin(title_id, title);
}

void ReaderController::OnGameStopped() {
    CoreSource::Instance().End();
}

void ReaderController::Use(ReadingSource* from) {
    ReaderSession::Instance().Use(from);
    connect(from, &ReadingSource::Began, this, [this, from](const QString& game_id, const QString& title) {
        SourceBegan(from, game_id, title);
    });
    connect(from, &ReadingSource::Ended, this, [this, from] { SourceEnded(from); });
}

void ReaderController::UpdateReading() {
    ReaderSession::Instance().SetReading((running || user_paused || opened->IsActive() || voice->On() || !source_has_game) && application_active &&
                                         dialogs_open == 0);
}

void ReaderController::SourceBegan(ReadingSource* from, const QString& title_id, const QString& title) {
    auto& session = ReaderSession::Instance();
    if (source && source != from) {
        // One source at a time: the one being read ends first.
        SourceEnded(source);
    }
    source = from;
    source_has_game = from->Describe().game;
    line_read_before = false;
    session.Start(title_id, title, from);
    if (MediaCapture* media = session.Media()) {
        media->frame_source = [this](int max_width, std::function<void(const QImage&)> callback) {
            CaptureFrame(max_width, std::move(callback));
        };
        media->lines_with_new_words = [this, media, game = session.GameKey()](const QList<qint64>& ids, MediaCapture::WithNewWords callback) {
            if (!NewWordLines::CanBeFound(*lookups, game)) {
                return false;
            }
            auto with = std::make_shared<QSet<qint64>>();
            NewWordLines::Find(media, *lookups, game,
                [ids] {
                    QList<ReaderApp::BacklogEntry> entries;
                    for (const qint64 id : ids) {
                        if (const auto entry = ReaderSession::Instance().Database().LineById(id)) {
                            entries.append(*entry);
                        }
                    }
                    return entries;
                },
                [with, callback = std::move(callback)](const NewWordLines::Batch& batch) {
                    for (const NewWords::Line& line : batch.words) {
                        with->insert(line.id);
                    }
                    if (batch.last) {
                        callback(batch.judged ? std::optional(*with) : std::nullopt);
                    }
                });
            return true;
        };
    }
    hovered_line = -1;
    hovered_offset = -1;
    cursor_homed_for = -2;
    placed_lines.clear();
    ApplyCursorSettings();
    cursor->SetArmed(session.Profile().loaded);
    if (source_has_game) {
        cursor->Attach();
    } else {
        // Nothing stands still or goes on under such a source: it is read from now on.
        UpdateReading();
    }
    RefreshPlaced();
    UpdateSessionLine();
    UpdateMenu();
    sync_timer.start();
}

void ReaderController::SourceEnded(ReadingSource* from) {
    if (source && source != from) {
        return; // another source is being read: this one's end is not its end
    }
    source.clear();
    source_has_game = true;
    opened->Close(true);
    voice->End();
    SetReading(false);
    lookups->CancelQuestions();
    lookups->Close();
    cursor->SetArmed(false);
    cursor->Detach();
    running = false;
    ReaderSession::Instance().Stop();
    placed.clear();
    mark_line = -1;
    UpdateMarks();
    UpdateSessionLine();
    UpdateMenu();
    overlay->hide();
    lookups->Popup()->PutAway();
}

void ReaderController::OnEmulationRunning(bool running_) {
    running = running_;
    if (!running) {
        // A paused game hears of no button being let go.
        cursor->Cancel();
    } else {
        // It goes on: whoever made it go on, the reader's own pause is over.
        GamePauseEnded();
        if (opened->IsHolding()) {
            opened->Close(true);
        }
        if (std::exchange(voice_paused, false)) {
            voice->End();
        }
    }
    // Keep the reader active while the game is paused.
    UpdateReading();
    sync_timer.start();
}

void ReaderController::OnApplicationActive(bool active) {
    application_active = active;
    UpdateReading();
}

void ReaderController::OnSettingsChanged() {
    ReaderSession::Instance().OnSettingsChanged();
    if (host.settings_changed) {
        host.settings_changed();
    }
    Miner::Forget();
    ApplyCursorSettings();
    RefreshPlaced();
    UpdateMarks();
    UpdateSessionLine();
    UpdateMenu();
}

void ReaderController::RunDialog(const std::function<void(QWidget* parent)>& run) {
    opened->Close(true);
    lookups->Close();
    voice->End();
    // The game waits while one of the reader's windows is in front, and goes on by itself
    // when it is left.
    const bool was_running = host.is_running && host.is_running();
    if (was_running && host.pause) {
        host.pause();
    }
    ++dialogs_open;
    CapturePad(true);
    ReaderSession::Instance().SetReading(false);
    run(main_window);
    CapturePad(false);
    --dialogs_open;
    if (was_running && host.resume) {
        host.resume();
    }
    UpdateReading();
}

// ---- The reader's windows, with a controller ----

void ReaderController::CapturePad(bool capture) {
    pad_captures += capture ? 1 : -1;
    if (capture && pad_captures == 1) {
        // Input arrives on whatever thread reads the controller.
        Reader::InputFilter::Instance().CaptureButtons([this](std::size_t button, bool pressed) {
            if (pressed) {
                QMetaObject::invokeMethod(this, [this, button] { OnPadButton(button); },
                                          Qt::QueuedConnection);
            }
        });
    } else if (!capture && pad_captures == 0) {
        Reader::InputFilter::Instance().CaptureButtons(nullptr);
    }
}

void ReaderController::OnPadButton(std::size_t button) {
    if (pad_captures == 0) {
        return;
    }
    // Release controller capture if no reader dialog is still open; leaving capture active would
    // keep turning Cancel/B presses into Escape over the game.
    if (dialogs_open == 0) {
        qWarning("reader: the controller was still held after the windows closed");
        pad_captures = 0;
        Reader::InputFilter::Instance().CaptureButtons(nullptr);
        return;
    }
    QWidget* const popup = QApplication::activePopupWidget();
    QWidget* focus = popup != nullptr ? popup : QApplication::focusWidget();
    if (focus == nullptr) {
        focus = QApplication::activeModalWidget();
    }
    if (focus == nullptr) {
        return;
    }
    const auto key = [focus](Qt::Key code) {
        QKeyEvent down_event(QEvent::KeyPress, code, Qt::NoModifier);
        QCoreApplication::sendEvent(focus, &down_event);
        QKeyEvent up_event(QEvent::KeyRelease, code, Qt::NoModifier);
        QCoreApplication::sendEvent(focus, &up_event);
    };
    // In a menu or a list the d-pad moves through the entries; elsewhere up and down go from
    // one control to the next, and left and right change the one that is chosen.
    const bool entries = popup != nullptr || qobject_cast<QAbstractItemView*>(focus) != nullptr;
    const bool steps = qobject_cast<QComboBox*>(focus) != nullptr ||
                       qobject_cast<QAbstractSpinBox*>(focus) != nullptr;
    const bool spin = qobject_cast<QAbstractSpinBox*>(focus) != nullptr;
    namespace Traits = Reader::ConsoleTraits;
    const int number = static_cast<int>(button);
    if (number == Traits::PadUp) {
        key(entries ? Qt::Key_Up : Qt::Key_Backtab);
    } else if (number == Traits::PadDown) {
        key(entries ? Qt::Key_Down : Qt::Key_Tab);
    } else if (number == Traits::PadLeft) {
        key(popup != nullptr ? Qt::Key_Left
            : entries        ? Qt::Key_Backtab
            : steps          ? (spin ? Qt::Key_Down : Qt::Key_Up)
                             : Qt::Key_Left);
    } else if (number == Traits::PadRight) {
        key(popup != nullptr ? Qt::Key_Right
            : entries        ? Qt::Key_Tab
            : steps          ? (spin ? Qt::Key_Up : Qt::Key_Down)
                             : Qt::Key_Right);
    } else if (number == Traits::PadYes) {
        if (auto* pressed = qobject_cast<QAbstractButton*>(focus); pressed != nullptr && popup == nullptr) {
            pressed->animateClick();
        } else if (auto* box = qobject_cast<QComboBox*>(focus); box != nullptr && popup == nullptr) {
            box->showPopup();
        } else {
            key(Qt::Key_Return);
        }
    } else if (number == Traits::PadNo ||
               number == ReaderSession::Instance().Settings().MenuButton()) {
        // The menu's own button closes what it opened.
        key(Qt::Key_Escape);
    }
}

// ---- Where the game's text is ----

QRectF ReaderController::PictureArea() const {
    return host.picture_rect ? host.picture_rect() : QRectF();
}

QImage ReaderController::WindowPicture() const {
    return host.window_picture ? host.window_picture() : QImage();
}

QRectF ReaderController::ScreenArea(int screen) const {
    if (host.screen_rect) {
        return host.screen_rect(screen);
    }
    return screen == 0 ? PictureArea() : QRectF();
}

void ReaderController::PublishPlaced() {
    auto& session = ReaderSession::Instance();
    if (!session.WantsScreenTexts()) {
        return;
    }
    // Whatever the hover setting: these are for another device.
    QList<PlacedText> all;
    if (session.IsActive()) {
        for (const ReaderApp::ScreenText& text : session.OnScreen()) {
            const QRectF area = ScreenArea(text.layout.screen);
            if (!area.isValid()) {
                continue;
            }
            if (auto one = PlacedText::Place(text.presented, text.layout, area)) {
                all.append(*one);
            }
        }
    }
    // As parts of the screen the window is on, which is what a picture of the screen shows.
    QScreen* screen = render_window->screen();
    if (screen == nullptr) {
        return;
    }
    const QRectF geometry(screen->geometry());
    const QPointF origin = QPointF(render_window->mapToGlobal(QPoint(0, 0)));
    const qreal scale = screen->devicePixelRatio();
    session.PublishScreenTexts(
        all, QRectF(geometry.topLeft() - origin, geometry.size()),
        QSize(qRound(geometry.width() * scale), qRound(geometry.height() * scale)));
    PublishBoxPicture();
}

void ReaderController::PublishBoxPicture() {
    constexpr qint64 EveryMs = 20000;
    auto& session = ReaderSession::Instance();
    if (!session.WantsScreenTexts() || !session.IsActive() ||
        (box_picture_clock.isValid() && box_picture_clock.elapsed() < EveryMs)) {
        return;
    }
    for (const ReaderApp::ScreenText& text : session.OnScreen()) {
        // The box the game's script knows, else what the characters cover, as parts of the picture.
        QRectF box = text.layout.box.value_or(QRectF());
        if (!text.layout.box) {
            for (const auto& cell : text.layout.cells) {
                box = cell ? box.united(*cell) : box;
            }
        }
        if (text.layout.screen != 0 || box.isEmpty() || text.layout.space_width <= 0 ||
            text.layout.space_height <= 0) {
            continue;
        }
        box_picture_clock.restart();
        const QRectF part(box.x() / text.layout.space_width, box.y() / text.layout.space_height,
                          box.width() / text.layout.space_width, box.height() / text.layout.space_height);
        CaptureFrame(640, [part](const QImage& frame) {
            const QRect area = QRectF(part.x() * frame.width(), part.y() * frame.height(),
                                      part.width() * frame.width(), part.height() * frame.height())
                                   .toRect()
                                   .intersected(frame.rect());
            if (frame.isNull() || area.isEmpty()) {
                return;
            }
            QByteArray jpeg;
            QBuffer out(&jpeg);
            out.open(QIODevice::WriteOnly);
            frame.copy(area).convertToFormat(QImage::Format_RGB888).save(&out, "JPEG", 80);
            ReaderSession::Instance().PublishBoxPicture(jpeg);
        });
        return;
    }
}

void ReaderController::RefreshPlaced() {
    auto& session = ReaderSession::Instance();
    PublishPlaced();
    placed.clear();
    if (!session.IsActive() || !session.Settings().ScreenText()) {
        overlay->SetOutlines({});
        ReadRefresh();
        return;
    }
    for (const ReaderApp::ScreenText& text : session.OnScreen()) {
        // Each text where the screen it is on is drawn; none for a screen that is not shown.
        const QRectF area = ScreenArea(text.layout.screen);
        if (!area.isValid()) {
            continue;
        }
        if (auto one = PlacedText::Place(text.presented, text.layout, area)) {
            placed.append(*one);
        }
    }
    opened->Place(placed);
    overlay->SetOutlines(session.Settings().ScreenTextOutline() ? placed
                                                                : QList<PlacedText>{});
    ReadRefresh();
}

const QList<PlacedText>& ReaderController::Placed() {
    RefreshPlaced();
    return placed;
}

PlacedText::Hit ReaderController::HitAt(const QPointF& position) {
    return PlacedText::HitAmong(placed, position);
}

namespace {
/// What the popup keeps clear of: the row of the character looked up, across its text. The
/// popup stands right next to the word, over the text's other rows if need be.
QRectF RowOf(const PlacedText& text, const PlacedText::Glyph& glyph) {
    return QRectF(text.rows.left(), glyph.drawn.top(), text.rows.width(), glyph.drawn.height());
}
} // namespace

void ReaderController::UpdateMarks() {
    QList<QRectF> marks;
    bool by_cursor = false;
    // Whether the marked text runs in columns: an underline then goes down its right side.
    QList<QRectF> cells;
    const auto cells_of = [&cells](const PlacedText& text) {
        for (const PlacedText::Glyph& character : text.characters) {
            cells.append(character.drawn);
        }
    };
    const std::optional<LineVoice::Lit> said = voice->Said();
    const auto spoken = std::find_if(placed.cbegin(), placed.cend(), [&said](const PlacedText& text) {
        return said && text.presented.backlog_id == said->line;
    });
    const ReadState read_state = ReadingState();
    if (spoken != placed.cend()) {
        // The line is being said again: the mark is on what is said now.
        marks = spoken->Marks(said->first, said->last);
        cells_of(*spoken);
        by_cursor = true;
    } else if ((read_state == ReadState::Text || read_state == ReadState::Popup) && !read_words.at(read_at).place.isNull()) {
        // Reading with the d-pad: the mark is the cursor, on its word whatever the popup found.
        const ReaderApp::WordWalk::Word& word = read_words.at(read_at);
        marks = placed.at(word.text).Marks(word.span.first, word.span.last);
        cells_of(placed.at(word.text));
        by_cursor = true;
    } else if (mark_line != -1 && mark_first >= 0) { // a menu's text has an id below -1
        for (const PlacedText& text : std::as_const(placed)) {
            if (text.presented.backlog_id == mark_line) {
                marks.append(text.Marks(mark_first, mark_last));
                cells_of(text);
            }
        }
    }
    const ReaderApp::ReaderSettings& settings = ReaderSession::Instance().Settings();
    const QString style = settings.WordMark();
    // The cursor and the phrase being said have to be seen, also where the word looked up is not marked.
    overlay->SetMarkStyle(by_cursor && style == QStringLiteral("none") ? QStringLiteral("outline") : style,
                          WordMark::ColourOf(settings.WordMarkColour(), Style::Accent),
                          ReaderApp::WordWalk::Vertical(cells));
    overlay->SetMarks(marks);
}

ReaderOverlay::SessionTheme ReaderController::PopupLook(const QString& theme) {
    const QString look = theme == QStringLiteral("popup") ? ReaderSession::Instance().Settings().PopupTheme() : theme;
    const LookupPopup::Palette palette = LookupPopup::ThemePalette(look);
    ReaderOverlay::SessionTheme popup;
    popup.active = palette.valid;
    popup.bg = palette.ground;
    popup.ink = palette.text;
    popup.muted = palette.dim;
    popup.accent = palette.accent;
    popup.rule = palette.rule;
    popup.radius = palette.radius;
    return popup;
}

void ReaderController::UpdateSessionLine() {
    auto& session = ReaderSession::Instance();
    const auto& settings = session.Settings();
    ReaderOverlay::SetSessionPopup(PopupLook(settings.StatsStyle()));
    QString text;
    if (session.IsActive() && settings.SessionHud()) {
        const bool by_day = settings.StatsScope() == QStringLiteral("day");
        const auto& counters = by_day ? session.TodayActivity() : session.SessionActivity();
        if (counters) {
            const qint64 daily_goal = settings.StatsGoal() ? QSettings().value(QStringLiteral("stats/goal"), 0).toInt() : 0;
            const qint64 today_chars = by_day ? -1 : (session.TodayActivity() ? session.TodayActivity()->characters : counters->characters);
            text = ReaderApp::SessionSummary::Format(*counters, false, daily_goal, today_chars);
        }
    }
    // Paused statistics show as a small mark in the corner, with or without the line.
    overlay->SetSessionLine(text, PictureArea(),
                            session.IsActive() && settings.StatsPaused(),
                            settings.StatsStyle(), settings.StatsScale());
    UpdateDiscord();
}

void ReaderController::UpdateDiscord() {
    auto& session = ReaderSession::Instance();
    discord.Configure(session.Settings().DiscordEnabled(),
                      session.Settings().DiscordApplicationId());
    if (!session.IsActive()) {
        session_started_s = 0;
        discord.Set(std::nullopt);
        return;
    }
    if (session_started_s == 0) {
        session_started_s = QDateTime::currentSecsSinceEpoch();
    }
    ReaderApp::DiscordPresence::Activity activity;
    activity.game = session.GameTitle();
    if (const auto& counters = session.SessionActivity()) {
        activity.characters = counters->characters;
        activity.active_ms = counters->active_ms;
    }
    activity.started_s = session_started_s;
    activity.paused = session.Settings().StatsPaused();
    discord.Set(activity);
}

void ReaderController::Notify(const QString& text) {
    QRectF area = PictureArea();
    if (!area.isValid()) {
        area = QRectF(render_window->rect());
    }
    overlay->ShowMessage(text, area);
    LOG_INFO(Frontend, "[Reader] {}", text.toStdString());
}

// ---- Lookups ----

LookupFlow::Anchor ReaderController::AnchorFor(const QRectF& rows, qreal near_x) const {
    LookupFlow::Anchor anchor;
    anchor.owner = render_window;
    anchor.bounds = render_window->rect();
    anchor.keep_clear = rows.toAlignedRect();
    anchor.near_x = static_cast<int>(std::lround(near_x));
    return anchor;
}

void ReaderController::LookUp(const PresentedLine& presented, int offset, const QRectF& rows,
                              qreal near_x, bool quiet, int longest, int count_after) {
    anchor_rows = rows;
    anchor_near_x = near_x;
    lookups->SetPopupParent(render_window->window());
    if (!lookups->IsOpen()) {
        AskPictureBehind(); // there by the time the popup opens
    }
    lookups->Lookup(presented, offset, AnchorFor(rows, near_x), quiet, longest, count_after);
}

// ---- Reading with a controller's d-pad ----

void ReaderController::ReadPointerUsed(const QPointF* position) {
    if (!reading) {
        return;
    }
    if (position != nullptr) {
        // The first place seen is where the pointer lay; a tremble of a few pixels is no use of it.
        if (!read_pointer_known) {
            read_pointer_known = true;
            read_pointer_from = *position;
            return;
        }
        if (std::abs(position->x() - read_pointer_from.x()) <= ReadPointerSlop &&
            std::abs(position->y() - read_pointer_from.y()) <= ReadPointerSlop) {
            return;
        }
    }
    ++read_pointer_ends;
    SetReading(false);
}

void ReaderController::SetReading(bool on) {
    if (reading == on) {
        return;
    }
    reading = on;
    qInfo("lookup mode: %s", on ? "on" : "off");
    read_pointer_known = false;
    read_in_popup = false;
    read_at = -1;
    read_line = -1;
    read_landed_for = -1;
    read_looked_line = -1;
    read_lines.clear();
    read_words.clear();
    read_timer.stop();
    if (on) {
        cursor->Cancel(); // the stick's pointer goes as the words are walked
        hover_timer.stop();
        resting.reset();
        hovered_line = -1;
        hovered_offset = -1;
        RefreshPlaced();
    } else {
        lookups->Close();
    }
    UpdateMarks();
}

ReaderController::ReadState ReaderController::ReadingState() const {
    if (!reading) {
        return ReadState::Off;
    }
    if (ReaderSession::Instance().CurrentChoices()) {
        return ReadState::Game;
    }
    if (read_at < 0 || read_at >= read_words.size()) {
        return ReadState::Idle;
    }
    return read_in_popup && lookups->IsOpen() ? ReadState::Popup : ReadState::Text;
}

void ReaderController::ReadRefresh() {
    if (!reading) {
        return;
    }
    QSet<qint64> seen;
    for (const PlacedText& text : std::as_const(placed)) {
        if (text.presented.line.IsChoice()) {
            continue;
        }
        const qint64 id = text.presented.backlog_id;
        seen.insert(id);
        ReadLine& line = read_lines[id];
        if (line.request == 0 || line.text != text.presented.line.text) {
            line = ReadLine{};
            line.text = text.presented.line.text;
            ReadWalk(id, 0);
        }
    }
    for (auto it = read_lines.begin(); it != read_lines.end();) {
        it = seen.contains(it.key()) ? std::next(it) : read_lines.erase(it);
    }
    ReadRebuild();
}

void ReaderController::ReadWalk(qint64 id, int from, int until) {
    ReadLine& line = read_lines[id];
    static int requests = 0;
    const int request = ++requests;
    (until < 0 ? line.request : line.before_request) = request;
    if (from == 0 && until < 0) {
        line.before_request = request; // the whole line: a stretch asked about before is of no use
    }
    const QString text = until < 0 ? line.text : line.text.left(until);
    auto& session = ReaderSession::Instance();
    ReaderApp::DictionaryLookup* lookup = &session.Lookup();
    const QString game = session.NamesKey();
    const QHash<QString, QString> kinds = session.Settings().DictionaryKinds();
    read_worker.start([this, id, from, until, request, text, lookup, game, kinds] {
        QList<ReaderApp::WordWalk::Span> spans;
        QList<ReaderApp::LookupResult> heads;
        try {
            for (const ReaderApp::LineWord& word : lookup->LineWords(text, from, game)) {
                spans.append({word.first, word.last});
                heads.append(word.head);
            }
            // What a hover on each word will show, made now while nobody waits: the popup's
            // model of its headword is kept (PopupModel::Prepare).
            for (const ReaderApp::LookupResult& head : std::as_const(heads)) {
                if (!head.expression.isEmpty()) {
                    ReaderApp::PopupModel::PrepareText(head, kinds);
                }
            }
        } catch (const std::exception&) {
            spans.clear();
            heads.clear();
        }
        QMetaObject::invokeMethod(
            this,
            [this, id, from, until, request, spans, heads] {
                const auto found = read_lines.find(id);
                if (found == read_lines.end() || (until < 0 ? found->request : found->before_request) != request) {
                    return; // the line went, or was asked about again
                }
                // What stood before `from` stays (a match resized by hand), and what stands after `until`.
                qsizetype at = 0;
                while (at < found->spans.size() && found->spans.at(at).last < from) {
                    ++at;
                }
                while (at < found->spans.size() && (until < 0 || found->spans.at(at).first < until)) {
                    found->spans.removeAt(at);
                    found->heads.removeAt(at);
                }
                for (qsizetype i = 0; i < spans.size(); ++i) {
                    found->spans.insert(at + i, spans.at(i));
                    found->heads.insert(at + i, heads.at(i));
                }
                found->unknown.clear();
                found->walked = true;
                ReadRebuild();
                UpdateMarks();
            },
            Qt::QueuedConnection);
    });
}

void ReaderController::WordsOf(const ReaderApp::PresentedLine& presented,
                               std::function<void(const QList<ReaderApp::LineWord>&)> callback) {
    auto& session = ReaderSession::Instance();
    ReaderApp::DictionaryLookup* lookup = &session.Lookup();
    const QString game = presented.game.isEmpty() ? session.NamesKey() : session.NamesKeyOf(presented.game);
    read_worker.start([this, text = presented.line.text, lookup, game, callback = std::move(callback)] {
        QList<ReaderApp::LineWord> words;
        try {
            words = lookup->LineWords(text, 0, game);
        } catch (const std::exception&) {
            words.clear();
        }
        QMetaObject::invokeMethod(this, [words, callback] { callback(words); }, Qt::QueuedConnection);
    });
}

bool ReaderController::LineShown() const {
    const auto& session = ReaderSession::Instance();
    if (!session.IsActive() || !session.Profile().loaded || !session.Current() || session.CurrentChoices()) {
        return false;
    }
    const PresentedLine& line = *session.Current();
    // A script that reports no windows says nothing of a line's end either.
    return line.line.window.isEmpty() || std::ranges::any_of(session.OnScreen(), [&line](const ReaderApp::ScreenText& text) {
               return text.presented.backlog_id == line.backlog_id;
           });
}

bool ReaderController::LineReadBefore() const {
    return line_read_before && Reader::ConsoleTraits::HasNextChoice && LineShown();
}

void ReaderController::SkipToUnread() {
    const int request = ++skip_request;
    if (Reader::Emu::SkippingToUnread()) {
        Reader::Emu::StopSkipToUnread();
        return;
    }
    if (!(host.is_running && host.is_running())) {
        return;
    }
    if (!LineReadBefore()) {
        Notify(tr("This line is unread"));
        return;
    }
    lookups->Close();
    auto& session = ReaderSession::Instance();
    session.AfterWrites([this, request, game = session.GameKey()] {
        std::shared_ptr<const Reader::ReadLines> read;
        try {
            read = ReaderSession::Instance().Database().LinesRead(game);
        } catch (const std::exception& error) {
            LOG_ERROR(Frontend, "[Reader] Could not load the lines that were read: {}", error.what());
            return;
        }
        QMetaObject::invokeMethod(
            this,
            [this, request, game, read] {
                if (request == skip_request && ReaderSession::Instance().IsActive() &&
                    ReaderSession::Instance().GameKey() == game) {
                    LOG_INFO(Frontend, "[Reader] {} lines were read before", read->Size());
                    Reader::Emu::SkipToUnread(read);
                }
            },
            Qt::QueuedConnection);
    });
}

void ReaderController::ReadRebuild() {
    using ReaderApp::WordWalk::Word;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QList<Word> words;
    read_vertical.clear();
    bool all_walked = true;
    qint64 newest = -1;
    int newest_text = -1;
    for (int t = 0; t < placed.size(); ++t) {
        const PlacedText& text = placed.at(t);
        if (text.presented.line.IsChoice()) {
            continue;
        }
        const qint64 id = text.presented.backlog_id;
        const auto line = read_lines.find(id);
        if (line == read_lines.end() || !line->walked) {
            all_walked = false;
            continue;
        }
        if (id > newest) {
            newest = id;
            newest_text = t;
        }
        // Which words are new (not in Anki or reviewed fewer times than the reviews threshold,
        // and neither ignored nor passed over as common): asked of this
        // computer's copy of the deck, now and then (it fills in the background, and a card just
        // made or the setting changes it).
        if (line->unknown.size() != line->spans.size() || now - line->known_at > 2000) {
            line->unknown.clear();
            line->common.clear();
            const LookupFlow::NewWordRule rule = LookupFlow::NewWordRule::Now();
            for (int i = 0; i < line->spans.size(); ++i) {
                const LookupFlow::Judged judged = lookups->Judge(text.presented, line->heads.at(i), line->spans.at(i).first,
                                                                 line->spans.at(i).last, rule);
                line->unknown.append(judged.is_new);
                line->common.append(judged.common);
            }
            line->known_at = now;
        }
        QList<QRectF> cells;
        for (const PlacedText::Glyph& glyph : text.characters) {
            cells.append(glyph.drawn);
        }
        const bool vertical = ReaderApp::WordWalk::Vertical(cells);
        read_vertical.insert(t, vertical);
        for (int i = 0; i < line->spans.size(); ++i) {
            const ReaderApp::WordWalk::Span span = line->spans.at(i);
            // Where it is drawn: its characters on the line (or column) it begins on.
            QRectF place;
            for (const PlacedText::Glyph& glyph : text.characters) {
                if (glyph.offset < span.first || glyph.offset > span.last) {
                    continue;
                }
                if (place.isNull()) {
                    if (glyph.offset != span.first) {
                        break; // its first character is not drawn yet
                    }
                    place = glyph.drawn;
                } else if (vertical ? glyph.drawn.center().x() > place.left() && glyph.drawn.center().x() < place.right()
                                    : glyph.drawn.center().y() > place.top() && glyph.drawn.center().y() < place.bottom()) {
                    place = place.united(glyph.drawn);
                }
            }
            words.append(Word{t, span, place, line->unknown.at(i), line->common.at(i)});
        }
    }
    read_words = words;
    read_at = -1;
    for (int i = 0; i < read_words.size(); ++i) {
        const Word& word = read_words.at(i);
        if (placed.at(word.text).presented.backlog_id == read_line && word.span.first == read_span.first) {
            read_at = i;
            read_span = word.span;
            break;
        }
    }
    if (all_walked && !read_words.isEmpty() && (read_at < 0 || newest != read_landed_for)) {
        // A new line: the cursor waits on its first word not in Anki, else on its first word.
        read_landed_for = newest;
        int land = ReaderApp::WordWalk::Landing(read_words, newest_text);
        if (land < 0) {
            land = ReaderApp::WordWalk::Landing(read_words);
        }
        read_at = -1;
        read_landed = true;
        ReadGo(land);
        return;
    }
    // The cursor's word has been drawn since (a line typed out), or its line moved.
    if (read_at >= 0 && !read_words.at(read_at).place.isNull() &&
        (read_looked_line != read_line || !(read_looked == read_span)) && !read_timer.isActive()) {
        read_timer.start();
    }
}

void ReaderController::ReadGo(int to) {
    if (to < 0 || to >= read_words.size() || to == read_at) {
        return;
    }
    const ReaderApp::WordWalk::Word& word = read_words.at(to);
    read_at = to;
    read_line = placed.at(word.text).presented.backlog_id;
    read_span = word.span;
    read_in_popup = false;
    UpdateMarks();
    if (!word.place.isNull()) {
        ReadFollow();
    }
}

void ReaderController::ReadFollow() {
    // Look up immediately after a pause; rapid repeated steps (holding the d-pad) debounce until
    // movement stops so intermediate words are skipped without delaying single steps.
    const bool quick = read_stepped.isValid() && read_stepped.elapsed() < ReadFollowMs;
    read_stepped.start();
    if (quick || read_timer.isActive()) {
        read_timer.start();
        return;
    }
    ReadLookup();
}

void ReaderController::ReadLookup() {
    if (opened->IsActive()) {
        return; // the line has its own words out; the popup comes back with the last of them gone
    }
    if (ReadingState() != ReadState::Text || read_at < 0 || read_at >= read_words.size()) {
        return;
    }
    const ReaderApp::WordWalk::Word& word = read_words.at(read_at);
    const PlacedText& text = placed.at(word.text);
    for (const PlacedText::Glyph& glyph : text.characters) {
        if (glyph.offset == word.span.first) {
            read_looked_line = read_line;
            read_looked = word.span;
            // The pointer's own lookup at that character, no further than the cursor's word.
            LookUp(text.presented, word.span.first, RowOf(text, glyph), glyph.drawn.left(), false,
                   word.span.last - word.span.first + 1,
                   read_landed ? LookupFlow::CountOnUse : LookupFlow::CountSteppedAfterMs);
            return;
        }
    }
}

void ReaderController::ReadResize(int by) {
    const auto line = read_lines.find(read_line);
    if (read_at < 0 || line == read_lines.end()) {
        return;
    }
    for (int i = 0; i < line->spans.size(); ++i) {
        if (line->spans.at(i).first != read_span.first) {
            continue;
        }
        const ReaderApp::WordWalk::Span resized = ReaderApp::WordWalk::Resized(
            line->text, line->spans.at(i), by, ReaderApp::DictionaryLookup::MaxScanLength);
        if (resized == line->spans.at(i)) {
            return;
        }
        // The words after it are found again from its new end.
        line->spans.resize(i + 1);
        line->heads.resize(i + 1);
        line->spans[i] = resized;
        line->heads[i] = ReaderApp::LookupResult{};
        line->unknown.clear();
        read_span = resized;
        ReadWalk(read_line, resized.last + 1);
        ReadRebuild();
        UpdateMarks();
        ReadFollow();
        return;
    }
}

void ReaderController::ReadMoveStart(int by) {
    const auto line = read_lines.find(read_line);
    if (read_at < 0 || line == read_lines.end()) {
        return;
    }
    for (int i = 0; i < line->spans.size(); ++i) {
        const ReaderApp::WordWalk::Span was = line->spans.at(i);
        if (was.first != read_span.first) {
            continue;
        }
        const ReaderApp::WordWalk::Span moved =
            ReaderApp::WordWalk::StartMoved(line->text, was, by, ReaderApp::DictionaryLookup::MaxScanLength);
        if (moved == was) {
            return;
        }
        line->spans[i] = moved;
        line->heads[i] = ReaderApp::LookupResult{};
        // The words it now begins inside of go, and what is left before it is divided again.
        while (i > 0 && line->spans.at(i - 1).last >= moved.first) {
            --i;
            line->spans.removeAt(i);
            line->heads.removeAt(i);
        }
        line->unknown.clear();
        read_span = moved;
        if (const int from = i > 0 ? line->spans.at(i - 1).last + 1 : 0; from < moved.first) {
            ReadWalk(read_line, from, moved.first);
        }
        ReadRebuild();
        UpdateMarks();
        ReadFollow();
        return;
    }
}

void ReaderController::ReadKeyPressed(ReadKey key) {
    using ReaderApp::WordWalk::Way;
    if (!reading) {
        return;
    }
    if (key == ReadKey::Popup || key == ReadKey::Text) {
        read_in_popup = key == ReadKey::Popup && lookups->IsOpen();
        if (read_in_popup) {
            lookups->CountLookup();
        }
        return;
    }
    if (read_at < 0 || read_at >= read_words.size() || ReadingState() == ReadState::Game) {
        return;
    }
    read_landed = false;
    switch (key) {
    case ReadKey::Left:
    case ReadKey::Right:
    case ReadKey::Up:
    case ReadKey::Down: {
        const Way way = key == ReadKey::Left ? Way::Left : key == ReadKey::Right ? Way::Right : key == ReadKey::Up ? Way::Up : Way::Down;
        ReadGo(ReaderApp::WordWalk::Move(read_words, read_at, way, read_vertical.value(read_words.at(read_at).text)));
        break;
    }
    case ReadKey::UnknownBefore:
    case ReadKey::UnknownNext:
        ReadGo(ReaderApp::WordWalk::StepUnknown(read_words, read_at, key == ReadKey::UnknownNext ? 1 : -1));
        break;
    case ReadKey::Shorter:
    case ReadKey::Longer:
        ReadResize(key == ReadKey::Longer ? 1 : -1);
        break;
    case ReadKey::StartBefore:
    case ReadKey::StartAfter:
        ReadMoveStart(key == ReadKey::StartAfter ? 1 : -1);
        break;
    default:
        break;
    }
}

QString ReaderController::ReadingSaid() const {
    static const char* const states[] = {"off", "idle", "text", "popup", "game"};
    QString said = QStringLiteral("reading %1").arg(QLatin1String(states[static_cast<int>(ReadingState())]));
    if (read_at >= 0 && read_at < read_words.size()) {
        const ReaderApp::WordWalk::Word& word = read_words.at(read_at);
        int unknown = 0;
        int common = 0;
        for (const ReaderApp::WordWalk::Word& each : read_words) {
            unknown += each.unknown ? 1 : 0;
            common += each.common ? 1 : 0;
        }
        said += QStringLiteral(", word %1 of %2 \"%3\"%4, %5 new, %6 common, popup %7")
                    .arg(read_at + 1)
                    .arg(read_words.size())
                    .arg(placed.at(word.text).presented.line.text.mid(word.span.first, word.span.last - word.span.first + 1),
                         word.unknown ? QStringLiteral(" (new)") : word.common ? QStringLiteral(" (common)") : QString())
                    .arg(unknown)
                    .arg(common)
                    .arg(lookups->IsOpen() ? QStringLiteral("open") : QStringLiteral("closed"));
    }
    return said;
}

void ReaderController::MineSentence() {
    auto& session = ReaderSession::Instance();
    if (!session.Current()) {
        Notify(tr("No lines read yet"));
        return;
    }
    session.NoteInteraction();
    lookups->MineSentence(*session.Current());
}

// ---- The pointer ----

void ReaderController::OnGamePress(const QPointF& position) {
    if (!ReaderSession::Instance().IsActive() || !Reader::Engine::Instance().ChoiceShown()) {
        return;
    }
    RefreshPlaced();
    for (const PlacedText& text : std::as_const(placed)) {
        if (const int answer = text.AnswerAt(position); answer >= 0) {
            Reader::Engine::Instance().MarkAnswer(answer);
            return;
        }
    }
}

bool ReaderController::OnPointerPress(const QPointF& position, bool left_button) {
    ReadPointerUsed(nullptr); // a pointer's button: reading with the d-pad is over
    hover_timer.stop();
    resting.reset();
    down = Down{};
    if (!left_button) {
        return false;
    }
    auto& session = ReaderSession::Instance();
    if (!session.IsActive()) {
        return false;
    }
    down.position = position;
    if (lookups->IsAsking()) {
        // A card is waiting to hear about its audio: a click anywhere else calls it off, and
        // does nothing besides.
        lookups->CancelQuestions();
        down.kind = DownKind::Swallow;
        return true;
    }
    // The picture may have moved since the last look.
    RefreshPlaced();
    const PlacedText::Hit hit = HitAt(position);
    if (opened->IsActive() && !lookups->IsOpen() && hit.kind != PlacedText::HitKind::Character) {
        // A click on a word looks it up in the open line too; beside the words it closes the line.
        opened->Close();
        down.kind = DownKind::Swallow;
        return true;
    }
    if (voice->On() && !lookups->IsOpen() && hit.kind != PlacedText::HitKind::Character) {
        voice->End(); // beside the words: a press like a button's
        down.kind = DownKind::Swallow;
        return true;
    }
    const bool pressing = PlayingByPresses();
    down.at = QDateTime::currentMSecsSinceEpoch();
    if (hit.kind == PlacedText::HitKind::Outside) {
        if (lookups->IsOpen()) {
            // Beside an open popup: the click closes it and never clicks what lies beneath.
            down.kind = DownKind::Scrim;
            return true;
        }
        if (pressing) {
            // Touch play: the player goes on; while a choice is up a click beside it would
            // confirm whatever answer is lit, so it does nothing (an answer is clicked).
            const bool choice = std::any_of(placed.begin(), placed.end(), [](const PlacedText& text) {
                return text.presented.line.IsChoice();
            });
            down.kind = choice ? DownKind::Swallow : DownKind::GoOn;
            return true;
        }
        return false;
    }
    // A press that begins inside a text box is the reader's: looking a word up cannot advance the
    // text. An answer of a game with a mouse is picked by a click, and looked up by a long press.
    down.presented = hit.text->presented;
    down.rows = hit.text->rows;
    const auto& line = down.presented.line;
    const bool clicked = !pressing && line.IsChoice() && !line.IsMenu() && Mouse().present && Mouse().present();
    if (hit.kind == PlacedText::HitKind::Character) {
        down.kind = DownKind::Character;
        down.offset = hit.glyph->offset;
        down.near_x = hit.glyph->drawn.left();
        down.rows = RowOf(*hit.text, *hit.glyph);
        if (clicked) {
            down.kind = DownKind::ClickAnswer;
        } else if (pressing && down.presented.line.IsChoice()) {
            // Touch play: an answer picked (a long press still looks its word up).
            down.kind = DownKind::Answer;
            down.answer = static_cast<int>(
                down.presented.line.text.left(down.offset).count(QLatin1Char('\n')));
        }
    } else if (clicked) {
        down.kind = DownKind::ClickAnswer; // the box is as wide as the widest answer: beside a shorter one's words
    } else if (pressing && !down.presented.line.IsChoice()) {
        down.kind = DownKind::GoOn; // in a message's box beside its words
    } else {
        down.kind = DownKind::Box;
    }
    return true;
}

void ReaderController::OnPointerMove(const QPointF& position) {
    ReadPointerUsed(&position);
    if (down.kind != DownKind::None) {
        if (std::abs(position.x() - down.position.x()) > ClickSlop ||
            std::abs(position.y() - down.position.y()) > ClickSlop) {
            down.moved = true;
        }
        return;
    }
    // Where the pointer really is decides first: over the popup (or the question about a
    // card's audio) it is in the popup, whatever the game's window still says it saw under it,
    // and nothing behind it is looked up.
    if (PointerOnOwnWindow()) {
        hover_timer.stop();
        resting.reset();
        PointerOver(position, true);
        return;
    }
    PointerOver(position, false);
    HoverAt(position);
}

bool ReaderController::PointerOnOwnWindow() const {
    // The popup's box: its window can be the whole game's, and stay while the popup is closed.
    const QPoint global = PointerPosition();
    const LookupPopup* popup = lookups->Popup();
    const QWidget* prompt = lookups->Prompt();
    return (popup != nullptr && popup->IsOpen() && popup->Box().contains(global)) ||
           (prompt != nullptr && prompt->isVisible() && prompt->geometry().contains(global));
}

bool ReaderController::PointerInsideNow() {
    const LookupPopup* popup = lookups->Popup();
    if (!popup || !popup->IsOpen()) {
        return false;
    }
    // The controller's cursor while it is in use, the mouse otherwise.
    const bool stick = cursor->IsActive();
    const QPoint global = stick ? render_window->mapToGlobal(cursor->Position().toPoint())
                                : PointerPosition();
    if (stick ? popup->Box().contains(global) : popup->Covers(global)) {
        return true;
    }
    const QPointF position = stick ? cursor->Position()
                                   : QPointF(render_window->mapFromGlobal(global));
    return KeptByPopup(position, HitAt(position));
}

void ReaderController::PointerOver(const QPointF& position, bool on_popup) {
    if (!lookups->IsOpen()) {
        return;
    }
    // On the popup, on the word the popup is about, on a word it covers, or between its word and
    // it: the popup is in use.
    lookups->PointerMoved(on_popup || KeptByPopup(position, HitAt(position)));
}

void ReaderController::OnPointerRelease(const QPointF&) {
    const Down released = down;
    down = Down{};
    if (released.moved) {
        return;
    }
    const bool held = QDateTime::currentMSecsSinceEpoch() - released.at >= LongPressMs;
    switch (released.kind) {
    case DownKind::GoOn:
        if (lookups->IsOpen()) {
            lookups->Close();
        } else {
            GoOn();
        }
        break;
    case DownKind::Answer:
        if (!held) {
            if (lookups->IsOpen()) {
                lookups->Close();
            } else {
                PickAnswer(released.answer);
            }
            break;
        }
        [[fallthrough]];
    case DownKind::ClickAnswer:
        if (released.kind == DownKind::ClickAnswer && (!held || released.offset < 0)) {
            // The answer is picked whether or not a popup is up: resting on the word may have opened it.
            hover_timer.stop();
            resting.reset();
            lookups->Close();
            OnGamePress(released.position);
            Mouse().click(released.position);
            break;
        }
        [[fallthrough]];
    case DownKind::Character:
        hovered_line = released.presented.backlog_id;
        hovered_offset = released.offset;
        LookUp(released.presented, released.offset, released.rows, released.near_x, false);
        break;
    case DownKind::Box:
    case DownKind::Scrim:
        lookups->Close();
        break;
    case DownKind::Swallow:
    case DownKind::None:
        break;
    }
}

ReaderController::GameMouse& ReaderController::Mouse() {
    static GameMouse mouse;
    return mouse;
}

bool ReaderController::PlayingByPresses() const {
    auto& session = ReaderSession::Instance();
    return session.IsActive() && session.Settings().TouchPlay() &&
           Games::TouchOf(session.GameKey()) == QStringLiteral("press");
}

void ReaderController::PressGameButton(int input) {
    Reader::Emu::PressButton(input, true);
    QTimer::singleShot(Reader::ConsoleTraits::ButtonPressMs, this, [input] { Reader::Emu::PressButton(input, false); });
}

void ReaderController::GoOn() {
    PressGameButton(Reader::ConsoleTraits::ButtonYes);
}

void ReaderController::PickAnswer(int answer) {
    if (!Reader::Engine::Instance().Cursor()) {
        Notify(tr("Use the controller to choose answers in this game"));
        return;
    }
    pick_answer = answer;
    pick_presses = 0;
    pick_last = std::numeric_limits<int>::min();
    pick_stuck = 0;
    PickStep();
}

void ReaderController::PickStep() {
    const auto cursor = Reader::Engine::Instance().Cursor();
    if (!cursor || pick_answer < 0 || pick_presses >= MaxPickPresses) {
        pick_answer = -1;
        return;
    }
    if (cursor->index == pick_answer) {
        pick_answer = -1;
        GoOn();
        return;
    }
    // A press that leaves the cursor where it was, twice: something else has the input (a game's
    // lesson over its first choice wants the confirm button first). Confirm once.
    pick_stuck = cursor->index == pick_last ? pick_stuck + 1 : 0;
    pick_last = cursor->index;
    if (pick_stuck >= 2) {
        pick_stuck = 0;
        pick_last = std::numeric_limits<int>::min();
        GoOn();
        ++pick_presses;
        QTimer::singleShot(Reader::ConsoleTraits::PickStepMs, this, [this] { PickStep(); });
        return;
    }
    const bool forward = cursor->index < pick_answer;
    namespace Traits = Reader::ConsoleTraits;
    PressGameButton(cursor->horizontal ? (forward ? Traits::ButtonRight : Traits::ButtonLeft)
                                       : (forward ? Traits::ButtonDown : Traits::ButtonUp));
    ++pick_presses;
    QTimer::singleShot(Reader::ConsoleTraits::PickStepMs, this, [this] { PickStep(); });
}

void ReaderController::HoverAt(const QPointF& position) {
    auto& session = ReaderSession::Instance();
    if (!session.IsActive()) {
        return;
    }
    const QString mode = session.Settings().HoverLookup();
    const bool wanted =
        mode == QStringLiteral("always") ||
        (mode == QStringLiteral("shift") &&
         QGuiApplication::keyboardModifiers().testFlag(Qt::ShiftModifier));
    if (!wanted) {
        hover_timer.stop();
        resting.reset();
        hovered_line = -1;
        hovered_offset = -1;
        return;
    }
    RefreshPlaced();
    RestOn(position, 0); // Coalesce mouse events without waiting for the controller pointer.
}

bool ReaderController::KeptByPopup(const QPointF& position, const PlacedText::Hit& hit) const {
    const LookupPopup* popup = lookups->Popup();
    if (!lookups->IsOpen() || !popup || !popup->IsOpen()) {
        // Not up yet (the dictionary is still being asked), or gone.
        return false;
    }
    const QRectF box{QPointF(render_window->mapFromGlobal(popup->Box().topLeft())),
                     QSizeF(popup->Box().size())};
    if (box.contains(position)) {
        return true;
    }
    const bool popups_word = hit.kind == PlacedText::HitKind::Character &&
                             lookups->IsAbout(hit.text->presented.backlog_id, hit.glyph->offset);
    return ReaderApp::KeptByPopup(position, hit, popups_word, box, anchor_rows);
}

void ReaderController::RestOn(const QPointF& position, int delay_ms) {
    const PlacedText::Hit hit = HitAt(position);
    if (KeptByPopup(position, hit)) {
        // The popup's own word, a word under the popup and the gap between them are the
        // popup's: nothing there is looked up.
        hover_timer.stop();
        resting.reset();
        hovered_line = -1;
        hovered_offset = -1;
        return;
    }
    if (hit.kind != PlacedText::HitKind::Character) {
        // Where no word begins nothing happens, and a popup that is open stays. The character
        // last rested on is forgotten: coming back to it is a new rest and looks it up again
        // (kept, a word looked up once could not be looked up by hovering until the pointer
        // had rested on another, nor one left before its lookup began).
        hover_timer.stop();
        resting.reset();
        hovered_line = -1;
        hovered_offset = -1;
        return;
    }
    const qint64 line = hit.text->presented.backlog_id;
    if (line == hovered_line && hit.glyph->offset == hovered_offset) {
        return; // still on the character rested on last (looked up, or about to be)
    }
    hovered_line = line;
    hovered_offset = hit.glyph->offset;
    Down target;
    target.kind = DownKind::Character;
    target.presented = hit.text->presented;
    target.offset = hit.glyph->offset;
    target.rows = RowOf(*hit.text, *hit.glyph);
    target.near_x = hit.glyph->drawn.left();
    target.position = position;
    resting = target;
    hover_timer.start(delay_ms);
}

// ---- The cursor, for a controller ----

void ReaderController::ApplyCursorSettings() {
    const auto& settings = ReaderSession::Instance().Settings();
    cursor->Configure(settings.CursorButton(), settings.CursorSpeed(), settings.CursorToggle());
    // The statistics button: a press pauses or resumes them. The cursor's button wins when
    // both are set to the same one. Input arrives on whatever thread reads the controller.
    const int stats_button = settings.StatsButton() == settings.CursorButton() ? -1
                                                                               : settings.StatsButton();
    Reader::InputFilter::Instance().SetPauseButton(stats_button, [this] {
        QMetaObject::invokeMethod(this, [this] { action_pause_stats->toggle(); },
                                  Qt::QueuedConnection);
    });
    // The menu button: gives way to the other two.
    const int menu_button =
        settings.MenuButton() == settings.CursorButton() || settings.MenuButton() == stats_button
            ? -1
            : settings.MenuButton();
    Reader::InputFilter::Instance().SetMenuButton(menu_button, [this] {
        QMetaObject::invokeMethod(this, [this] { RunAction(QStringLiteral("reader_menu")); }, Qt::QueuedConnection);
    });
}

void ReaderController::RefreshSticks() {
    // The stick as the game last saw it would stay where it was while the cursor has it.
    Reader::Emu::RestSticks();
}

void ReaderController::OnCursorActive(bool active) {
    if (active) {
        RefreshPlaced();
        cursor->SetBounds(QRectF(render_window->rect()));
        // Put at the start of the text it points at nothing yet; left where it was, it has
        // not been pointed anywhere this time.
        cursor_pointed = ReaderSession::Instance().Settings().CursorHome();
        HomeCursor();
        OnCursorMoved(false);
    } else {
        hover_timer.stop();
        resting.reset();
        hovered_line = -1;
        hovered_offset = -1;
        overlay->SetCursor(false, {}, std::nullopt);
    }
}

/**
 * A new text has the cursor at its start, just before the first character, so that the way to
 * a word is always the same. Within one text the cursor stays where it was left. As a setting
 * it stays where it was left throughout, and only starts out in the middle of the picture.
 */
void ReaderController::HomeCursor() {
    const bool home = ReaderSession::Instance().Settings().CursorHome();
    if (home && !placed.isEmpty()) {
        const PlacedText& text = placed.first();
        const qint64 line = text.presented.backlog_id;
        if (cursor_homed_for == line) {
            return;
        }
        cursor_homed_for = line;
        const PlacedText::Glyph& first = text.characters.first();
        cursor->Place(QPointF(first.touch.left() - 1, first.drawn.center().y()));
    } else if (cursor_homed_for == -2) {
        cursor_homed_for = -1;
        QRectF area = PictureArea();
        if (!area.isValid()) {
            area = QRectF(render_window->rect());
        }
        cursor->Place(area.center());
    }
}

void ReaderController::ShowCursor() {
    if (!cursor->IsActive()) {
        return;
    }
    const QPointF position = cursor->Position();
    std::optional<QRectF> character;
    if (ReaderSession::Instance().Settings().CursorFrame()) {
        const PlacedText::Hit hit = HitAt(position);
        if (hit.kind == PlacedText::HitKind::Character) {
            character = hit.glyph->drawn;
        }
    }
    overlay->SetCursor(true, position, character);
}

void ReaderController::OnCursorMoved(bool by_player) {
    if (!cursor->IsActive()) {
        return;
    }
    if (by_player) {
        ReadPointerUsed(nullptr); // the stick pointer in use (not a cursor put on a new line)
    }
    if (by_player && !cursor_pointed) {
        // Moved by the player: from here on, what it rests on was pointed at.
        cursor_pointed = true;
        hovered_line = -1;
        hovered_offset = -1;
    }
    ShowCursor();
    const QPointF position = cursor->Position();
    const LookupPopup* popup = lookups->Popup();
    const bool over_popup =
        popup->IsOpen() &&
        popup->Box().contains(render_window->mapToGlobal(position.toPoint()));
    PointerOver(position, over_popup);
    if (!cursor_pointed || over_popup || reading) {
        hover_timer.stop();
        resting.reset();
        hovered_line = -1;
        hovered_offset = -1;
        return;
    }
    RestOn(position, ReaderSession::Instance().Settings().PointerHoverDelayMs());
}

/// A click at the cursor, for whatever of the reader's is there: a word, the popup's box, or
/// nothing, which closes the popup as a click beside it would.
void ReaderController::CursorClick() {
    if (!cursor->IsActive()) {
        return;
    }
    const QPointF position = cursor->Position();
    LookupPopup* popup = lookups->Popup();
    const QPoint global = render_window->mapToGlobal(position.toPoint());
    if (AudioPrompt* prompt = lookups->Prompt();
        prompt->isVisible() && prompt->geometry().contains(global)) {
        // One of the question's buttons, or the space between them.
        if (auto* button =
                qobject_cast<QAbstractButton*>(prompt->childAt(prompt->mapFromGlobal(global)))) {
            button->click();
        }
        return;
    }
    if (popup->IsOpen() && popup->Box().contains(global)) {
        const QPoint local = popup->mapFromGlobal(global);
        for (const QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, QPointF(local), QPointF(global), Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                              Qt::NoModifier);
            QCoreApplication::sendEvent(popup, &event);
        }
        return;
    }
    if (OnPointerPress(position, true)) {
        OnPointerRelease(position);
    }
}

// ---- The windows that lie over the game ----

bool ReaderController::eventFilter(QObject* watched, QEvent* event) {
    switch (event->type()) {
    case QEvent::Move:
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::Hide:
    case QEvent::ParentChange:
    case QEvent::WindowStateChange:
        sync_timer.start();
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

void ReaderController::SyncWindows() {
    auto& session = ReaderSession::Instance();
    QWidget* top = render_window->window();
    // The render window is a window of its own at times (full screen, or when the game is not
    // shown inside the main window): what lies over it belongs to that window then.
    if (top != main_window && top != nullptr) {
        top->removeEventFilter(this);
        top->installEventFilter(this);
    }
    if (overlay->parentWidget() != top) {
        overlay->setParent(top, overlay->windowFlags());
    }
    lookups->SetPopupParent(top);

    const bool shown = session.IsActive() && render_window->isVisible() && top &&
                       !top->isMinimized() && dialogs_open == 0;
    const QRect global(render_window->mapToGlobal(QPoint(0, 0)), render_window->size());
    cursor->SetBounds(QRectF(render_window->rect()));
    const bool geometry_changed = overlay->geometry() != global;
    const QRectF picture = PictureArea();
    if (geometry_changed) {
        overlay->setGeometry(global);
    }
    if (geometry_changed || picture != last_picture) {
        opened->Close(true); // its letters are cut for the size before
        last_picture = picture;
        // The picture's place in the window changes with the window's size or core layout.
        RefreshPlaced();
        UpdateMarks();
        UpdateSessionLine();
    }
    const bool overlay_wanted = shown && overlay->HasContent();
    if (overlay->isVisible() != overlay_wanted) {
        overlay->setVisible(overlay_wanted);
        lookups->Popup()->OverOthers(overlay_wanted); // the popup's layer stays above this one
    }
    if (lookups->IsOpen()) {
        if (!shown) {
            lookups->Close();
        } else {
            lookups->Reposition(AnchorFor(anchor_rows, anchor_near_x));
        }
    }
    if (!shown) {
        lookups->Popup()->PutAway(); // its window, where it stays while the popup is closed
    }
    if (!shown && dialogs_open == 0) {
        lookups->CancelQuestions();
    }
}

// ---- The game's picture, for cards ----

void ReaderController::UpdateBackdrop() {
    // The blur behind a see-through popup, drawn here where no compositor does it (on Windows
    // DWM does: LookupPopup::UpdateBackdropBlur). The game's picture is taken small, blurred
    // whole, and the part the popup stands on is handed to the popup, which draws it under its
    // page. Over anything that is not the game's picture (no game, the bars beside it) there
    // is nothing to blur and the popup is as it was.
    LookupPopup* popup = lookups->Popup();
    const QRectF picture = PictureArea();
    if (!popup->IsOpen() || !popup->WantsBackdrop() || !picture.isValid() || !host.grab_picture ||
        !host.is_powered_on || !host.is_powered_on()) {
        popup->SetBackdrop(QImage());
        backdrop_at = QRect();
        return;
    }
    if (popup->InLayer()) {
        AskPictureBehind();
        return;
    }
    // Where the popup stands in the render window: where the reader placed it (a window
    // manager may show it elsewhere), else where it is on the screen.
    const QVariant placed = popup->property("placed_at");
    const QPoint corner = placed.isValid() && popup->parentWidget() != nullptr &&
                                  popup->parentWidget()->window() == render_window->window()
                              ? render_window->mapFrom(render_window->window(), placed.toPoint())
                              : render_window->mapFromGlobal(popup->mapToGlobal(QPoint(0, 0)));
    const QRect at(corner, popup->size());
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!backdrop_asking && now - backdrop_asked_ms >= 280) {
        backdrop_asking = true;
        backdrop_asked_ms = now;
        const double window_width = picture.width();
        CaptureFrame(480, [this, window_width](const QImage& frame) {
            backdrop_asking = false;
            if (frame.isNull() || window_width <= 0) {
                return;
            }
            // As strong as the page's own blur(8px) would be, at the frame's size.
            backdrop_frame = ReaderApp::Blurred(frame, 8.0 * frame.width() / window_width);
            backdrop_fresh = true;
            UpdateBackdrop();
        });
    }
    if (backdrop_frame.isNull() || (at == backdrop_at && !backdrop_fresh)) {
        return;
    }
    backdrop_at = at;
    backdrop_fresh = false;
    popup->SetBackdrop(ReaderApp::PartUnder(backdrop_frame, picture, at));
}

void ReaderController::AskPictureBehind() {
    // Where the page draws what is behind its box, it is given the whole picture: the box may then
    // go anywhere over it. Made small, blurred and packed away from the window's thread.
    LookupPopup* popup = lookups->Popup();
    const QRectF picture = PictureArea();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (backdrop_asking || now - backdrop_asked_ms < 280 || !popup->InLayer() || !popup->WantsBackdrop() ||
        !picture.isValid() || !host.grab_picture || !host.is_powered_on || !host.is_powered_on()) {
        return;
    }
    backdrop_asking = true;
    backdrop_asked_ms = now;
    CaptureFrame(480, [self = QPointer<ReaderController>(this), picture](const QImage& frame) {
        if (!self) {
            return;
        }
        if (frame.isNull()) {
            self->backdrop_asking = false;
            return;
        }
        QThreadPool::globalInstance()->start([self, picture, frame] {
            const QByteArray packed = LookupPopup::EncodePicture(
                ReaderApp::Blurred(frame, 8.0 * frame.width() / picture.width()));
            QMetaObject::invokeMethod(qApp, [self, picture, packed] {
                if (!self) {
                    return;
                }
                self->backdrop_asking = false;
                if (self->lookups && self->lookups->Popup()->WantsBackdrop()) {
                    self->lookups->Popup()->SetPictureBehind(
                        packed, picture.translated(self->render_window->mapToGlobal(QPoint(0, 0))));
                }
            });
        });
    });
}

void ReaderController::CaptureFrame(int max_width, std::function<void(const QImage&)> callback) {
    TryCapture(max_width, std::move(callback), 8);
}

void ReaderController::TryCapture(int max_width, std::function<void(const QImage&)> callback,
                                  int tries_left) {
    Q_UNUSED(tries_left);
    if (!host.is_powered_on || !host.is_powered_on() || !host.grab_picture) {
        callback(QImage());
        return;
    }
    const int width = std::max(max_width, 320);
    const QPointer<ReaderController> self(this);
    host.grab_picture([self, width, callback](const QImage& frame) {
        if (!self) {
            return;
        }
        QImage picture = frame;
        if (!picture.isNull() && picture.width() > width) {
            picture = picture.scaledToWidth(width, Qt::SmoothTransformation);
        }
        callback(picture);
    });
}

} // namespace ReaderUi
