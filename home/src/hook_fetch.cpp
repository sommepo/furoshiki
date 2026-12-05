// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hook_fetch.h"

#include "pc_launch.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#ifdef HOME_QUAZIP
#include <quazip.h>
#include <quazipfile.h>
#endif

namespace Home::Hooks {

namespace {
#ifdef _WIN32
constexpr bool OnWindows = true;
const QString Exe = QStringLiteral(".exe");
#else
constexpr bool OnWindows = false;
const QString Exe;
#endif

QString Address(const QString& key) {
    if (key == QStringLiteral("scripts")) {
        return qEnvironmentVariable("READER_HOME_SCRIPTS_URL", QStringLiteral("https://codeload.github.com/0xDC00/scripts/zip/refs/heads/main"));
    }
    if (key == QStringLiteral("frida")) {
        return qEnvironmentVariable("READER_HOME_FRIDA_URL",
                                    QStringLiteral("https://github.com/frida/frida/releases/download/%1/frida-inject-%1-%2").arg(FridaVersion, OnWindows ? QStringLiteral("windows-x86_64.exe.xz") : QStringLiteral("linux-x86_64.xz")));
    }
    if (key == QStringLiteral("frida-wine")) {
        // Windows' frida-inject, for a Windows game that Wine or Proton runs on Linux.
        return qEnvironmentVariable("READER_HOME_FRIDA_WINE_URL",
                                    QStringLiteral("https://github.com/frida/frida/releases/download/%1/frida-inject-%1-windows-x86_64.exe.xz").arg(FridaVersion));
    }
    if (key == QStringLiteral("textractor")) {
        return QStringLiteral("https://github.com/Artikash/Textractor/releases/download/v%1/Textractor-%1-Zip-Version-English-Only.zip").arg(TextractorVersion);
    }
    if (key == QStringLiteral("luna")) {
        return QStringLiteral("https://github.com/HIllya51/LunaTranslator/releases/download/v%1/LunaTranslator_x64.zip").arg(LunaVersion);
    }
    if (key == QStringLiteral("proton")) {
        return qEnvironmentVariable("READER_HOME_PROTON_URL",
                                    QStringLiteral("https://github.com/GloriousEggroll/proton-ge-custom/releases/download/%1/%1-x86_64.tar.gz").arg(PcLaunch::ProtonRelease));
    }
    if (key == QStringLiteral("luna-tables")) {
        // LunaHook's tables of games on emulators, its source as it is now (core_hooks.h).
        return qEnvironmentVariable("READER_HOME_LUNA_TABLES_URL",
                                    QStringLiteral("https://raw.githubusercontent.com/HIllya51/LunaTranslator/main/src/NativeImpl/LunaHook/LunaHook/emulators"));
    }
    return {};
}

QStringList Words(const char* variable) {
    return qEnvironmentVariable(variable).split(QLatin1Char('|'), Qt::SkipEmptyParts);
}

/// The members of Textractor's zip that its CLIs need.
QStringList TextractorMembers() {
    QStringList members;
    for (const QString& size : {QStringLiteral("x86"), QStringLiteral("x64")}) {
        for (const QString& file : {QStringLiteral("TextractorCLI.exe"), QStringLiteral("texthook.dll"), QStringLiteral("msvcp140.dll"), QStringLiteral("vcruntime140.dll")}) {
            members.append(QStringLiteral("Textractor/%1/%2").arg(size, file));
        }
    }
    members.append(QStringLiteral("Textractor/x64/vcruntime140_1.dll"));
    return members;
}

/// Unpacks a zip into a folder, its first folder left out (GitHub's zip has the whole tree under
/// "scripts-main/"), with its names as the zip says them in UTF-8. Done here, not by tar: Windows'
/// tar turns names into the console's code page, could not with four of the scripts' (＆, ē, ’, β:
/// "Error exit delayed from previous errors", 2026-11-10 on the Z13) and gave up on all of them.
bool Unzip(const QString& file, const QString& into, QString& why) {
#ifndef HOME_QUAZIP
    (void)file;
    (void)into;
    why = QStringLiteral("this build of Furoshiki can't unpack downloads");
    return false;
#else
    QuaZip zip(file);
    if (!zip.open(QuaZip::mdUnzip)) {
        why = QStringLiteral("the download isn't a zip file. Try again");
        return false;
    }
    const QString root = QDir(into).absolutePath() + QLatin1Char('/');
    int count = 0;
    for (bool more = zip.goToFirstFile(); more; more = zip.goToNextFile()) {
        const QString name = zip.getCurrentFileName().section(QLatin1Char('/'), 1);
        if (name.isEmpty()) {
            continue;
        }
        const QString path = QDir::cleanPath(root + name);
        if (!path.startsWith(root)) {
            continue; // nothing outside the folder
        }
        if (name.endsWith(QLatin1Char('/'))) {
            QDir().mkpath(path);
            continue;
        }
        QDir().mkpath(QFileInfo(path).absolutePath());
        QuaZipFile in(&zip);
        QFile out(path);
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) {
            why = QStringLiteral("couldn't write %1. Check that Furoshiki's data folder can be written").arg(name);
            return false;
        }
        out.write(in.readAll());
        ++count;
    }
    if (count == 0) {
        why = QStringLiteral("the download was empty. Try again");
        return false;
    }
    return true;
#endif
}

QStringList LunaMembers() {
    return {QStringLiteral("LunaTranslator_x64/files/LunaHook/LunaHost64.dll"), QStringLiteral("LunaTranslator_x64/files/LunaHook/LunaHook32.dll"),
            QStringLiteral("LunaTranslator_x64/files/LunaHook/LunaHook64.dll"), QStringLiteral("LunaTranslator_x64/files/LunaSubprocess32.exe"),
            QStringLiteral("LunaTranslator_x64/files/LunaSubprocess64.exe")};
}
} // namespace

