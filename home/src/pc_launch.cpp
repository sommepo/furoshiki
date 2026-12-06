// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "pc_launch.h"

#include <algorithm>
#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>

namespace Home::PcLaunch {

namespace {
/// The folders in `parent` that hold a `proton` script, newest first by their names
/// ("GE-Proton11-16" before "GE-Proton10-3", "Proton 9.0" before "Proton 8.0").
QStringList ProtonsIn(const QString& parent, const QString& pattern) {
    QStringList found;
    const QDir dir(parent);
    QStringList names = dir.entryList({pattern}, QDir::Dirs | QDir::NoDotAndDotDot);
    QCollator collator;
    collator.setNumericMode(true);
    std::sort(names.begin(), names.end(), [&](const QString& a, const QString& b) { return collator.compare(a, b) > 0; });
    for (const QString& name : names) {
        const QString script = dir.filePath(name + QStringLiteral("/proton"));
        if (QFileInfo(script).isFile()) {
            found.append(script);
        }
    }
    return found;
}

bool Search(const QString& folder, const QString& name, int depth, QString& found) {
    QDir dir(folder);
    for (const QFileInfo& file : dir.entryInfoList(QDir::Files | QDir::Readable)) {
        if (file.fileName().compare(name, Qt::CaseInsensitive) == 0) {
            found = file.absoluteFilePath();
            return true;
        }
    }
    if (depth <= 0) {
        return false;
    }
    // Skip Wine prefix internals and hidden directories, which are large and hold system files rather than games.
    for (const QFileInfo& sub : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable)) {
        const QString base = sub.fileName();
        if (sub.isSymLink() || base.startsWith(QLatin1Char('.')) || base == QStringLiteral("pfx") || base == QStringLiteral("dosdevices") ||
            base == QStringLiteral("windows") || base == QStringLiteral("compatdata")) {
            continue;
        }
        if (Search(sub.absoluteFilePath(), name, depth - 1, found)) {
            return true;
        }
    }
    return false;
}
} // namespace

QString PcFolder(const QString& shared) {
    return shared + QStringLiteral("/program/pc");
}

QString ProtonFolder(const QString& shared) {
    return PcFolder(shared) + QStringLiteral("/proton");
}

QString PrefixFolder(const QString& shared) {
    return PcFolder(shared) + QStringLiteral("/prefix");
}

QString RunningFile(qint64 pid, const QString& name, const QString& proc) {
    QFile maps(QStringLiteral("%1/%2/maps").arg(proc).arg(pid));
    if (name.isEmpty() || !maps.open(QIODevice::ReadOnly)) {
        return {};
    }
    // "addr perms offset dev inode   /path/to/file": the path is the line's sixth field on.
    while (!maps.atEnd()) {
        const QString line = QString::fromUtf8(maps.readLine()).trimmed();
        const int slash = line.indexOf(QLatin1Char('/'));
        if (slash < 0) {
            continue;
        }
        const QString path = line.mid(slash);
        if (QFileInfo(path).fileName().compare(name, Qt::CaseInsensitive) == 0 && QFileInfo(path).isFile()) {
            return path;
        }
    }
    return {};
}

QString LocalPath(const QString& path) {
#ifdef _WIN32
    return path;
#else
    if (path.size() > 2 && (path.startsWith(QStringLiteral("Z:")) || path.startsWith(QStringLiteral("z:"))) &&
        (path[2] == QLatin1Char('\\') || path[2] == QLatin1Char('/'))) {
        QString local = path.mid(2);
        local.replace(QLatin1Char('\\'), QLatin1Char('/'));
        return local;
    }
    return path;
#endif
}

QString FindProgram(const QString& name, const QString& known, const QStringList& folders, int depth) {
    if (!known.isEmpty()) {
        const QFileInfo file(LocalPath(known));
        if (file.isFile()) {
            return file.absoluteFilePath();
        }
    }
    if (name.trimmed().isEmpty()) {
        return {};
    }
    for (const QString& folder : folders) {
        QString found;
        if (!folder.isEmpty() && QFileInfo(folder).isDir() && Search(folder, name.trimmed(), depth, found)) {
            return found;
        }
    }
    return {};
}

QStringList UsualFolders(const QString& home) {
    QStringList folders{home + QStringLiteral("/Games")};
#ifndef _WIN32
    // SteamOS mounts an SD card at /run/media/<user>/<label> (or /run/media/<label>).
    const QString user = QFileInfo(home).fileName();
    for (const QString& root : {QStringLiteral("/run/media/") + user, QStringLiteral("/run/media")}) {
        for (const QFileInfo& card : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (card.fileName() != user) {
                folders.append(card.absoluteFilePath());
            }
        }
    }
#endif
    return folders;
}

