// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <optional>
#include <stdexcept>
#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include "anki/card_template.h"

namespace ReaderApp {

/// Error raised when communicating with Anki; Message() provides a UI-facing description.
class AnkiError : public std::runtime_error {
public:
    /// `detail` is included in what() for logging (request duration, raw response) and omitted
    /// from the UI-facing Message().
    explicit AnkiError(const QString& message, const QString& detail = {}, bool timed_out_ = false)
        : std::runtime_error((detail.isEmpty() ? message : message + QStringLiteral(" [") + detail + u']')
                                 .toStdString()),
          text{message}, timed_out{timed_out_} {}

    [[nodiscard]] const QString& Message() const {
        return text;
    }
    /// True when the TCP connection opened (Anki is running) but no response arrived in time.
    [[nodiscard]] bool TimedOut() const {
        return timed_out;
    }

private:
    QString text;
    bool timed_out{};
};

/// AnkiConnect's answer was longer than AnkiConnectClient::MaxReplyBytes: ask for less.
class AnkiReplyTooLarge : public AnkiError {
public:
    explicit AnkiReplyTooLarge(const QString& detail)
        : AnkiError(QStringLiteral("AnkiConnect's answer was too large to read"), detail) {}
};

/// Anki answered and said no: the error text is its own. Other AnkiErrors mean that no usable
/// answer came (Anki closed, the wrong address, a reply cut short).
class AnkiRefused : public AnkiError {
public:
    explicit AnkiRefused(const QString& message) : AnkiError(message) {}
};

/// AnkiConnect wants an API key and was given none or another one.
class AnkiKeyRefused : public AnkiRefused {
public:
    AnkiKeyRefused() : AnkiRefused(QStringLiteral("AnkiConnect refused the API key")) {}
};

/// What to change where Anki refused a card for its deck, its note type or its first field, in the
/// program's own words; empty for any other refusal, whose text is then Anki's own.
[[nodiscard]] QString RefusalAdviceText(const QString& said, const QString& deck, const QString& note_type);

/// What Anki itself is asked to do about a note whose first field it already has.
enum class Duplicates { Allow, RefuseInDeck, RefuseAnywhere };

/// True when the miner must look for existing notes before adding: either duplicates are refused
/// or an existing card is meant to be updated in place.
[[nodiscard]] inline bool ShouldFindExisting(Duplicates duplicates, bool update_existing) {
    return duplicates != Duplicates::Allow || update_existing;
}

/// Search strings in the syntax of Anki's card browser.
namespace AnkiSearch {
/// Notes whose `field` is exactly `value`, within `deck` and its subdecks unless it is empty.
[[nodiscard]] QString FieldIs(const QString& deck, const QString& field, const QString& value);
[[nodiscard]] QString Notes(const QList<qint64>& note_ids);
/// Notes that have something in `field`, within `deck` and its subdecks unless it is empty.
[[nodiscard]] QString HasField(const QString& deck, const QString& field);
/// Notes of the note type `model`, to put after another term.
[[nodiscard]] QString OfType(const QString& model);
/// `text` for use inside a quoted term: nothing in it acts as a wildcard or ends the quote.
[[nodiscard]] QString Escape(const QString& text);
} // namespace AnkiSearch

/**
 * Builds and injects a source URL for a game card.
 *
 * Browser-mined Yomitan cards populate {url} with the page URL; for games, {url} resolves to
 * the publisher's store page derived from the title ID so shared note templates work identically.
 *
 * VN Library's media bridge add-on rejects notes whose source field lacks a URL because it uses
 * that URL to locate media. Since this app supplies its own media, if the add-on rejects a note
 * for a missing URL, the named field is wrapped in a link to the game's URL and resubmitted
 * automatically without requiring manual configuration.
 */
namespace SourceAddress {
/// The game's page at Nintendo, or nothing without a game's ID (16 hexadecimal digits).
[[nodiscard]] QString Of(const QString& title_id);
/// The field the add-on wants an address in, when `error` is its refusal for the lack of
/// one; empty for anything else. The two sentences are the add-on's (vnkit/anki_bridge.py
/// in VN Library, MediaBridge.enrich): an empty field, and one with text but no address.
[[nodiscard]] QString AskedFor(const QString& error);
[[nodiscard]] bool HasAddress(const QString& value);
/// `fields` with `field` holding `url`: as a link around what the field holds, or around the
/// game's `title` when it holds nothing. A field that has an address already is left. A note
/// type without such a field is not harmed: Anki ignores a field it does not have.
[[nodiscard]] QMap<QString, QString> With(const QMap<QString, QString>& fields,
                                          const QString& field, const QString& url,
                                          const QString& title);
/// A note's id, the field that was given an address for it (to remember), if any, and the fields
/// it was sent with.
struct Added {
    qint64 id{};
    QString field;
    QMap<QString, QString> fields;
};
/// Adds the note with `add`, which throws AnkiError. `known` is the field an earlier card had
/// to be given an address in; it gets one at once. A refusal for the lack of an address is
/// answered once, by giving the named field the address and sending again.
Added AddNote(const std::function<qint64(const QMap<QString, QString>&)>& add,
              const QMap<QString, QString>& fields, const QString& url, const QString& title,
              const QString& known);
} // namespace SourceAddress

/**
 * AnkiConnect (version 6 protocol): Anki on this computer or another one, reached over HTTP.
 * Media is sent inline, so Anki does not need access to this app's files. All calls block and
 * may throw AnkiError: use a worker thread.
 */
class AnkiConnectClient {
public:
    static constexpr int ConnectTimeoutMs = 8000;
    static constexpr int ReadTimeoutMs = 30000;
    /// How long ShowNotes asks again while AnkiConnect says a collection operation is active,
    /// and how long it waits between asks.
    static constexpr int BusyWaitMs = 6000;
    static constexpr int BusyRetryMs = 200;
    /// The longest answer read. A page of notesInfo is the largest: notes with long definitions
    /// in HTML can take tens of kilobytes each (AnkiIndex asks for fewer at a time past it).
    static constexpr qsizetype MaxReplyBytes = 32 * 1024 * 1024;

