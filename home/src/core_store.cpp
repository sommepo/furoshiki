// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <limits>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <quazip.h>
#include <quazipfile.h>
#include <quazipfileinfo.h>
#include "core_store.h"

namespace Home::Cores {

namespace {

QString At(const QString& cores, const QString& name) {
    return cores + QLatin1Char('/') + name;
}

bool RemoveAll(const QString& path) {
    const QFileInfo info(path);
    if (!info.exists() && !info.isSymLink()) {
        return true;
    }
    if (info.isDir() && !info.isSymLink()) {
        return QDir(path).removeRecursively();
    }
    return QFile::remove(path);
}

bool Touch(const QString& path) {
    QFile mark(path);
    return mark.open(QIODevice::WriteOnly | QIODevice::Truncate);
}

QStringList Texts(const QJsonValue& value) {
    QStringList out;
    for (const QJsonValue& item : value.toArray()) {
        out.append(item.toString());
    }
    return out;
}

struct ParsedVersion {
    QList<int> numbers;
    QStringList pre;
    bool valid{};
};

/// Parses a release version ("0.7.12", "v0.7.0-beta1", ignoring "+build" metadata).
ParsedVersion ParseVersion(const QString& raw) {
    ParsedVersion out;
    QString s = raw.trimmed();
    if (s.startsWith(QLatin1Char('v')) || s.startsWith(QLatin1Char('V'))) {
        s.remove(0, 1);
    }
    const qsizetype plus = s.indexOf(QLatin1Char('+'));
    if (plus >= 0) {
        s.truncate(plus);
    }
    if (s.isEmpty()) {
        return out;
    }
    const qsizetype dash = s.indexOf(QLatin1Char('-'));
    const QString main = dash >= 0 ? s.left(dash) : s;
    const QString suffix = dash >= 0 ? s.mid(dash + 1) : QString();
    if (dash >= 0 && suffix.isEmpty()) {
        return out;
    }
    const QStringList parts = main.split(QLatin1Char('.'));
    for (const QString& part : parts) {
        if (part.isEmpty()) {
            return {};
        }
        bool ok = false;
        const int number = part.toInt(&ok);
        if (!ok || number < 0) {
            return {};
        }
        out.numbers.append(number);
    }
    if (!suffix.isEmpty()) {
        out.pre = suffix.split(QLatin1Char('.'));
        for (const QString& id : out.pre) {
            if (id.isEmpty()) {
                return {};
            }
        }
    }
    out.valid = !out.numbers.isEmpty();
    return out;
}

int ComparePreIdentifier(const QString& a, const QString& b) {
    bool a_num = false, b_num = false;
    const int ai = a.toInt(&a_num);
    const int bi = b.toInt(&b_num);
    if (a_num && b_num) {
        return ai < bi ? -1 : (ai > bi ? 1 : 0);
    }
    if (a_num != b_num) {
        return a_num ? -1 : 1;
    }
    // Split trailing digits so "beta2" orders before "beta10" and "rc1" before "rc2".
    auto split_tail = [](const QString& s, QString& prefix, int& num) {
        qsizetype cut = s.size();
        while (cut > 0 && s[cut - 1].isDigit()) {
            --cut;
        }
        if (cut < s.size()) {
            bool ok = false;
            const int v = s.mid(cut).toInt(&ok);
            if (ok) {
                prefix = s.left(cut);
                num = v;
                return true;
            }
        }
        return false;
    };
    QString ap, bp;
    int an = 0, bn = 0;
    if (split_tail(a, ap, an) && split_tail(b, bp, bn) && ap == bp) {
        return an < bn ? -1 : (an > bn ? 1 : 0);
    }
    const int cmp = a.compare(b);
    return cmp < 0 ? -1 : (cmp > 0 ? 1 : 0);
}

} // namespace

bool ParseIndex(const QByteArray& text, QList<IndexCore>& cores, QString& error) {
    QJsonParseError parse{};
    const QJsonDocument document = QJsonDocument::fromJson(text, &parse);
    if (!document.isObject()) {
        error = QStringLiteral("Couldn't read the list of cores. Try again later.");
        return false;
    }
    const QJsonObject root = document.object();
    const int format = root.value(QStringLiteral("format")).toInt();
    if (format > IndexFormat) {
        error = QStringLiteral("Update Furoshiki to see newer cores.");
        return false;
    }
    if (format < 1) {
        error = QStringLiteral("Couldn't read the list of cores. Try again later.");
        return false;
    }
    cores.clear();
    for (const QJsonValue& value : root.value(QStringLiteral("cores")).toArray()) {
        const QJsonObject given = value.toObject();
        const auto text_of = [&given](const char* key) { return given.value(QLatin1String(key)).toString(); };
        IndexCore core;
        core.id = text_of("id");
        core.console = text_of("console");
        if (!UsableId(core.id) || core.console.isEmpty()) {
            continue;
        }
        core.kind = text_of("kind");
        core.name = text_of("name");
        core.system = text_of("system");
        core.short_name = text_of("short_name");
        core.licence = text_of("licence");
        core.source_url = text_of("source_url");
        core.runs_on = text_of("runs_on");
        core.saves_note = text_of("saves_note");
        core.script_index_url = text_of("script_index_url");
        core.file_types = Texts(given.value(QStringLiteral("file_types")));
        core.unique_file_types = Texts(given.value(QStringLiteral("unique_file_types")));
        for (const QJsonValue& release_value : given.value(QStringLiteral("releases")).toArray()) {
            const QJsonObject r = release_value.toObject();
            Release release;
            release.revision = r.value(QStringLiteral("revision")).toInt();
            release.upstream_version = r.value(QStringLiteral("upstream_version")).toString();
            release.api_version = r.value(QStringLiteral("api_version")).toInt();
            release.min_program = r.value(QStringLiteral("min_program")).toString();
            release.source_commit = r.value(QStringLiteral("source_commit")).toString();
            release.source_tag = r.value(QStringLiteral("source_tag")).toString();
            release.notes = r.value(QStringLiteral("notes")).toString();
            const QJsonObject platforms = r.value(QStringLiteral("platforms")).toObject();
            for (auto at = platforms.constBegin(); at != platforms.constEnd(); ++at) {
                const QJsonObject a = at.value().toObject();
                Asset asset;
                asset.url = a.value(QStringLiteral("url")).toString();
                asset.size = a.value(QStringLiteral("size")).toInteger();
                asset.unpacked_size = a.value(QStringLiteral("unpacked_size")).toInteger();
                asset.sha256 = a.value(QStringLiteral("sha256")).toString().toLower();
                asset.max_glibc = a.value(QStringLiteral("max_glibc")).toString();
                if (!asset.url.isEmpty() && asset.sha256.size() == 64) {
                    release.platforms.insert(at.key(), asset);
                }
            }
            if (release.revision > 0) {
                core.releases.append(release);
            }
        }
        std::stable_sort(core.releases.begin(), core.releases.end(),
                         [](const Release& a, const Release& b) { return a.revision > b.revision; });
        cores.append(core);
    }
    return true;
}

QList<IndexCore> MergeIndexes(const QList<IndexCore>& base, const QList<IndexCore>& extra) {
    QList<IndexCore> out;
    for (const IndexCore& core : base) {
        const bool replaced = std::any_of(extra.cbegin(), extra.cend(), [&core](const IndexCore& e) { return e.id == core.id; });
        if (!replaced) {
            out.append(core);
        }
    }
    out.append(extra);
    return out;
}

QString Platform() {
#ifdef _WIN32
    return QStringLiteral("windows-x64");
#else
    return QStringLiteral("linux-x64");
#endif
}

bool ProgramAtLeast(const QString& have, const QString& need) {
    if (need.trimmed().isEmpty()) {
        return true;
    }
    const ParsedVersion wanted = ParseVersion(need);
    if (!wanted.valid) {
        return false;
    }
    const ParsedVersion got = ParseVersion(have);
    if (!got.valid) {
        return true; // a build that is no release ("dev"): the newest there is
    }
    for (qsizetype i = 0; i < std::max(wanted.numbers.size(), got.numbers.size()); ++i) {
        const int a = got.numbers.value(i);
        const int b = wanted.numbers.value(i);
        if (a != b) {
            return a > b;
        }
    }
    if (got.pre.isEmpty() && wanted.pre.isEmpty()) {
        return true;
    }
    if (got.pre.isEmpty() != wanted.pre.isEmpty()) {
        return got.pre.isEmpty(); // release > pre-release
    }
    const qsizetype shared = std::min(got.pre.size(), wanted.pre.size());
    for (qsizetype i = 0; i < shared; ++i) {
        const int cmp = ComparePreIdentifier(got.pre[i], wanted.pre[i]);
        if (cmp != 0) {
            return cmp > 0;
        }
    }
    return got.pre.size() >= wanted.pre.size();
}

bool SupportsCore(const QString& program, const QString& minimum) {
    // The first downloadable cores target the 0.7.0 interface, also present in its test builds.
    static const QRegularExpression preview(QStringLiteral("^[vV]?0\\.7\\.0-(?:beta|rc)(?:\\.?[0-9]+)?(?:\\+[^ ]+)?$"));
    return ProgramAtLeast(program, minimum) ||
           (minimum == QStringLiteral("0.7.0") && preview.match(program).hasMatch());
}

Pick PickRelease(const IndexCore& core, const QString& platform, int api_version, const QString& program) {
    Pick pick;
    for (const Release& release : core.releases) {
        if (release.api_version != api_version) {
            continue;
        }
        const auto asset = release.platforms.constFind(platform);
        if (asset == release.platforms.constEnd()) {
            continue;
        }
        if (!SupportsCore(program, release.min_program)) {
            if (pick.needs_program.isEmpty()) {
                pick.needs_program = release.min_program;
            }
            continue;
        }
        pick.release = &release;
        pick.asset = &asset.value();
        pick.needs_program.clear();
        return pick;
    }
    return pick;
}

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

QString CoreFileName(const QString& id) {
#ifdef _WIN32
    return QStringLiteral("reader_core_%1.dll").arg(id);
#else
    return QStringLiteral("reader_core_%1.so").arg(id);
#endif
}

bool UsableId(const QString& id) {
    if (id.isEmpty() || id.size() > 64) {
        return false;
    }
    const QChar first = id[0];
    if (!first.isLetterOrNumber() || first.unicode() > 127) {
        return false;
    }
    for (const QChar c : id) {
        const ushort u = c.unicode();
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') ||
                        u == '_' || u == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool SafeUnpack(const QString& zip_file, const QString& into, qint64 cap, QString& error) {
    if (cap <= 0) {
        error = QStringLiteral("the zip file unpacks to more than a core can be");
        return false;
    }
    RemoveAll(into);
    QuaZip zip(zip_file);
    if (!zip.open(QuaZip::mdUnzip)) {
        error = QStringLiteral("the file isn't a zip file");
        return false;
    }
    // Every entry looked at before anything is written: a bad one refuses the whole zip.
    struct Entry {
        QString name;
        bool folder{};
    };
    QList<Entry> entries;
    QString top;
    bool one_top = true;
    qint64 declared = 0;
    for (bool more = zip.goToFirstFile(); more; more = zip.goToNextFile()) {
        QuaZipFileInfo64 info;
        if (!zip.getCurrentFileInfo(&info)) {
            error = QStringLiteral("the zip file is damaged");
            return false;
        }
        const QString name = info.name;
        const bool folder = name.endsWith(QLatin1Char('/'));
        const quint32 mode = (info.externalAttr >> 16) & 0170000;
        if (mode == 0120000) {
            error = QStringLiteral("the zip file has a link in it (%1)").arg(name);
            return false;
        }
        if (name.isEmpty() || name.contains(QLatin1Char('\0')) || name.startsWith(QLatin1Char('/')) ||
            name.startsWith(QLatin1Char('\\')) || name.contains(QLatin1Char('\\')) ||
            (name.size() > 1 && name[1] == QLatin1Char(':')) ||
            name.split(QLatin1Char('/')).contains(QStringLiteral(".."))) {
            error = QStringLiteral("the zip file has a path outside its folder (%1)").arg(name);
            return false;
        }
        if (info.uncompressedSize > static_cast<quint64>(cap - declared)) {
            error = QStringLiteral("the zip file unpacks to more than a core can be");
            return false;
        }
        declared += static_cast<qint64>(info.uncompressedSize);
        const QString first = name.section(QLatin1Char('/'), 0, 0);
        if (!name.contains(QLatin1Char('/'))) {
            one_top = false;
        } else if (top.isEmpty()) {
            top = first;
        } else if (top != first) {
            one_top = false;
        }
        entries.append({name, folder});
    }
    if (entries.isEmpty()) {
        error = QStringLiteral("the zip file is empty");
        return false;
    }
    // A zip with everything inside one folder (pcsx2/core.json): unpacked without the folder.
    const bool strip = one_top && !top.isEmpty();
    if (!QDir().mkpath(into)) {
        error = QStringLiteral("couldn't make the folder %1").arg(QDir::toNativeSeparators(into));
        return false;
    }
    const QString canonical = QFileInfo(into).canonicalFilePath();
    if (canonical.isEmpty()) {
        error = QStringLiteral("couldn't make the folder %1").arg(QDir::toNativeSeparators(into));
        RemoveAll(into);
        return false;
    }
    const QString root = canonical + QLatin1Char('/');
    qint64 written = 0;
    QByteArray buffer(1 << 16, Qt::Uninitialized);
    for (bool more = zip.goToFirstFile(); more; more = zip.goToNextFile()) {
        QString name = zip.getCurrentFileName();
        if (strip) {
            name = name.section(QLatin1Char('/'), 1);
        }
        if (name.isEmpty()) {
            continue;
        }
        const QString path = QDir::cleanPath(root + name);
        if (!path.startsWith(root)) {
            error = QStringLiteral("the zip file has a path outside its folder (%1)").arg(name);
            RemoveAll(into);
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
            RemoveAll(into);
            return false;
        }
        QuaZipFile in(&zip);
        QFile out(path);
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) {
            error = QStringLiteral("couldn't write %1").arg(name);
            RemoveAll(into);
            return false;
        }
        for (;;) {
            const qint64 got = in.read(buffer.data(), buffer.size());
            if (got < 0) {
                error = QStringLiteral("the zip file is damaged (%1)").arg(name);
                RemoveAll(into);
                return false;
            }
            if (got == 0) {
                break;
            }
            if (got > cap - written) {
                error = QStringLiteral("the zip file unpacks to more than a core can be");
                RemoveAll(into);
                return false;
            }
            written += got;
            if (out.write(buffer.constData(), got) != got) {
                error = QStringLiteral("couldn't write %1. Check that there is free space").arg(name);
                RemoveAll(into);
                return false;
            }
        }
        if (!out.flush()) {
            error = QStringLiteral("couldn't write %1. Check that there is free space").arg(name);
            RemoveAll(into);
            return false;
        }
        in.close();
        if (in.getZipError() != UNZ_OK) {
            error = QStringLiteral("the zip file is damaged (%1)").arg(name);
            RemoveAll(into);
            return false;
        }
#ifndef _WIN32
        // A file keeps its execute bit, for a helper program a core runs.
        if (QuaZipFileInfo64 info; zip.getCurrentFileInfo(&info) && ((info.externalAttr >> 16) & 0111) != 0) {
            out.setPermissions(out.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
        }
#endif
    }
    return true;
}

bool PeekZip(const QString& zip_file, Installed& out, QString& error) {
    QuaZip zip(zip_file);
    if (!zip.open(QuaZip::mdUnzip)) {
        error = QStringLiteral("the file isn't a zip file");
        return false;
    }
    QString best;
    for (bool more = zip.goToFirstFile(); more; more = zip.goToNextFile()) {
        const QString name = zip.getCurrentFileName();
        if (name == QStringLiteral("core.json") || (name.count(QLatin1Char('/')) == 1 && name.endsWith(QStringLiteral("/core.json")))) {
            if (best.isEmpty() || name.size() < best.size()) {
                best = name;
            }
        }
    }
    if (best.isEmpty() || !zip.setCurrentFile(best)) {
        error = QStringLiteral("it isn't a Furoshiki core (it has no core.json)");
        return false;
    }
    QuaZipFile in(&zip);
    if (!in.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("the zip file is damaged");
        return false;
    }
    const QByteArray text = in.read(1 << 20);
    QString why;
    if (!ParseInstalled(text, out, why)) {
        error = QStringLiteral("it isn't a Furoshiki core (%1)").arg(why);
        return false;
    }
    if (!UsableId(out.id)) {
        error = QStringLiteral("its core.json has no usable id");
        return false;
    }
    return true;
}

bool ParseInstalled(const QByteArray& text, Installed& out, QString& error) {
    if (!ParseCoreJson(text, out.manifest, error)) {
        return false;
    }
    const QJsonObject root = QJsonDocument::fromJson(text).object();
    out.id = root.value(QStringLiteral("id")).toString();
    out.manifest.id = out.id;
    out.revision = root.value(QStringLiteral("revision")).toInt();
    out.min_program = root.value(QStringLiteral("min_program")).toString();
    out.licence = root.value(QStringLiteral("licence")).toString();
    out.source_commit = root.value(QStringLiteral("source_commit")).toString();
    out.source_url = root.value(QStringLiteral("source_url")).toString();
    out.local = root.value(QStringLiteral("source")).toString() == QStringLiteral("local");
    return true;
}

bool CheckCoreFolder(const QString& folder, const QString& want_id, int api_version, Installed& out, QString& error) {
    QFile file(folder + QStringLiteral("/core.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("it isn't a Furoshiki core (it has no core.json)");
        return false;
    }
    QString why;
    if (!ParseInstalled(file.readAll(), out, why)) {
        error = QStringLiteral("it isn't a Furoshiki core (%1)").arg(why);
        return false;
    }
    if (!UsableId(out.id)) {
        error = QStringLiteral("its core.json has no usable id");
        return false;
    }
    if (!want_id.isEmpty() && out.id != want_id) {
        error = QStringLiteral("it is the %1 core, not %2").arg(out.id, want_id);
        return false;
    }
    if (out.manifest.api_version != api_version) {
        error = out.manifest.api_version > api_version ? QStringLiteral("This core needs a newer version of Furoshiki.")
                                                       : QStringLiteral("This core needs an older version of Furoshiki.");
        return false;
    }
    if (!QFileInfo(folder + QLatin1Char('/') + CoreFileName(out.id)).isFile()) {
        error = QStringLiteral("it has no %1. It may be for another computer").arg(CoreFileName(out.id));
        return false;
    }
    return true;
}

bool HoldsCore(const QString& folder, const QString& id) {
    QFile file(folder + QStringLiteral("/core.json"));
    Installed installed;
    QString why;
    return file.open(QIODevice::ReadOnly) && ParseInstalled(file.readAll(), installed, why) && installed.id == id &&
           QFileInfo(folder + QLatin1Char('/') + CoreFileName(id)).isFile();
}

void MarkLocal(const QString& folder) {
    QFile file(folder + QStringLiteral("/core.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    root.insert(QStringLiteral("source"), QStringLiteral("local"));
    QSaveFile out(folder + QStringLiteral("/core.json"));
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson());
        out.commit();
    }
}

bool Place(const QString& cores, const QString& id, bool loaded, bool& staged, QString& error) {
    staged = false;
    if (!UsableId(id)) {
        error = QStringLiteral("not a usable core id");
        return false;
    }
    const QString fresh = At(cores, id + QStringLiteral(".new"));
    const QString now = At(cores, id);
    const QString before = At(cores, id + QStringLiteral(".prev"));
    if (loaded) {
        const QString waiting = At(cores, id + QStringLiteral(".staged"));
        RemoveAll(waiting);
        if (!QDir().rename(fresh, waiting)) {
            error = QStringLiteral("couldn't move the new core into place");
            return false;
        }
        QFile::remove(At(cores, id + QStringLiteral(".remove")));
        QFile::remove(At(cores, id + QStringLiteral(".rollback")));
        staged = true;
        return true;
    }
    if (QFileInfo(now).isDir()) {
        RemoveAll(before);
        if (!QDir().rename(now, before)) {
            error = QStringLiteral("couldn't move the installed core aside. Close anything using it and try again");
            return false;
        }
    }
    if (!QDir().rename(fresh, now)) {
        // The one before goes back, so the core is as it was.
        if (QFileInfo(before).isDir() && !QFileInfo(now).exists()) {
            QDir().rename(before, now);
        }
        error = QStringLiteral("couldn't move the new core into place");
        return false;
    }
    return true;
}

bool Remove(const QString& cores, const QString& id, bool loaded, bool& later, QString& error) {
    later = loaded;
    if (!UsableId(id)) {
        error = QStringLiteral("not a usable core id");
        return false;
    }
    if (loaded) {
        QFile::remove(At(cores, id + QStringLiteral(".rollback")));
        RemoveAll(At(cores, id + QStringLiteral(".staged")));
        if (!Touch(At(cores, id + QStringLiteral(".remove")))) {
            error = QStringLiteral("couldn't write in %1").arg(QDir::toNativeSeparators(cores));
            return false;
        }
        return true;
    }
    // The marker is written first: a removal that stops half way is finished at the next start
    // (ApplyPending), and the revision before is never taken for one to put back.
    const QString marker = At(cores, id + QStringLiteral(".remove"));
    const bool asked_before = QFileInfo::exists(marker);
    if (!asked_before && !Touch(marker)) {
        error = QStringLiteral("couldn't write in %1").arg(QDir::toNativeSeparators(cores));
        return false;
    }
    // Never delete the active copy while a backup could still be mistaken for a failed update.
    if (!RemoveAll(At(cores, id + QStringLiteral(".staged"))) ||
        !RemoveAll(At(cores, id + QStringLiteral(".new"))) ||
        !RemoveAll(At(cores, id + QStringLiteral(".prev"))) || !RemoveAll(At(cores, id))) {
        // Still installed. A removal asked for now is given up; one that waited for this start
        // keeps its marker (ApplyPending decides).
        if (!asked_before) {
            QFile::remove(marker);
        }
        error = QStringLiteral("couldn't remove %1. Close anything using it and try again")
                    .arg(QDir::toNativeSeparators(At(cores, id)));
        return false;
    }
    QFile::remove(At(cores, id + QStringLiteral(".loading")));
    // Keep the decision in this profile. A later install in user data still takes precedence.
    const QString disabled = At(cores, id + QStringLiteral(".disabled"));
    if (QFileInfo(disabled).isFile()) {
        QFile::remove(marker);
    } else if (!QFile::rename(marker, disabled)) {
        error = QStringLiteral("couldn't write in %1").arg(QDir::toNativeSeparators(cores));
        return false;
    }
    return true;
}

bool RollBack(const QString& cores, const QString& id, bool loaded, bool& later, QString& error) {
    later = loaded;
    if (!UsableId(id)) {
        error = QStringLiteral("not a usable core id");
        return false;
    }
    const QString before = At(cores, id + QStringLiteral(".prev"));
    if (!QFileInfo(before).isDir()) {
        error = QStringLiteral("there is no earlier revision to go back to");
        return false;
    }
    if (loaded) {
        QFile::remove(At(cores, id + QStringLiteral(".remove")));
        RemoveAll(At(cores, id + QStringLiteral(".staged")));
        if (!Touch(At(cores, id + QStringLiteral(".rollback")))) {
            error = QStringLiteral("couldn't write in %1").arg(QDir::toNativeSeparators(cores));
            return false;
        }
        return true;
    }
    const QString now = At(cores, id);
    const QString dropped = At(cores, id + QStringLiteral(".drop"));
    RemoveAll(dropped);
    if (QFileInfo(now).isDir() && !QDir().rename(now, dropped)) {
        error = QStringLiteral("couldn't move the installed core aside. Close anything using it and try again");
        return false;
    }
    if (!QDir().rename(before, now)) {
        QDir().rename(dropped, now);
        error = QStringLiteral("couldn't put the earlier revision back");
        return false;
    }
    RemoveAll(dropped);
    QFile::remove(At(cores, id + QStringLiteral(".loading")));
    return true;
}

QString PendingOf(const QString& cores, const QString& id) {
    if (!UsableId(id)) {
        return {};
    }
    if (QFileInfo::exists(At(cores, id + QStringLiteral(".remove")))) {
        return QStringLiteral("remove");
    }
    if (QFileInfo::exists(At(cores, id + QStringLiteral(".rollback")))) {
        return QStringLiteral("rollback");
    }
    if (QFileInfo(At(cores, id + QStringLiteral(".staged"))).isDir()) {
        return QStringLiteral("update");
    }
    return {};
}

bool HasPrevious(const QString& cores, const QString& id, int* revision) {
    if (!UsableId(id)) {
        return false;
    }
    const QString before = At(cores, id + QStringLiteral(".prev"));
    if (!QFileInfo(before).isDir()) {
        return false;
    }
    if (revision != nullptr) {
        *revision = 0;
        QFile file(before + QStringLiteral("/core.json"));
        Installed installed;
        QString why;
        if (file.open(QIODevice::ReadOnly) && ParseInstalled(file.readAll(), installed, why)) {
            *revision = installed.revision;
        }
    }
    return true;
}

QStringList ApplyPending(const QString& cores) {
    QStringList done;
    const QDir dir(cores);
    if (!dir.exists()) {
        return done;
    }
    for (const QString& name : dir.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name)) {
        const QString path = dir.filePath(name);
        QString error;
        bool later = false;
        if (name.endsWith(QStringLiteral(".remove"))) {
            const QString id = name.chopped(7);
            if (!UsableId(id)) {
                continue;
            }
            if (Remove(cores, id, false, later, error)) {
                QFile::remove(path);
                done.append(QStringLiteral("removed the %1 core").arg(id));
            } else {
                done.append(QStringLiteral("couldn't remove the %1 core: %2").arg(id, error));
            }
        } else if (name.endsWith(QStringLiteral(".rollback"))) {
            const QString id = name.chopped(9);
            if (!UsableId(id)) {
                continue;
            }
            if (RollBack(cores, id, false, later, error)) {
                QFile::remove(path);
                done.append(QStringLiteral("rolled the %1 core back").arg(id));
            } else {
                if (!QFileInfo(At(cores, id + QStringLiteral(".prev"))).isDir()) {
                    QFile::remove(path);
                }
                done.append(QStringLiteral("couldn't roll the %1 core back: %2").arg(id, error));
            }
        }
    }
    // An update or a roll back that stopped between its two renames left no `<id>`, only the
    // revision before as `<id>.prev`: that one goes back in place, before anything is cleared.
    // (A removal deletes `<id>.prev` first and was finished above, so this never undoes one.)
    for (const QString& name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (!name.endsWith(QStringLiteral(".prev"))) {
            continue;
        }
        const QString id = name.chopped(5);
        if (!UsableId(id) || QFileInfo::exists(dir.filePath(id)) || !HoldsCore(dir.filePath(name), id)) {
            continue;
        }
        if (QFileInfo::exists(dir.filePath(id + QStringLiteral(".remove")))) {
            continue;
        }
        // Older releases could leave a backup after removal. A new update or rollback
        // of an explicitly reinstalled core still needs its own interrupted swap recovered.
        if (QFileInfo::exists(dir.filePath(id + QStringLiteral(".disabled"))) &&
            !QFileInfo::exists(dir.filePath(id + QStringLiteral(".new"))) &&
            !QFileInfo::exists(dir.filePath(id + QStringLiteral(".drop")))) {
            continue;
        }
        if (QDir().rename(dir.filePath(name), dir.filePath(id))) {
            done.append(QStringLiteral("restored previous %1 core after an incomplete update").arg(id));
        } else {
            done.append(QStringLiteral("couldn't restore previous %1 core").arg(id));
        }
    }
    for (const QString& name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString path = dir.filePath(name);
        if (name.endsWith(QStringLiteral(".staged"))) {
            const QString id = name.chopped(7);
            if (!UsableId(id)) {
                continue;
            }
            if (QFileInfo::exists(dir.filePath(id + QStringLiteral(".remove")))) {
                continue;
            }
            const QString fresh = dir.filePath(id + QStringLiteral(".new"));
            RemoveAll(fresh);
            QString error;
            bool staged = false;
            if (!QDir().rename(path, fresh)) {
                done.append(QStringLiteral("couldn't update the %1 core: couldn't move the staged core").arg(id));
            } else if (Place(cores, id, false, staged, error)) {
                QFile::remove(dir.filePath(id + QStringLiteral(".loading")));
                done.append(QStringLiteral("updated the %1 core").arg(id));
            } else {
                // Keep the staged update for the next start when the old core couldn't be moved aside.
                QDir().rename(fresh, path);
                done.append(QStringLiteral("couldn't update the %1 core: %2").arg(id, error));
            }
        } else if (name.endsWith(QStringLiteral(".new")) || name.endsWith(QStringLiteral(".drop")) ||
                   name.endsWith(QStringLiteral(".dropped"))) {
            RemoveAll(path); // an install or a roll back stopped half way
        }
    }
    const QString temporary = dir.filePath(QStringLiteral(".tmp"));
    if (QFileInfo(temporary).isDir()) {
        QDir(temporary).removeRecursively();
    }
    return done;
}

void MarkLoading(const QString& cores, const QString& id, bool on) {
    if (!UsableId(id)) {
        return;
    }
    const QString mark = At(cores, id + QStringLiteral(".loading"));
    if (on) {
        QDir().mkpath(cores);
        Touch(mark);
    } else {
        QFile::remove(mark);
    }
}

bool CrashedLoading(const QString& cores, const QString& id) {
    return UsableId(id) && QFileInfo::exists(At(cores, id + QStringLiteral(".loading")));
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
    for (const QString& id : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (id.contains(QLatin1Char('.'))) {
            continue; // <id>.prev and the like
        }
        const QString folder = dir.filePath(id);
        QString name = id;
        Installed installed;
        QString why;
        if (QFile file(folder + QStringLiteral("/core.json")); file.open(QIODevice::ReadOnly) && ParseInstalled(file.readAll(), installed, why)) {
            name = installed.manifest.name.isEmpty() ? id : installed.manifest.name;
        }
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
