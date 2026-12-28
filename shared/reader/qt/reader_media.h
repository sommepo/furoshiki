// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include "reader/desktop/anki.h"
#include "reader/desktop/anki_index.h"
#include "reader/desktop/dictionary.h"
#include "reader/desktop/reader_database.h"
#include "reader/desktop/screen_text.h"
#include "reader/desktop/settings.h"

namespace ReaderUi {

class ClipPlayer;

/**
 * Screenshots and audio clips of lines, for cards.
 *
 * A screenshot of each line is kept for the most recent lines so that a card made from the
 * backlog shows the scene of that line rather than the current one. Audio comes from the
 * core's history of emulated output: everything the game played, not an isolated voice.
 *
 * Main thread unless noted; encoding and file work run on a thread of their own.
 */
class MediaCapture : public QObject {
    Q_OBJECT

public:
    explicit MediaCapture(ReaderApp::ReaderSettings& settings_);
    ~MediaCapture() override;

    /**
     * Copies the game's picture into an image no wider than the given width and passes it (or
     * a null image) to the callback on the main thread. Provided by the reader's controller
     * while a game is shown.
     */
    using FrameSource =
        std::function<void(int max_width, std::function<void(const QImage&)> callback)>;
    FrameSource frame_source;

    /// Keeps a screenshot for the backlog line: at once when `immediately`, otherwise after
    /// the line had time to appear. Does nothing when the line already has one.
    void CaptureForLine(qint64 backlog_id, bool immediately);
    /// The kept screenshot of a backlog line as a JPEG, or empty.
    [[nodiscard]] QByteArray ScreenshotFor(qint64 backlog_id) const;
    /// Takes a screenshot of the current frame; the callback gets it as a JPEG, or empty.
    void CaptureNow(std::function<void(const QByteArray&)> callback);

    /**
     * Call about once a second with the newest line, whose audio began at history position
     * `start`. The history only goes back so far, and a line that is read slowly would lose
     * its audio: once a clip's worth of it has played, it is copied out and kept until
     * another line has stayed as long.
     */
    void KeepAudioOf(qint64 backlog_id, qint64 start);
    /// A line's audio: as it goes into a card, and as it can be played to the user first.
    struct Clip {
        QByteArray ogg;
        /// Interleaved stereo at the console's rate (AudioTap::SampleRate).
        std::shared_ptr<const std::vector<qint16>> samples;

        [[nodiscard]] bool IsEmpty() const {
            return ogg.isEmpty();
        }
        /// The audio went on past the longest clip: its end is missing.
        bool cut{};
    };
    /**
     * Encodes the emulated audio of a line between two history positions as an Ogg Opus clip.
     * `end` may be empty for "until now". The clip is limited to the configured maximum
     * length and trailing silence is removed. The callback receives an empty clip when there
     * is nothing audible, or when the audio is no longer there.
     */
    void AudioClip(qint64 backlog_id, qint64 start, std::optional<qint64> end,
                   std::function<void(const Clip&)> callback,
                   std::optional<qint64> floor = std::nullopt,
                   bool single_utterance = true);

    /**
     * Keeps the clip of a line that has just given way to the next one: its audio from `start`
     * to `end` (where the next line began), cut and encoded as for a card, in a file of its own.
     * The backlog plays it again and a card made from that line later gets it, after the
     * history has moved past it. The most recent KeptClipLines lines keep theirs.
     */
    void KeepClip(qint64 backlog_id, qint64 start, qint64 end,
                  std::optional<qint64> floor = std::nullopt);
    /// Whether a line's clip is kept.
    [[nodiscard]] bool HasKeptClip(qint64 backlog_id) const {
        return kept_clips.contains(backlog_id);
    }
    /**
     * Plays a line's audio again: its kept clip, else what the history still has of it from
     * `start` (negative: none) to `end` (empty: until now). The callback gets what went wrong,
     * or nothing when it plays. Another line's playing is stopped first.
     */
    enum class Played { Yes, NoAudio, NoDevice };
    void PlayLine(qint64 backlog_id, qint64 start, std::optional<qint64> end,
                  std::function<void(Played)> callback,
                  std::optional<qint64> floor = std::nullopt);
    void StopPlaying();
    [[nodiscard]] bool IsPlaying() const;

    static constexpr int KeptClipLines = 1000;

private:
    void CaptureInto(qint64 backlog_id);
    [[nodiscard]] QString FileFor(qint64 backlog_id) const;
    [[nodiscard]] qint64 ClipStart(qint64 start, std::optional<qint64> floor = std::nullopt) const;

