// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "unpack.h"

#ifdef HOME_QUAZIP
#include <algorithm>
#include <limits>
#include <vector>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <quazip.h>
#include <quazipfile.h>
#include <quazipfileinfo.h>
#include "cores/core_folder.h"
#endif

namespace Home {

#ifdef HOME_QUAZIP
bool Unpack(const QString& zip_file, const QString& into, qint64 limit, QString& error, const QString& only) {
    QDir(into).removeRecursively();
    QuaZip zip(zip_file);
    if (!zip.open(QuaZip::mdUnzip)) {
        error = QStringLiteral("the file isn't a zip file");
        return false;
    }
    // Every entry looked at before anything is written: a bad one refuses the whole zip.
    std::vector<::Cores::ZipEntry> entries;
    for (bool more = zip.goToFirstFile(); more; more = zip.goToNextFile()) {
        QuaZipFileInfo64 info;
        if (!zip.getCurrentFileInfo(&info)) {
            error = QStringLiteral("the zip file is damaged");
            return false;
        }
        if (((info.externalAttr >> 16) & 0170000) == 0120000) {
            error = QStringLiteral("the zip file has a link in it (%1)").arg(info.name);
            return false;
        }
        const quint64 most = static_cast<quint64>(std::numeric_limits<qint64>::max());
        entries.push_back({info.name.toStdString(), static_cast<std::int64_t>(std::min<quint64>(info.uncompressedSize, most))});
    }
    const ::Cores::ZipPlan plan = ::Cores::PlanUnpack(entries, limit);
    if (!plan.error.empty()) {
        error = QString::fromStdString(plan.error);
        return false;
    }
    if (!QDir().mkpath(into)) {
        error = QStringLiteral("couldn't make the folder %1").arg(QDir::toNativeSeparators(into));
        return false;
    }
    const QString canonical = QFileInfo(into).canonicalFilePath();
    if (canonical.isEmpty()) {
        error = QStringLiteral("couldn't make the folder %1").arg(QDir::toNativeSeparators(into));
        QDir(into).removeRecursively();
        return false;
    }
    const QString root = canonical + QLatin1Char('/');
    qint64 written = 0;
    int files = 0;
    QByteArray buffer(1 << 16, Qt::Uninitialized);
    std::size_t at = 0;
    for (bool more = zip.goToFirstFile(); more && at < plan.paths.size(); more = zip.goToNextFile()) {
        const std::size_t entry = at++;
        QString name = QString::fromStdString(only.isEmpty() ? plan.paths[entry] : entries[entry].name);
        if (!only.isEmpty()) {
            if (!name.startsWith(only)) {
                continue;
            }
            name.remove(0, only.size());
        }
        if (name.isEmpty()) {
            continue;
        }
        const QString path = QDir::cleanPath(root + name);
        if (!path.startsWith(root)) {
            error = QStringLiteral("the zip file has a path outside its folder (%1)").arg(name);
            QDir(into).removeRecursively();
            return false;
        }
        if (name.endsWith(QLatin1Char('/'))) {
            QDir().mkpath(path);
            continue;
        }
        QDir().mkpath(QFileInfo(path).absolutePath());
        // The folder made may itself be a link already there; nothing written leaves `into`.
        if (!QFileInfo(QFileInfo(path).absolutePath()).canonicalFilePath().append(QLatin1Char('/')).startsWith(root)) {
            error = QStringLiteral("the zip file has a path outside its folder (%1)").arg(name);
            QDir(into).removeRecursively();
            return false;
        }
        QuaZipFile in(&zip);
        QFile out(path);
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) {
            error = QStringLiteral("couldn't write %1").arg(name);
            QDir(into).removeRecursively();
            return false;
        }
        for (;;) {
            const qint64 got = in.read(buffer.data(), buffer.size());
            if (got < 0) {
                error = QStringLiteral("the zip file is damaged (%1)").arg(name);
                QDir(into).removeRecursively();
                return false;
            }
            if (got == 0) {
                break;
            }
            if (got > limit - written) {
                error = QStringLiteral("the zip file unpacks to more than it should");
                QDir(into).removeRecursively();
                return false;
            }
            written += got;
            if (out.write(buffer.constData(), got) != got) {
                error = QStringLiteral("couldn't write %1. Check that there is free space").arg(name);
                QDir(into).removeRecursively();
                return false;
            }
        }
        if (!out.flush()) {
            error = QStringLiteral("couldn't write %1. Check that there is free space").arg(name);
            QDir(into).removeRecursively();
            return false;
        }
        ++files;
        in.close();
        if (in.getZipError() != UNZ_OK) {
            error = QStringLiteral("the zip file is damaged (%1)").arg(name);
            QDir(into).removeRecursively();
            return false;
        }
#ifndef _WIN32
        // A file keeps its execute bit, for a helper program a core runs.
        if (QuaZipFileInfo64 info; zip.getCurrentFileInfo(&info) && ((info.externalAttr >> 16) & 0111) != 0) {
            out.setPermissions(out.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
        }
#endif
    }
    if (files == 0) {
        error = only.isEmpty() ? QStringLiteral("the zip file is empty") : QStringLiteral("%1 is not in the zip file").arg(only);
        QDir(into).removeRecursively();
        return false;
    }
    return true;
}
#else
bool Unpack(const QString&, const QString&, qint64, QString& error, const QString&) {
    error = QStringLiteral("this build of Furoshiki can't unpack downloads");
    return false;
}
#endif

} // namespace Home
