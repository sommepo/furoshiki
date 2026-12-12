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

QString CacheFile(const QString& cache, const QString& id) {
    return cache + QLatin1Char('/') + id + QStringLiteral(".json");
}

} // namespace

// Finding the cores and reading core.json are the core manager's (shared/cores), which the
// Android app is to call too; these turn its plain types into the program's.

QStringList CoreFolders(const QString& given, const QString& program, const QString& app) {
    QStringList folders;
    for (const std::string& folder : ::Cores::CoreFolders(given.toStdString(), program.toStdString(), app.toStdString())) {
        folders.append(QString::fromStdString(folder));
    }
    return folders;
}

QList<InstalledCore> FindInstalledCores(const QStringList& folders, const QString& user_data) {
    std::vector<std::string> given;
    for (const QString& folder : folders) {
        given.push_back(folder.toStdString());
    }
    QList<InstalledCore> out;
    for (const ::Cores::InstalledCore& core : ::Cores::FindInstalledCores(given, user_data.toStdString())) {
        out.append({QString::fromStdString(core.id), QDir::cleanPath(QString::fromStdString(core.binary)), core.user_data});
    }
    return out;
}

CoreManifest FromShared(const ::Cores::CoreManifest& shared) {
    const auto text = [](const std::string& value) { return QString::fromStdString(value); };
    CoreManifest manifest;
    manifest.id = text(shared.id);
    manifest.key = text(shared.key);
    manifest.name = text(shared.name);
    manifest.version = text(shared.version);
    manifest.system = text(shared.system);
    manifest.short_name = text(shared.short_name);
    manifest.app = text(shared.app);
    manifest.app_name = text(shared.app_name);
    manifest.game_id = text(shared.game_id);
    manifest.script_index_url = text(shared.script_index_url);
    manifest.api_version = shared.api_version;
    manifest.script_api = shared.script_api;
    manifest.features = shared.features;
    manifest.identifies = shared.identifies;
    manifest.ports = shared.ports;
    manifest.pointer_screens = shared.pointer_screens;
    manifest.state_slots = shared.state_slots;
    for (const std::string& type : shared.types) {
        manifest.types.append(text(type));
    }
    for (const ::Cores::CoreSetting& given : shared.settings) {
        PlaySetting setting;
        setting.key = text(given.key);
        setting.label = text(given.label);
        setting.kind = given.kind;
        setting.default_value = text(given.default_value);
        setting.low = given.low;
        setting.high = given.high;
        setting.step = given.step;
        setting.group = GroupOf(setting.key);
        for (std::size_t c = 0; c < given.choices.size(); ++c) {
            setting.choices.append(text(given.choices[c]));
            setting.choice_labels.append(c < given.choice_labels.size() ? text(given.choice_labels[c]) : QString());
        }
        manifest.settings.append(setting);
    }
    return manifest;
}

::Cores::CoreManifest ToShared(const CoreManifest& manifest) {
    ::Cores::CoreManifest shared;
    shared.id = manifest.id.toStdString();
    shared.key = manifest.key.toStdString();
    shared.name = manifest.name.toStdString();
    shared.system = manifest.system.toStdString();
    shared.app = manifest.app.toStdString();
    shared.api_version = manifest.api_version;
    shared.script_api = manifest.script_api;
    shared.identifies = manifest.identifies;
    for (const QString& type : manifest.types) {
        shared.types.push_back(type.toStdString());
    }
    return shared;
}

bool ParseCoreJson(const QByteArray& text, CoreManifest& manifest, QString& error) {
    ::Cores::CoreManifest shared;
    std::string why;
    if (!::Cores::ParseCoreJson(std::string_view(text.constData(), static_cast<std::size_t>(text.size())), shared, why)) {
        error = QString::fromStdString(why);
        return false;
    }
    manifest = FromShared(shared);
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

QStringList FoundGameFolders() {
    QStringList out;
    for (const std::filesystem::path& folder : ::Cores::FoundGameFolders(::Cores::ThisComputer())) {
        const std::u8string text = folder.u8string();
        out.append(QDir::cleanPath(QString::fromUtf8(reinterpret_cast<const char*>(text.data()), static_cast<qsizetype>(text.size()))));
    }
    return out;
}

} // namespace Home
