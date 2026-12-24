// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The note written when a game is quit with its place kept
// (`program/consoles/<key>/states/resume/<ID>.json`): the game's file, when it was quit, the
// newest time of the game's own saves then, and where those saves are. The start of a game
// (MainWindow) and the shelf's marks (HomeWindow) both read it here and both decide with
// Saves::DecideResume (shared/saves/saves_index.h).

#include <filesystem>
#include <vector>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include "saves_index.h"
#include "library/discs.h"
#include "reader/desktop/json_file.h"

namespace Home::ResumeNote {

/// The setting that keeps which disc of a game was in: the next start is with that one.
inline QString KeptDiscKey(const QString& path) {
    return QStringLiteral("discs/") + QString::fromStdString(::Library::DiscGroupKey(QDir::cleanPath(path).toStdString()));
}

struct Note {
    bool found{};
    QString path;       ///< the game's file; of a game on several discs, the disc that was in
    qint64 saved_ms{};  ///< when the game was quit
    qint64 saves_ms{};  ///< the newest time of its saves then
    bool has_spots{};   ///< the note says where the saves are (notes written before did not)
    std::vector<Saves::SaveSpot> spots;
};

/// What the note says for Saves::DecideResume, against the game's saves as they are now: where
/// they are (`now`) and their newest time.
inline Saves::ResumeFacts Facts(const Note& note, const std::vector<Saves::SaveSpot>& now) {
    Saves::ResumeFacts facts;
    facts.note = note.found;
    facts.note_path = note.path.toStdString();
    facts.note_saves_ms = note.saves_ms;
    facts.note_saved_ms = note.saved_ms;
    facts.saves_ms = Saves::NewestSave(now);
    // With no saves named, the note's time is 0 whatever the game had saved.
    facts.note_measured = note.saves_ms != 0 || !note.spots.empty() || now.empty();
    return facts;
}

inline Note Read(const QString& file) {
    Note note;
    const QJsonObject kept = JsonFile::Read(file);
    note.path = kept.value(QStringLiteral("path")).toString();
    note.saved_ms = static_cast<qint64>(kept.value(QStringLiteral("saved_ms")).toDouble());
    note.saves_ms = static_cast<qint64>(kept.value(QStringLiteral("saves_ms")).toDouble());
    note.found = !note.path.isEmpty();
    if (kept.contains(QStringLiteral("saves"))) {
        note.has_spots = true;
        for (const QJsonValue& value : kept.value(QStringLiteral("saves")).toArray()) {
            const QJsonObject one = value.toObject();
            Saves::SaveSpot spot;
            spot.kind = one.value(QStringLiteral("kind")).toInt();
            spot.label = one.value(QStringLiteral("label")).toString().toStdString();
            spot.path = std::filesystem::path(one.value(QStringLiteral("path")).toString().toStdU16String());
            note.spots.push_back(std::move(spot));
        }
    }
    return note;
}

/// Written whole or not at all: a note cut off would read as no note.
inline bool Write(const QString& file, const QString& path, qint64 saves_ms, const std::vector<Saves::SaveSpot>& spots) {
    QJsonArray saves;
    for (const Saves::SaveSpot& spot : spots) {
        saves.append(QJsonObject{{QStringLiteral("kind"), spot.kind},
                                 {QStringLiteral("label"), QString::fromStdString(spot.label)},
                                 {QStringLiteral("path"), QString::fromStdU16String(spot.path.u16string())}});
    }
    return JsonFile::Write(file, QJsonObject{{QStringLiteral("path"), path},
                                             {QStringLiteral("saved_ms"), static_cast<double>(QDateTime::currentMSecsSinceEpoch())},
                                             {QStringLiteral("saves_ms"), static_cast<double>(saves_ms)},
                                             {QStringLiteral("saves"), saves}});
}

} // namespace Home::ResumeNote
