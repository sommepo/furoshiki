// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "jiten_list.h"

#include <QDate>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrl>

namespace Home {

namespace {

// Named so that the log and the settings file know it for a secret (Logs::PrivateName).
const QString KeyPlace = QStringLiteral("jiten/api_key");
const QString SendPlace = QStringLiteral("jiten/send_characters");

QString Address() {
    // A test's stand-in server, on this computer only: the key goes to no other address.
    const QUrl test(qEnvironmentVariable("READER_HOME_JITEN"));
    return test.isValid() && test.host() == QStringLiteral("127.0.0.1") ? test.toString(QUrl::StripTrailingSlash) : QStringLiteral("https://api.jiten.moe");
}

} // namespace

JitenList::JitenList(QObject* parent) : QObject(parent), net(new QNetworkAccessManager(this)) {}

bool JitenList::HasKey() {
    return !QSettings().value(KeyPlace).toString().isEmpty();
}

bool JitenList::SetKey(const QString& typed) {
    const std::string key = JitenAccount::Key(typed.toStdString());
    if (key.empty()) {
        if (!typed.trimmed().isEmpty()) {
            return false;
        }
        QSettings().remove(KeyPlace);
        return true;
    }
    QSettings().setValue(KeyPlace, QString::fromStdString(key));
    return true;
}

bool JitenList::SendsCharacters() {
    return QSettings().value(SendPlace, false).toBool();
}

void JitenList::SetSendsCharacters(bool on) {
    QSettings().setValue(SendPlace, on);
}

void JitenList::Ask(const char* verb, const std::string& path, const std::string& body,
                    std::function<void(const QByteArray&, const QString& error)> done) {
    QNetworkRequest request(QUrl(Address() + QString::fromStdString(path)));
    request.setRawHeader("X-Api-Key", QSettings().value(KeyPlace).toString().toLatin1());
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Furoshiki/1"));
    // The key must not follow a redirect to another address.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    if (!body.empty()) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    }
    QNetworkReply* reply = net->sendCustomRequest(request, verb, QByteArray::fromStdString(body));
    connect(reply, &QNetworkReply::finished, this, [reply, done = std::move(done)] {
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray answer = reply->readAll();
        QString error;
        if (code == 0) {
            error = QStringLiteral("Couldn't reach Jiten. Check your connection and try again");
        } else if (code == 401 || code == 403) {
            error = QStringLiteral("Jiten didn't accept your API key. Check it in Settings › Integrations");
        } else if (code == 429) {
            error = QStringLiteral("Jiten is busy. Try again in a minute");
        } else if (code < 200 || code > 299) {
            error = QStringLiteral("Jiten returned an error (%1). Try again later").arg(code);
        }
        if (!error.isEmpty()) {
            qWarning("jiten: %d", code);
        }
        done(answer, error);
    });
}

void JitenList::Status(qint64 deck, std::function<void(std::optional<JitenAccount::Status>, const QString& error)> done) {
    Ask("GET", JitenAccount::StatusPath(deck), {}, [done = std::move(done)](const QByteArray& answer, const QString& error) {
        const auto status = error.isEmpty() ? JitenAccount::StatusIn(answer.toStdString()) : std::nullopt;
        done(status, !error.isEmpty() || status ? error : QStringLiteral("Couldn't read Jiten's response. Try again later"));
    });
}

void JitenList::SetStatus(qint64 deck, JitenAccount::Status status, JitenAccount::Status before, std::function<void(const QString& error)> done) {
    const std::string body = JitenAccount::StatusBody(status, before, QDate::currentDate().toString(Qt::ISODate).toStdString());
    if (body.empty()) {
        return;
    }
    Ask("POST", JitenAccount::SetStatusPath(deck), body, [done = std::move(done)](const QByteArray&, const QString& error) { done(error); });
}

void JitenList::SendCharacters(qint64 deck, qint64 read) {
    if (!HasKey() || !SendsCharacters() || deck <= 0 || read <= 0) {
        return;
    }
    Ask("GET", JitenAccount::EntriesPath(deck), {}, [this, deck, read](const QByteArray& answer, const QString& error) {
        const auto send = error.isEmpty() ? JitenAccount::ToSend(answer.toStdString(), read) : std::nullopt;
        if (!send) {
            return;
        }
        Ask("PUT", JitenAccount::EntryPath(deck, send->entry), JitenAccount::CharactersBody(send->count),
            [](const QByteArray&, const QString& failed) {
                if (failed.isEmpty()) {
                    qInfo("jiten: characters read sent");
                }
            });
    });
}

} // namespace Home
