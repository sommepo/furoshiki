// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <vector>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <quazip.h>
#include <quazipfile.h>
#include <quazipfileinfo.h>
#include "core_store.h"

namespace Home::Cores {

QString Sha256Of(const QString& file) {
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&in)) {
        return {};
    }
    return QString::fromLatin1(hash.result().toHex());
}

bool PeekZip(const QString& zip_file, ::Cores::PackedCore& core, QString& error) {
    QuaZip zip(zip_file);
    if (!zip.open(QuaZip::mdUnzip)) {
        error = QStringLiteral("the file isn't a zip file");
        return false;
    }
    const QStringList names = zip.getFileNameList();
    std::vector<std::string> plain;
    for (const QString& name : names) {
        plain.push_back(name.toStdString());
    }
    const int at = ::Cores::CoreJsonEntry(plain);
    if (at < 0 || !zip.setCurrentFile(names[at])) {
        error = QString::fromLatin1(::Cores::NoCoreJson);
        return false;
    }
    QuaZipFile in(&zip);
    if (!in.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("the zip file is damaged");
        return false;
    }
    error = QString::fromStdString(::Cores::CheckCoreJson(in.read(1 << 20).toStdString(), core));
    return error.isEmpty();
}

qint64 FreeSpace(const QString& folder) {
    QString at = folder;
    while (!at.isEmpty() && !QFileInfo::exists(at)) {
        const QString up = QFileInfo(at).absolutePath();
        if (up == at) {
            break;
        }
        at = up;
    }
    const QStorageInfo storage(at);
    return storage.isValid() ? storage.bytesAvailable() : -1;
}

QList<LicenceFile> LicenceFiles(const QString& cores) {
    QList<LicenceFile> out;
    const QDir dir(cores);
    const auto installed = ::Cores::CoresFolder(cores.toStdString()).Installed();
    for (const QString& id : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (id.contains(QLatin1Char('.'))) {
            continue; // <id>.prev and the like
        }
        const QString folder = dir.filePath(id);
        const auto core = installed.find(id.toStdString());
        const QString name = core == installed.end() || core->second.manifest.name.empty()
                                 ? id : QString::fromStdString(core->second.manifest.name);
        for (const QString& top : {QStringLiteral("COPYING.txt"), QStringLiteral("SOURCE.txt")}) {
            if (QFileInfo(folder + QLatin1Char('/') + top).isFile()) {
                out.append({id, QStringLiteral("%1: %2").arg(name, top), folder + QLatin1Char('/') + top});
            }
        }
        QDirIterator it(folder + QStringLiteral("/licenses"), QDir::Files, QDirIterator::Subdirectories);
        QStringList found;
        while (it.hasNext()) {
            found.append(it.next());
        }
        found.sort();
        for (const QString& path : std::as_const(found)) {
            out.append({id, QStringLiteral("%1: %2").arg(name, QDir(folder).relativeFilePath(path)), path});
        }
    }
    return out;
}

} // namespace Home::Cores