    explicit AnkiConnectClient(QString url_, QString key_ = {},
                               int connect_timeout_ms_ = ConnectTimeoutMs,
                               int read_timeout_ms_ = ReadTimeoutMs);

    [[nodiscard]] QStringList DeckNames();
    /// Makes the deck (and those above it); one that is there already is no error.
    void CreateDeck(const QString& name);
    [[nodiscard]] QStringList ModelNames();
    [[nodiscard]] QStringList FieldNames(const QString& model);
    /// The note type's card types with their templates, and its CSS. Changes nothing in Anki.
    [[nodiscard]] QList<Anki::CardType> CardTypes(const QString& model);
    [[nodiscard]] QString Styling(const QString& model);
    /// Puts `data` into the collection's media. Returns the name it was stored under.
    QString StoreMedia(const QByteArray& data, const QString& preferred_name);
    /// Adds a note and returns its id. `fields` is keyed by field name.
    qint64 AddNote(const QString& deck, const QString& model, const QMap<QString, QString>& fields,
                   const QStringList& tags, Duplicates duplicates);
    /// Puts `fields` into the note `note_id`, leaving its other fields as they are, and adds
    /// `tags` to its own.
    void UpdateNote(qint64 note_id, const QMap<QString, QString>& fields, const QStringList& tags);
    /// Ids of the notes whose `field` holds exactly `value`: those with a card in `deck` or
    /// one of its subdecks, or in the whole collection when `deck` is empty.
    [[nodiscard]] QList<qint64> FindNotes(const QString& deck, const QString& field,
                                          const QString& value);
    /// The same for several values in one request (AnkiConnect's `multi`): one list of ids
    /// per value, in the order of `values`.
    [[nodiscard]] QList<QList<qint64>> FindNotesEach(const QString& deck, const QString& field,
                                                     const QStringList& values);
    /// Ids of the notes a search in the syntax of Anki's card browser finds.
    [[nodiscard]] QList<qint64> FindNotesWhere(const QString& query);
    /// A note's id and what its fields hold.
    struct NoteFields {
        qint64 id{};
        QMap<QString, QString> fields;
    };
    /// The fields of `note_ids`, in one request.
    [[nodiscard]] QList<NoteFields> NotesInfo(const QList<qint64>& note_ids);
    /// Takes `note_ids` out of the collection, with their cards.
    void DeleteNotes(const QList<qint64>& note_ids);
    /// Opens Anki's card browser on `note_ids`, asking again for a few seconds while Anki is
    /// busy with another request.
    void ShowNotes(const QList<qint64>& note_ids);
    /// The protocol version the server reports; a cheap way to test the connection.
    [[nodiscard]] int Version();