QString HooksFolder(const QString& shared) {
    return shared + QStringLiteral("/program/hooks");
}

QString ScriptsFolder(const QString& shared) {
    return HooksFolder(shared) + QStringLiteral("/scripts");
}

QString FridaInject(const QString& shared) {
    const QString name = QStringLiteral("frida-inject") + Exe;
    for (const QString& file : {qEnvironmentVariable("READER_HOME_FRIDA_INJECT"), QCoreApplication::applicationDirPath() + QStringLiteral("/hooks/") + name,
                                HooksFolder(shared) + QStringLiteral("/frida-%1/").arg(FridaVersion) + name}) {
        if (!file.isEmpty() && QFileInfo(file).isFile()) {
            return file;
        }
    }
    return {};
}

QString FridaInjectForWine(const QString& shared) {
    const QString name = QStringLiteral("frida-inject.exe");
    for (const QString& file : {qEnvironmentVariable("READER_HOME_FRIDA_INJECT_EXE"), QCoreApplication::applicationDirPath() + QStringLiteral("/hooks/") + name,
                                HooksFolder(shared) + QStringLiteral("/frida-%1/").arg(FridaVersion) + name}) {
        if (!file.isEmpty() && QFileInfo(file).isFile()) {
            return file;
        }
    }
    return {};
}

QStringList TextractorCommand(const QString& shared, bool is32) {
    if (const QStringList standin = Words("READER_HOME_TEXTRACTOR_CLI"); !standin.isEmpty()) {
        return standin;
    }
    const QString file = HooksFolder(shared) + QStringLiteral("/textractor-%1/Textractor/%2/TextractorCLI.exe").arg(TextractorVersion, is32 ? QStringLiteral("x86") : QStringLiteral("x64"));
    return QFileInfo(file).isFile() ? QStringList{file} : QStringList();
}

QString LunaFolder(const QString& shared) {
    return HooksFolder(shared) + QStringLiteral("/luna-%1/LunaTranslator_x64/files").arg(LunaVersion);
}

QStringList LunaCommand(const QString& shared) {
    if (const QStringList standin = Words("READER_HOME_LUNA_HOST"); !standin.isEmpty()) {
        return standin;
    }
    const QString host = QCoreApplication::applicationDirPath() + QStringLiteral("/hooks/furoshiki-luna-host.exe");
    const QString folder = LunaFolder(shared);
    if (!QFileInfo(host).isFile() || !QFileInfo(folder + QStringLiteral("/LunaHook/LunaHost64.dll")).isFile()) {
        return {};
    }
    return {host, QDir::toNativeSeparators(folder)};
}

qint64 ScriptsFetched(const QString& shared) {
    QFile in(HooksFolder(shared) + QStringLiteral("/scripts.json"));
    return in.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(in.readAll()).object().value(QStringLiteral("fetched")).toInteger() : 0;
}

