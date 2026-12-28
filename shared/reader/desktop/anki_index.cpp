// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <functional>
#include <utility>
#include <vector>
#include "reader/desktop/anki_index.h"

namespace ReaderApp {

namespace {
constexpr int FileVersion = 1;
constexpr qsizetype SmallestPage = 25;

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
        if (part && part->source == source) {
            const auto read = part->notes.by_value.constFind(Normal(value));
            if (read != part->notes.by_value.constEnd()) {
                return {Answer::Present, *read};
            }
        }
        return {};
    }
    const auto found = all.by_value.constFind(Normal(value));
    if (found == all.by_value.constEnd() || found->isEmpty()) {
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

bool AnkiIndex::Read(AnkiConnectClient& client, const QList<qint64>& ids, const QString& field,
                     const std::function<bool()>& cancelled, qsizetype page,
                     const std::function<void(const QHash<qint64, QString>&)>& take) {
    // notesInfo answers with every field of every note: notes with long definitions in HTML
    // make a page too large to read, and then half as many are asked for, down to one.
    for (qsizetype at = 0; at < ids.size();) {
        if (cancelled && cancelled()) {
            return false;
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
        QHash<qint64, QString> out;
        for (const AnkiConnectClient::NoteFields& note : notes) {
            const auto value = note.fields.constFind(field);
            if (value != note.fields.constEnd()) {
                out.insert(note.id, Normal(*value));
            }
        }
        take(out);
        at += these.size();
    }
    return true;
}

void AnkiIndex::Fill(AnkiConnectClient& client, const Source& source, qint64 now,
                     const std::function<bool()>& cancelled) {
    QList<qint64> ids = client.FindNotesWhere(AnkiSearch::HasField(source.scope, source.field));
    std::sort(ids.begin(), ids.end(), std::greater<>());
    const QSet<qint64> there(ids.begin(), ids.end());
    QList<qint64> left;
    qsizetype page = PageSize;
    {
        QMutexLocker lock(&mutex);
        if (!part || !(part->source == source) || now < part->begun || now - part->begun >= PartLastsMs) {
            part = Part{source, now, PageSize, {}};
        }
        page = part->page;
        for (const qint64 id : part->notes.value_of.keys()) {
            if (!there.contains(id)) {
                part->notes.Drop(id);
            }
        }
        for (const qint64 id : std::as_const(ids)) {
            if (!part->notes.value_of.contains(id)) {
                left.append(id);
            }
        }
    }
    bool whole = false;
    try {
        whole = Read(client, left, source.field, cancelled, page, [&](const QHash<qint64, QString>& values) {
            QMutexLocker lock(&mutex);
            if (part && part->source == source) {
                for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
                    part->notes.Put(it.key(), it.value());
                }
            }
        });
    } catch (const AnkiError&) {
        // An Anki that is slow to answer is asked for less the next time.
        QMutexLocker lock(&mutex);
        if (part) {
            part->page = std::max(SmallestPage, part->page / 2);
        }
        throw;
    }
    if (!whole) {
        return;
    }
    Notes before; // what was held goes without the lookups waiting
    QMutexLocker lock(&mutex);
    if (!part || !(part->source == source)) {
        return; // cleared meanwhile
    }
    held = source;
    ready = true;
    filled_at = now;
    // What changed while it was read is read by the next refresh.
    refreshed_at = part->begun;
    before = std::exchange(all, std::move(part->notes));
    part.reset();
    lock.unlock();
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
    QHash<qint64, QString> values;
    if (!Read(client, ids, source.field, cancelled, PageSize,
              [&](const QHash<qint64, QString>& read) { values.insert(read); })) {
        return;
    }
    QMutexLocker lock(&mutex);
    if (!(held == source)) {
        return;
    }
    refreshed_at = now;
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        all.Put(it.key(), it.value());
    }
}

QList<QList<qint64>> AnkiIndex::Ask(AnkiConnectClient& client, const Source& source, const QStringList& values) {
    QList<QList<qint64>> said = client.FindNotesEach(source.scope, source.field, values);
    QList<QList<qint64>> known(values.size());
    QStringList ids;
    QSet<qint64> doubted;
    for (qsizetype i = 0; i < values.size(); ++i) {
        if (!said.at(i).isEmpty()) {
            continue;
        }
        known[i] = Find(source, values.at(i)).notes;
        for (const qint64 id : std::as_const(known[i])) {
            if (!doubted.contains(id)) {
                doubted.insert(id);
                ids.append(QString::number(id));
            }
        }
    }
    QHash<qint64, QString> still;
    if (!doubted.isEmpty()) {
        // Those that are still among the notes of the source.
        QList<qint64> there = client.FindNotesWhere(AnkiSearch::HasField(source.scope, source.field) +
                                                    QStringLiteral(" nid:") + ids.join(u','));
        there.removeIf([&](qint64 id) { return !doubted.contains(id); });
        Read(client, there, source.field, {}, PageSize, [&](const QHash<qint64, QString>& read) { still.insert(read); });
    }
    for (qsizetype i = 0; i < values.size(); ++i) {
        for (const qint64 id : std::as_const(known[i])) {
            const auto now = still.constFind(id);
            if (now != still.constEnd() && *now == Normal(values.at(i))) {
                said[i].append(id);
            }
        }
        Learn(source, values.at(i), said.at(i));
    }
    return said;
}

void AnkiIndex::Each(const Source& source, const std::function<void(Notes&)>& change) {
    if (ready && held == source) {
        change(all);
    }
    if (part && part->source == source) {
        change(part->notes);
    }
}

void AnkiIndex::Learn(const Source& source, const QString& value, const QList<qint64>& notes) {
    QMutexLocker lock(&mutex);
    Each(source, [key = Normal(value), &notes](Notes& kept) { kept.Learn(key, notes); });
}

void AnkiIndex::Notes::Learn(const QString& key, const QList<qint64>& notes) {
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
    Each(source, [key = Normal(value), note](Notes& kept) { kept.Put(note, key); });
}

void AnkiIndex::Remove(const Source& source, qint64 note) {
    QMutexLocker lock(&mutex);
    Each(source, [note](Notes& kept) { kept.Drop(note); });
}

void AnkiIndex::Notes::Put(qint64 id, const QString& value) {
    Drop(id);
    value_of.insert(id, value);
    QList<qint64>& notes = by_value[value];
    if (!notes.contains(id)) {
        notes.append(id);
    }
}

void AnkiIndex::Notes::Drop(qint64 id) {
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
        values = all.value_of;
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
    Notes read{ByValue(values), values};
    QMutexLocker lock(&mutex);
    held = Source{root.value(QStringLiteral("url")).toString(),
                  root.value(QStringLiteral("scope")).toString(),
                  root.value(QStringLiteral("field")).toString()};
    ready = true;
    filled_at = root.value(QStringLiteral("filled_at")).toInteger();
    refreshed_at = root.value(QStringLiteral("refreshed_at")).toInteger();
    std::swap(all, read);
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
    all = {};
    part.reset();
    reviewed_source = {};
    reviewed_min = 0;
    reviewed_at = 0;
    reviewed.clear();
}

qsizetype AnkiIndex::Size() const {
    QMutexLocker lock(&mutex);
    return all.value_of.size();
}

} // namespace ReaderApp
