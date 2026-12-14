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
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>
#include "saves_index.h"

namespace Home::ResumeNote {

struct Note {
    bool found{};
    QString path;       ///< the game's file
    qint64 saved_ms{};  ///< when the game was quit
    qint64 saves_ms{};  ///< the newest time of its saves then
    bool has_spots{};   ///< the note says where the saves are (notes written before did not)
    std::vector<Saves::SaveSpot> spots;
};

inline Note Read(const QString& file) {
    Note note;
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) {
        return note;
    }
    const QJsonObject kept = QJsonDocument::fromJson(in.readAll()).object();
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
    QDir().mkpath(QFileInfo(file).path());
    QJsonArray saves;
    for (const Saves::SaveSpot& spot : spots) {
        saves.append(QJsonObject{{QStringLiteral("kind"), spot.kind},
                                 {QStringLiteral("label"), QString::fromStdString(spot.label)},
                                 {QStringLiteral("path"), QString::fromStdU16String(spot.path.u16string())}});
    }
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly)) {
        return false;
    }
    out.write(QJsonDocument(QJsonObject{{QStringLiteral("path"), path},
                                        {QStringLiteral("saved_ms"), static_cast<double>(QDateTime::currentMSecsSinceEpoch())},
                                        {QStringLiteral("saves_ms"), static_cast<double>(saves_ms)},
                                        {QStringLiteral("saves"), saves}})
                  .toJson());
    return out.commit();
}

} // namespace Home::ResumeNote
