// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QHash>
#include <QSet>
#include <QString>
#include <QThread>
#include <QTimer>
#include "reader/core/types.h"
#include "reader/desktop/dictionary.h"
#include "reader/desktop/reader_database.h"
#include "reader/desktop/screen_text.h"
#include "reader/desktop/settings.h"
#include "reader/desktop/stats.h"
#ifndef READER_NO_TEXT_SERVER
#include "reader/desktop/text_hook_server.h"
#endif
#include "reader/desktop/text_line.h"
#include "reader/desktop/voice_book.h"

namespace ReaderUi {

class MediaCapture;

/// Whether a text profile is active for the running game.
struct ProfileStatus {
    QString title_id;
    bool loaded{};
    int hooks{};
    QString error;
};

/**
 * What a reading session's lines come from: the thing that begins a session, says the game's ID
 * and title, and hands over its lines. The text engine over a running game is the first one
 * (CoreSource); an app may have others (lines another program sends, text copied, a window read
 * by OCR), which it makes and hands to ReaderController::Use. One source at a time is the
 * session's; another's lines are not taken meanwhile.
 *
 * Main thread: its signals are emitted there.
 */
class ReadingSource : public QObject {
    Q_OBJECT

public:
    struct About {
        /// What it is, as a word that is kept: "core", "websocket", "clipboard".
        QString kind;
        /// The same for the user ("WebSocket").
        QString label;
        /// A game runs in the app's window under the reader: there is a picture for cards, sound,
        /// places for the text, a controller's pointer. Without one the lines are all there is.
        bool game{};
    };

    using QObject::QObject;
    [[nodiscard]] virtual About Describe() const = 0;

signals:
    /// A title is being read from here on. The game's ID is the session's key: statistics, the
    /// backlog, the names dictionary and the settings of one game go by it.
    void Began(const QString& game_id, const QString& title);
    void Line(const ReaderApp::TextLine& line);
    void Ended();
};

/// The text engine's lines of the game an emulator runs: the source every reader app has.
/// ReaderBridge hands it the engine's events; the app's window says when a game begins and ends
/// (ReaderController::OnGameBooted, OnGameStopped).
class CoreSource final : public ReadingSource {
    Q_OBJECT

public:
    static CoreSource& Instance();
    [[nodiscard]] About Describe() const override;
    void Begin(const QString& game_id, const QString& title) {
        emit Began(game_id, title);
    }
    void Hand(const ReaderApp::TextLine& line) {
        emit Line(line);
    }
    void End() {
        emit Ended();
    }

private:
    using ReadingSource::ReadingSource;
};

/**
 * The reading session of the running game, on the desktop: receives text from its source (the
 * core's text engine, or another ReadingSource), counts
 * it, keeps the backlog and feeds everything that shows or forwards text. The desktop sibling
 * of the Android app's ReaderSession.
 *
 * Lives on the app's main thread, and its signals are emitted there. Database and counting
 * work happens on one worker thread, in arrival order.
 */
class ReaderSession : public QObject {
    Q_OBJECT

public:
    static ReaderSession& Instance();

    // ---- What the reader keeps, whether a game runs or not ----

    [[nodiscard]] ReaderApp::ReaderSettings& Settings();
    [[nodiscard]] ReaderApp::ReaderDatabase& Database();
    /// Runs `task` on the session's worker, after what a game that just stopped still has to
    /// write of its statistics.
    void AfterWrites(std::function<void()> task);
    [[nodiscard]] ReaderApp::DictionaryDatabase& Dictionaries();
    [[nodiscard]] ReaderApp::DictionaryLookup& Lookup();
    /// The folder the reader keeps its files in (inside the app's own).
    [[nodiscard]] static QString DataDirectory();

    // ---- The running game ----