    ReaderApp::ReaderSettings& settings;
    QString directory;
    QThreadPool background;
    QHash<qint64, QTimer*> pending;
    /// Lines that have a screenshot, oldest first.
    QList<qint64> captured;

    /// The audio of a line, copied out of the history before the history moved on.
    struct Held {
        qint64 backlog_id{-1};
        qint64 from{};
        std::vector<qint16> samples;
    };
    mutable QMutex held_mutex;
    Held held;
    qint64 holding{-1};

    [[nodiscard]] QString ClipFileFor(qint64 backlog_id) const;
    /// Lines whose clip is kept, oldest first.
    QList<qint64> kept_clips;
    std::unique_ptr<ClipPlayer> player;
};

/**
 * Makes an Anki card from a line: gathers the screenshot and audio the note's fields ask for,
 * stores them in Anki, then adds the note. Reading statistics and the game are not affected.
 * Main thread; Anki is talked to on threads of its own.
 */
class Miner : public QObject {
    Q_OBJECT

public:
    struct Outcome {
        /// Cancelled: the user was asked about the audio and called the card off.
        /// Queued: no Anki answered at any of its addresses; the card is kept on this computer
        /// and sent when one does.
        /// Updated: Anki had the word, and its newest note was brought up to date with this line.
        enum class Kind { Added, Exists, Updated, Failed, Cancelled, Queued };
        Kind kind{Kind::Failed};
        /// Added: the new note. Exists: the notes Anki has already.
        QList<qint64> notes;
        /// Failed: what went wrong, and whether that says it all (it names what to change).
        QString message;
        bool says_all{};
        /// Added: the field VN Library's media add-on wanted a web address in, when the card
        /// went through it and this was not known yet. It is remembered for the next card.
        QString address_field;
        /// Added: the deck it went to, where that is not Anki setup's.
        QString deck;
        /// The card was made without its audio although that was asked for: why, in words.
        QString note;
        /// Added: the picture the card got (sent on to Furochibi's list of today's cards).
        QByteArray picture;
    };

    explicit Miner(QObject* parent = nullptr);
    ~Miner() override;

    /// Whether a card is being made or sent, or Anki is being asked something. Destroying the
    /// miner then waits for the answer. Main thread.
    [[nodiscard]] bool Busy() const;

    /**
     * Puts the question of a game whose cards ask about their audio: does this card get
     * `clip`, what the game played during its line? `answer` takes true to keep it, false to
     * make the card without it, nothing to make no card. Main thread.
     */
    using AudioAnswer = std::function<void(std::optional<bool> keep)>;
    using AudioQuestion = std::function<void(const MediaCapture::Clip& clip, AudioAnswer answer)>;

    /**
     * Adds a card for `presented`, about `word` when one was looked up (its place in the line
     * is [first, last]). Where the card's audio is to be asked about, `question` is put
     * first (without one the audio is added). `with_audio`: with the line's audio (true) or
     * without (false), whatever the settings say (the popup's two pluses); none: as they say.
     * The callback runs on the main thread. `handed_over`, when given, runs on the main thread
     * as soon as the card is complete and goes to be sent (after any question about its audio),
     * before Anki has answered; the callback still follows with what Anki said.
     */
    void Mine(const ReaderApp::PresentedLine& presented,
              const std::optional<ReaderApp::LookupResult>& word, int first, int last,
              AudioQuestion question, std::function<void(const Outcome&)> callback,
              std::optional<bool> with_audio = std::nullopt, std::function<void()> handed_over = {});
    /**
     * What this computer's copy of the deck (ReaderApp::AnkiIndex) says about `word` at once,
     * without asking Anki: whether a card made from it now would be one Anki has, by the note
     * type's first field in the deck cards go to (or anywhere, when the user chose that).
     * `set_up` is false when no card can be made (cards off, Anki not set up): there is then
     * nothing to ask. Brings the copy up to date in the background when that is due. Main
     * thread.
     */
    struct Known {
        bool set_up{};
        ReaderApp::AnkiIndex::Answer answer{ReaderApp::AnkiIndex::Answer::NotReady};
        QList<qint64> notes;
        /// With a word in Anki and Lookup mode's reviews threshold on: whether one of its notes
        /// has a card reviewed that often; nothing until Anki was asked.
        std::optional<bool> reviewed;
    };
    [[nodiscard]] Known KnownNow(const ReaderApp::PresentedLine& presented,
                                 const ReaderApp::LookupResult& word, int first, int last);
    /**
     * Asks Anki which notes it has for each of `words` (all found at `first` in the line), in
     * one request. The callback gets, on the main thread, one entry per word: its notes (an
     * empty list when there are none), or nothing when that cannot be told for it; or
     * `reached` false when Anki did not answer.
     */
    struct Confirmed {
        bool reached{};
        QList<std::optional<QList<qint64>>> notes;
    };
    void Confirm(const ReaderApp::PresentedLine& presented,
                 const QList<ReaderApp::LookupResult>& words, int first,
                 std::function<void(const Confirmed&)> callback, int root_last = -1);
    /**
     * Which of `words` no card is made of yet: by the copy of the usual deck, which is brought up
     * to date first where Anki answers, then by asking Anki about the rest in the other decks set
     * for consoles and games (AnkiDecksOfGames). The callback gets the words, or nothing and why
     * that cannot be told. Main thread.
     */
    void NotInAnki(const QList<ReaderApp::LookedUpWord>& words,
                   std::function<void(std::optional<QList<ReaderApp::LookedUpWord>>, const QString& problem)> callback);
    /**
     * Takes the card asked for last, in this miner or another, back out of Anki, once it was
     * sent (once: the one before it stays). A note that is not as it was added any more stays.
     * `undone` is false with no failure when there is none to take back. Main thread.
     */
    void Undo(std::function<void(bool undone, const QString& failure)> callback);
    /// Opens Anki's browser on `notes`; the callback gets an empty text, or what went wrong.
    void ShowNotes(const QList<qint64>& notes, std::function<void(const QString&)> callback);

