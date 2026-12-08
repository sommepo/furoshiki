// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include "core_json.h"
#include "core_manifest.h"

namespace Home {

namespace {

#ifdef _WIN32
const QString CoreSuffix = QStringLiteral(".dll");
#else
const QString CoreSuffix = QStringLiteral(".so");
#endif

QString IdOf(const QString& file_name) {
    return QString::fromStdString(CoreIdOfFile(file_name.toStdString()));
}

// A core's id has no dot, so a copy left beside a core under another name
// (reader_core_ppsspp.stripped.dll, reader_core_eden.old.so) is not taken for a core of its own.
bool IsCoreFile(const QString& file_name) {
    const QString id = IdOf(file_name);
    return file_name.startsWith(QStringLiteral("reader_core_")) && file_name.endsWith(CoreSuffix) && !id.isEmpty() &&
           !id.contains(QLatin1Char('.'));
}

QString CacheFile(const QString& cache, const QString& id) {
    return cache + QLatin1Char('/') + id + QStringLiteral(".json");
}

} // namespace

QStringList CoreFolders(const QString& given, const QString& program, const QString& app) {
    QStringList folders;
    if (!given.isEmpty()) {
        folders.append(given);
    }
    folders.append(program + QStringLiteral("/cores"));
    folders.append(app + QStringLiteral("/cores"));
    folders.append(app);
    folders.removeDuplicates();
    return folders;
}

QList<InstalledCore> FindInstalledCores(const QStringList& folders, const QString& user_data) {
    QList<InstalledCore> out;
    QSet<QString> seen;
    const auto add = [&](const QString& path, bool own) {
        const QString id = IdOf(QFileInfo(path).fileName());
        if (id.isEmpty() || seen.contains(id)) {
            return;
        }
        seen.insert(id);
        out.append({id, path, own});
    };
    for (const QString& folder : folders) {
        const QDir dir(folder);
        if (!dir.exists()) {
            continue;
        }
        // A core in the user-data folder is marked, so that removing cores never touches the
        // program's own.
        const bool own = QDir::cleanPath(folder) == QDir::cleanPath(user_data);
        // A folder a core: cores/<id>/reader_core_<id>. Folders whose names begin with a dot
        // are a download or an update not finished.
        for (const QString& sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (sub.startsWith(QLatin1Char('.'))) {
                continue;
            }
            const QString file = dir.filePath(sub + QStringLiteral("/reader_core_") + sub + CoreSuffix);
            if (QFileInfo(file).isFile()) {
                add(file, own);
            }
        }
        // A core's file straight in the folder, as the packages have them.
        for (const QString& name : dir.entryList({QStringLiteral("reader_core_*") + CoreSuffix}, QDir::Files, QDir::Name)) {
            if (IsCoreFile(name)) {
                add(dir.filePath(name), own);
            }
        }
    }
    return out;
}

bool ParseCoreJson(const QByteArray& text, CoreManifest& manifest, QString& error) {
    QJsonParseError parse{};
    const QJsonDocument document = QJsonDocument::fromJson(text, &parse);
    if (!document.isObject()) {
        error = QStringLiteral("its core.json is not JSON: %1").arg(parse.errorString());
        return false;
    }
    const QJsonObject root = document.object();
    const int format = root.value(QStringLiteral("format")).toInt();
    if (format < 1 || format > CoreJsonFormat) {
        error = QStringLiteral("its core.json is of format %1; this program reads %2").arg(format).arg(CoreJsonFormat);
        return false;
    }
    const auto text_of = [&root](const char* key) { return root.value(QLatin1String(key)).toString(); };
    manifest = {};
    manifest.id = text_of("id");
    manifest.key = text_of("key");
    manifest.name = text_of("name");
    manifest.version = text_of("version");
    manifest.system = text_of("system");
    manifest.short_name = text_of("short");
    manifest.app = text_of("app");
    manifest.app_name = text_of("app_name");
    manifest.game_id = text_of("game_id");
    manifest.script_index_url = text_of("script_index_url");
    manifest.api_version = root.value(QStringLiteral("api_version")).toInt();
    manifest.features = static_cast<uint32_t>(root.value(QStringLiteral("features")).toDouble());
    manifest.identifies = root.value(QStringLiteral("identifies")).toBool();
    manifest.ports = static_cast<uint32_t>(std::max(1, root.value(QStringLiteral("ports")).toInt(1)));
    manifest.pointer_screens = static_cast<uint32_t>(root.value(QStringLiteral("pointer_screens")).toInt());
    manifest.state_slots = root.value(QStringLiteral("state_slots")).toInt();
    for (const QJsonValue& type : root.value(QStringLiteral("types")).toArray()) {
        manifest.types.append(type.toString().toLower());
    }
    for (const QJsonValue& value : root.value(QStringLiteral("settings")).toArray()) {
        const QJsonObject given = value.toObject();
        PlaySetting setting;
        setting.key = given.value(QStringLiteral("key")).toString();
        if (setting.key.isEmpty()) {
            continue;
        }
        setting.label = given.value(QStringLiteral("label")).toString();
        setting.kind = given.value(QStringLiteral("kind")).toInt();
        setting.default_value = given.value(QStringLiteral("default")).toString();
        setting.low = given.value(QStringLiteral("low")).toDouble();
        setting.high = given.value(QStringLiteral("high")).toDouble();
        setting.step = given.value(QStringLiteral("step")).toDouble();
        setting.group = GroupOf(setting.key);
        const QJsonArray choices = given.value(QStringLiteral("choices")).toArray();
        const QJsonArray labels = given.value(QStringLiteral("choice_labels")).toArray();
        for (qsizetype c = 0; c < choices.size(); ++c) {
            setting.choices.append(choices[c].toString());
            setting.choice_labels.append(c < labels.size() ? labels[c].toString() : QString());
        }
        manifest.settings.append(setting);
    }
    if (manifest.key.isEmpty() || manifest.app.isEmpty()) {
        error = QStringLiteral("its core.json does not say its console's key and app");
        return false;
    }
    return true;
}

PlayConsole ConsoleOf(const CoreManifest& manifest) {
    return {manifest.key, manifest.short_name.isEmpty() ? manifest.key : manifest.short_name, manifest.app,
            manifest.settings};
}

QByteArray StoredCoreJson(const InstalledCore& core, const QString& cache) {
    const QFileInfo binary(core.binary);
    if (QFile beside(binary.absolutePath() + QStringLiteral("/core.json"));
        binary.absoluteDir().dirName() == core.id && beside.open(QIODevice::ReadOnly)) {
        return beside.readAll(); // a core in a folder of its own, as a core's zip has it
    }
    QFile kept(CacheFile(cache, core.id));
    if (!kept.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QJsonObject root = QJsonDocument::fromJson(kept.readAll()).object();
    const bool same = root.value(QStringLiteral("binary")).toString() == binary.absoluteFilePath() &&
                      root.value(QStringLiteral("size")).toInteger() == binary.size() &&
                      root.value(QStringLiteral("modified")).toInteger() == binary.lastModified().toMSecsSinceEpoch();
    return same ? QJsonDocument(root.value(QStringLiteral("core")).toObject()).toJson(QJsonDocument::Compact) : QByteArray();
}

void KeepCoreJson(const InstalledCore& core, const QString& cache, const std::string& json) {
    const QFileInfo binary(core.binary);
    const QJsonObject root{
        {QStringLiteral("binary"), binary.absoluteFilePath()},
        {QStringLiteral("size"), binary.size()},
        {QStringLiteral("modified"), binary.lastModified().toMSecsSinceEpoch()},
        {QStringLiteral("core"), QJsonDocument::fromJson(QByteArray::fromStdString(json)).object()},
    };
    QDir().mkpath(cache);
    QSaveFile out(CacheFile(cache, core.id));
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson());
        out.commit();
    }
}

} // namespace Home