    /// Takes the lines `source` hands over while it is the running session's (Start). The
    /// engine's (CoreSource) is taken from the first.
    void Use(ReadingSource* source);
    /// Starts a session for the game that was just loaded, read from `source` (none: the core).
    void Start(const QString& game_id, const QString& title, ReadingSource* source = nullptr);
    /// What the running session is read from; its kind is empty while there is none.
    [[nodiscard]] ReadingSource::About Source() const;
    /// A line already presented turned out to be the beginning of the next one (text that was
    /// still being written when it was handed over): it is taken back out of what was counted.
    /// It leaves the backlog too, unless it is starred.
    void TakeBack(const ReaderApp::TextLine& line);
    /**
     * Counts a backlog line, or takes it out of what was counted, by hand
     * (ReaderDatabase::ToggleLineCounted), with what the running game's tracker has not saved
     * yet saved first and its figures and counted lines read again after, so that the session's
     * numbers match and nothing is added back later. True if the line's state changed. Waits
     * for the session's worker; a database error is thrown here.
     */
    bool SetLineCounted(qint64 id, bool counted);
    /// The same without waiting for the database's thread: `then` is called on the main thread,
    /// unless `owner` is gone by then, with whether the line changed, or nothing when it failed.
    void SetLineCountedLater(qint64 id, bool counted, QObject* owner, std::function<void(std::optional<bool>)> then);
    /// Removes the lines of `game` that repeat the line just before them
    /// (ReaderDatabase::ClearDuplicateLines) the same way: how many were removed.
    int ClearDuplicateLines(const QString& game);
    /// Ends the session and saves pending activity.
    void Stop();
    /// True while the game is running in front of the user.
    void SetReading(bool value);
    /// Re-reads the settings that affect a running session.
    void OnSettingsChanged();
    /// The user did something that shows they are still reading.
    void NoteInteraction();
    /// Forgets the tracker's open session after sessions were deleted or cleared.
    void OnActivityCleared();
    /// Saves pending activity now, then runs `then` on the main thread.
    void Flush(std::function<void()> then = {});
    /**
     * Works the reading time of every session out again from when its lines came
     * (ReaderDatabase::TidyReadingTime, with the idle timeout set), all but the one a game is
     * adding to (that one is tidied when the game stops), then runs `then` on the main thread
     * with what it did. `undo` puts every tidied day's time back as it was counted instead.
     */
    void TidyReadingTime(std::function<void(const ReaderApp::TidyReport&)> then, bool undo = false);

    /**
     * A change to the kept statistics (ReaderDatabase::DeleteReading, RestoreReading) on the
     * worker, with what the open session has not saved yet saved first and its figures read again
     * after. Then `then` on the main thread.
     */
    void ChangeReading(std::function<void(ReaderApp::ReaderDatabase&)> change, std::function<void()> then);