QStringList Protons(const QString& shared, const QString& home) {
    QStringList found;
    const QString said = qEnvironmentVariable("FUROSHIKI_PROTON");
    if (!said.isEmpty() && QFileInfo(said).isFile()) {
        found.append(said);
    }
    found += ProtonsIn(ProtonFolder(shared), QStringLiteral("*"));
    for (const QString& steam : {home + QStringLiteral("/.local/share/Steam"), home + QStringLiteral("/.steam/root"),
                                 home + QStringLiteral("/.var/app/com.valvesoftware.Steam/data/Steam")}) {
        found += ProtonsIn(steam + QStringLiteral("/compatibilitytools.d"), QStringLiteral("*"));
    }
    for (const QString& steam : {home + QStringLiteral("/.local/share/Steam"), home + QStringLiteral("/.var/app/com.valvesoftware.Steam/data/Steam")}) {
        found += ProtonsIn(steam + QStringLiteral("/steamapps/common"), QStringLiteral("Proton*"));
    }
    found.removeDuplicates();
    // The same folder reached twice (~/.steam/root is a link to ~/.local/share/Steam).
    QStringList unique;
    QStringList seen;
    for (const QString& one : found) {
        const QString real = QFileInfo(one).canonicalFilePath();
        if (!seen.contains(real)) {
            seen.append(real);
            unique.append(one);
        }
    }
    return unique;
}

std::optional<Plan> PlanFor(const QString& file, const QString& shared, const QString& home, const QProcessEnvironment& from, QString& error) {
    const QFileInfo info(file);
    if (!info.isFile()) {
        error = QStringLiteral("Couldn't find %1").arg(file);
        return std::nullopt;
    }
    Plan plan;
    plan.folder = info.absolutePath();
    plan.log = PcFolder(shared) + QStringLiteral("/") + info.completeBaseName() + QStringLiteral(".log");
#ifdef _WIN32
    Q_UNUSED(home);
    plan.program = info.absoluteFilePath();
    plan.environment = from;
    return plan;
#else
    const QStringList protons = Protons(shared, home);
    if (protons.isEmpty()) {
        error = QStringLiteral("Proton is needed to start %1").arg(info.fileName());
        return std::nullopt;
    }
    plan.program = protons.first();
    plan.arguments = {QStringLiteral("run"), info.absoluteFilePath()};
    plan.with = QFileInfo(QFileInfo(plan.program).absolutePath()).fileName();
    // Inherit the environment without Furoshiki-specific variables (Qt, LD_LIBRARY_PATH, Python,
    // reader flags, Wine/LC_ALL), then configure the shared Proton prefix, Steam path, and
    // Japanese locale. Proton derives Wine's locale from LANG and drops LC_ALL, so setting LANG
    // to ja_JP.UTF-8 prevents Western code page mojibake in window titles and save paths.
    QProcessEnvironment environment = from;
    for (const QString& key : from.keys()) {
        if (key.startsWith(QStringLiteral("QT_")) || key.startsWith(QStringLiteral("QTWEBENGINE")) || key.startsWith(QStringLiteral("READER_")) ||
            key == QStringLiteral("LD_LIBRARY_PATH") || key == QStringLiteral("PYTHONHOME") || key == QStringLiteral("PYTHONPATH") ||
            key.startsWith(QStringLiteral("WINE")) || key == QStringLiteral("LC_ALL")) {
            environment.remove(key);
        }
    }
    QDir().mkpath(PrefixFolder(shared));
    environment.insert(QStringLiteral("STEAM_COMPAT_DATA_PATH"), PrefixFolder(shared));
    const QString steam = home + QStringLiteral("/.local/share/Steam");
    environment.insert(QStringLiteral("STEAM_COMPAT_CLIENT_INSTALL_PATH"), QFileInfo(steam).isDir() ? steam : PcFolder(shared));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("ja_JP.UTF-8"));
    environment.insert(QStringLiteral("WINEDEBUG"), QStringLiteral("-all"));
    plan.environment = environment;
    return plan;
#endif
}

bool Start(const Plan& plan, QString& error) {
    QDir().mkpath(QFileInfo(plan.log).absolutePath());
    QProcess process;
    process.setProgram(plan.program);
    process.setArguments(plan.arguments);
    process.setWorkingDirectory(plan.folder);
    process.setProcessEnvironment(plan.environment);
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(plan.log);
    process.setStandardErrorFile(plan.log, QIODevice::Append);
    if (!process.startDetached()) {
        error = QStringLiteral("Couldn't start %1: %2").arg(QFileInfo(plan.arguments.isEmpty() ? plan.program : plan.arguments.last()).fileName(), process.errorString());
        return false;
    }
    return true;
}

} // namespace Home::PcLaunch
