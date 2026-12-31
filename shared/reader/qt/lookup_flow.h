// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <QCache>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include "reader/desktop/scan_text.h"
#include "reader/desktop/dictionary.h"
#include "reader/desktop/reader_database.h"
#include "reader/desktop/screen_text.h"
#include "reader/desktop/voice_book.h"
#include "reader/qt/audio_prompt.h"
#include "reader/qt/lookup_popup.h"
#include "reader/qt/reader_media.h"

namespace ReaderUi {

/**
 * Dictionary lookups over some text: runs the lookup for a character, shows the popup beside
 * the text, says which word was matched so that it can be marked, and makes cards from the
 * results. Used for the game's own text and for the backlog; each has one of its own.
 *
 * Main thread. The dictionary is searched on a thread of this object's.
 */
class LookupFlow : public QObject {
    Q_OBJECT

public:
    /**
     * Where the popup belongs, in the coordinates of `bounds`' owner: above or below
     * `keep_clear` (the text the word is in, which the popup must not cover), starting near
     * `near_x` (the word), and inside `bounds`.
     */
    struct Anchor {
        QRect bounds;
        QRect keep_clear;
        int near_x{};
        /// The widget those coordinates are in: the popup is placed on screen from them.
        QWidget* owner{};

        /// For a window that is a strip of text itself: the popup goes above or below
        /// `keep_clear`, beside the word, anywhere on the window's screen.
        [[nodiscard]] static Anchor OfWindow(QWidget* window, const QRect& keep_clear, qreal near_x);
    };

    /// `popup_parent` is the window the popup belongs to and stays above.
    explicit LookupFlow(QWidget* popup_parent);
    ~LookupFlow() override;
    /// Lets go of the flow of a window that closes. Its popup closes at once; a card still on its
    /// way to Anki is finished first, without the window waiting for it. `notify` still says how
    /// it went: it must not belong to the window any more.
    static void Retire(std::unique_ptr<LookupFlow> flow);

    /// Marks [first, last] of the line `backlog_id`'s text, or takes the mark away (-1).
    std::function<void(qint64 backlog_id, int first, int last)> mark;
    /// Callback for brief status notifications (for example, card creation outcomes).
    std::function<void(const QString&)> notify;
    /// The popup lies over the window its words are in (the anchor's owner), not over the game: a
    /// see-through one has that window's own picture under it, blurred, where the system blurs
    /// nothing behind a window. The owner calls RefreshBehind when what it draws changes.
    bool over_owner{};
    void RefreshBehind();
    /// True while the owner is painted for that picture, and not for the screen.
    [[nodiscard]] bool IsPaintingBehind() const {
        return painting_behind;
    }
    /// A card of the word at `first` of a line is complete and on its way (`made`), or Anki then
    /// refused it (not `made`).
    std::function<void(const ReaderApp::PresentedLine& presented, int first, bool made)> card_of_word;
    /// The popup's "open the dictionaries" was pressed.
    std::function<void()> open_dictionaries;
    /// Opens the backlog at line `id` of `game`: one of the lines under the popup's "Looked up"
    /// line was pressed. The popup is closed by then. Without it those lines only show.
    std::function<void(const QString& game, qint64 id)> open_line;

