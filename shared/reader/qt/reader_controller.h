// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QHash>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include "reader/core/types.h"
#include "reader/desktop/discord_presence.h"
#include "reader/desktop/screen_text.h"
#include "reader/qt/host.h"
#include "reader/qt/line_voice.h"
#include "reader/qt/lookup_flow.h"
#include "reader/qt/reader_cursor.h"
#include "reader/qt/reader_overlay.h"

class QAction;
class QDialog;
class QMainWindow;
class QMenu;

namespace Core {
class System;
}

namespace ReaderUi {

/**
 * The reader layer of the desktop app: makes the text a game shows something to click. A
 * click on a word of the game's own text looks it up and shows the popup beside it, no click
 * that begins in a text box reaches the game, and the reader's actions (TriggerAction) do the
 * rest (cards, the backlog, statistics). The desktop sibling of the Android app's
 * ReaderOverlay.
 */
class ReaderController : public QObject, public ReaderPointerFilter {
    Q_OBJECT

public:
    /// The session line's look for a popup look's key (ReaderSettings::StatsStyle; "popup": the
    /// popup's own, ReaderSettings::PopupTheme): its colours and corner, inactive where none.
    [[nodiscard]] static ReaderOverlay::SessionTheme PopupLook(const QString& theme);
    /// What the emulator's window does for the reader (see host.h).
    using Host = EmulatorHost;

    ReaderController(QMainWindow* main_window_, QWidget* render_window_, Host host_);
    ~ReaderController() override;

    /// The reader's actions by name (TriggerAction). Never shown: the program has menus of its own.
    [[nodiscard]] QMenu* Menu() const {
        return menu;
    }
    /// Reads from `source` too: a session begins when it says so (ReadingSource::Began) and ends
    /// with it. The core's (CoreSource) is used from the first; an app adds its own.
    void Use(class ReadingSource* source);

    // ---- From the main window ----

    /// A game was loaded and is about to run: the core's source begins.
    void OnGameBooted(const QString& game_id, const QString& title);
    void OnGameStopped();
    /// The game runs, or is paused.
    void OnEmulationRunning(bool running);
    void OnApplicationActive(bool active);

    // ---- ReaderPointerFilter ----

    /// A press that went to the game: on an answer of a choice, it is the answer given.
    void OnGamePress(const QPointF& position);
    bool OnPointerPress(const QPointF& position, bool left_button) override;
    void OnPointerMove(const QPointF& position) override;
    void OnPointerRelease(const QPointF& position) override;

    // ---- For the development control channel and for tests ----

    [[nodiscard]] ReaderOverlay* Overlay() const {
        return overlay.data();
    }
    [[nodiscard]] LookupFlow& Lookups() {
        return *lookups;
    }
    /// "Open up the line": a line of the game with readings and meanings at its new words.
    [[nodiscard]] class OpenLineFlow& OpenedLine() {
        return *opened;
    }
    [[nodiscard]] StickCursor* Cursor() const {
        return cursor;
    }
    [[nodiscard]] const QList<ReaderApp::PlacedText>& Placed();
    /// Where the game's picture is in the render window, in the window's own coordinates.
    [[nodiscard]] QRectF PictureArea() const;
    /// Where one of the console's screens (0 the upper, 1 the lower) is drawn in the render
    /// window; nothing when it is not shown there.
    [[nodiscard]] QRectF ScreenArea(int screen) const;
    /// The game's picture as it is drawn now, no wider than `max_width`. A null image when
    /// there is none to be had.
    void CaptureFrame(int max_width, std::function<void(const QImage&)> callback);
    /// The render window as drawn now, where the emulator can give it (host.window_picture);
    /// a null image otherwise.
    [[nodiscard]] QImage WindowPicture() const;
    void TriggerAction(const QString& name);
    /// Says a sentence over the game's picture for a moment (what the app's save sync did, say).
    void Notify(const QString& text);
    /// A controller's back button went down (1 to 5): what the settings say it does.
    void OnBackButton(int button);
    /// Does what an action named in the settings does (reader_backlog, reader_menu,
    /// furoshiki_guide...): a back button's, or a button's the program gives one.
    void RunAction(const QString& name);
    /// The same for an action that lasts while its button is held: true when `name` is one, and
    /// then its release (`down` false) is to be told too.
    bool HoldAction(const QString& name, bool down);
    /// While set, the back buttons go here first (a screen learning them); true: taken.
    static std::function<bool(int)>& BackButtonCapture();
    /// The game's own mouse, set by the program: whether the game in play has one, and a click of its
    /// left button at a place in the render window. A choice's answers are clicked with it.
    struct GameMouse {
        std::function<bool()> present;
        std::function<void(const QPointF& at)> click;
    };
    static GameMouse& Mouse();
    /// While set, the reader's actions go here first, before the checks that want an emulator
    /// running (a game of the computer read beside the program has none); true: done.
    static std::function<bool(const QString&)>& ActionTaker();
    /// The game goes on again though the reader did not say so (the emulator's own pause
    /// key, say): the reader's "paused" is over too.
    void GamePauseEnded();
    /// Whether the game stands still because the user asked the reader for it.
    [[nodiscard]] bool GamePausedByUser() const {
        return user_paused;
    }
    /// The newest line's voice played again over the game (the action "reader_line_audio"). While
    /// it is on, the game stands still and its buttons go here first: On, End.
    [[nodiscard]] LineVoice& Voice() const {
        return *voice;
    }
    /// The Steam Controller without Steam (Windows), for the development channel.
    [[nodiscard]] class SteamControllerBridge* Steam() const {
        return steam;
    }
    /// The controller's back buttons, for the development channel.
    [[nodiscard]] class ReaderPad* Pad() const {
        return pad;
    }

