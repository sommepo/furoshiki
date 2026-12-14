// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the PCSX2 Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QStringDecoder>
#include "reader/desktop/catalog.h"
#include "reader/desktop/script_index.h"

namespace ReaderApp::Scripts {

namespace {

/// The list's own format; a later one is refused rather than half understood.
constexpr int IndexFormat = 1;
/// More than any script needs: a file larger than this is not taken.
constexpr qint64 ScriptMax = 1 << 20;
constexpr qint64 DataMax = 16 << 20;
const QString RecordName = QStringLiteral(".installed.json");
// An install's work folder inside the profiles folder (Folder::Install).
const QString UpdateName = QStringLiteral(".update");
const QString JournalName = QStringLiteral("journal.json");

// One install or recovery at a time in this program, whichever Folder object asks.
QMutex& InstallLock() {
    static QMutex lock;
    return lock;
}

QString Text(const QJsonObject& object, const char* key) {
    return object.value(QLatin1StringView(key)).toString().trimmed();
}

std::optional<FileEntry> FileOf(const QJsonObject& object) {
    FileEntry file{Text(object, "file"), Text(object, "sha256").toLower(),
                   static_cast<qint64>(object.value(QStringLiteral("size")).toDouble(-1))};
    if (!IdOfFile(file.file) || file.sha256.size() != 64 || file.size < 0) {
        return std::nullopt;
    }
    return file;
}

std::optional<FileEntry> NamesOf(const QJsonValue& value) {
    if (!value.isObject()) {
        return std::nullopt;
    }
    const QJsonObject object = value.toObject();
    FileEntry file{Text(object, "file"), Text(object, "sha256").toLower(),
                   static_cast<qint64>(object.value(QStringLiteral("size")).toDouble(-1))};
    if (!IsNamesFile(file.file) || file.sha256.size() != 64 || file.size < 0 || file.size > DataMax) {
        return std::nullopt;
    }
    return file;
}

bool IsUtf8(const QByteArray& bytes) {
    QStringDecoder decoder(QStringDecoder::Utf8);
    (void)QString(decoder(bytes));
    return !decoder.hasError();
}

} // namespace

bool IsNamesFile(const QString& name) {
    static const QRegularExpression pattern(QStringLiteral("^names-[a-z0-9][a-z0-9-]*\\.zip$"));
    return pattern.match(name).hasMatch();
}

std::optional<QString> IdOfFile(const QString& name) {
    const qsizetype dot = name.indexOf(u'.');
    if (dot <= 0) {
        return std::nullopt;
    }
    static const QRegularExpression rest(
        QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z0-9_-]+(\\.[A-Za-z0-9_-]+)*")));
    const QString id = name.left(dot);
    // A game's ID as the console writes it, or an engine script's name.
    if (!rest.match(name.mid(dot + 1)).hasMatch() ||
        (!IsEngineId(id) && Catalog::TitleIdOf(id + QStringLiteral(".lua")) != id)) {
        return std::nullopt;
    }
    return id;
}

std::optional<Index> ParseIndex(const QByteArray& json, QString* error) {
    const auto fail = [error](const QString& why) -> std::optional<Index> {
        if (error) {
            *error = why;
        }
        return std::nullopt;
    };
    QJsonParseError parse{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) {
        return fail(QStringLiteral("Couldn't read the list of game scripts (%1). Try again later").arg(parse.errorString()));
    }
    const QJsonObject root = document.object();
    const int format = root.value(QStringLiteral("format")).toInt(0);
    if (format < 1 || format > IndexFormat) {
        return fail(QStringLiteral("The list of game scripts needs a newer version of this app (format %1)").arg(format));
    }
    Index index;
    index.system = Text(root, "system");
    for (const QJsonValue& value : root.value(QStringLiteral("scripts")).toArray()) {
        const QJsonObject object = value.toObject();
        Entry entry;
        entry.id = Text(object, "id");
        entry.title = Text(object, "title");
        entry.reads = Text(object, "reads");
        entry.version = Text(object, "version");
        entry.api = object.value(QStringLiteral("api")).toInt(1);
        const auto script = FileOf(object);
        // An entry that is not whole, or whose file is not its game's script, is passed over.
        if (!script || Catalog::TitleIdOf(script->file) != entry.id) {
            continue;
        }
        entry.script = *script;
        bool whole = true;
        for (const QJsonValue& data : object.value(QStringLiteral("data")).toArray()) {
            const auto file = FileOf(data.toObject());
            if (!file || IdOfFile(file->file) != entry.id || file->file == entry.script.file) {
                whole = false;
                break;
            }
            entry.data.append(*file);
        }
        if (!whole) {
            continue;
        }
        // Names that are not as they should be are passed over; the script is still listed.
        entry.names = NamesOf(object.value(QStringLiteral("names")));
        if (entry.title.isEmpty()) {
            entry.title = entry.id;
        }
        index.entries.append(entry);
    }
    for (const QJsonValue& value : root.value(QStringLiteral("engines")).toArray()) {
        const QJsonObject object = value.toObject();
        Entry entry;
        entry.id = QStringLiteral("engine-") + Text(object, "engine");
        entry.title = Text(object, "engine");
        entry.reads = Text(object, "reads");
        entry.api = object.value(QStringLiteral("api")).toInt(1);
        const auto script = FileOf(object);
        if (!IsEngineId(entry.id) || !script || script->file != entry.id + QStringLiteral(".lua")) {
            continue;
        }
        entry.script = *script;
        index.engines.append(entry);
    }
    return index;
}

bool IsEngineId(const QString& id) {
    static const QRegularExpression engine(QStringLiteral("^engine-[a-z0-9][a-z0-9-]*$"));
    return engine.match(id).hasMatch();
}

QString Sha256(const QByteArray& bytes) {
    return QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

int ApiOf(const QString& source) {
    for (const QString& raw : source.split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) {
            continue;
        }
        if (!line.startsWith(QStringLiteral("--"))) {
            break; // as in Catalog::Describe: only the comments at the top say anything
        }
        static const QRegularExpression api(QStringLiteral("^--\\s*reader:\\s*api\\s+(\\d+)\\s*$"));
        const QRegularExpressionMatch match = api.match(line);
        if (match.hasMatch()) {
            return match.captured(1).toInt();
        }
    }
    return 1;
}

State StateOf(const Entry& entry, const std::optional<QByteArray>& user,
              const std::optional<QByteArray>& bundled, const QString& recorded) {
    if (entry.api > Api) {
        return State::TooNew;
    }
    if (user) {
        const QString sha = Sha256(*user);
        if (sha == entry.script.sha256) {
            return State::Installed;
        }
        // Installed from the list and not changed since: the list has moved on.
        return !recorded.isEmpty() && sha == recorded ? State::Update : State::Own;
    }
    if (bundled) {
        return Sha256(*bundled) == entry.script.sha256 ? State::Installed : State::Update;
    }
    return State::NotInstalled;
}

// ---- The user's folder ----

Folder::Folder(QString path_) : path(std::move(path_)) {
    if (QFileInfo::exists(path + u'/' + UpdateName)) {
        QMutexLocker lock(&InstallLock());
        Recover();
    }
}

void Folder::Recover() const {
    const QString work = path + u'/' + UpdateName;
    QFile journal_file(work + u'/' + JournalName);
    if (journal_file.open(QIODevice::ReadOnly)) {
        const QJsonObject journal = QJsonDocument::fromJson(journal_file.readAll()).object();
        journal_file.close();
        if (!journal.value(QStringLiteral("done")).toBool()) {
            // The switch began and did not finish: every file goes back to what it was.
            for (const QJsonValue& value : journal.value(QStringLiteral("files")).toArray()) {
                const QString name = value.toString();
                if (!IdOfFile(name)) {
                    continue;
                }
                const QString kept = work + QStringLiteral("/old/") + name;
                const QString staged = work + QStringLiteral("/new/") + name;
                if (QFileInfo::exists(kept)) {
                    QFile::remove(path + u'/' + name);
                    QFile::rename(kept, path + u'/' + name);
                } else if (!QFileInfo::exists(staged) &&
                           journal.value(QStringLiteral("added")).toArray().contains(name)) {
                    QFile::remove(path + u'/' + name); // the new file, where there was none before
                }
            }
            // The record says what it said before, whether or not the new entry was written.
            const QString id = journal.value(QStringLiteral("id")).toString();
            QFile record_file(path + u'/' + RecordName);
            if (!id.isEmpty() && record_file.open(QIODevice::ReadOnly)) {
                QJsonObject root = QJsonDocument::fromJson(record_file.readAll()).object();
                record_file.close();
                const QJsonValue before = journal.value(QStringLiteral("record_before"));
                const QJsonValue now = root.value(id);
                if (before.isObject() ? now != before : !now.isUndefined()) {
                    if (before.isObject()) {
                        root.insert(id, before);
                    } else {
                        root.remove(id);
                    }
                    QString unused;
                    WriteFile(RecordName, QJsonDocument(root).toJson(QJsonDocument::Indented), &unused);
                }
            }
        }
    }
    // Without a journal nothing was switched; with a finished one everything was.
    QDir(work).removeRecursively();
}

std::optional<QByteArray> Folder::Script(const QString& id) const {
    QFile file(path + u'/' + id + QStringLiteral(".lua"));
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    return file.readAll();
}

QString Folder::Recorded(const QString& id) const {
    return ReadRecord().value(id);
}

QHash<QString, QString> Folder::ReadRecord() const {
    // {"<ID>": {"sha256": "...", "data": ["<ID>.charset", ...]}}: the data files are what
    // Remove takes away with the script.
    QHash<QString, QString> record;
    QFile file(path + u'/' + RecordName);
    if (!file.open(QIODevice::ReadOnly)) {
        return record;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        record.insert(it.key(), it.value().toObject().value(QStringLiteral("sha256")).toString());
    }
    return record;
}

bool Folder::WriteRecord(const QHash<QString, QString>& record) const {
    // The data files of each are kept as they were.
    QJsonObject old;
    {
        QFile file(path + u'/' + RecordName);
        if (file.open(QIODevice::ReadOnly)) {
            old = QJsonDocument::fromJson(file.readAll()).object();
        }
    }
    QJsonObject root;
    for (auto it = record.begin(); it != record.end(); ++it) {
        QJsonObject entry = old.value(it.key()).toObject();
        entry.insert(QStringLiteral("sha256"), it.value());
        root.insert(it.key(), entry);
    }
    QString unused;
    return WriteFile(RecordName, QJsonDocument(root).toJson(QJsonDocument::Indented), &unused);
}

bool Folder::WriteFile(const QString& name, const QByteArray& bytes, QString* error) const {
    if (!QDir().mkpath(path)) {
        *error = QStringLiteral("Couldn't create the folder %1").arg(path);
        return false;
    }
    QSaveFile file(path + u'/' + name);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        *error = QStringLiteral("Couldn't write %1: %2").arg(name, file.errorString());
        return false;
    }
    return true;
}

