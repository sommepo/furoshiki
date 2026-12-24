// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <utility>
#include <vector>
#include "reader/desktop/anki_index.h"

namespace ReaderApp {

namespace {
constexpr int FileVersion = 1;

QHash<QString, QList<qint64>> ByValue(const QHash<qint64, QString>& values) {
    QHash<QString, QList<qint64>> notes;
    notes.reserve(values.size());
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        notes[it.value()].append(it.key());
    }
    return notes;
}
} // namespace

QString AnkiIndex::Normal(const QString& value) {
    static const QRegularExpression markup{QStringLiteral("<[^>]*>")};
    QString out = value;
    out.remove(markup);
    out.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    out.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    out.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    out.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return out.trimmed().toCaseFolded();
}

AnkiIndex::Found AnkiIndex::Find(const Source& source, const QString& value) const {
    QMutexLocker lock(&mutex);
    if (!ready || !(held == source)) {
        return {};
    }
    const auto found = by_value.constFind(Normal(value));
    if (found == by_value.constEnd() || found->isEmpty()) {
        return {Answer::Absent, {}};
    }
    return {Answer::Present, *found};
}

bool AnkiIndex::ReadyFor(const Source& source) const {
    QMutexLocker lock(&mutex);
    return ready && held == source;
}

AnkiIndex::Due AnkiIndex::WhatIsDue(const Source& source, qint64 now) const {
    QMutexLocker lock(&mutex);
    if (!ready || !(held == source) || now - filled_at >= RefillAfterMs || now < filled_at) {
        return Due::Fill;
    }
    return now - refreshed_at >= RefreshAfterMs ? Due::Refresh : Due::Nothing;
}

QHash<qint64, QString> AnkiIndex::Read(AnkiConnectClient& client, const QList<qint64>& ids,
                                       const QString& field,
                                       const std::function<bool()>& cancelled, bool& stopped) {
    QHash<qint64, QString> out;
    stopped = false;
    // notesInfo answers with every field of every note: notes with long definitions in HTML
    // make a page too large to read, and then half as many are asked for, down to one.
    qsizetype page = PageSize;
    for (qsizetype at = 0; at < ids.size();) {
        if (cancelled && cancelled()) {
            stopped = true;
            return out;
        }
        const QList<qint64> these = ids.mid(at, page);
        QList<AnkiConnectClient::NoteFields> notes;
        try {
            notes = client.NotesInfo(these);
        } catch (const AnkiReplyTooLarge&) {
            if (page == 1) {
                throw;
            }
            page = std::max<qsizetype>(1, page / 2);
            continue;
        }
        for (const AnkiConnectClient::NoteFields& note : notes) {
            const auto value = note.fields.constFind(field);
            if (value != note.fields.constEnd()) {
                out.insert(note.id, Normal(*value));
            }
        }
        at += these.size();
    }
    return out;
}

void AnkiIndex::Fill(AnkiConnectClient& client, const Source& source, qint64 now,
                     const std::function<bool()>& cancelled) {
    const QList<qint64> ids = client.FindNotesWhere(AnkiSearch::HasField(source.scope, source.field));
    bool stopped = false;
    const QHash<qint64, QString> values = Read(client, ids, source.field, cancelled, stopped);
    if (stopped) {
        return;
    }
    QHash<QString, QList<qint64>> notes = ByValue(values);
    QMutexLocker lock(&mutex);
    held = source;
    ready = true;
    filled_at = now;
    refreshed_at = now;
    by_value.swap(notes);
    value_of = values;
    lock.unlock(); // what was held before goes without the lookups waiting
}

void AnkiIndex::Refresh(AnkiConnectClient& client, const Source& source, qint64 now,
                        const std::function<bool()>& cancelled) {
    {
        QMutexLocker lock(&mutex);
        if (!ready || !(held == source)) {
            lock.unlock();
            Fill(client, source, now, cancelled);
            return;
        }
    }
    const QList<qint64> ids = client.FindNotesWhere(
        AnkiSearch::HasField(source.scope, source.field) + QStringLiteral(" edited:1"));
    bool stopped = false;
    const QHash<qint64, QString> values = Read(client, ids, source.field, cancelled, stopped);
    if (stopped) {
        return;
    }
    QMutexLocker lock(&mutex);
    if (!(held == source)) {
        return;
    }
    refreshed_at = now;
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        Put(it.key(), it.value());
    }
}

void AnkiIndex::Learn(const Source& source, const QString& value, const QList<qint64>& notes) {
    QMutexLocker lock(&mutex);
    if (!ready || !(held == source)) {
        return;
    }
    const QString key = Normal(value);
    // Notes that Anki no longer gives for this value were deleted or changed.
    for (const qint64 id : by_value.value(key)) {
        if (!notes.contains(id)) {
            Drop(id);
        }
    }
    for (const qint64 id : notes) {
        Put(id, key);
    }
}