    /// Whether a line of the story is on the screen, as far as the game's script says, and no choice.
    [[nodiscard]] bool LineShown() const;
    /// Whether the line on the screen was read before, so that there may be more read text after it
    /// (SkipToUnread). A line that counts nothing (「……」) is as the one before it.
    [[nodiscard]] bool LineReadBefore() const;
    /// Runs the game to the first line that was not read before, or stops the run
    /// (reader/core/skip_read.h). What was read is loaded on the session's worker first.
    void SkipToUnread();

    /// The words of a line, found on a thread and handed to `callback` on the main thread, whether
    /// Lookup mode is on or not. LookupFlow::Judge says which of them are new to the player.
    void WordsOf(const ReaderApp::PresentedLine& presented,
                 std::function<void(const QList<ReaderApp::LineWord>&)> callback);

    // ---- Reading with a controller's d-pad, no pointer (the host's controller polling drives
    // it: Furoshiki's MainWindow::PollPads). The cursor is on a word of the game's text; the
    // popup follows it through the pointer's own lookup. ----

    enum class ReadState {
        Off,   ///< Not reading
        Idle,  ///< Reading, and no word is on screen
        Text,  ///< The cursor is on the text
        Popup, ///< The popup has the buttons
        Game,  ///< A choice (or a menu of the game's) is up: the buttons are the game's
    };
    enum class ReadKey {
        Left,
        Right,
        Up,
        Down,
        UnknownBefore, ///< the previous word not in Anki
        UnknownNext,
        Shorter, ///< the match a character shorter
        Longer,
        StartBefore, ///< the match begun a character earlier
        StartAfter,  ///< the match without its first character
        Popup, ///< into the popup
        Text,  ///< back to the text
    };
    /// How long the popup waits before it follows the cursor.
    static constexpr int ReadFollowMs = 100;
    void SetReading(bool on);
    /// The popup follows the cursor: at once after a pause, else once quick steps stop.
    void ReadFollow();
    [[nodiscard]] bool Reading() const {
        return reading;
    }
    [[nodiscard]] ReadState ReadingState() const;
    void ReadKeyPressed(ReadKey key);
    /// Where the cursor is, in a line of text (the development channel's "read say").
    [[nodiscard]] QString ReadingSaid() const;
    /// How often a pointer really used ended reading (the mouse moved more than a few pixels or
    /// pressed, the stick pointer moved by the player): the host does not start it again by itself.
    [[nodiscard]] int ReadPointerEnds() const {
        return read_pointer_ends;
    }
    /// A pointer may end reading by a move of more than this, from where it was when reading began.
    static constexpr int ReadPointerSlop = 6;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /// Swallow: the press called a card's question off and does nothing else.
    // GoOn and Answer are touch play's: a press beside the text, and one on a choice's answer.
    enum class DownKind { None, Scrim, Box, Character, Swallow, GoOn, Answer, ClickAnswer };
    struct Down {
        DownKind kind{DownKind::None};
        QPointF position;
        bool moved{};
        qint64 at{};    ///< when the press began (ms): a long one on an answer looks it up
        int answer{-1}; ///< which answer of the choice, for Answer
        ReaderApp::PresentedLine presented;
        int offset{-1}; ///< the character pressed, or -1 beside the words
        QRectF rows;
        qreal near_x{};
    };