Kit KitOf(const QString& key) {
    if (key == QStringLiteral("scripts")) {
        return {key, QStringLiteral("0xDC00's hook scripts"), Address(key), QStringLiteral("1.5 MB"), QStringLiteral("0xDC00 and contributors, MIT")};
    }
    if (key == QStringLiteral("frida")) {
        return {key, QStringLiteral("Frida %1 (frida-inject)").arg(FridaVersion), Address(key), OnWindows ? QStringLiteral("20 MB") : QStringLiteral("18.5 MB"),
                QStringLiteral("Frida's authors, wxWindows Library Licence 3.1")};
    }
    if (key == QStringLiteral("frida-wine")) {
        return {key, QStringLiteral("Frida %1 (frida-inject for Windows games)").arg(FridaVersion), Address(key), QStringLiteral("20 MB"),
                QStringLiteral("Frida's authors, wxWindows Library Licence 3.1")};
    }
    if (key == QStringLiteral("textractor")) {
        return {key, QStringLiteral("Textractor %1").arg(TextractorVersion), Address(key), QStringLiteral("35 MB"), QStringLiteral("Artikash, GPL-3.0")};
    }
    if (key == QStringLiteral("luna")) {
        return {key, QStringLiteral("LunaHook (LunaTranslator %1)").arg(LunaVersion), Address(key), QStringLiteral("67 MB"), QStringLiteral("HIllya51, GPL-3.0")};
    }
    if (key == QStringLiteral("proton")) {
        return {key, PcLaunch::ProtonRelease, Address(key), QStringLiteral("600 MB"), QStringLiteral("GloriousEggroll and Valve, BSD-3-Clause and the licences of Wine and its parts")};
    }
    if (key == QStringLiteral("luna-tables")) {
        return {key, QStringLiteral("LunaHook's list for emulators"), Address(key), QStringLiteral("0.5 MB"), QStringLiteral("HIllya51 and contributors, GPL-3.0")};
    }
    return {};
}

bool CanFetch(const QString& key) {
    if (key == QStringLiteral("scripts") || key == QStringLiteral("luna-tables")) {
        return true;
    }
    if (key == QStringLiteral("frida")) {
        return !OnWindows; // Windows has no xz: frida-inject.exe comes with the package
    }
    if (key == QStringLiteral("proton") || key == QStringLiteral("frida-wine")) {
        return !OnWindows; // Windows games need neither there
    }
    return OnWindows && (key == QStringLiteral("textractor") || key == QStringLiteral("luna"));
}

Fetch::Fetch(QObject* parent) : QObject(parent) {
    process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (steps.isEmpty()) {
            return;
        }
        const Step done = steps.takeFirst();
        if (status != QProcess::NormalExit || code != 0) {
            const QString tail = QString::fromLocal8Bit(process.readAll()).trimmed().section(QLatin1Char('\n'), -1);
            End(false, QStringLiteral("%1 failed%2. Check the internet connection and try again").arg(done.what, tail.isEmpty() ? QString() : QStringLiteral(": ") + tail));
            return;
        }
        Next();
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && !steps.isEmpty()) {
            const Step failed = steps.takeFirst();
            End(false, QStringLiteral("Couldn't download: this computer has no %1 program").arg(failed.program));
        }
    });
}

Fetch::~Fetch() {
    steps.clear();
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
    }
}