void AnkiIndex::Add(const Source& source, const QString& value, qint64 note) {
    QMutexLocker lock(&mutex);
    if (ready && held == source) {
        Put(note, Normal(value));
    }
}

void AnkiIndex::Remove(const Source& source, qint64 note) {
    QMutexLocker lock(&mutex);
    if (ready && held == source) {
        Drop(note);
    }
}

void AnkiIndex::Put(qint64 id, const QString& value) {
    Drop(id);
    value_of.insert(id, value);
    QList<qint64>& notes = by_value[value];
    if (!notes.contains(id)) {
        notes.append(id);
    }
}

void AnkiIndex::Drop(qint64 id) {
    const auto old = value_of.constFind(id);
    if (old == value_of.constEnd()) {
        return;
    }
    const auto notes = by_value.find(*old);
    if (notes != by_value.end()) {
        notes->removeAll(id);
        if (notes->isEmpty()) {
            by_value.erase(notes);
        }
    }
    value_of.erase(old);
}

bool AnkiIndex::Save(const QString& path) const {
    // A lookup waits for this lock on the main thread: only a copy is taken under it (the data is
    // shared until one of the two changes).
    QHash<qint64, QString> values;
    QJsonObject root;
    {
        QMutexLocker lock(&mutex);
        if (!ready) {
            return false;
        }
        values = value_of;
        root = QJsonObject{{QStringLiteral("version"), FileVersion},
                           {QStringLiteral("url"), held.url},
                           {QStringLiteral("scope"), held.scope},
                           {QStringLiteral("field"), held.field},
                           {QStringLiteral("filled_at"), filled_at},
                           {QStringLiteral("refreshed_at"), refreshed_at}};
    }
    // In the order of their names: put in anywhere else, each makes the object move the rest.
    std::vector<std::pair<QString, QString>> sorted;
    sorted.reserve(static_cast<std::size_t>(values.size()));
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        sorted.emplace_back(QString::number(it.key()), it.value());
    }
    std::sort(sorted.begin(), sorted.end());
    QJsonObject notes;
    for (const auto& [id, value] : sorted) {
        notes.insert(id, value);
    }
    root.insert(QStringLiteral("notes"), notes);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return file.commit();
}

bool AnkiIndex::Load(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.value(QStringLiteral("version")).toInt() != FileVersion) {
        return false;
    }
    const QJsonObject notes = root.value(QStringLiteral("notes")).toObject();
    QHash<qint64, QString> values;
    values.reserve(notes.size());
    for (auto it = notes.constBegin(); it != notes.constEnd(); ++it) {
        values.insert(it.key().toLongLong(), it.value().toString());
    }
    QHash<QString, QList<qint64>> read = ByValue(values);
    QMutexLocker lock(&mutex);
    held = Source{root.value(QStringLiteral("url")).toString(),
                  root.value(QStringLiteral("scope")).toString(),
                  root.value(QStringLiteral("field")).toString()};
    ready = true;
    filled_at = root.value(QStringLiteral("filled_at")).toInteger();
    refreshed_at = root.value(QStringLiteral("refreshed_at")).toInteger();
    by_value.swap(read);
    value_of.swap(values);
    lock.unlock();
    return true;
}

void AnkiIndex::Review(AnkiConnectClient& client, const Source& source, int min, qint64 now) {
    if (min <= 0) {
        return;
    }
    const QList<qint64> ids = client.FindNotesWhere(AnkiSearch::HasField(source.scope, source.field) +
                                                    QStringLiteral(" prop:reps>=%1").arg(min));
    QMutexLocker lock(&mutex);
    reviewed_source = source;
    reviewed_min = min;
    reviewed_at = now;
    reviewed = QSet<qint64>(ids.begin(), ids.end());
}

bool AnkiIndex::ReviewIsDue(const Source& source, int min, qint64 now) const {
    QMutexLocker lock(&mutex);
    return min > 0 && (!(reviewed_source == source) || reviewed_min != min || now - reviewed_at >= RefreshAfterMs ||
                       now < reviewed_at);
}

std::optional<bool> AnkiIndex::Reviewed(const Source& source, int min, const QList<qint64>& notes) const {
    QMutexLocker lock(&mutex);
    if (min <= 0 || !(reviewed_source == source) || reviewed_min != min) {
        return std::nullopt;
    }
    return std::any_of(notes.begin(), notes.end(), [this](qint64 note) { return reviewed.contains(note); });
}

void AnkiIndex::Clear() {
    QMutexLocker lock(&mutex);
    held = {};
    ready = false;
    filled_at = 0;
    refreshed_at = 0;
    by_value.clear();
    value_of.clear();
    reviewed_source = {};
    reviewed_min = 0;
    reviewed_at = 0;
    reviewed.clear();
}

qsizetype AnkiIndex::Size() const {
    QMutexLocker lock(&mutex);
    return value_of.size();
}

} // namespace ReaderApp