    void SourceBegan(class ReadingSource* source, const QString& game_id, const QString& title);
    void SourceEnded(class ReadingSource* source);
    /// Report active reading only while the game or external source is in focus
    /// and no reader dialog is open. Pausing the game still permits reading.
    void UpdateReading();
    /// The source being read, while a session runs.
    QPointer<class ReadingSource> source;
    /// Whether that source has a game under the reader (true while there is none, as before).
    bool source_has_game{true};
    void BuildMenu();
    void RefreshPlaced();
    /// Tells the text server's clients that asked where the texts on screen are.
    void PublishPlaced();
    [[nodiscard]] ReaderApp::PlacedText::Hit HitAt(const QPointF& position);
    /**
     * True while the pointer at `position` (with `hit` under it) is the open popup's: on it, on
     * its word, on a word it covers, or between its word and it (ReaderApp::KeptByPopup).
     * Nothing there is looked up, and it does not count as leaving the popup.
     */
    [[nodiscard]] bool KeptByPopup(const QPointF& position,
                                   const ReaderApp::PlacedText::Hit& hit) const;
    void LookUp(const ReaderApp::PresentedLine& presented, int offset, const QRectF& rows,
                qreal near_x, bool quiet, int longest = -1, int count_after = LookupFlow::CountAfterMs);
    [[nodiscard]] LookupFlow::Anchor AnchorFor(const QRectF& rows, qreal near_x) const;
    void UpdateMarks();
    void UpdateSessionLine();
    /// The Discord status follows the session: the game, what was read, how fast.
    void UpdateDiscord();
    ReaderApp::DiscordPresence discord{this};
    qint64 session_started_s{};
    void UpdateMenu();
    void SyncWindows();
    void HoverAt(const QPointF& position);
    /// Looks up the word at `position`, at once, unless it is the open popup's (KeptByPopup).
    void RestOn(const QPointF& position, int delay_ms);
    /// The pointer (the mouse, or the controller's cursor) is at `position` of the picture,
    /// or on the popup: tells the lookups whether that is on the open popup or its word.
    void PointerOver(const QPointF& position, bool on_popup);
    /// Whether the pointer is on the open popup or on its word right now.
    [[nodiscard]] bool PointerInsideNow();
    /// Whether the pointer is over the popup or the question about a card's audio now.
    [[nodiscard]] bool PointerOnOwnWindow() const;
    void ApplyCursorSettings();
    /// Now and then, a picture of the game's text box for the text server's clients.
    void PublishBoxPicture();
    void HomeCursor();
    void OnCursorMoved(bool by_player);
    void OnCursorActive(bool active);
    void CursorClick();
    void ShowCursor();
    void RefreshSticks();
    void MineSentence();
    /// Runs one of the reader's windows with the game paused, and lets the game go on after.
    void RunDialog(const std::function<void(QWidget* parent)>& run);
    /// Gives the controller to the reader's windows, or back to the game. Calls nest.
    void CapturePad(bool capture);
    /// A controller button went down while a window of the reader's had it.
    void OnPadButton(std::size_t button);
    void OnSettingsChanged();
    void TryCapture(int max_width, std::function<void(const QImage&)> callback, int tries_left);

    QMainWindow* main_window;
    QWidget* render_window;
    Host host;

    QMenu* menu{};
    QAction* action_sentence_card{};
    QAction* action_backlog{};
    QAction* action_explain{};
    QAction* action_word_card{};
    QAction* action_say_word{};
    QAction* action_copy{};
    QAction* action_undo_card{};
    QAction* action_reload_profile{};
    QAction* action_pause_stats{};
    QAction* action_status{};
    QAction* action_statistics{};
    QMenu* menu_card_audio{};
    /// What the running game's profile offers to do in the game (reader.action); filled
    /// by UpdateMenu, hidden when there is nothing.
    QMenu* menu_game_actions{};
    /// The four choices of the running game's line audio: as in the settings, always, ask,
    /// never.
    QList<QAction*> card_audio_actions;

    QPointer<ReaderOverlay> overlay;
    std::unique_ptr<LookupFlow> lookups;
    class OpenLineFlow* opened{};
    /// The reader's actions may run now: a game is read, and nothing of the reader's is in front.
    [[nodiscard]] bool ActionsRun() const;

    QList<ReaderApp::PlacedText> placed;
    /// The word that is marked: a line of the backlog and a range of its text, or none.
    qint64 mark_line{-1};
    int mark_first{-1};
    int mark_last{-1};
    /// Where the open popup's text is, to keep the popup beside it when the window moves.
    QRectF anchor_rows;
    qreal anchor_near_x{};