bool Folder::Install(const Entry& entry, const QHash<QString, QByteArray>& files,
                     QString* error) {
    const auto check = [&files, &entry, error](const FileEntry& wanted) {
        const auto found = files.constFind(wanted.file);
        if (found == files.constEnd()) {
            *error = QStringLiteral("Couldn't download %1. Try again").arg(wanted.file);
            return false;
        }
        if (IdOfFile(wanted.file) != entry.id) {
            *error = QStringLiteral("%1 is not a file of %2").arg(wanted.file, entry.id);
            return false;
        }
        if (found->size() != wanted.size || Sha256(*found) != wanted.sha256) {
            *error = QStringLiteral("%1 changed while it was downloading. Press Refresh and try again").arg(wanted.file);
            return false;
        }
        return true;
    };
    if (entry.api > Api) {
        *error = QStringLiteral("This game script needs a newer version of this app");
        return false;
    }
    if (!check(entry.script)) {
        return false;
    }
    const QByteArray& source = files.value(entry.script.file);
    if (!IsUtf8(source) || ApiOf(QString::fromUtf8(source)) > Api) {
        *error = QStringLiteral("%1 isn't a game script this app can run").arg(entry.script.file);
        return false;
    }
    for (const FileEntry& data : entry.data) {
        if (!check(data)) {
            return false;
        }
    }
    // A whole revision is staged first, then switched in, so that the folder never holds a new
    // data file beside the old script (or a record that names another revision than the files):
    //   .update/new/<file>   every file of the new revision
    //   .update/journal.json which files, which of them are new, the record's entry before
    //   .update/old/<file>   each file as it was, moved there as its new one takes its place
    // A failure at any step, or a start that finds an unfinished journal (Recover), puts the
    // files and the record back as they were, the user's own changes to them included.
    QMutexLocker lock(&InstallLock());
    Recover();
    const QString work = path + u'/' + UpdateName;
    QStringList names;
    QJsonArray data_names;
    for (const FileEntry& data : entry.data) {
        names.append(data.file);
        data_names.append(data.file);
    }
    names.append(entry.script.file);
    const auto give_up = [this] {
        Recover();
        return false;
    };
    if (!QDir().mkpath(work + QStringLiteral("/new")) || !QDir().mkpath(work + QStringLiteral("/old"))) {
        *error = QStringLiteral("Couldn't create the folder %1").arg(work);
        return give_up();
    }
    for (const QString& name : names) {
        if (!WriteFile(UpdateName + QStringLiteral("/new/") + name, files.value(name), error)) {
            return give_up();
        }
    }
    QJsonObject record;
    {
        QFile record_file(path + u'/' + RecordName);
        if (record_file.open(QIODevice::ReadOnly)) {
            record = QJsonDocument::fromJson(record_file.readAll()).object();
        }
    }
    QJsonArray added;
    for (const QString& name : names) {
        if (!QFileInfo::exists(path + u'/' + name)) {
            added.append(name);
        }
    }
    QJsonObject journal{{QStringLiteral("id"), entry.id},
                        {QStringLiteral("files"), QJsonArray::fromStringList(names)},
                        {QStringLiteral("added"), added},
                        {QStringLiteral("record_before"), record.value(entry.id)},
                        {QStringLiteral("done"), false}};
    const QString journal_name = UpdateName + u'/' + JournalName;
    if (!WriteFile(journal_name, QJsonDocument(journal).toJson(), error)) {
        return give_up();
    }
    // The data first, the script last, as they were always written.
    for (const QString& name : names) {
        const QString target = path + u'/' + name;
        if (QFileInfo::exists(target) && !QFile::rename(target, work + QStringLiteral("/old/") + name)) {
            *error = QStringLiteral("Couldn't replace %1. Close anything using it and try again").arg(name);
            return give_up();
        }
        if ((test_fault && test_fault(QStringLiteral("switch:") + name)) ||
            !QFile::rename(work + QStringLiteral("/new/") + name, target)) {
            *error = QStringLiteral("Couldn't write %1").arg(name);
            return give_up();
        }
    }
    record.insert(entry.id, QJsonObject{{QStringLiteral("sha256"), entry.script.sha256},
                                        {QStringLiteral("data"), data_names}});
    if ((test_fault && test_fault(QStringLiteral("record"))) ||
        !WriteFile(RecordName, QJsonDocument(record).toJson(QJsonDocument::Indented), error)) {
        if (error->isEmpty()) {
            *error = QStringLiteral("Couldn't write %1").arg(RecordName);
        }
        return give_up();
    }
    journal.insert(QStringLiteral("done"), true);
    QString unused;
    if (!WriteFile(journal_name, QJsonDocument(journal).toJson(), &unused)) {
        // Everything is in place; only the work folder's removal is left, which Recover would
        // otherwise take for an unfinished switch.
        QFile::remove(path + u'/' + journal_name);
        QDir(work + QStringLiteral("/old")).removeRecursively();
    }
    QDir(work).removeRecursively();
    // The names come along where they were fetched as the list has them; without them the
    // script is installed all the same (the names are fetched again with the list).
    if (entry.names && files.contains(entry.names->file)) {
        InstallNames(entry, files.value(entry.names->file), &unused);
    }
    return true;
}