    /// The request body for `action`, as sent. For tests.
    [[nodiscard]] QByteArray RequestBody(const QString& action, const QJsonObject* params) const;

private:
    QJsonValue Invoke(const QString& action, const QJsonObject* params = nullptr);
    QByteArray Post(const QByteArray& body, const QString& action = {});

    QString url;
    QString key;
    int connect_timeout_ms;
    int read_timeout_ms;
};

/**
 * One card as it is sent to Anki: where it goes, what its fields hold and what is done when Anki
 * has the word already. A card made while Anki answers and one that waited on this computer are
 * the same thing, and CardDelivery::Deliver sends both.
 */
struct CardJob {
    QString deck;
    QString model;
    /// The tags as sent (CardBuilder::Tags).
    QStringList tags;
    Duplicates duplicates{Duplicates::RefuseInDeck};
    /// Update existing card was on when the card was made.
    bool update_existing{};
    /// The deck existing notes are looked for in, or empty for the whole collection.
    QString scope;
    /// The note type's first field, when it was known; otherwise Anki is asked.
    QString key_field;
    /// Field name to template, for the rules of an update. Empty in a card kept by an older
    /// version, which is only ever added.
    QMap<QString, QString> templates;
    /// The fields as built, with the three names below where the templates ask for them.
    QMap<QString, QString> fields;
    /// The names the picture and the line's clip are given in Anki, or empty for none.
    QString picture;
    QString clip;
    /// The name the word's recording is given in Anki, when a field asks for one and the card
    /// has a word. The recording itself is fetched at delivery.
    QString word_audio;
    QString word_expression;
    QString word_reading;
    /// The game's page and title, for a card that goes through VN Library's media add-on.
    QString game_url;
    QString game_title;

    // What became of earlier tries, for a card that waits.
    /// An add was sent and its answer never came; `before` are the notes of this note type
    /// that had the word then.
    bool sent{};
    QList<qint64> before;
    /// Anki's words when it refused the card, or empty.
    QString refused;
    /// Which of "picture" and "clip" were not in the queue's folder at the last try.
    QStringList missing;
    /// The user chose to send the card without its missing files.
    bool without_missing{};
    /// The size of each file as it was kept, to tell a damaged one. 0: not recorded.
    qint64 picture_size{};
    qint64 clip_size{};