    [[nodiscard]] bool IsActive() const {
        return !title_id.isEmpty();
    }
    [[nodiscard]] const QString& GameKey() const {
        return title_id;
    }
    [[nodiscard]] const QString& GameTitle() const {
        return title;
    }
    /// The console the game in hand is for, as its core names it ("PlayStation 2"), for a
    /// card's {console}; empty where no one said (a fork's own program).
    [[nodiscard]] const QString& ConsoleName() const {
        return console_name;
    }
    void SetConsoleName(const QString& name) {
        console_name = name;
    }
    /// The game ID whose names dictionary a game uses (docs/titles.md), where it is not the
    /// game's own: a title read from lines that was added under a name of its own gets the ID
    /// its title record gives. Both IDs are upper-cased; an empty `names_id` takes it back.
    void SetNamesOf(const QString& game_id, const QString& names_id) {
        if (names_id.trimmed().isEmpty()) {
            names_of.remove(game_id.trimmed().toUpper());
        } else {
            names_of.insert(game_id.trimmed().toUpper(), names_id.trimmed().toUpper());
        }
    }
    /// The ID the game in hand's names dictionary is scoped to: what to give a lookup as its game.
    [[nodiscard]] QString NamesKey() const {
        return NamesKeyOf(title_id);
    }
    /// The same for any game played here.
    [[nodiscard]] QString NamesKeyOf(const QString& game) const {
        return names_of.value(game, game);
    }
    /// Every game whose names dictionary goes by another ID, for a thread that asks as NamesKeyOf does.
    [[nodiscard]] QHash<QString, QString> NamesIds() const {
        return names_of;
    }
    [[nodiscard]] const ProfileStatus& Profile() const {
        return profile_status;
    }
    /// Whether the lines `ids` (oldest first) were read one right after the other in this run.
    [[nodiscard]] bool FollowEachOther(const QList<qint64>& ids) const {
        return ReaderApp::PresentedLine::FollowEachOther(ids, recent);
    }
    /// The line most recently presented.
    [[nodiscard]] const std::optional<ReaderApp::PresentedLine>& Current() const {
        return current;
    }
    /// Where the game stands among its choices: what the next one follows (ChoiceMap::Came, with the
    /// choice it speaks of).
    struct ChoicePlace {
        int came{};
        qint64 origin{};
    };
    /// Asks the worker for that place now; `then` runs on the main thread.
    void AskChoicePlace(std::function<void(const ChoicePlace&)> then);
    /// Said just before a state is loaded whose place is known: one kept at a choice, one kept with
    /// AskChoicePlace's answer, or the one the player stopped at (Came::Started, 0). After any other
    /// state nothing is taken to be known. Nothing: the state was not loaded after all.
    void ExpectState(const std::optional<ChoicePlace>& place);
    /// The latest choice list, shown beside the current line.
    [[nodiscard]] const std::optional<ReaderApp::PresentedLine>& CurrentChoices() const {
        return current_choices;
    }
    /// The lines whose text the game is showing, with where each character is.
    [[nodiscard]] QList<ReaderApp::ScreenText> OnScreen() const {
        return screen.OnScreen();
    }
    [[nodiscard]] std::optional<ReaderApp::ScreenText> PlacementOf(
        const ReaderApp::PresentedLine& presented) const {
        return screen.PlacementOf(presented);
    }
    /// What the reading session being added to holds so far. Nothing until a line was counted.
    [[nodiscard]] const std::optional<ReaderApp::ReadingCounters>& SessionActivity() const {
        return session_activity;
    }
    /// Totals for the current reading day (4am rollover) across all games, including unsaved activity.
    [[nodiscard]] const std::optional<ReaderApp::ReadingCounters>& TodayActivity() const {
        return today_activity;
    }
    /// Audio history position where the line after `backlog_id` began, or nothing when that
    /// line is the newest one (its audio runs until now).
    [[nodiscard]] std::optional<qint64> AudioEndFor(qint64 backlog_id) const;
    /// Audio history position of the line before `backlog_id` (strictly earlier), if known.
    /// Bounds pre-start voice lookback so it does not cross into an earlier line.
    [[nodiscard]] std::optional<qint64> AudioFloorFor(qint64 backlog_id) const;
    /// The first line that came since the running game was started, or -1: the clips and pictures
    /// kept are of lines from it on.
    [[nodiscard]] qint64 FirstLineOfRun() const {
        return first_of_run;
    }
    /// The same of `game`: the one running, or the one quit last until another is started; else -1.
    [[nodiscard]] qint64 FirstLineOfRun(const QString& game) const {
        return !game.isEmpty() && game == run_of ? first_of_run : -1;
    }
    /// The running game, or the one quit last.
    [[nodiscard]] const QString& RunOf() const {
        return run_of;
    }
    /// A line of this run by its backlog id, with its audio position.
    [[nodiscard]] std::optional<ReaderApp::PresentedLine> RecentLine(qint64 backlog_id) const;
    /// A word of a line, looked up in this run: its place in the line's text, its dictionary form
    /// and reading.
    struct LookedUp {
        int first{};
        int last{};
        QString expression;
        QString reading;
    };
    void NoteLookedUp(qint64 backlog_id, const LookedUp& word) {
        looked_up[backlog_id].append(word);
    }
    /// The words looked up in this run, by their lines. Not kept beyond it.
    [[nodiscard]] QHash<qint64, QList<LookedUp>> LookedUpWords() const {
        return looked_up;
    }
    /// Screenshots and audio for cards. Null while no game is running.
    [[nodiscard]] MediaCapture* Media() const {
        return media.get();
    }
    /// What is kept of the lines of the run: the running game's, or that of the game quit last until
    /// another is started. Null before the first game.
    [[nodiscard]] MediaCapture* KeptMedia() const {
        return media ? media.get() : past_media.get();
    }
    /// Who speaks the running game's characters (voice_book.h). Null until it is read, and for a
    /// game whose cast is not known.
    [[nodiscard]] const std::shared_ptr<const ReaderApp::VoiceBook>& Voices() const {
        return voices;
    }
    /// Address other programs can connect to, or empty when the text server is off.
    [[nodiscard]] QString TextHookAddress() const;
    /// A client of the text server asked for where the text on screen is.
    [[nodiscard]] bool WantsScreenTexts() const;
    /// Sends where the texts on screen are (ReaderApp::TextHookServer::EncodeScreenTexts) to
    /// the text server's clients that asked.
    void PublishScreenTexts(const QList<ReaderApp::PlacedText>& placed, const QRectF& screen,
                            const QSize& pixels);
    /// A picture (JPEG) of the game's text box, for the clients that asked where the text is.
    void PublishBoxPicture(const QByteArray& jpeg);
    /// A card made, for the text server's clients (Furochibi's 今日): the word (none for a
    /// sentence card), the line, Anki's note and the card's picture (made small here).
    void PublishCard(const ReaderApp::PresentedLine& presented,
                     const std::optional<ReaderApp::LookupResult>& word, qint64 note,
                     const QByteArray& picture, int first = -1, int length = 0);

