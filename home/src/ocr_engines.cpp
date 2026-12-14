// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_engines.h"
#include "library.h"

#include <memory>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QUrl>

#include "one_ocr.h"

#ifdef HOME_QUAZIP
#include <quazip.h>
#include <quazipfile.h>
#endif

namespace Home::OcrEngines {

namespace {

QString Platform() {
#ifdef Q_OS_WIN
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#else
    return QStringLiteral("linux");
#endif
}

/// The file that says which version was downloaded.
constexpr const char* Receipt = "engine.json";

QString Sha256(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return QString::fromLatin1(hash.result().toHex());
}

/// `member` of the zip `archive` written as `out`.
bool Unzip(const QString& archive, const QString& member, const QString& out, QString& error) {
#ifdef HOME_QUAZIP
    QuaZip zip(archive);
    if (!zip.open(QuaZip::mdUnzip)) {
        error = QStringLiteral("invalid zip file");
        return false;
    }
    if (!zip.setCurrentFile(member)) {
        error = QStringLiteral("%1 is not in the download").arg(member);
        return false;
    }
    QuaZipFile in(&zip);
    if (!in.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("couldn't read %1 in the download").arg(member);
        return false;
    }
    QSaveFile file(out);
    if (!file.open(QIODevice::WriteOnly)) {
        error = QStringLiteral("couldn't write %1").arg(out);
        return false;
    }
    char block[1 << 16];
    for (qint64 read; (read = in.read(block, sizeof block)) > 0;) {
        if (file.write(block, read) != read) {
            error = QStringLiteral("couldn't write %1").arg(out);
            return false;
        }
    }
    if (in.getZipError() != 0 || !file.commit()) {
        error = QStringLiteral("couldn't extract %1").arg(member);
        return false;
    }
    return true;
#else
    Q_UNUSED(archive);
    Q_UNUSED(member);
    Q_UNUSED(out);
    error = QStringLiteral("zip extraction isn't supported in this build");
    return false;
#endif
}

/// Every file of the zip `archive` under `prefix` written under `out`, with its folders, the
/// prefix taken off.
bool UnzipAll(const QString& archive, const QString& prefix, const QString& out, QString& error) {
#ifdef HOME_QUAZIP
    QuaZip zip(archive);
    if (!zip.open(QuaZip::mdUnzip)) {
        error = QStringLiteral("invalid zip file");
        return false;
    }
    int written = 0;
    for (bool more = zip.goToFirstFile(); more; more = zip.goToNextFile()) {
        const QString name = zip.getCurrentFileName();
        if (!name.startsWith(prefix) || name.endsWith(QLatin1Char('/'))) {
            continue;
        }
        const QString relative = name.mid(prefix.size());
        if (relative.isEmpty() || relative.contains(QStringLiteral("..")) || QDir::isAbsolutePath(relative)) {
            continue;
        }
        const QString path = QDir(out).filePath(relative);
        QDir().mkpath(QFileInfo(path).path());
        QuaZipFile in(&zip);
        QSaveFile file(path);
        if (!in.open(QIODevice::ReadOnly) || !file.open(QIODevice::WriteOnly)) {
            error = QStringLiteral("couldn't extract %1").arg(relative);
            return false;
        }
        char block[1 << 16];
        for (qint64 read; (read = in.read(block, sizeof block)) > 0;) {
            if (file.write(block, read) != read) {
                error = QStringLiteral("couldn't write %1").arg(path);
                return false;
            }
        }
        in.close();
        if (in.getZipError() != 0 || !file.commit()) {
            error = QStringLiteral("couldn't extract %1").arg(relative);
            return false;
        }
        ++written;
    }
    if (written == 0) {
        error = QStringLiteral("%1 is not in the download").arg(prefix);
        return false;
    }
    return true;
#else
    Q_UNUSED(archive);
    Q_UNUSED(prefix);
    Q_UNUSED(out);
    error = QStringLiteral("zip extraction isn't supported in this build");
    return false;
#endif
}

QString PendingMark(const QString& id) {
    return SharedFolder() + QStringLiteral("/program/ocr/") + id + QStringLiteral(".remove");
}

/// `file` copied to `out` from another engine whose list has the same download for it and which is
/// downloaded whole.
bool CopyFromOther(const File& file, const QString& out) {
    for (const Engine& other : List()) {
        for (const File& same : other.files) {
            if (same.name != file.name || same.url != file.url || same.sha256 != file.sha256 || same.member != file.member) {
                continue;
            }
            const QString there = QDir(Folder(other.id)).filePath(file.name);
            if (QFileInfo(there).isFile() && Installed(other.id) && QFile::copy(there, out)) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

qint64 Engine::Size() const {
    qint64 size = 0;
    for (const File& file : files) {
        size += file.size;
    }
    return size;
}

QList<Engine> List() {
    QFile file(QStringLiteral(":/ocr/engines.json"));
    QList<Engine> out;
    if (!file.open(QIODevice::ReadOnly)) {
        return out;
    }
    const QString platform = Platform();
    for (const QJsonValue& value : QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("engines")).toArray()) {
        const QJsonObject item = value.toObject();
        Engine engine{item.value(QStringLiteral("id")).toString(), item.value(QStringLiteral("name")).toString(),
                      item.value(QStringLiteral("version")).toString(), item.value(QStringLiteral("license")).toString(),
                      item.value(QStringLiteral("home")).toString(), item.value(QStringLiteral("needs")).toString(), {}};
        bool runtime = false;
        for (const QJsonValue& entry : item.value(QStringLiteral("files")).toArray()) {
            const QJsonObject one = entry.toObject();
            const QString only = one.value(QStringLiteral("platform")).toString();
            if (!only.isEmpty() && only != platform) {
                continue;
            }
            runtime = runtime || !only.isEmpty();
            engine.files.append({one.value(QStringLiteral("name")).toString(), one.value(QStringLiteral("url")).toString(),
                                 one.value(QStringLiteral("sha256")).toString().toLower(), one.value(QStringLiteral("member")).toString(),
                                 one.value(QStringLiteral("unpack")).toString(), one.value(QStringLiteral("size")).toInteger()});
        }
        // An engine with no runtime for this system is not offered here; one that reads with
        // another is offered where that one is.
        if (!engine.id.isEmpty() && (runtime || !engine.needs.isEmpty())) {
            out.append(engine);
        }
    }
    QList<Engine> offered;
    for (const Engine& engine : out) {
        if (engine.needs.isEmpty() || Find(out, engine.needs)) {
            offered.append(engine);
        }
    }
    return offered;
}

const Engine* Find(const QList<Engine>& engines, const QString& id) {
    for (const Engine& engine : engines) {
        if (engine.id == id) {
            return &engine;
        }
    }
    return nullptr;
}

QString Folder(const QString& id) {
    const char* own = id == MeikiOcr ? "READER_OCR_ENGINE_DIR" : id == Vocr ? "READER_OCR_VOCR_DIR" : nullptr;
    if (own) {
        if (const QString folder = qEnvironmentVariable(own); !folder.isEmpty()) {
            return QDir::cleanPath(folder);
        }
    }
    return SharedFolder() + QStringLiteral("/program/ocr/") + id;
}

QString Chosen(const QString& stored) {
    if (!stored.isEmpty()) {
        return stored;
    }
    return Installed(Vocr) && !Installed(MeikiOcr) ? Vocr : MeikiOcr;
}

bool Offered(const QString& id) {
    if (id == GoogleLens) {
        return true;
    }
    if (id == OneOcr) {
#ifdef Q_OS_WIN
        return true;
#else
        return false;
#endif
    }
    return Find(List(), id) != nullptr;
}

bool Installed(const QString& id) {
    if ((id == Vocr && !qEnvironmentVariableIsEmpty("READER_OCR_VOCR_DIR")) || (id == MeikiOcr && !qEnvironmentVariableIsEmpty("READER_OCR_ENGINE_DIR"))) {
        return QFileInfo(Folder(id)).isDir();
    }
    if (id == GoogleLens) {
        return true;
    }
    if (id == OneOcr) {
        const QDir folder(Folder(id));
        for (const char* name : Ocr::OneOcr::Files) {
            if (!QFileInfo(folder.filePath(QString::fromLatin1(name))).isFile()) {
                return false;
            }
        }
        return !QFileInfo::exists(PendingMark(id));
    }
    const QList<Engine> engines = List();
    const Engine* engine = Find(engines, id);
    if (!engine) {
        return false;
    }
    const QDir folder(Folder(id));
    for (const File& file : engine->files) {
        if (!QFileInfo(folder.filePath(file.name)).isFile()) {
            return false;
        }
    }
    return !QFileInfo::exists(PendingMark(id));
}

QString InstalledVersion(const QString& id) {
    QFile file(QDir(Folder(id)).filePath(QString::fromLatin1(Receipt)));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("version")).toString();
}

bool Remove(const QString& id, QString* error) {
    const QString folder = Folder(id);
    if (!QFileInfo::exists(folder)) {
        QFile::remove(PendingMark(id));
        return true;
    }
    if (QDir(folder).removeRecursively()) {
        QFile::remove(PendingMark(id));
        return true;
    }
    // A runtime read with in this run is in use on Windows: the rest goes at the next start.
    QFile mark(PendingMark(id));
    if (mark.open(QIODevice::WriteOnly)) {
        mark.write("remove\n");
    }
    if (error) {
        *error = QStringLiteral("It's removed the next time Furoshiki starts.");
    }
    return false;
}

void ApplyPending() {
    QStringList ids{OneOcr};
    for (const Engine& engine : List()) {
        ids.append(engine.id);
    }
    for (const QString& id : ids) {
        if (QFileInfo::exists(PendingMark(id)) && QDir(Folder(id)).removeRecursively()) {
            QFile::remove(PendingMark(id));
        }
    }
}

bool CopyOneOcr(QString* error) {
    std::string why;
    const QString folder = Folder(OneOcr);
    QDir().mkpath(folder);
    if (!Ocr::OneOcr::CopyFromSnippingTool(QDir::toNativeSeparators(folder).toStdString(), &why)) {
        if (error) {
            *error = QString::fromStdString(why);
        }
        return false;
    }
    QFile::remove(PendingMark(OneOcr));
    return true;
}

// ---- The download ----

Download::Download(const Engine& engine_, QObject* parent) : QObject(parent), engine(engine_), net(new QNetworkAccessManager(this)) {}

Download::~Download() {
    if (reply) {
        reply->abort();
    }
}

QString Download::Part() const {
    return Folder(engine.id) + QStringLiteral(".part");
}

void Download::Start() {
    if (running) {
        return;
    }
    running = true;
    at = 0;
    done_before = 0;
    QDir(Part()).removeRecursively();
    if (!QDir().mkpath(Part())) {
        Fail(QStringLiteral("Couldn't download %1. Couldn't make the folder %2").arg(engine.name, QDir::toNativeSeparators(Part())));
        return;
    }
    // A file already in the engine's folder that is the one listed is kept, not fetched again.
    Next();
}

void Download::Cancel() {
    if (!running) {
        return;
    }
    running = false;
    if (reply) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        reply = nullptr;
    }
    QDir(Part()).removeRecursively();
    emit Finished(false, QString());
}

void Download::Fail(const QString& error) {
    running = false;
    if (reply) {
        reply->disconnect(this);
        reply->deleteLater();
        reply = nullptr;
    }
    QDir(Part()).removeRecursively();
    emit Finished(false, error);
}

void Download::Next() {
    if (!running) {
        return;
    }
    const QDir part(Part());
    while (at < engine.files.size()) {
        const File& file = engine.files[at];
        // The same file in the folder now (a download of an engine that is there already): kept.
        const QString there = QDir(Folder(engine.id)).filePath(file.name);
        if (file.member.isEmpty() && file.unpack.isEmpty() && QFileInfo(there).size() == file.size && Sha256(there) == file.sha256 &&
            QFile::copy(there, part.filePath(file.name))) {
            done_before += file.size;
            ++at;
            continue;
        }
        // The same download taken already by another engine that is whole (ONNX Runtime, which
        // meikiocr and VOCR6 both read with): copied from it.
        if (file.unpack.isEmpty() && CopyFromOther(file, part.filePath(file.name))) {
            done_before += file.size;
            ++at;
            continue;
        }
        break;
    }
    if (at >= engine.files.size()) {
        // Whole: the receipt, then the folder put in place of the one before.
        QFile receipt(part.filePath(QString::fromLatin1(Receipt)));
        if (receipt.open(QIODevice::WriteOnly)) {
            receipt.write(QJsonDocument(QJsonObject{{QStringLiteral("id"), engine.id}, {QStringLiteral("version"), engine.version}})
                              .toJson(QJsonDocument::Compact));
            receipt.close();
        }
        const QString folder = Folder(engine.id);
        const QString old = folder + QStringLiteral(".old");
        QDir(old).removeRecursively();
        if (QFileInfo::exists(folder) && !QDir().rename(folder, old)) {
            Fail(QStringLiteral("Couldn't install %1: files are in use. Restart Furoshiki and try again.")
                     .arg(engine.name));
            return;
        }
        if (!QDir().rename(Part(), folder)) {
            QDir().rename(old, folder);
            Fail(QStringLiteral("Couldn't install %1 in %2").arg(engine.name, QDir::toNativeSeparators(folder)));
            return;
        }
        QDir(old).removeRecursively();
        QFile::remove(PendingMark(engine.id));
        running = false;
        emit Progress(engine.Size(), engine.Size());
        emit Finished(true, QString());
        return;
    }
    const File file = engine.files[at];
    const QString target = part.filePath(file.member.isEmpty() && file.unpack.isEmpty() ? file.name : file.name + QStringLiteral(".zip"));
    auto* out = new QFile(target, this);
    if (!out->open(QIODevice::WriteOnly)) {
        delete out;
        Fail(QStringLiteral("Couldn't download %1. Couldn't write %2").arg(engine.name, QDir::toNativeSeparators(target)));
        return;
    }
    QNetworkRequest request{QUrl(file.url)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Furoshiki"));
    request.setTransferTimeout(60000);
    reply = net->get(request);
    auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    connect(reply, &QNetworkReply::readyRead, this, [this, out, hash] {
        const QByteArray block = reply->readAll();
        hash->addData(block);
        out->write(block);
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this, file](qint64 received, qint64) {
        emit Progress(done_before + std::min(received, file.size), engine.Size());
    });
    connect(reply, &QNetworkReply::finished, this, [this, out, hash, file, target] {
        QNetworkReply* done = reply;
        reply = nullptr;
        done->deleteLater();
        const QByteArray rest = done->readAll();
        hash->addData(rest);
        out->write(rest);
        out->close();
        out->deleteLater();
        const QString sum = QString::fromLatin1(hash->result().toHex());
        if (!running) {
            return;
        }
        if (done->error() != QNetworkReply::NoError) {
            Fail(QStringLiteral("Couldn't download %1. Check the connection and try again (%2)").arg(engine.name, done->errorString()));
            return;
        }
        if (sum != file.sha256) {
            Fail(QStringLiteral("Couldn't download %1: %2 failed verification. Try again later.").arg(engine.name, file.name));
            return;
        }
        if (!file.unpack.isEmpty()) {
            QString error;
            const bool ok = UnzipAll(target, file.unpack, Part(), error);
            QFile::remove(target);
            if (!ok || !QFileInfo(QDir(Part()).filePath(file.name)).isFile()) {
                Fail(QStringLiteral("Couldn't download %1: %2").arg(engine.name, ok ? QStringLiteral("%1 is not in the download").arg(file.name) : error));
                return;
            }
        } else if (!file.member.isEmpty()) {
            QString error;
            const bool ok = Unzip(target, file.member, QDir(Part()).filePath(file.name), error);
            QFile::remove(target);
            if (!ok) {
                Fail(QStringLiteral("Couldn't download %1: %2").arg(engine.name, error));
                return;
            }
        }
        done_before += file.size;
        ++at;
        Next();
    });
}

} // namespace Home::OcrEngines
