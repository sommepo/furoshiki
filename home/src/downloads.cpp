// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "downloads.h"

#include <algorithm>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace Home {

QString SaveToDownloads(const QString& name, const QByteArray& data) {
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return SaveToDownloads(name.left(dot), {{name.mid(dot), data}});
}

QString SaveToDownloads(const QString& name, const QList<std::pair<QString, QByteArray>>& files) {
    QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (folder.isEmpty() || !QDir().mkpath(folder)) {
        folder = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    }
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        folder = QDir::homePath();
    }
    return SaveIn(folder, name, files);
}

QString SaveIn(const QString& folder, const QString& name, const QList<std::pair<QString, QByteArray>>& files) {
    if (!QDir().mkpath(folder)) {
        return {};
    }
    const auto taken = [&files](const QString& path) {
        return std::any_of(files.begin(), files.end(), [&path](const auto& file) { return QFileInfo::exists(path + file.first); });
    };
    const QString first = QDir(folder).filePath(name);
    QString path = first;
    for (int n = 2; taken(path); ++n) {
        path = first + QStringLiteral(" (%1)").arg(n);
    }
    QStringList written;
    for (const auto& [ending, data] : files) {
        QSaveFile file(path + ending);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
            for (const QString& other : written) {
                QFile::remove(other);
            }
            return {};
        }
        written.append(path + ending);
    }
    return written.value(0);
}

} // namespace Home