    Down down;
    bool running{};
    /// The user paused the game through the reader, to read what is on screen.
    bool user_paused{};
    LineVoice* voice{};
    /// The game was stopped for the line's voice, and goes on after it.
    bool voice_paused{};
    class ReaderPad* pad{};
    class SteamControllerBridge* steam{};
    QAction* action_pause_game{};
    QAction* action_next_choice{};
    QAction* action_skip_read{};
    bool line_read_before{}; ///< LineReadBefore, kept as each line comes
    int skip_request{};      ///< The newest call of SkipToUnread: what an older one loads is not used
    QAction* action_progress{};
    bool application_active{true};
    int dialogs_open{};
    int pad_captures{};

    QTimer sync_timer;
    QTimer hover_timer;
    QElapsedTimer box_picture_clock;
    /// Looks where the pointer is, where the emulator's window does not say (host.watch_pointer).
    QTimer pointer_watch;
    QPoint pointer_seen;
    /// Touch play: one step of moving the game's cursor to the answer picked, then confirming.
    QTimer pick_timer;
    int pick_answer{-1};
    int pick_presses{};
    int pick_last{};
    int pick_stuck{};
    /// Touch play: the profile of the running game says it is played by pressing its buttons.
    [[nodiscard]] bool PlayingByPresses() const;
    void PressGameButton(int input);
    void GoOn();
    void PickAnswer(int answer);
    void PickStep();
    /// What the pointer rests on, to be looked up once it has rested there for a moment.
    std::optional<Down> resting;
    qint64 hovered_line{-1};
    int hovered_offset{-1};

    /// Reading with the d-pad: a line's words, as the dictionary cuts them.
    struct ReadLine {
        QString text;
        QList<ReaderApp::WordWalk::Span> spans;
        /// The first word the dictionary has at each span (no expression: none).
        QList<ReaderApp::LookupResult> heads;
        /// Which of them are not in Anki, and when that was asked.
        QList<bool> unknown;
        /// Which of them the d-pad passes over as common (WordWalk::Common), asked with `unknown`.
        QList<bool> common;
        qint64 known_at{};
        bool walked{};
        int request{};
        /// The same for a stretch before the match whose start was moved.
        int before_request{};
    };
    /// The texts on screen changed: their words are found (on a thread) and placed.
    void ReadRefresh();
    /// The line's words from `from` on, up to `until` (-1: to its end); those outside stay.
    void ReadWalk(qint64 line, int from, int until = -1);
    void ReadRebuild();
    void ReadGo(int to);
    void ReadLookup();
    void ReadResize(int by);
    void ReadMoveStart(int by);
    /// The pointer is at `position` (nothing: it pressed, or it is the stick pointer moved by
    /// the player): reading ends if that is a pointer really used.
    void ReadPointerUsed(const QPointF* position);
    int read_pointer_ends{};
    bool read_pointer_known{};
    QPointF read_pointer_from;
    bool reading{};
    bool read_in_popup{};
    QHash<qint64, ReadLine> read_lines;
    QList<ReaderApp::WordWalk::Word> read_words;
    /// Whether each text on screen (by its place in `placed`) is written in columns.
    QHash<int, bool> read_vertical;
    /// The cursor's word: its place in read_words (-1 none), its line and its stretch of it.
    int read_at{-1};
    qint64 read_line{-1};
    ReaderApp::WordWalk::Span read_span;
    /// The newest line the cursor was put on, and the word last looked up for it.
    qint64 read_landed_for{-1};
    /// The cursor waits where it was put for a new line: nobody has moved it since.
    bool read_landed{};
    qint64 read_looked_line{-1};
    ReaderApp::WordWalk::Span read_looked;
    QTimer read_timer;
    QElapsedTimer read_stepped; ///< since the cursor last moved (ReadFollow)
    /// The blurred game picture under a see-through popup, where the system blurs nothing
    /// behind a window (UpdateBackdrop): the whole frame, small and blurred, when it was asked
    /// for, and where of it the popup last stood.
    QTimer backdrop_timer;
    QImage backdrop_frame;
    QRect backdrop_at;
    qint64 backdrop_asked_ms{};
    bool backdrop_asking{};
    bool backdrop_fresh{};
    void UpdateBackdrop();
    void AskPictureBehind();
    QThreadPool read_worker;

    /// The cursor steered with a controller's sticks.
    StickCursor* cursor{};
    /// The line the cursor was last brought to the start of: -2 before it was put anywhere,
    /// -1 when it was put in the middle of the picture.
    qint64 cursor_homed_for{-2};
    /**
     * What the cursor rests on is something the player pointed at. Not so for a cursor that
     * was left where it was while a new line came, or that was just switched on again: what
     * happens to be under it is only looked up once the cursor has been moved.
     */
    bool cursor_pointed{true};
    QList<qint64> placed_lines;
    QRectF last_picture;
};

} // namespace ReaderUi