    /**
     * Looks up the word starting at `offset` of `presented`'s text and shows what was found
     * at `beside`. A `quiet` lookup that finds no word opens nothing, and closes a popup that
     * is open (the pointer went from its word to something else): for lookups nobody asked for
     * by hand, such as under a pointer passing over punctuation.
     */
    /// `longest` (when above 0): the word is looked for in that many UTF-16 units from `offset`
    /// and no further (a match made shorter or longer by hand: reading with a controller).
    /// `count_after`: how long its popup is up, in ms, before the word counts as looked up, or
    /// CountOnUse (CountLookup).
    void Lookup(const ReaderApp::PresentedLine& presented, int offset, const Anchor& beside,
                bool quiet = false, int longest = -1, int count_after = CountAfterMs);
    /**
     * Counts the open popup's word as looked up, once: when the popup stayed up for a moment
     * (Lookup's `count_after`) or something was done in it. Passing over a word, which looks it
     * up at once, does not count; nor does the same word in the same line again.
     */
    void CountLookup();
    /**
     * Whether `word`, found at [first, last] of `presented`, is in Anki, as this computer's copy
     * of the deck says at once (the popup's "not in Anki" mark asks the same): 1 it is not, 0 it
     * is or the copy cannot tell yet, -1 no card can be made (Anki is not set up). With Lookup
     * mode's reviews threshold on (ReadMinReviews), a word whose cards were reviewed fewer times
     * is 1 too. Main thread.
     */
    [[nodiscard]] int NotInAnki(const ReaderApp::PresentedLine& presented,
                                const ReaderApp::LookupResult& word, int first, int last);
    /// The settings that say which words are new to the player, read once for a whole line.
    struct NewWordRule {
        int skip_rank{};
        int step_skip_rank{};
        QStringList ignored;
        [[nodiscard]] static NewWordRule Now();
    };
    /// Whether this computer's copy of the deck can say anything of the word: not without Anki, and
    /// not before the copy is filled. NotInAnki counts such a word as one that is there.
    [[nodiscard]] bool DeckKnows(const ReaderApp::PresentedLine& presented, const ReaderApp::LookupResult& word, int first, int last);
    /// What the player knows of a word of a line.
    struct Judged {
        /// As NotInAnki says; 0 for an ignored word and for one the dictionaries do not have.
        int not_in_anki{};
        /// Lookup mode's shoulder buttons stop at it (WordWalk::New).
        bool is_new{};
        /// The d-pad passes over it (WordWalk::Common).
        bool common{};
    };
    /// The one place that decides which words of a line are new. Main thread.
    [[nodiscard]] Judged Judge(const ReaderApp::PresentedLine& presented, const ReaderApp::LookupResult& word,
                               int first, int last, const NewWordRule& rule);
    /// The same on any thread; `check` says what the deck has, and is asked only where it matters.
    [[nodiscard]] static Judged Judge(const ReaderApp::PresentedLine& presented, const ReaderApp::LookupResult& word,
                                      int first, int last, const NewWordRule& rule, const Miner::DeckCheck& check);
    /// What the deck has, for the words of many lines on another thread. Main thread.
    [[nodiscard]] Miner::DeckCheck DeckCheckFor(const QString& game) {
        return miner.DeckCheckFor(game);
    }
    void Close();
    /// Makes a card of `presented` alone, without a word.
    void MineSentence(const ReaderApp::PresentedLine& presented);
    /// A card of the word the open popup shows first; false when no popup is open.
    bool MineShown();
    /// Copies from the popup that is open, whichever window it belongs to: the definition the
    /// cursor is on, else the word. False when none is open.
    static bool CopyFromOpen();
    /// Takes the card made last back out of Anki, and says so.
    void UndoLast();

    [[nodiscard]] bool IsOpen() const;

    /// A controller's button, while the popup is open and has the controller (it is modal).
    enum class PadKey {
        EntryBefore,   ///< d-pad up
        EntryNext,     ///< d-pad down
        KanjiBefore,   ///< d-pad left (kanji tab)
        KanjiNext,     ///< d-pad right (kanji tab)
        TabBefore,     ///< L1
        TabNext,       ///< R1
        Card,          ///< north: a card without the line's audio (the popup's right plus)
        CardWithAudio, ///< west: a card with it (the popup's left plus)
        ToggleMore,    ///< east: expand/collapse "more" and <details> on the chosen entry
        MoreDown,      ///< east pressed: a tap is ToggleMore, a hold opens the word's parts
        MoreUp,        ///< east let go again
        PartBefore,    ///< L1 while an inflected word's parts are open; false when it is not theirs
        PartNext,      ///< R1, the same
        Close,         ///< south: collapses what was opened last, else back from a word looked up inside, else the popup closes
        Pick,          ///< Start: the definition the controller is at, on the card or off it
        Say,           ///< a stick's click (L3): the chosen entry's word said aloud
    };
    /// Does what `key` does in the open popup; false when no popup is open.
    bool OnPad(PadKey key);
    /// Whether Close would collapse something of the chosen entry, and not go back or close.
    [[nodiscard]] bool HasOpened() const;
    /// The left stick's up and down while the popup is open: -1 (up) to 1 (down), once a frame.
    void PadScroll(float y);
    /// The right stick (-1 to 1, down positive), once a frame: from word to word of the meanings.
    void PadStick(float x, float y);
    /// True when the open popup is about the character at `offset` of the line `backlog_id`.
    [[nodiscard]] bool IsAbout(qint64 backlog_id, int offset) const;
    /**
     * The pointer moved: the mouse, or the controller's cursor. `inside`: it is on the popup
     * or on the popup's word. Inside, the popup's time starts over; outside, the popup goes
     * away after a moment (long enough to cross from the word to the popup) when the settings
     * say so. The mouse on the popup itself is seen here.
     */
    void PointerMoved(bool inside);
    /// Asked when the popup comes up and when its time is up: whether the pointer is on the
    /// popup or on its word right now (it may have been resting there without moving).
    std::function<bool()> pointer_inside_now;
    /// How long the pointer may be off the word and the popup before the popup goes (a slip
    /// off the word; the way to the popup is the popup's anyway, ReaderApp::KeptByPopup).
    static constexpr int ExitGraceMs = 150;
    /// A popup up this long counts its word as looked up (CountLookup).
    static constexpr int CountAfterMs = 1000;
    /// The same for a word the d-pad was moved to: it stops at words on its way to others.
    static constexpr int CountSteppedAfterMs = 2000;
    /// Counted only when something is done in the popup, however long it is up: it came up by
    /// itself, and stays while the line is read.
    static constexpr int CountOnUse = -1;
    /// How long a popup drawn by the page waits for the page's layout at most.
    static constexpr int LayoutWaitMs = 1500;
    [[nodiscard]] LookupPopup* Popup() const {
        return popup.data();
    }
    /// The popup shows a word looked up inside a meaning: Close goes back to the one before it.
    [[nodiscard]] bool IsInside() const {
        return !trail.isEmpty();
    }
    /// True while a card's question about its audio is up.
    [[nodiscard]] bool IsAsking() const {
        return !asking.isEmpty();
    }
    /// Calls off every card that is waiting for an answer about its audio.
    void CancelQuestions();
    [[nodiscard]] AudioPrompt* Prompt() const {
        return prompt.data();
    }
    /// Where a question goes that belongs to no popup (a card of the sentence): the middle
    /// of this widget.
    void SetHome(QWidget* widget) {
        home = widget;
    }