    [[nodiscard]] QJsonObject ToJson() const;
    /// Reads a job, also one of the first form (deck, model, tags, duplicates, fields, picture,
    /// clip), which is added and never updates a note.
    [[nodiscard]] static CardJob FromJson(const QJsonObject& json);
    /// The word (or line) the card is about: what its first mapped field holds, without markup.
    [[nodiscard]] QString Title() const;
};

namespace CardDelivery {

struct Media {
    QByteArray picture;
    QByteArray clip;
};

struct Options {
    /// Where the word's recording is asked for (WordAudio::Recording), and its cache folder.
    QStringList word_sources;
    QString word_cache;
    /// The field VN Library's media add-on asked an address for at this Anki, if known.
    QString address_field;
    /// For tests: what an address answers, in place of the network.
    std::function<QByteArray(const QString& address)> fetcher;
};

struct Delivered {
    enum class Kind { Added, Exists, Updated };
    Kind kind{Kind::Added};
    /// Added: the new note. Updated: the note that was brought up to date.
    qint64 note{};
    /// Exists and Updated: the notes Anki has for the word, of any note type.
    QList<qint64> existing;
    /// Added: the field the add-on wanted an address in, when one was given for this card.
    QString address_field;
    /// The note type's first field and what the card holds in it, when known.
    QString key_field;
    QString key_value;
    /// Added: Anki never answered the add, and `note` is a note for the word that appeared since.
    /// It is nearly certainly this card, but it is not taken out of Anki on that ground.
    bool guessed{};
    /// Added: the fields as they were sent.
    QMap<QString, QString> fields;
};

enum class Taken { Removed, Changed };

/**
 * Takes the note `delivered` says was added out of Anki. It is looked at first: one with any field
 * that is not as it was sent, or that was left empty and holds something by now, stays (Changed).
 * One that is gone already counts as removed. Throws AnkiError.
 */
Taken TakeBack(AnkiConnectClient& client, const Delivered& delivered);

/**
 * Sends `job` with `media` (empty bytes for a file the card goes without: its place in the
 * fields is taken out). Looks for the word first when duplicates are refused or an existing
 * card is to be updated; an update goes only to a note of the job's own note type, the newest,
 * and keeps the pronunciation that note has when none can be fetched. The names Anki stores the
 * files under are the ones the fields get.
 *
 * `record`, when given, is called with the job right before the note is added, so that a caller
 * that keeps jobs can save that an add went out. A job whose earlier add got no answer is first
 * looked for in Anki, and counts as added when a note for it has appeared since.
 *
 * Throws AnkiRefused when Anki said no, another AnkiError when it did not answer.
 */
Delivered Deliver(AnkiConnectClient& client, CardJob& job, const Media& media, const Options& options,
                  const std::function<void(const CardJob&)>& record = {});

} // namespace CardDelivery

/**
 * Cards that wait on this computer for an Anki that answers: a folder with one JSON file a card
 * and its picture and clip beside it. A card stays until Anki confirms it or the user discards
 * it. One that Anki refused, or whose files are gone, waits for the user's answer and does not
 * hold up the others. Safe to use from several threads.
 */
class CardQueue {
public:
    explicit CardQueue(QString folder_);

    struct Entry {
        QString id;
        CardJob job;
        /// True when the card is not sent again until the user says what to do with it.
        [[nodiscard]] bool NeedsAnswer() const {
            return !job.refused.isEmpty() || (!job.missing.isEmpty() && !job.without_missing);
        }
    };

    /// Keeps `job` with its files and returns its id. Empty when any of it could not be written:
    /// nothing is kept.
    QString Keep(CardJob job, const CardDelivery::Media& media);
    /// The cards that wait, oldest first.
    [[nodiscard]] QList<Entry> Jobs() const;
    [[nodiscard]] int Count() const;

    /// False when Anki stopped answering before the end: the rest wait on.
    using OnDelivered = std::function<void(const Entry&, const CardDelivery::Delivered&)>;
    /// Sends the cards that do not wait for an answer, oldest first.
    bool Flush(AnkiConnectClient& client, const CardDelivery::Options& options, const OnDelivered& delivered = {});
    /// The user's answers for one card. Retry sends a refused card again; SendWithoutMissing
    /// sends it without the files that are gone. Each returns what went wrong, or nothing.
    QString Retry(const QString& id, AnkiConnectClient& client, const CardDelivery::Options& options,
                  const OnDelivered& delivered = {});
    QString SendWithoutMissing(const QString& id, AnkiConnectClient& client, const CardDelivery::Options& options,
                               const OnDelivered& delivered = {});
    /// False when no such card waits any more.
    bool Discard(const QString& id);

private:
    enum class Sent { Gone, Kept, Unreachable };
    Sent Send(const QString& id, AnkiConnectClient& client, const CardDelivery::Options& options,
              const OnDelivered& delivered, QString* failure);
    [[nodiscard]] QString PathOf(const QString& id) const;
    [[nodiscard]] std::optional<CardJob> Read(const QString& id) const;
    bool Write(const QString& id, const CardJob& job) const;
    void Remove(const QString& id, const CardJob& job) const;

    QString folder;
};

} // namespace ReaderApp