bool Fetch::Start(const QString& key_, const QString& shared_) {
    if (Busy() || !CanFetch(key_)) {
        return false;
    }
    key = key_;
    shared = shared_;
    const Kit kit = KitOf(key);
    work = HooksFolder(shared) + QStringLiteral("/fetch-") + key;
    QDir(work).removeRecursively();
    QDir().mkpath(work);
    const QString got = work + QStringLiteral("/download");
    if (key == QStringLiteral("luna-tables")) {
        // Four files of LunaHook's source and its licence, each fetched as it is.
        QDir().mkpath(work + QStringLiteral("/files"));
        for (const QString& name : {QStringLiteral("ppsspp_1.cpp"), QStringLiteral("PCSX2_1.cpp"), QStringLiteral("vita3k_1.cpp"), QStringLiteral("yuzu_1.cpp")}) {
            steps.append({QStringLiteral("Downloading LunaHook %1").arg(name), QStringLiteral("curl"),
                          {QStringLiteral("-fsSL"), QStringLiteral("--retry"), QStringLiteral("2"), QStringLiteral("--connect-timeout"), QStringLiteral("20"), QStringLiteral("-o"),
                           work + QStringLiteral("/files/") + name, kit.from + u'/' + name}});
        }
        steps.append({QStringLiteral("Downloading the licence"), QStringLiteral("curl"),
                      {QStringLiteral("-fsSL"), QStringLiteral("--retry"), QStringLiteral("2"), QStringLiteral("--connect-timeout"), QStringLiteral("20"), QStringLiteral("-o"),
                       work + QStringLiteral("/files/LICENSE"), kit.from.section(QStringLiteral("/src/"), 0, 0) + QStringLiteral("/LICENSE")}});
        Next();
        return true;
    }
    steps.append({QStringLiteral("Downloading %1").arg(kit.name), QStringLiteral("curl"),
                  {QStringLiteral("-fsSL"), QStringLiteral("--retry"), QStringLiteral("2"), QStringLiteral("--connect-timeout"), QStringLiteral("20"), QStringLiteral("-o"), got, kit.from}});
    if (key == QStringLiteral("scripts")) {
        QDir().mkpath(work + QStringLiteral("/scripts"));
        steps.append({QStringLiteral("Extracting scripts"), QString(), {got, work + QStringLiteral("/scripts")}}); // here, by Unzip
    } else if (key == QStringLiteral("proton")) {
        // Checked against the release's own sum before it is unpacked (1.6 GB).
        const QString tarball = work + QStringLiteral("/%1-x86_64.tar.gz").arg(PcLaunch::ProtonRelease);
        steps[0].arguments[6] = tarball;
        steps[0].what = QStringLiteral("Downloading %1 (600 MB)").arg(PcLaunch::ProtonRelease);
        const QString sum = kit.from.left(kit.from.size() - QStringLiteral(".tar.gz").size()) + QStringLiteral(".sha512sum");
        steps.append({QStringLiteral("Downloading its checksum"), QStringLiteral("curl"),
                      {QStringLiteral("-fsSL"), QStringLiteral("--retry"), QStringLiteral("2"), QStringLiteral("--connect-timeout"), QStringLiteral("20"), QStringLiteral("-o"),
                       work + QStringLiteral("/proton.sha512sum"), sum}});
        steps.append({QStringLiteral("Checking %1").arg(PcLaunch::ProtonRelease), QStringLiteral("sh"),
                      {QStringLiteral("-c"), QStringLiteral("cd \"$0\" && sha512sum -c proton.sha512sum"), work}});
        QDir().mkpath(work + QStringLiteral("/files"));
        steps.append({QStringLiteral("Unpacking %1").arg(PcLaunch::ProtonRelease), QStringLiteral("tar"),
                      {QStringLiteral("-xzf"), tarball, QStringLiteral("-C"), work + QStringLiteral("/files")}});
    } else if (key == QStringLiteral("frida") || key == QStringLiteral("frida-wine")) {
        QFile::remove(got + QStringLiteral(".xz"));
        steps[0].arguments[6] = got + QStringLiteral(".xz");
        steps.append({QStringLiteral("Extracting frida-inject"), QStringLiteral("xz"), {QStringLiteral("-d"), QStringLiteral("-f"), got + QStringLiteral(".xz")}});
    } else {
        QDir().mkpath(work + QStringLiteral("/files"));
        QStringList arguments{QStringLiteral("-xf"), got, QStringLiteral("-C"), work + QStringLiteral("/files")};
        arguments += key == QStringLiteral("textractor") ? TextractorMembers() : LunaMembers();
        steps.append({QStringLiteral("Extracting %1").arg(kit.name), QStringLiteral("tar"), arguments});
    }
    Next();
    return true;
}

void Fetch::Next() {
    if (steps.isEmpty()) {
        QString why;
        const bool ok = Finish(why);
        End(ok, why);
        return;
    }
    said = steps.first().what;
    if (steps.first().program.isEmpty()) {
        // A step done in this program: the zip unpacked.
        const Step step = steps.takeFirst();
        QString why;
        if (!Unzip(step.arguments.value(0), step.arguments.value(1), why)) {
            End(false, QStringLiteral("%1 failed: %2").arg(step.what, why));
            return;
        }
        Next();
        return;
    }
    process.start(steps.first().program, steps.first().arguments);
}

