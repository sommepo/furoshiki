// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include "reader/desktop/sqlite_db.h"
#include "reader/desktop/word_audio.h"

namespace ReaderApp::WordAudio {

const char* const Missing = "ae6398b5a27bc8c0a771df6c907ade794be15518174773c58c7c7ddd17098906";

namespace {

constexpr qsizetype Smallest = 256;
constexpr qsizetype Largest = 2 * 1024 * 1024;
constexpr int TimeoutMs = 10000;

QByteArray Download(const QString& address) {
    if (!Allowed(address)) {
        return {};
    }
    QNetworkAccessManager manager;
    QNetworkRequest request{QUrl{address}};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setMaximumRedirectsAllowed(4);
    QNetworkReply* reply = manager.get(request);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(TimeoutMs);
    loop.exec();
    QByteArray out;
    if (reply->isFinished() && reply->error() == QNetworkReply::NoError &&
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) {
        out = reply->read(Largest + 1);
    } else {
        reply->abort();
    }
    reply->deleteLater();
    return out;
}

char FirstNonSpace(const QByteArray& bytes) {
    qsizetype i = (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
                   static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF)
                      ? 3
                      : 0;
    while (i < bytes.size() && (bytes[i] == ' ' || bytes[i] == '\t' || bytes[i] == '\r' || bytes[i] == '\n')) {
        ++i;
    }
    return i < bytes.size() ? bytes[i] : '\0';
}

} // namespace

QString Address(const QString& expression, const QString& reading) {
    const QString kana = reading.isEmpty() ? expression : reading;
    const QString written = expression == kana ? QString() : expression;
    QUrlQuery query;
    if (!written.isEmpty()) {
        query.addQueryItem(QStringLiteral("kanji"),
                           QString::fromLatin1(QUrl::toPercentEncoding(written)));
    }
    if (!kana.isEmpty()) {
        query.addQueryItem(QStringLiteral("kana"),
                           QString::fromLatin1(QUrl::toPercentEncoding(kana)));
    }
    return QStringLiteral("https://assets.languagepod101.com/dictionary/japanese/audiomp3.php?") +
           query.toString(QUrl::FullyEncoded);
}

QString FileName(const QString& expression, const QString& reading) {
    QByteArray key = expression.toUtf8();
    key.append('\0');
    key.append(reading.toUtf8());
    const QByteArray digest = QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex();
    return QStringLiteral("reader_word_") + QString::fromLatin1(digest.left(16)) +
           QStringLiteral(".mp3");
}

bool IsRecording(const QByteArray& bytes) {
    if (bytes.size() < Smallest || bytes.size() > Largest) {
        return false;
    }
    const char head = FirstNonSpace(bytes);
    if (head == '<' || head == '{') {
        return false;
    }
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() !=
           QByteArray{Missing};
}

QStringList SourcesOf(const QString& setting, const QString& local) {
    QStringList out = SourcesOf(setting);
    if (!local.trimmed().isEmpty()) {
        out.prepend(QStringLiteral("local:") + local.trimmed());
    }
    return out;
}

qint64 LocalCount(const QString& path) {
    if (path.isEmpty() || !QFileInfo(path).isFile()) {
        return -1;
    }
    try {
        SqliteDb db;
        db.OpenReadOnly(path);
        SqliteDb::Statement count(db, "SELECT COUNT(*) FROM entries");
        return count.Step() ? count.Int(0) : -1;
    } catch (...) {
        return -1;
    }
}

QByteArray FromLocal(const QString& path, const QString& expression, const QString& reading) {
    const QString term = expression.isEmpty() ? reading : expression;
    const QString kana = reading.isEmpty() ? expression : reading;
    if (term.isEmpty() || path.isEmpty() || !QFileInfo(path).isFile()) {
        return {};
    }
    try {
        SqliteDb db;
        db.OpenReadOnly(path);
        SqliteDb::Statement has(db, "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'android'");
        const bool inside = has.Step();
        // The add-on's own query (db_utils.py, execute_query): the written word, and its reading
        // where the entry has one; its sets in the order the add-on lists them by default.
        SqliteDb::Statement found(db, "SELECT source, file FROM entries WHERE expression = ?1 AND (reading IS NULL OR reading = ?2) "
                                      "ORDER BY CASE source WHEN 'nhk16' THEN 0 WHEN 'shinmeikai8' THEN 1 WHEN 'forvo' THEN 2 "
                                      "WHEN 'jpod' THEN 3 WHEN 'jpod_alternate' THEN 4 WHEN 'ozk5' THEN 5 ELSE 6 END, speaker, reading LIMIT 6");
        found.Bind(1, term).Bind(2, kana);
        const QDir folder = QFileInfo(path).absoluteDir();
        while (found.Step()) {
            const QString source = found.Text(0);
            const QString file = found.Text(1);
            QByteArray bytes;
            if (inside) {
                SqliteDb::Statement data(db, "SELECT data FROM android WHERE file = ?1 AND source = ?2 LIMIT 1");
                data.Bind(1, file).Bind(2, source);
                if (data.Step()) {
                    bytes = data.Blob(0);
                }
            } else if (!file.contains(QStringLiteral("..")) && !QDir::isAbsolutePath(file) && !source.contains(QLatin1Char('/')) &&
                       !source.contains(QLatin1Char('\\')) && !source.contains(QStringLiteral(".."))) {
                QFile one(folder.filePath(source + QStringLiteral("_files/") + file));
                if (one.size() <= Largest && one.open(QIODevice::ReadOnly)) {
                    bytes = one.readAll();
                }
            }
            if (IsRecording(bytes)) {
                return bytes;
            }
        }
    } catch (...) {
    }
    return {};
}

QStringList SourcesOf(const QString& setting) {
    QStringList out;
    for (const QString& line : setting.split(QLatin1Char('\n'))) {
        const QString one = line.trimmed();
        if (!one.isEmpty() && !one.startsWith(QLatin1Char('#'))) {
            out.append(one);
        }
    }
    return out.isEmpty() ? QStringList{QStringLiteral("jpod")} : out;
}

bool Allowed(const QString& address) {
    if (address.startsWith(QStringLiteral("https://"))) {
        return true;
    }
    if (!address.startsWith(QStringLiteral("http://"))) {
        return false;
    }
    const QString host = address.mid(7).section(QLatin1Char('/'), 0, 0).section(QLatin1Char(':'), 0, 0);
    static const QRegularExpression private_b(QStringLiteral("^172\\.(1[6-9]|2\\d|3[01])\\."));
    return host == QStringLiteral("localhost") || host.startsWith(QStringLiteral("127.")) ||
           host.startsWith(QStringLiteral("10.")) || host.startsWith(QStringLiteral("192.168.")) ||
           host.endsWith(QStringLiteral(".local")) || private_b.match(host).hasMatch();
}

QString AddressOf(const QString& source, const QString& expression, const QString& reading) {
    if (source == QStringLiteral("jpod")) {
        return Address(expression, reading);
    }
    if (!Allowed(source)) {
        return {};
    }
    QString out = source;
    out.replace(QStringLiteral("{term}"),
                QString::fromLatin1(QUrl::toPercentEncoding(expression.isEmpty() ? reading : expression)));
    out.replace(QStringLiteral("{reading}"),
                QString::fromLatin1(QUrl::toPercentEncoding(reading.isEmpty() ? expression : reading)));
    return out;
}

QString TypeOf(const QByteArray& bytes) {
    if (bytes.startsWith("Og")) {
        return QStringLiteral("audio/ogg");
    }
    if (bytes.startsWith("RI")) {
        return QStringLiteral("audio/wav");
    }
    if (bytes.size() > 8 && bytes.mid(4, 2) == "ft") {
        return QStringLiteral("audio/mp4");
    }
    return QStringLiteral("audio/mpeg");
}

namespace {
/// Where a recording fetched from `source` is kept in `cache_folder`: the source is part of the
/// name, so that one fetched from another source is not taken for it.
QString CacheFile(const QString& cache_folder, const QString& source, const QString& expression,
                  const QString& reading) {
    const QByteArray of_source = QCryptographicHash::hash(source.toUtf8(), QCryptographicHash::Sha256).toHex().left(8);
    return cache_folder + QLatin1Char('/') + QString::fromLatin1(of_source) + QLatin1Char('-') +
           FileName(expression, reading);
}
} // namespace

QByteArray Recording(const QString& expression, const QString& reading, const QStringList& sources,
                     const QString& cache_folder, const Fetcher& fetcher) {
    if (expression.trimmed().isEmpty() && reading.trimmed().isEmpty()) {
        return {};
    }
    const auto get = [&](const QString& address) -> QByteArray {
        try {
            return fetcher ? fetcher(address) : Download(address);
        } catch (...) {
            return {};
        }
    };
    const auto kept_for = [&](const QString& source) {
        return cache_folder.isEmpty() ? QString() : CacheFile(cache_folder, source, expression, reading);
    };
    // First what can be had without the network, in the sources' order: a local file answers
    // before anything kept from the network when it is listed first, and what was kept from one
    // source is not used for another. A local file listed after a network source waits for that
    // source to be asked.
    bool network_before = false;
    for (const QString& source : sources) {
        if (source.startsWith(QStringLiteral("local:"))) {
            if (!network_before) {
                QByteArray bytes = FromLocal(source.mid(6), expression, reading);
                if (!bytes.isEmpty()) {
                    return bytes;
                }
            }
            continue;
        }
        if (AddressOf(source, expression, reading).isEmpty()) {
            continue;
        }
        network_before = true;
        const QString kept = kept_for(source);
        if (kept.isEmpty()) {
            continue;
        }
        QFile file(kept);
        if (file.size() >= Smallest && file.open(QIODevice::ReadOnly)) {
            const QByteArray bytes = file.readAll();
            file.close();
            file.open(QIODevice::ReadWrite);
            file.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
            return bytes;
        }
    }
    // Then every source in its order, the network asked.
    for (const QString& source : sources) {
        if (source.startsWith(QStringLiteral("local:"))) {
            // On this computer already: nothing is kept in the cache for it.
            QByteArray bytes = FromLocal(source.mid(6), expression, reading);
            if (!bytes.isEmpty()) {
                return bytes;
            }
            continue;
        }
        const QString address = AddressOf(source, expression, reading);
        if (address.isEmpty()) {
            continue;
        }
        const QString kept = kept_for(source);
        QByteArray bytes = get(address);
        if (bytes.size() < 64 * 1024 && FirstNonSpace(bytes) == '{') {
            // A list of recordings (Yomitan's "custom JSON"): the first that can be had.
            const QByteArray json = bytes.startsWith("\xEF\xBB\xBF") ? bytes.mid(3) : bytes;
            const QJsonArray list = QJsonDocument::fromJson(json).object().value(QStringLiteral("audioSources")).toArray();
            bytes.clear();
            for (int i = 0; i < list.size() && i < 6; ++i) {
                const QString url = list.at(i).toObject().value(QStringLiteral("url")).toString();
                if (!Allowed(url)) {
                    continue;
                }
                const QByteArray one = get(url);
                if (IsRecording(one)) {
                    bytes = one;
                    break;
                }
            }
        }
        if (!IsRecording(bytes)) {
            continue;
        }
        if (!kept.isEmpty()) {
            QDir().mkpath(cache_folder);
            // In its place only when whole: a recording cut short would be played, and put on
            // cards, from then on.
            QSaveFile file(kept);
            if (file.open(QIODevice::WriteOnly)) {
                file.write(bytes);
                (void)file.commit();
            }
            // The oldest go once there are many.
            const QFileInfoList all = QDir(cache_folder).entryInfoList(QDir::Files, QDir::Time | QDir::Reversed);
            for (int i = 0; i < all.size() - 600; ++i) {
                QFile::remove(all.at(i).absoluteFilePath());
            }
        }
        return bytes;
    }
    return {};
}

QByteArray Fetch(const QString& expression, const QString& reading, const Fetcher& fetcher) {
    return Recording(expression, reading, {QStringLiteral("jpod")}, {}, fetcher);
}

} // namespace ReaderApp::WordAudio