bool Folder::NeedsNames(const Entry& entry) const {
    if (!entry.names) {
        return false;
    }
    QFile file(path + u'/' + entry.names->file);
    if (!file.open(QIODevice::ReadOnly)) {
        return true;
    }
    return file.size() != entry.names->size || Sha256(file.readAll()) != entry.names->sha256;
}

bool Folder::InstallNames(const Entry& entry, const QByteArray& bytes, QString* error) {
    if (!entry.names) {
        *error = QStringLiteral("%1 has no names dictionary").arg(entry.id);
        return false;
    }
    if (bytes.size() != entry.names->size || Sha256(bytes) != entry.names->sha256) {
        *error = QStringLiteral("%1 is not the file the list names").arg(entry.names->file);
        return false;
    }
    return WriteFile(entry.names->file, bytes, error);
}

QStringList Folder::InstallFiles(const QStringList& paths, QString* error) {
    QStringList installed;
    QStringList problems;
    QHash<QString, QString> record = ReadRecord();
    for (const QString& file_path : paths) {
        const QString name = QFileInfo(file_path).fileName();
        const auto id = IdOfFile(name);
        if (!id) {
            problems.append(QStringLiteral("%1: not a game script. Name it after its game's ID, for example SLPM-65555.lua").arg(name));
            continue;
        }
        const bool script = name.endsWith(QStringLiteral(".lua"));
        QFile file(file_path);
        if (!file.open(QIODevice::ReadOnly)) {
            problems.append(QStringLiteral("%1: %2").arg(name, file.errorString()));
            continue;
        }
        if (file.size() > (script ? ScriptMax : DataMax)) {
            problems.append(QStringLiteral("%1: too large").arg(name));
            continue;
        }
        const QByteArray bytes = file.readAll();
        if (script && (!Catalog::TitleIdOf(name) || !IsUtf8(bytes))) {
            problems.append(QStringLiteral("%1: not a game script (it must be UTF-8 text)").arg(name));
            continue;
        }
        if (script && ApiOf(QString::fromUtf8(bytes)) > Api) {
            problems.append(QStringLiteral("%1: needs a newer version of this app").arg(name));
            continue;
        }
        QString why;
        if (!WriteFile(name, bytes, &why)) {
            problems.append(why);
            continue;
        }
        if (script) {
            installed.append(*id);
            record.remove(*id); // the user's own now
        }
    }
    WriteRecord(record);
    if (error) {
        *error = problems.join(u'\n');
    }
    return installed;
}

bool Folder::Remove(const QString& id) {
    QJsonObject root;
    {
        QFile file(path + u'/' + RecordName);
        if (file.open(QIODevice::ReadOnly)) {
            root = QJsonDocument::fromJson(file.readAll()).object();
        }
    }
    for (const QJsonValue& data : root.value(id).toObject().value(QStringLiteral("data")).toArray()) {
        const QString name = data.toString();
        if (IdOfFile(name) == id) {
            QFile::remove(path + u'/' + name);
        }
    }
    const bool had = QFile::remove(path + u'/' + id + QStringLiteral(".lua"));
    if (root.contains(id)) {
        root.remove(id);
        QString unused;
        WriteFile(RecordName, QJsonDocument(root).toJson(QJsonDocument::Indented), &unused);
    }
    return had;
}

} // namespace ReaderApp::Scripts
