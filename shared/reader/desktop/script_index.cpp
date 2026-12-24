// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the PCSX2 Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include "reader/desktop/script_index.h"

namespace ReaderApp::Scripts {

namespace {

FileEntry FromStore(const ScriptStore::File& file) {
    return {QString::fromStdString(file.file), QString::fromStdString(file.sha256), file.size};
}

ScriptStore::File ToStore(const FileEntry& file) {
    return {file.file.toStdString(), file.sha256.toStdString(), file.size};
}

QList<Entry> FromStore(const std::vector<ScriptStore::Entry>& entries) {
    QList<Entry> out;
    for (const ScriptStore::Entry& from : entries) {
        Entry entry{QString::fromStdString(from.id), QString::fromStdString(from.title),
                    QString::fromStdString(from.reads), QString::fromStdString(from.version),
                    from.api, FromStore(from.script), {}, {}};
        for (const ScriptStore::File& file : from.data) {
            entry.data.append(FromStore(file));
        }
        if (from.names) {
            entry.names = FromStore(*from.names);
        }
        out.append(entry);
    }
    return out;
}

ScriptStore::Entry ToStore(const Entry& from) {
    ScriptStore::Entry entry{from.id.toStdString(), from.title.toStdString(), from.reads.toStdString(),
                             from.version.toStdString(), from.api, ToStore(from.script), {}, {}};
    for (const FileEntry& file : from.data) {
        entry.data.push_back(ToStore(file));
    }
    if (from.names) {
        entry.names = ToStore(*from.names);
    }
    return entry;
}

std::optional<std::string> ToStore(const std::optional<QByteArray>& bytes) {
    return bytes ? std::optional(bytes->toStdString()) : std::nullopt;
}

bool Done(const std::string& problem, QString* error) {
    if (!problem.empty()) {
        *error = QString::fromStdString(problem);
    }
    return problem.empty();
}

} // namespace

bool IsEngineId(const QString& id) {
    return ScriptStore::IsEngineId(id.toStdString());
}

std::optional<Index> ParseIndex(const QByteArray& json, QString* error) {
    std::string problem;
    const auto index = ScriptStore::ParseIndex({json.constData(), static_cast<std::size_t>(json.size())},
                                               Reader::ConsoleTraits::GameIdPattern, problem);
    if (!index) {
        if (error) {
            *error = QString::fromStdString(problem);
        }
        return std::nullopt;
    }
    return Index{QString::fromStdString(index->system), FromStore(index->entries), FromStore(index->engines)};
}

QString Sha256(const QByteArray& bytes) {
    return QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

State StateOf(const Entry& entry, const std::optional<QByteArray>& user,
              const std::optional<QByteArray>& bundled, const QString& recorded) {
    return ScriptStore::StateOf(entry.api, entry.script.sha256.toStdString(), ToStore(user), ToStore(bundled),
                                recorded.toStdString());
}

std::optional<QByteArray> BundledScript(const Entry& entry, const QString& directory) {
    for (const FileEntry& data : entry.data) {
        if (!QFile::exists(directory + u'/' + data.file)) {
            return std::nullopt;
        }
    }
    QFile file(directory + u'/' + entry.script.file);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    return file.readAll();
}

// ---- The user's folder ----

Folder::Folder(QString path_) : path(std::move(path_)) {
    Store().Recover();
}

ScriptStore::Folder Folder::Store() const {
    return {path.toStdString(), Reader::ConsoleTraits::GameIdPattern};
}

std::optional<QByteArray> Folder::Script(const QString& id) const {
    const auto bytes = Store().Script(id.toStdString());
    return bytes ? std::optional(QByteArray::fromStdString(*bytes)) : std::nullopt;
}

QString Folder::Recorded(const QString& id) const {
    return QString::fromStdString(Store().Recorded(id.toStdString()));
}

bool Folder::Install(const Entry& entry, const QHash<QString, QByteArray>& files, QString* error) {
    std::map<std::string, std::string> bytes;
    for (auto it = files.begin(); it != files.end(); ++it) {
        bytes[it.key().toStdString()] = it.value().toStdString();
    }
    return Done(Store().Install(ToStore(entry), bytes), error);
}

bool Folder::NeedsNames(const Entry& entry) const {
    return Store().NeedsNames(ToStore(entry));
}

bool Folder::InstallNames(const Entry& entry, const QByteArray& bytes, QString* error) {
    return Done(Store().InstallNames(ToStore(entry), bytes.toStdString()), error);
}

QStringList Folder::InstallFiles(const QStringList& paths, QString* error) {
    QStringList problems;
    std::vector<std::pair<std::string, std::string>> files;
    for (const QString& file_path : paths) {
        const QString name = QFileInfo(file_path).fileName();
        QFile file(file_path);
        if (file.open(QIODevice::ReadOnly)) {
            // One byte more than is ever taken, so that a file that is too large is seen to be.
            files.emplace_back(name.toStdString(), file.read(ScriptStore::DataMax + 1).toStdString());
        } else {
            problems.append(QStringLiteral("%1: %2").arg(name, file.errorString()));
        }
    }
    const auto taken = Store().InstallFiles(files);
    for (const std::string& problem : taken.problems) {
        problems.append(QString::fromStdString(problem));
    }
    if (error) {
        *error = problems.join(u'\n');
    }
    QStringList installed;
    for (const std::string& id : taken.installed) {
        installed.append(QString::fromStdString(id));
    }
    return installed;
}

bool Folder::Remove(const QString& id) {
    return Store().Remove(id.toStdString());
}

} // namespace ReaderApp::Scripts