bool Fetch::Finish(QString& why) {
    const QString hooks = HooksFolder(shared);
    const auto swap = [&](const QString& from, const QString& to) {
        QDir(to + QStringLiteral(".old")).removeRecursively();
        if (QFileInfo::exists(to) && !QDir().rename(to, to + QStringLiteral(".old"))) {
            return false;
        }
        const bool moved = QDir().rename(from, to);
        QDir(to + QStringLiteral(".old")).removeRecursively();
        return moved;
    };
    if (key == QStringLiteral("scripts")) {
        if (!QFileInfo(work + QStringLiteral("/scripts/libLoader.js")).isFile()) {
            why = QStringLiteral("The download isn't a set of hook scripts. Try again");
            return false;
        }
        if (!swap(work + QStringLiteral("/scripts"), ScriptsFolder(shared))) {
            why = QStringLiteral("Couldn't save the hook scripts to %1. Check that the folder can be written").arg(ScriptsFolder(shared));
            return false;
        }
        QFile out(hooks + QStringLiteral("/scripts.json"));
        if (out.open(QIODevice::WriteOnly)) {
            out.write(QJsonDocument(QJsonObject{{QStringLiteral("fetched"), QDateTime::currentMSecsSinceEpoch()}, {QStringLiteral("from"), KitOf(key).from}}).toJson());
        }
        const int count = static_cast<int>(QDir(ScriptsFolder(shared)).entryList({QStringLiteral("*.js")}, QDir::Files).size());
        why = QStringLiteral("%1 hook scripts downloaded").arg(count);
        return true;
    }
    if (key == QStringLiteral("luna-tables")) {
        if (!QFileInfo(work + QStringLiteral("/files/ppsspp_1.cpp")).isFile()) {
            why = QStringLiteral("The download isn't LunaHook's list. Try again");
            return false;
        }
        if (!swap(work + QStringLiteral("/files"), hooks + QStringLiteral("/luna-tables"))) {
            why = QStringLiteral("Couldn't save LunaHook's list to %1. Check that the folder can be written").arg(hooks);
            return false;
        }
        why = QStringLiteral("LunaHook's list downloaded");
        return true;
    }
    if (key == QStringLiteral("proton")) {
        // The release's one folder ("GE-Proton11-16" or with "-x86_64"), with its proton script.
        const QStringList made = QDir(work + QStringLiteral("/files")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        if (made.size() != 1 || !QFileInfo(work + QStringLiteral("/files/") + made.first() + QStringLiteral("/proton")).isFile()) {
            why = QStringLiteral("The downloaded file isn't Proton. Try again.");
            return false;
        }
        QDir().mkpath(PcLaunch::ProtonFolder(shared));
        if (!swap(work + QStringLiteral("/files/") + made.first(), PcLaunch::ProtonFolder(shared) + QLatin1Char('/') + made.first())) {
            why = QStringLiteral("Couldn't save Proton to %1. Check folder permissions and try again.").arg(PcLaunch::ProtonFolder(shared));
            return false;
        }
        why = QStringLiteral("%1 downloaded").arg(PcLaunch::ProtonRelease);
        return true;
    }
    if (key == QStringLiteral("frida") || key == QStringLiteral("frida-wine")) {
        const QString folder = hooks + QStringLiteral("/frida-%1").arg(FridaVersion);
        const QString file = folder + QStringLiteral("/frida-inject") + (key == QStringLiteral("frida-wine") ? QStringLiteral(".exe") : Exe);
        QDir().mkpath(folder);
        QFile::remove(file);
        if (!QFile::rename(work + QStringLiteral("/download"), file)) {
            why = QStringLiteral("Couldn't save frida-inject to %1. Check that the folder can be written").arg(folder);
            return false;
        }
        QFile::setPermissions(file, QFile::permissions(file) | QFileDevice::ExeOwner | QFileDevice::ExeUser);
        why = QStringLiteral("Frida %1 downloaded").arg(FridaVersion);
        return true;
    }
    const QString folder = hooks + (key == QStringLiteral("textractor") ? QStringLiteral("/textractor-") + TextractorVersion : QStringLiteral("/luna-") + LunaVersion);
    if (!swap(work + QStringLiteral("/files"), folder)) {
        why = QStringLiteral("Couldn't save %1 to %2. Check that the folder can be written").arg(KitOf(key).name, folder);
        return false;
    }
    why = QStringLiteral("%1 downloaded").arg(KitOf(key).name);
    return true;
}

void Fetch::End(bool ok, const QString& why) {
    steps.clear();
    QDir(work).removeRecursively();
    said = why;
    emit Done(key, ok, why);
}

} // namespace Home::Hooks
