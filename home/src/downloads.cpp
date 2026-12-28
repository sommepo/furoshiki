// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "downloads.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace Home {

QString SaveToDownloads(const QString& name, const QByteArray& data) {
    QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (folder.isEmpty() || !QDir().mkpath(folder)) {
        folder = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    }
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        folder = QDir::homePath();
    }
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    QString path = QDir(folder).filePath(name);
    for (int n = 2; QFileInfo::exists(path); ++n) {
        path = QDir(folder).filePath(name.left(dot) + QStringLiteral(" (%1)").arg(n) + name.mid(dot));
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        return {};
    }
    return path;
}

} // namespace Home
