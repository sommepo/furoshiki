// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "shared_stats.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QSaveFile>
#include <QSettings>
#include <QSysInfo>
#include <QUuid>

namespace Home::SharedStats {

namespace {

const QString KeyFolder = QStringLiteral("stats/shared_folder");
const QString KeyDevice = QStringLiteral("stats/device_id");
const QString KeyInstall = QStringLiteral("stats/own_install");
const QString Format = QStringLiteral("furoshiki.stats");

QString Platform() {
#if defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#else
    return QStringLiteral("linux");
#endif
}

QJsonObject ReadJson(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool WriteJson(const QString& path, const QJsonObject& object) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    return file.commit();
}

/// A copy Syncthing keeps beside a file when two devices changed it (name.sync-conflict-....json):
/// the same device's reading a second time.
bool IsConflictCopy(const QFileInfo& info) {
    return info.fileName().contains(QStringLiteral(".sync-conflict-"));
}

} // namespace

QString OwnInstall() {
    return QSettings().value(KeyInstall).toString().trimmed().toLower();
}

void SetOwnInstall(const QString& install) {
    const QString clean = install.trimmed().toLower();
    if (!clean.isEmpty() && clean != OwnInstall()) {
        QSettings().setValue(KeyInstall, clean);
    }
}

QString Folder() {
    const QString chosen = QSettings().value(KeyFolder).toString().trimmed();
    return chosen.isEmpty() ? SharedFolder() + QStringLiteral("/stats") : chosen;
}

void SetFolder(const QString& folder) {
    QSettings().setValue(KeyFolder, folder.trimmed());
}

QString DeviceId() {
    QSettings settings;
    QString id = settings.value(KeyDevice).toString();
    if (id.isEmpty()) {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.setValue(KeyDevice, id);
    }
    return id;
}

QJsonObject Record(const Library& library) {
    QJsonObject games;
    QJsonObject systems;
    QJsonArray days;
    for (const GameDay& day : library.game_days) {
        if (day.chars <= 0 && day.active_ms <= 0) {
            continue;
        }
        games.insert(day.game, day.title);
        if (!day.system.isEmpty()) {
            systems.insert(day.game, day.system);
        }
        days.append(QJsonObject{{QStringLiteral("day"), day.day},
                                {QStringLiteral("game"), day.game},
                                {QStringLiteral("chars"), static_cast<double>(day.chars)},
                                {QStringLiteral("active_ms"), static_cast<double>(day.active_ms)}});
    }
    QString name = QHostInfo::localHostName();
    if (name.isEmpty()) {
        name = QSysInfo::machineHostName();
    }
    QJsonObject record{{QStringLiteral("format"), Format},
                       {QStringLiteral("version"), 1},
                       {QStringLiteral("device"), DeviceId()},
                       {QStringLiteral("name"), name},
                       {QStringLiteral("platform"), Platform()},
                       {QStringLiteral("games"), games},
                       {QStringLiteral("systems"), systems},
                       {QStringLiteral("days"), days}};
    // Which install this is on the save sync service, so that a device that also takes this
    // reading from there (service-<install>.json) counts it once.
    const QString install = OwnInstall();
    if (!install.isEmpty()) {
        record.insert(QStringLiteral("install"), install);
    }
    return record;
}

bool WriteOwn(const QString& folder, const QJsonObject& record) {
    if (!QDir().mkpath(folder)) {
        return false;
    }
    const QString path = QDir(folder).filePath(record.value(QStringLiteral("device")).toString() + QStringLiteral(".json"));
    // Written only when the reading changed: a sync tool sends each write to every device.
    QJsonObject was = ReadJson(path);
    was.remove(QStringLiteral("written"));
    if (was == record) {
        return true;
    }
    QJsonObject out = record;
    out.insert(QStringLiteral("written"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()));
    return WriteJson(path, out);
}

int AddOthers(Library& library, const QString& folder) {
    const QString own = DeviceId();
    const QString own_install = OwnInstall();
    QMap<QString, Day> days;
    for (const Day& day : library.days) {
        days.insert(day.day, day);
    }
    QHash<QString, QString> system_of;
    for (const Game& game : library.games) {
        system_of.insert(game.id, game.system);
    }
    // Every device's file once: not a sync tool's conflict copy, not this device's reading as the
    // service has it (written by another device), and a device that writes its own file and is
    // also taken from the service (its file names its install) by its own file only.
    QList<QJsonObject> roots;
    QSet<QString> own_files_installs;
    const QDir dir(folder);
    for (const QFileInfo& info : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        if (IsConflictCopy(info)) {
            continue;
        }
        const QJsonObject root = ReadJson(info.absoluteFilePath());
        if (root.value(QStringLiteral("format")).toString() != Format || root.value(QStringLiteral("version")).toInt() > 1) {
            continue;
        }
        const QString device = root.value(QStringLiteral("device")).toString();
        if (device.isEmpty() || device == own) {
            continue;
        }
        const QString install = root.value(QStringLiteral("install")).toString().toLower();
        if (!device.startsWith(QStringLiteral("service-")) && !install.isEmpty()) {
            own_files_installs.insert(install);
        }
        roots.append(root);
    }
    int added = 0;
    QSet<QString> devices_added;
    for (const QJsonObject& root : roots) {
        const QString device = root.value(QStringLiteral("device")).toString();
        if (device.startsWith(QStringLiteral("service-"))) {
            const QString install = device.mid(8).toLower();
            if ((!own_install.isEmpty() && install == own_install) || own_files_installs.contains(install)) {
                continue;
            }
        }
        if (devices_added.contains(device)) {
            continue;
        }
        devices_added.insert(device);
        const QJsonObject games = root.value(QStringLiteral("games")).toObject();
        const QJsonObject systems = root.value(QStringLiteral("systems")).toObject();
        for (const QJsonValue& value : root.value(QStringLiteral("days")).toArray()) {
            const QJsonObject entry = value.toObject();
            const QString day = entry.value(QStringLiteral("day")).toString();
            const QString game = entry.value(QStringLiteral("game")).toString();
            const qint64 chars = static_cast<qint64>(entry.value(QStringLiteral("chars")).toDouble());
            const qint64 active = static_cast<qint64>(entry.value(QStringLiteral("active_ms")).toDouble());
            if (day.isEmpty() || (chars <= 0 && active <= 0)) {
                continue;
            }
            Day& total = days[day];
            total.day = day;
            total.chars += chars;
            total.active_ms += active;
            QString system = systems.value(game).toString();
            if (system.isEmpty()) {
                system = system_of.value(game);
            }
            QString title = games.value(game).toString();
            library.game_days.append(GameDay{day, game, title.isEmpty() ? game : title, system, chars, active});
            library.chars += chars;
            library.active_ms += active;
        }
        ++added;
    }
    library.days = days.values();
    return added;
}

int TakeFromService(const QString& folder, const QByteArray& stats_json, const QString& own_install) {
    SetOwnInstall(own_install);
    const QJsonArray devices = QJsonDocument::fromJson(stats_json).object().value(QStringLiteral("devices")).toArray();
    if (devices.isEmpty() || !QDir().mkpath(folder)) {
        return 0;
    }
    static const QRegularExpression install_form(QStringLiteral("^[0-9a-f]{8,64}$"));
    int changed = 0;
    for (const QJsonValue& value : devices) {
        const QJsonObject record = value.toObject();
        const QString app = record.value(QStringLiteral("app")).toString();
        const QString install = record.value(QStringLiteral("id")).toString().toLower();
        if ((app != QStringLiteral("reader-home") && !app.startsWith(QStringLiteral("furoshi"))) ||
            !install_form.match(install).hasMatch() || install == own_install.toLower()) {
            continue;
        }
        QJsonArray days;
        for (const QJsonValue& entry : record.value(QStringLiteral("days")).toArray()) {
            const QJsonObject day = entry.toObject();
            days.append(QJsonObject{{QStringLiteral("day"), day.value(QStringLiteral("day"))},
                                    {QStringLiteral("game"), day.value(QStringLiteral("game"))},
                                    {QStringLiteral("chars"), day.value(QStringLiteral("chars"))},
                                    {QStringLiteral("active_ms"), day.value(QStringLiteral("active_ms"))}});
        }
        QString name = record.value(QStringLiteral("device")).toString().trimmed();
        const QJsonObject made{{QStringLiteral("format"), Format},
                               {QStringLiteral("version"), 1},
                               {QStringLiteral("device"), QStringLiteral("service-") + install},
                               {QStringLiteral("install"), install},
                               {QStringLiteral("name"), name.isEmpty() ? app : name},
                               {QStringLiteral("platform"), record.value(QStringLiteral("platform")).toString()},
                               {QStringLiteral("from"), QStringLiteral("save sync service")},
                               {QStringLiteral("games"), record.value(QStringLiteral("games")).toObject()},
                               {QStringLiteral("systems"), QJsonObject{}},
                               {QStringLiteral("days"), days}};
        const QString path = QDir(folder).filePath(QStringLiteral("service-") + install + QStringLiteral(".json"));
        QJsonObject was = ReadJson(path);
        was.remove(QStringLiteral("written"));
        if (was == made) {
            continue;
        }
        QJsonObject out = made;
        out.insert(QStringLiteral("written"), record.value(QStringLiteral("sent")).toDouble());
        if (WriteJson(path, out)) {
            ++changed;
        }
    }
    return changed;
}

Goals ReadGoals(const QString& folder) {
    const QJsonObject root = ReadJson(QDir(folder).filePath(QStringLiteral("goals.json")));
    Goals goals;
    goals.daily = root.value(QStringLiteral("daily")).toInt();
    goals.weekly = root.value(QStringLiteral("weekly")).toInt();
    goals.monthly = root.value(QStringLiteral("monthly")).toInt();
    goals.yearly = root.value(QStringLiteral("yearly")).toInt();
    goals.written = static_cast<qint64>(root.value(QStringLiteral("written")).toDouble());
    return goals;
}

bool TakeGoalsOnChoosing(const QString& folder) {
    if (ReadGoals(folder).written <= 0) {
        return false;
    }
    // HomeWindow::Reload takes goals.json when it was written after this device's goals
    // ("stats/goals_written"): as if this device had never set any, so the next reload does.
    QSettings().setValue(QStringLiteral("stats/goals_written"), 0);
    return true;
}

bool WriteGoals(const QString& folder, const Goals& goals) {
    if (!QDir().mkpath(folder)) {
        return false;
    }
    return WriteJson(QDir(folder).filePath(QStringLiteral("goals.json")),
                     QJsonObject{{QStringLiteral("format"), QStringLiteral("furoshiki.goals")},
                                 {QStringLiteral("daily"), goals.daily},
                                 {QStringLiteral("weekly"), goals.weekly},
                                 {QStringLiteral("monthly"), goals.monthly},
                                 {QStringLiteral("yearly"), goals.yearly},
                                 {QStringLiteral("written"), static_cast<double>(goals.written)}});
}

} // namespace Home::SharedStats
