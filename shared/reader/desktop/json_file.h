// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The program's own JSON files: one way to read them and one way to write them.

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>

namespace JsonFile {

/// The object in the file `path` (":/..." for one built in). Empty when there is no such file,
/// or it holds something else.
[[nodiscard]] inline QJsonObject Read(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

/// Writes `bytes` as the whole of the file `path`, in one step: a write that is cut off leaves
/// the file as it was. The folder is made where it is missing. False when it could not be written.
inline bool WriteBytes(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

inline bool Write(const QString& path, const QJsonObject& object, QJsonDocument::JsonFormat format = QJsonDocument::Indented) {
    return WriteBytes(path, QJsonDocument(object).toJson(format));
}

} // namespace JsonFile