    // ---- From the source (the core's reports come from whatever thread it has) ----

    void PostLine(ReaderApp::TextLine line);
    void PostLayout(ReaderApp::ScreenLayout layout);
    void PostLog(int level, QString message);
    void PostProfileStatus(std::string game_id, bool loaded, int hooks, std::string message);

signals:
    void LinePresented(const ReaderApp::PresentedLine& presented);
    /// A card went into Anki: its line, its word for a word card (else empty) and where that
    /// word stands in the line (`first` -1: not known), and its picture (a JPEG; may be empty).
    /// Furoshiki's companion window lists them.
    void CardAdded(const QString& sentence, const QString& expression, const QString& reading, int first, int length,
                   const QByteArray& picture);
    /// The last card made was taken out of Anki again.
    void CardUndone();
    void ProfileStatusChanged();
    /// Totals in the database changed.
    void ActivityChanged();
    /// What OnScreen returns changed: text appeared on screen, moved or went away.
    void ScreenTextChanged();
    /// A client of the text server wants the texts on screen now (PublishScreenTexts).
    void ScreenTextsWanted();
    void SessionActivityChanged();

private:
    ReaderSession();
    ~ReaderSession() override;

    void OpenData();
    void HandleLine(const ReaderApp::TextLine& line, qint64 now); // worker thread
    void PublishActivity();                                         // worker thread
    void FlushTracker();                                            // worker thread
    /// What a line says about the choices: a state loaded before it, the open choice answered.
    void FollowChoices(const ReaderApp::TextLine& line);            // worker thread
    /// The same once it is stored as line `id`.
    void KeepChoice(const ReaderApp::TextLine& line, qint64 id);    // worker thread
    void Present(const ReaderApp::PresentedLine& presented);
    void AdoptWindowLine(const ReaderApp::PresentedLine& presented);
    void ClearScreenTexts();
    void ApplyTextHookSettings();
    /// A client of the text server marked a line counted or not (TextHookServer::CountAsked).
    void CountLine(qint64 id, const QString& source_id, const QString& text, bool counted);
    void Heartbeat();
    /// Runs `task` on the worker thread, after everything queued before it.
    void OnWorker(std::function<void()> task);
    /// SetLineCounted's work, on the worker's thread.
    bool CountStored(qint64 id, bool counted);
    /// The same, and waits for it; what it throws is thrown here. Main thread.
    void OnWorkerAndWait(const std::function<void()>& task);

    QHash<qint64, QList<LookedUp>> looked_up;
    std::unique_ptr<ReaderApp::ReaderSettings> settings;
    std::unique_ptr<ReaderApp::ReaderDatabase> database;
    std::unique_ptr<ReaderApp::DictionaryDatabase> dictionaries;
    std::unique_ptr<ReaderApp::DictionaryLookup> lookup;

