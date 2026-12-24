// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrl>
#include "cores/core_index.h"
#include "release_notice.h"

namespace Home::ReleaseNotice {

namespace {

const QString Latest = QStringLiteral("https://api.github.com/repos/sommepo/furoshiki/releases/latest");
const QString Pages = QStringLiteral("https://github.com/sommepo/furoshiki/releases/");
constexpr qint64 HourMs = 60LL * 60 * 1000;
constexpr qint64 DayMs = 24 * HourMs;

} // namespace

Release Read(const QByteArray& json, const QString& package) {
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (root.value(QStringLiteral("draft")).toBool() || root.value(QStringLiteral("prerelease")).toBool()) {
        return {};
    }
    QString version = root.value(QStringLiteral("tag_name")).toString().trimmed();
    if (!version.startsWith(QLatin1Char('v'))) {
        return {};
    }
    version.remove(0, 1);
    // An address that is not the project's own is never opened.
    const QString page = root.value(QStringLiteral("html_url")).toString();
    if (!page.startsWith(Pages)) {
        return {};
    }
    for (const QJsonValue& asset : root.value(QStringLiteral("assets")).toArray()) {
        if (asset.toObject().value(QStringLiteral("name")).toString().endsWith(package)) {
            return {version, page};
        }
    }
    return {};
}

QString Package() {
#if defined(_WIN32)
    return QStringLiteral("-windows.zip");
#else
    return QStringLiteral("-linux.tar.gz");
#endif
}

bool Due(qint64 now, qint64 checked, qint64 tried) {
    return (now - checked >= DayMs || now < checked) && (now - tried >= HourMs || now < tried);
}

bool IsRelease() {
    // A build without a version counts as newer than every release.
    return ::Cores::NewerVersion("99999.0.0", FUROSHIKI_VERSION);
}

Release Newer() {
    const QSettings settings;
    const Release found{settings.value(QStringLiteral("release/version")).toString(), settings.value(QStringLiteral("release/page")).toString()};
    return ::Cores::NewerVersion(found.version.toStdString(), FUROSHIKI_VERSION) ? found : Release{};
}

bool TellOnce(const Release& release) {
    QSettings settings;
    if (settings.value(QStringLiteral("release/told")).toString() == release.version) {
        return false;
    }
    settings.setValue(QStringLiteral("release/told"), release.version);
    return true;
}

void Check(QObject* context, bool only_if_due, std::function<void(const Release&, const QString&)> done) {
    QSettings settings;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (only_if_due && !Due(now, settings.value(QStringLiteral("release/checked"), 0).toLongLong(),
                            settings.value(QStringLiteral("release/tried"), 0).toLongLong())) {
        return;
    }
    settings.setValue(QStringLiteral("release/tried"), now);
    auto* const net = new QNetworkAccessManager(context);
    QNetworkRequest request{QUrl(Latest)};
    request.setTransferTimeout(15000);
    request.setRawHeader("User-Agent", "Furoshiki");
    request.setRawHeader("Accept", "application/vnd.github+json");
    QNetworkReply* const reply = net->get(request);
    QObject::connect(reply, &QNetworkReply::finished, context, [net, reply, done = std::move(done)] {
        net->deleteLater(); // with its reply
        if (reply->error() != QNetworkReply::NoError) {
            qInfo("release: GitHub did not answer: %s", qPrintable(reply->errorString()));
            done({}, reply->errorString());
            return;
        }
        const Release found = Read(reply->readAll(), Package());
        QSettings kept;
        kept.setValue(QStringLiteral("release/checked"), QDateTime::currentMSecsSinceEpoch());
        kept.setValue(QStringLiteral("release/version"), found.version);
        kept.setValue(QStringLiteral("release/page"), found.page);
        done(Newer(), {});
    });
}

} // namespace Home::ReleaseNotice
