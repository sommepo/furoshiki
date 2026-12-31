// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "saved_pages.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QLocale>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include "library.h"

namespace Home::SavedPages {
namespace {

constexpr qsizetype LongestRequest = 16 * 1024;
constexpr int RequestMs = 5000;

QByteArray Reply(const QByteArray& status, const QByteArray& page, bool head) {
    return "HTTP/1.1 " + status + "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + QByteArray::number(page.size()) +
           "\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n"
           "Cross-Origin-Resource-Policy: same-origin\r\nConnection: close\r\n\r\n" +
           (head ? QByteArray() : page);
}

QFileInfoList Logs(const QString& folder) {
    return QDir(folder).entryInfoList({QStringLiteral("*.html")}, QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Time);
}

QByteArray List(const QFileInfoList& logs, const Colours& colours) {
    QString rows;
    for (const QFileInfo& log : logs) {
        rows += QStringLiteral("<li><a href=\"%1\">%2</a><span>%3</span></li>")
                    .arg(QString::fromLatin1(QUrl::toPercentEncoding(log.fileName())), log.completeBaseName().toHtmlEscaped(),
                         QLocale().toString(log.lastModified(), QLocale::ShortFormat).toHtmlEscaped());
    }
    return QStringLiteral("<!DOCTYPE html><html lang=\"en\"><meta charset=\"utf-8\">"
                          "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>Reading logs</title><style>"
                          "body{margin:0;background:%1;color:%2;font:16px/1.5 system-ui,sans-serif}"
                          "main{max-width:44rem;margin:0 auto;padding:3rem 1.5rem}h1{font-size:1.5rem;font-weight:600;margin:0 0 1rem}"
                          "ul{list-style:none;margin:0;padding:0}li{display:flex;gap:1.5rem;align-items:baseline;border-top:1px solid %3}"
                          "a{flex:1;padding:.8rem 0;color:%2;text-decoration:none}a:hover,a:focus-visible{color:%4}span{color:%3}"
                          "</style><main><h1>Reading logs</h1>%5</main></html>")
        .arg(colours.paper, colours.ink, colours.dim, colours.accent,
             rows.isEmpty() ? QStringLiteral("<p>No reading logs yet</p>") : QStringLiteral("<ul>%1</ul>").arg(rows))
        .toUtf8();
}

class Server final : public QObject {
public:
    explicit Server(QObject* parent) : QObject(parent) {
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* socket = server.nextPendingConnection()) {
                Take(socket);
            }
        });
    }
    bool Listen() {
        return server.isListening() || server.listen(QHostAddress::LocalHost, 0);
    }
    [[nodiscard]] QUrl Address() const {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/%2/").arg(server.serverPort()).arg(key));
    }
    Colours colours;

private:
    void Take(QTcpSocket* socket) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        QTimer::singleShot(RequestMs, socket, [socket] {
            if (!socket->property("asked").toBool()) {
                socket->abort();
            }
        });
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            if (socket->property("asked").toBool()) {
                socket->readAll();
                return;
            }
            const QByteArray request = socket->peek(LongestRequest);
            if (!request.contains("\r\n\r\n")) {
                if (request.size() >= LongestRequest) {
                    socket->abort();
                }
                return;
            }
            socket->setProperty("asked", true);
            socket->readAll();
            // A log can be 80 MB: read away from the window's thread.
            QThreadPool::globalInstance()->start([to = QPointer(socket), request, key = key, port = server.serverPort(), colours = colours] {
                const QByteArray answer = Answer(request, key, port, LogFolder(), colours);
                QMetaObject::invokeMethod(qApp, [to, answer] {
                    if (to) {
                        to->write(answer);
                        to->disconnectFromHost(); // once all of it is sent
                    }
                }, Qt::QueuedConnection);
            });
        });
    }

    QTcpServer server;
    const QString key = QUuid::createUuid().toString(QUuid::Id128);
};

} // namespace

QString LogFolder() {
    static const QString folder = [] {
        const QString now = SharedFolder() + QStringLiteral("/Reading logs");
        // The folder's name before; where it cannot be renamed, both stay.
        if (const QString before = SharedFolder() + QStringLiteral("/Picture scrolls"); !QFileInfo::exists(now) && QFileInfo::exists(before)) {
            QDir().rename(before, now);
        }
        return now;
    }();
    return folder;
}

QString AudioFolder() {
    return SharedFolder() + QStringLiteral("/Condensed audio");
}

QString OpenAudioFolder() {
    return QDesktopServices::openUrl(QUrl::fromLocalFile(AudioFolder()))
               ? QString()
               : QStringLiteral("Couldn't open the folder. It is %1").arg(QDir::toNativeSeparators(AudioFolder()));
}

QByteArray Answer(const QByteArray& request, const QString& key, quint16 port, const QString& folder, const Colours& colours) {
    const QByteArray text = request.left(request.indexOf("\r\n\r\n"));
    const QList<QByteArray> lines = text.split('\n');
    const QList<QByteArray> asked = lines.first().trimmed().split(' ');
    const bool head = asked.first() == "HEAD";
    if (asked.size() != 3 || (asked.first() != "GET" && !head)) {
        return Reply("405 Method Not Allowed", {}, head);
    }
    // A page elsewhere that has its own name lead here is told apart by the name it asks for.
    QByteArray host;
    int hosts = 0;
    for (const QByteArray& line : lines.mid(1)) {
        const qsizetype colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).trimmed().toLower() == "host") {
            host = line.mid(colon + 1).trimmed().toLower();
            ++hosts;
        }
    }
    const QByteArray at = QByteArray::number(port);
    if (hosts != 1 || (host != "127.0.0.1:" + at && host != "localhost:" + at)) {
        return Reply("403 Forbidden", {}, head);
    }
    const QByteArray path = asked.at(1).left(asked.at(1).indexOf('?') < 0 ? asked.at(1).size() : asked.at(1).indexOf('?'));
    const QByteArray start = '/' + key.toLatin1() + '/';
    if (key.isEmpty() || !path.startsWith(start)) {
        return Reply("404 Not Found", {}, head);
    }
    const QFileInfoList logs = Logs(folder);
    const QString name = QUrl::fromPercentEncoding(path.mid(start.size()));
    if (name.isEmpty()) {
        return Reply("200 OK", List(logs, colours), head);
    }
    // Looked for among the folder's own files, so that no path leads out of it.
    for (const QFileInfo& log : logs) {
        if (log.fileName() == name) {
            QFile file(log.filePath());
            if (file.open(QIODevice::ReadOnly)) {
                return Reply("200 OK", file.readAll(), head);
            }
        }
    }
    return Reply("404 Not Found", {}, head);
}

bool OpenLogs(const Colours& colours) {
    static QPointer<Server> server;
    if (!server) {
        server = new Server(qApp);
    }
    server->colours = colours;
    return server->Listen() && QDesktopServices::openUrl(server->Address());
}

} // namespace Home::SavedPages