    QThread worker_thread;
    QObject* worker_context{};
    // Worker thread only.
    std::unique_ptr<ReaderApp::ActivityTracker> tracker;
    std::optional<ReaderApp::TextLine> last_line;
    std::optional<ReaderApp::PresentedLine> last_presented;
    std::optional<ReaderApp::ReadingCounters> published_activity;
    std::optional<ReaderApp::ReadingCounters> published_today;
    qint64 last_flush{};
    QString worker_title_id;
    /// The choice that is up: its line and its answers.
    std::optional<std::pair<qint64, std::vector<std::string>>> open_choice;
    /// The open choice's answer was read from the screen (ChoiceMap::AnswerLeft): surer than a cursor.
    bool answer_left{};
    ChoicePlace choice_place;
    qint64 choice_before_start{}; ///< The last choice of the time before this one
    qint64 line_before{};         ///< The last line that is no choice, 0 since a state was loaded
    qint64 states_seen{};
    std::optional<std::pair<qint64, ChoicePlace>> state_expected; ///< With the count it will have

    // Main thread only.
    QList<QPointer<ReadingSource>> sources;
    QPointer<ReadingSource> active_source;
    QString title_id;
    QString paused_in; ///< the game read last: a pause of the reading clock lasts while it is read
    QString console_name;
    QHash<QString, QString> names_of;
    QString title;
    bool reading{};
    ProfileStatus profile_status;
    ReaderApp::ScreenTexts screen;
    std::optional<ReaderApp::PresentedLine> current;
    std::optional<ReaderApp::PresentedLine> current_choices;
    std::optional<ReaderApp::ReadingCounters> session_activity;
    std::optional<ReaderApp::ReadingCounters> today_activity;
    qint64 first_of_run{-1};
    QString run_of; ///< The game that first_of_run, recent, looked_up and the media are of
    /// Recent narrative lines, oldest first, to find where a line's audio ends.
    QList<ReaderApp::PresentedLine> recent;
    std::unique_ptr<MediaCapture> media;
    std::unique_ptr<MediaCapture> past_media; ///< Of the game quit last
    std::shared_ptr<const ReaderApp::VoiceBook> voices;
    QSet<QString> voices_kept; ///< The speakers of this game a line is kept of
    /// Keeps the clip of a line that just ended as its speaker's, when it is the first good one.
    void KeepVoice(qint64 backlog_id, const QByteArray& ogg);
#ifndef READER_NO_TEXT_SERVER
    std::unique_ptr<ReaderApp::TextHookServer> hook_server;
#endif
    QTimer heartbeat;
    /// Counts sessions: what the worker sends back for an earlier one is dropped.
    std::atomic<quint64> generation{};
};

/// What the emulator's frontend calls around a game, and what the text engine is given.
namespace ReaderBridge {
/// A game is about to be loaded: the text engine reports to the app from here on.
/// Once, on the main thread: reads what the emulator's threads will ask for later (the
/// bundled profiles, where the user's are), since those threads may not use Qt.
void PrepareFiles();
void OnGameLoading();
/// The game is loaded: its text profile goes in before any of its code has run.
void OnGameStarted();
void OnGameStopped();
/// Reloads the running game's profile at the next emulated frame.
void ReloadProfile();
/// The files the running game is read with: the one loaded first (its own, or an engine
/// script) and, after an engine script the game's own file uses, that file. Empty when the
/// game is not read.
[[nodiscard]] std::pair<std::string, std::string> ScriptFiles();
/// The profile the game `title_id` is read with: a file in the app's folder under
/// reader/profiles wins over the one bundled with the app. Nothing when there is none.
[[nodiscard]] std::optional<QByteArray> ProfileSource(const QString& title_id);
[[nodiscard]] bool HasUserProfile(const QString& title_id);
[[nodiscard]] bool HasBundledProfile(const QString& title_id);
/// The folder a profile of the user's own goes in.
[[nodiscard]] QString UserProfileDirectory();
/// The script interface version of the core that plays next (its core.json's script_api, 1 when
/// it says none). A script written for another version is passed over (Reader::ChooseScript).
void SetScriptApi(int script_api);
/// Whether games are read at all (on until said otherwise). Off, no script is chosen, so none
/// is loaded and no game's code is hooked; the next game loaded, or ReloadProfile, has it.
void SetReading(bool on);
/// The script the game `title_id` would be read with but is passed over for its interface
/// version: its file name and the version it was written for. Nothing when none is. Reads the
/// files as PrepareFiles does, so it may be asked before a game is loaded.
[[nodiscard]] std::optional<std::pair<QString, int>> PassedOver(const QString& title_id);
} // namespace ReaderBridge

} // namespace ReaderUi