    /// The anchor has moved (the window was moved or resized): the popup follows.
    void Reposition(const Anchor& beside);
    /// The window the popup belongs to changed (the game went to full screen).
    void SetPopupParent(QWidget* parent);

signals:
    /// The popup went away, however that came about.
    void Closed();
    /// A lookup's popup came up.
    void Opened();

private:
    struct Pinned {
        ReaderApp::PresentedLine presented;
        int offset{};
        QList<ReaderApp::LookupResult> results;
        /// The notes Anki has for the words of the open popup, as far as it has answered.
        QHash<int, QList<qint64>> notes;
        /// Its word was counted as looked up (CountLookup).
        bool counted{};
        /// Where the game's own word ends, while the popup shows a word looked up inside it.
        int root_last{-1};
        /// What was looked up where the settings' rules changed the line's text (scan_text.h).
        std::optional<ReaderApp::ScanText::Replaced> replaced;
        /// How much of the line the lookup was to take at most (0: no limit): a step back to it
        /// takes no more.
        int longest{};
        /// How much of the line a match of `length` characters stands for.
        [[nodiscard]] int LineLength(qsizetype length) const {
            return replaced ? replaced->SourceLength(static_cast<int>(length)) : static_cast<int>(length);
        }
    };
    /// A word the popup showed before another was looked up inside it, and the text looked up
    /// to show it (null: the game's line).
    struct Step {
        QString word;
        QString text;
        bool whole{};
    };
    QList<Step> trail;
    QString scan_rules_text;
    QList<ReaderApp::ScanText::Rule> scan_rules;
    QString inside_text;
    bool inside_whole{};
    QString shown_word;
    /// Looks up `text` in the open popup: `step` 1 for a word clicked in a meaning, -1 for a step back.
    void LookInside(const QString& text, int step, bool whole = false, int back_to = -1);
    void Back(int to);
    /// Fetches the `index`th word's recording and hands it to the popup's page to play.
    void Say(int index);
    /**
     * Finds the lines in which the `index`th word was read before (ReaderApp::FindEarlierLines)
     * and hands each to the popup as it is found, or (`on` false) stops looking. On a thread of
     * its own: a lookup made meanwhile does not wait for it.
     */
    void Earlier(int index, bool on);
    /// Plays one of those lines again, or stops it.
    void PlayEarlier(qint64 id);
    void OnInsideDone(int request, const QString& text, int step, bool whole, int back_to,
                      const std::optional<ReaderApp::ScanText::Replaced>& replaced,
                      const QList<ReaderApp::LookupResult>& results,
                      const QList<ReaderApp::LookupHistory>& history, const QList<ReaderApp::VoiceCard>& voiced);

