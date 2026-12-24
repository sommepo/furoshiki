// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the PCSX2 Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include "reader/core/console.h"
#include "scripts/script_store.h"

namespace ReaderApp {

/**
 * Game scripts to install, in Qt's types: shared/scripts/script_store.h, which has the rules and
 * describes them, with this app's console (Reader::ConsoleTraits::GameIdPattern, as it is when a
 * function is called).
 */
namespace Scripts {

using ScriptStore::Api;
using ScriptStore::State;

/// Where the app fetches the list of scripts unless told otherwise (READER_SCRIPTS_URL). Asked
/// each time: a program that plays several consoles says it at run time.
inline const char* DefaultIndexUrl() {
    return Reader::ConsoleTraits::ScriptIndexUrl;
}

struct FileEntry {
    QString file;
    QString sha256;
    qint64 size{};
};

/// ScriptStore::Entry.
struct Entry {
    QString id;
    QString title;
    QString reads;
    QString version;
    int api = 1;
    FileEntry script;
    QList<FileEntry> data;
    std::optional<FileEntry> names;
};

/// ScriptStore::Index.
struct Index {
    QString system;
    QList<Entry> entries;
    QList<Entry> engines;
};

[[nodiscard]] bool IsEngineId(const QString& id);

/// Reads a list. Nothing, and `error` set, when it is not one this app understands.
[[nodiscard]] std::optional<Index> ParseIndex(const QByteArray& json, QString* error = nullptr);

[[nodiscard]] QString Sha256(const QByteArray& bytes);

[[nodiscard]] State StateOf(const Entry& entry, const std::optional<QByteArray>& user,
                            const std::optional<QByteArray>& bundled, const QString& recorded);

/// The app's own script for the entry, read from `directory` (a resource folder): nothing when
/// one of the data files that the list names for it is not there, as the script cannot run
/// without it and has to be installed from the list.
[[nodiscard]] std::optional<QByteArray> BundledScript(const Entry& entry, const QString& directory);

/// The user's scripts folder.
class Folder {
public:
    /// An install that an earlier run left unfinished is undone here.
    explicit Folder(QString path);

    [[nodiscard]] const QString& Path() const {
        return path;
    }
    [[nodiscard]] std::optional<QByteArray> Script(const QString& id) const;
    [[nodiscard]] QString Recorded(const QString& id) const;
    /// False, and `error` set, when nothing was installed.
    bool Install(const Entry& entry, const QHash<QString, QByteArray>& files, QString* error);
    [[nodiscard]] bool NeedsNames(const Entry& entry) const;
    bool InstallNames(const Entry& entry, const QByteArray& bytes, QString* error);
    /// Installs files the user chose. The IDs of the scripts installed; `error` says what was not
    /// taken and why.
    QStringList InstallFiles(const QStringList& paths, QString* error);
    bool Remove(const QString& id);

private:
    [[nodiscard]] ScriptStore::Folder Store() const;

    QString path;
};

} // namespace Scripts
} // namespace ReaderApp
