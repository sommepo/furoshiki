// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <optional>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QSet>
#include <QString>
#include "reader/desktop/anki.h"

namespace ReaderApp {

/**
 * What the deck cards go to holds, kept on this computer: for each note, what is in the field
 * Anki tells notes apart by. The popup asks it whether a word is in Anki before it is drawn,
 * so the right box is there at once; Anki itself is asked afterwards, to confirm.
 *
 * It is filled by reading every note of the deck once (in pages), brought up to date with
 * the notes changed since (RefreshAfterMs), and read whole again now and then
 * (RefillAfterMs), which is how it learns of notes that were deleted. What Anki says about a
 * word in between goes into it too (Learn, Add). It is kept in a file, so that it answers
 * from the start when the app starts again, also while Anki is closed.
 *
 * A first reading that breaks off is taken up where it stopped the next time. Until it is whole,
 * Find says of the notes read so far that they are there, and never that a word is absent.
 *
 * Safe to use from several threads.
 */
class AnkiIndex {
public:
    /// Which notes it holds: those at one Anki address, in one deck (or the whole collection
    /// when `scope` is empty), by one field. Another source makes it start over.
    struct Source {
        QString url;
        QString scope;
        QString field;

        bool operator==(const Source&) const = default;
    };

    enum class Answer {
        NotReady, ///< Not filled for this source yet: only Anki can tell.
        Absent,
        Present,
    };
    struct Found {
        Answer answer{Answer::NotReady};
        QList<qint64> notes;
    };

    /// What it should do next: nothing, read what changed, or read everything.
    enum class Due { Nothing, Refresh, Fill };

    static constexpr int PageSize = 200;
    static constexpr qint64 RefreshAfterMs = 3 * 60 * 1000;
    static constexpr qint64 RefillAfterMs = 30 * 60 * 1000;
    /// How long a reading that broke off is gone on with: "edited:1" covers one day.
    static constexpr qint64 PartLastsMs = 12 * 60 * 60 * 1000;

    [[nodiscard]] Found Find(const Source& source, const QString& value) const;
    [[nodiscard]] bool ReadyFor(const Source& source) const;
    [[nodiscard]] Due WhatIsDue(const Source& source, qint64 now) const;

    /// Reads every note of the source from Anki and holds those instead of what it held.
    /// Stops early, keeping what it held, when `cancelled` says so. Throws AnkiError. Either way
    /// the next call goes on from the notes already read. The newest notes are read first.
    void Fill(AnkiConnectClient& client, const Source& source, qint64 now,
              const std::function<bool()>& cancelled = {});
    /// Reads the notes changed in the last day (Anki's "edited:1") and holds them as they are
    /// now. A source it is not filled for is filled instead. Throws AnkiError.
    void Refresh(AnkiConnectClient& client, const Source& source, qint64 now,
                 const std::function<bool()>& cancelled = {});
    /// Asks Anki which notes of the source have a card reviewed at least `min` times (Anki's
    /// `prop:reps`), ids only: one search, however large the deck. Lookup mode takes a word whose
    /// notes are not among them as one still to learn. Throws AnkiError.
    void Review(AnkiConnectClient& client, const Source& source, int min, qint64 now);
    /// Whether Review is to be asked again: another source or count, or a while since.
    [[nodiscard]] bool ReviewIsDue(const Source& source, int min, qint64 now) const;
    /// Whether one of `notes` has a card reviewed `min` times; nothing before Anki was asked.
    [[nodiscard]] std::optional<bool> Reviewed(const Source& source, int min, const QList<qint64>& notes) const;
    /// Asks Anki which notes it has for each of `values`, in their order, and learns the answers.
    /// Anki compares a field as it is stored: a word with markup around it is not found by its
    /// text, so notes this copy knows are read again before they count as gone. Throws AnkiError.
    QList<QList<qint64>> Ask(AnkiConnectClient& client, const Source& source, const QStringList& values);
    /// What Anki said it has for `value`: no notes, or these.
    void Learn(const Source& source, const QString& value, const QList<qint64>& notes);
    /// A note that was just added with `value`.
    void Add(const Source& source, const QString& value, qint64 note);
    /// A note that was just deleted. The other notes of its value stay.
    void Remove(const Source& source, qint64 note);

    /// Keeps what it holds in `path`, or reads it back from there. False when that failed;
    /// reading a file of another form leaves it as it was.
    bool Save(const QString& path) const;
    bool Load(const QString& path);
    void Clear();

    [[nodiscard]] qsizetype Size() const;
    /// A field's value as it is compared: without markup, spaces at its ends or case.
    [[nodiscard]] static QString Normal(const QString& value);

private:
    /// Notes by their id and by their value.
    struct Notes {
        QHash<QString, QList<qint64>> by_value;
        QHash<qint64, QString> value_of;

        void Put(qint64 id, const QString& value);
        void Drop(qint64 id);
        /// What Anki said it has for the value `key`: the others were deleted or changed.
        void Learn(const QString& key, const QList<qint64>& notes);
    };
    /// A reading of the whole deck that is not finished: what was read, and since when.
    struct Part {
        Source source;
        qint64 begun{};
        qsizetype page{PageSize};
        Notes notes;
    };
    /// Changes what is kept for `source`: the copy, and a reading under way. `mutex` is held.
    void Each(const Source& source, const std::function<void(Notes&)>& change);
    /// Gives `take` the values of `field` of `ids`, a page at a time. False when called off.
    static bool Read(AnkiConnectClient& client, const QList<qint64>& ids, const QString& field,
                     const std::function<bool()>& cancelled, qsizetype page,
                     const std::function<void(const QHash<qint64, QString>&)>& take);

    mutable QMutex mutex;
    Source held;
    bool ready{};
    qint64 filled_at{};
    qint64 refreshed_at{};
    Notes all;
    std::optional<Part> part;
    Source reviewed_source;
    int reviewed_min{};
    qint64 reviewed_at{};
    QSet<qint64> reviewed;
};

} // namespace ReaderApp