    void OnLookupDone(int request, const ReaderApp::PresentedLine& presented, int offset,
                      bool quiet, bool has_dictionaries, bool all_off,
                      const std::optional<ReaderApp::ScanText::Replaced>& replaced,
                      const QList<ReaderApp::LookupResult>& results,
                      const QList<ReaderApp::LookupHistory>& history, int longest,
                      const QList<ReaderApp::VoiceCard>& voiced);
    /// The popup's settings, before anything is shown in it.
    void DressPopup();
    /// Shows the popup now, or once its page has said how tall it is.
    void ShowWhenLaidOut();
    /// What the names cards among `results` say about voices. On the worker.
    [[nodiscard]] static QList<ReaderApp::VoiceCard> VoicesIn(const QList<ReaderApp::LookupResult>& results,
                                                              const std::shared_ptr<const ReaderApp::VoiceBook>& book,
                                                              ReaderApp::ReaderDatabase& database);
    void SetVoices(const QList<ReaderApp::VoiceCard>& found);
    /// Hands the popup's page the kept line `at` of the names card `id` (LookupPopup::VoiceRequested).
    void PlayVoice(const QString& id, int at);
    void Keep(const QString& kept_as, const QList<ReaderApp::LookupResult>& results);
    void AskAnki();
    /// Places and shows the popup with what it has been given.
    void ShowNow();
    /// How wide the popup is: as wide as it may be beside its anchor.
    [[nodiscard]] int PopupWidth() const;
    /// A card of the popup's `index`th word: `audio` with the line's audio or without, or as the settings say.
    /// `entries`: the word's definitions chosen for the card, or none.
    void Mine(int index, std::optional<bool> audio = std::nullopt, const QList<int>& entries = {});
    void ShowNotes(int index);
    void Report(const Miner::Outcome& outcome);
    /// Puts `text` of the popup on the clipboard, and says so.
    void Copied(const QString& text);
    void Position();
    /// The same where the page places its own box (LookupPopup::InLayer).
    void PlaceInLayer(bool with_results);
    bool painting_behind{};
    int behind_asked{}; ///< The picture asked for last (RefreshBehind); one made for an earlier call is dropped
    void Ask(const MediaCapture::Clip& clip, Miner::AudioAnswer answer);
    void ShowQuestion();
    void PlaceQuestion();
    void AnswerQuestion(std::optional<bool> keep);

    /// Its window's, and gone with it: the pointer says whether it is still there.
    QPointer<LookupPopup> popup;
    Miner miner;
    QThreadPool worker;
    /// The search for earlier lines. `searching` counts them: one that is not the latest stops.
    QThreadPool searcher;
    std::atomic<int> searching{};
    QHash<qint64, QString> earlier_games; ///< The game of each line it found, for open_line
    qint64 earlier_playing{-1};           ///< The one of them that is played
    QMetaObject::Connection earlier_end;
    void StopEarlier();
    std::optional<Pinned> pinned;
    bool eventFilter(QObject* watched, QEvent* event) override;
    /// Starts the popup's time over: it closes by itself when left alone for the time in the
    /// settings.
    void KeepOpen();
    /// The word the open popup is about, also when nothing was found for it.
    qint64 word_line{-1};
    int word_first{-1};
    int word_last{-1};
    bool pointer_inside{};
    /// What the popup's names cards say about voices, with the clips' files.
    QList<ReaderApp::VoiceCard> voices;
    QTimer hide_timer;
    QTimer count_timer;
    /// The `count_after` of the lookup asked for last.
    int count_after{CountAfterMs};
    /// The result whose plus asked about a card's audio (its question comes up over it), or -1.
    int asking_index{-1};
    /// The question stands in the popup page (not in its own window).
    bool asking_on_page{};
    /// A popup drawn by the page waits for the page's layout before it is shown.
    bool show_pending{};
    QTimer exit_timer;
    Anchor anchor;
    /// Counts what the popup has shown: answers about an earlier content are dropped.
    int token{};
    /// The results whose card has gone to Anki and not been answered yet, by SendingKey: they
    /// show as in the deck already, and nothing the Anki check finds meanwhile changes that.
    QSet<qint64> sending;
    [[nodiscard]] static qint64 SendingKey(int request, int index) {
        return (static_cast<qint64>(request) << 32) | static_cast<quint32>(index);
    }
    /// Counts lookups: only the latest one's result is shown, and one that is no longer the
    /// latest when its turn on the worker comes is not made (read there).
    std::atomic<int> asked{};
    int answered{}; ///< The last request whose words are shown, or that needs no other place
    /// Whole lookups kept by the dictionaries' state, the game and the text (48 MB of their
    /// definitions at the most): a word hovered again is not looked up again. Used on the worker.
    QMutex hover_mutex;
    QCache<QString, QList<ReaderApp::LookupResult>> hovers{48 * 1024 * 1024};

    /// A card that waits for the answer about its audio.
    struct Asked {
        MediaCapture::Clip clip;
        Miner::AudioAnswer answer;
    };
    /// One question is shown at a time; the others wait their turn.
    QList<Asked> asking;
    QPointer<AudioPrompt> prompt;
    ClipPlayer player;
    QPointer<QWidget> home;
};

} // namespace ReaderUi