    /// How many cards wait on this computer for an Anki that answers.
    [[nodiscard]] static int Waiting();
    /**
     * The waiting cards that are not sent again until the user says what to do with them: Anki
     * refused the card, or its picture or clip is no longer on this computer.
     */
    struct Pending {
        QString id;
        /// The word or line the card is about, and the deck it goes to.
        QString title;
        QString deck;
        /// Anki's own words when it refused the card, or empty.
        QString refused;
        bool missing_picture{};
        bool missing_clip{};
    };
    [[nodiscard]] static QList<Pending> PendingCards();
    /// The user's answer for one of them: send it again, send it without the files that are
    /// gone, or throw it away.
    enum class Answer { Retry, SendWithoutMissing, Discard };
    /// Called on the main thread; returns the work, which blocks while Anki is asked and is to
    /// be run on another thread. The work returns what went wrong, or nothing.
    [[nodiscard]] static std::function<QString()> AnswerPending(const QString& id, Answer answer);
    /// Forgets what was learned from Anki: after the setup changed.
    static void Forget();

private:
    /// Cards whose picture, clip or question about their audio is still awaited (main thread).
    int gathering{0};
    QThreadPool worker;
    /// Questions about what Anki has do not wait behind a card that is being sent.
    QThreadPool checker;
    /// Reads the deck into the copy on this computer, without holding up either.
    QThreadPool indexer;
    /// Undo waits here for a card that is still being made, perhaps on `worker`.
    QThreadPool undoer;
    std::atomic<bool> stopping{false};
    /// Drops stale queued Confirm checks when the user moves on to another word.
    std::atomic<int> confirm_generation{0};
    /// Tries the cards that wait, now and then.
    QTimer retry;
    /// Reads the deck into the copy when that is due (any thread; `key` is AnkiConnect's).
    /// When `source.field` is empty and `model` is given, resolves the first field with a 30 s client.
    /// Where nothing is at the source's address, another of `addresses` is read.
    void KeepIndex(const QStringList& addresses, const ReaderApp::AnkiIndex::Source& source,
                   const QString& key, const QString& model = {}, bool ignore_quiet = false);
};

/**
 * Plays a line's audio to the user before it goes into a card, through a sound device of its
 * own beside the game's. Main thread.
 */
class ClipPlayer : public QObject {
    Q_OBJECT

public:
    explicit ClipPlayer(QObject* parent = nullptr);
    ~ClipPlayer() override;

    /// Plays `samples` (interleaved stereo at the console's rate) from the start. False when
    /// no sound device could be opened.
    bool Play(std::shared_ptr<const std::vector<qint16>> samples);
    void Stop();
    [[nodiscard]] bool IsPlaying() const {
        return device != 0;
    }

signals:
    /// Playing began, or ended (by itself or because it was stopped).
    void PlayingChanged(bool playing);

private:
    void Poll();

    unsigned int device{}; ///< The sound device while a clip plays
    std::shared_ptr<const std::vector<qint16>> playing;
    QTimer poll;
};

} // namespace ReaderUi
