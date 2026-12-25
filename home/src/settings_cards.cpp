// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>
#include <QWidget>
#include "ask_card.h"
#include "play_settings.h"
#include "reader/desktop/stats.h"
#include "reader/qt/reader_session.h"
#include "settings_cards.h"
#include "../../cores/reader_core.h"

namespace Home {

namespace SettingsCards {

namespace {

const QString KeyUser = QStringLiteral(READER_CORE_SETTING_ACHIEVEMENTS_USER);
const QString KeyToken = QStringLiteral(READER_CORE_SETTING_ACHIEVEMENTS_TOKEN);
const QString KeyHardcore = QStringLiteral(READER_CORE_SETTING_ACHIEVEMENTS_HARDCORE);

/// Into all consoles' layer of program/settings.json, where a core's start reads it.
void Keep(PlaySettings& play, const QString& key, const QString& value) {
    play.Set(key, value);
    play.Save();
}

void SendPassword(QWidget* over, PlaySettings& play, const QString& user, const QString& password,
                  std::function<void(const QString&)> say, std::function<void()> changed) {
    auto* network = new QNetworkAccessManager(over);
    QNetworkRequest request(QUrl(QStringLiteral("https://retroachievements.org/dorequest.php")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Furoshiki/1"));
    // Encoded here: QUrlQuery leaves a plus sign as it is, which a form's reader takes for a space.
    const auto encoded = [](const QString& text) { return QString::fromLatin1(QUrl::toPercentEncoding(text)); };
    const QString form = QStringLiteral("r=login2&u=%1&p=%2").arg(encoded(user), encoded(password));
    say(QStringLiteral("Signing in…"));
    QNetworkReply* reply = network->post(request, form.toLatin1());
    QObject::connect(reply, &QNetworkReply::finished, over, [&play, reply, network, say, changed] {
        const QJsonObject answer = QJsonDocument::fromJson(reply->readAll()).object();
        const QString token = answer.value(QStringLiteral("Token")).toString();
        if (answer.value(QStringLiteral("Success")).toBool() && !token.isEmpty()) {
            Keep(play, KeyToken, token);
            changed();
            say(QStringLiteral("Signed in to RetroAchievements"));
        } else if (answer.isEmpty()) {
            say(QStringLiteral("Couldn't reach RetroAchievements. Check your connection and try again"));
        } else {
            say(QStringLiteral("Couldn't sign in. Check your username and password"));
        }
        reply->deleteLater();
        network->deleteLater();
    });
}

void AskPassword(QWidget* over, PlaySettings& play, const QString& user, std::function<void(const QString&)> say, std::function<void()> changed) {
    AskCard::Question ask;
    ask.title = QStringLiteral("Password for %1").arg(QuotedName(user));
    ask.field = AskCard::Field::Password;
    ask.hint = QStringLiteral("Your password isn't saved");
    ask.accept = QStringLiteral("Sign in");
    ask.check = [](const QString& typed) { return AskCard::Checked{{}, typed.isEmpty(), false}; };
    const QPointer<QWidget> on(over);
    AskCard::Open(over, ask, [on, &play, user, say = std::move(say), changed = std::move(changed)](const QString& password) {
        if (on && !password.isEmpty()) {
            SendPassword(on, play, user, password, say, changed);
        }
    });
}

} // namespace

QString RetroUser(const PlaySettings& play) {
    const QString kept = play.Raw(KeyUser);
    return kept.isEmpty() ? qEnvironmentVariable("READER_RA_USER") : kept;
}

bool RetroSignedIn(const PlaySettings& play) {
    return !play.Raw(KeyUser).isEmpty() && !play.Raw(KeyToken).isEmpty();
}

bool RetroHardcore(const PlaySettings& play) {
    const QString kept = play.Raw(KeyHardcore);
    return (kept.isEmpty() ? qEnvironmentVariable("READER_RA_HARDCORE") : kept) == QStringLiteral("1");
}

void AskRetroUser(QWidget* over, PlaySettings& play, std::function<void()> changed) {
    AskCard::Question ask;
    ask.title = QStringLiteral("RetroAchievements username");
    ask.field = AskCard::Field::Line;
    ask.text = play.Raw(KeyUser);
    AskCard::Open(over, ask, [&play, changed = std::move(changed)](const QString& typed) {
        Keep(play, KeyUser, typed.trimmed());
        changed();
    });
}

void AskRetroToken(QWidget* over, PlaySettings& play, std::function<void()> changed) {
    AskCard::Question ask;
    ask.title = QStringLiteral("RetroAchievements API token");
    ask.field = AskCard::Field::Password;
    ask.text = play.Raw(KeyToken);
    ask.hint = QStringLiteral("Signing in fills this in");
    AskCard::Open(over, ask, [&play, changed = std::move(changed)](const QString& typed) {
        Keep(play, KeyToken, typed.trimmed());
        changed();
    });
}

void SwitchRetroHardcore(PlaySettings& play) {
    Keep(play, KeyHardcore, RetroHardcore(play) ? QStringLiteral("0") : QStringLiteral("1"));
}

void SignInRetro(QWidget* over, PlaySettings& play, std::function<void(const QString&)> say, std::function<void()> changed) {
    if (const QString user = play.Raw(KeyUser); !user.isEmpty()) {
        AskPassword(over, play, user, std::move(say), std::move(changed));
        return;
    }
    const QPointer<QWidget> on(over);
    AskCard::Question ask;
    ask.title = QStringLiteral("RetroAchievements username");
    ask.field = AskCard::Field::Line;
    ask.accept = QStringLiteral("Next");
    ask.check = [](const QString& typed) { return AskCard::Checked{{}, typed.trimmed().isEmpty(), false}; };
    AskCard::Open(over, ask, [on, &play, say = std::move(say), changed = std::move(changed)](const QString& typed) {
        if (on && !typed.trimmed().isEmpty()) {
            Keep(play, KeyUser, typed.trimmed());
            changed();
            AskPassword(on, play, typed.trimmed(), say, changed);
        }
    });
}

void SignOutRetro(PlaySettings& play) {
    play.Set(KeyUser, {});
    play.Set(KeyToken, {});
    play.Save();
}

void AskTidyReading(QWidget* over, std::function<void(const QString&)> say, std::function<void()> changed) {
    const auto run = [say, changed](bool undo) {
        say(undo ? QStringLiteral("Restoring original times…") : QStringLiteral("Recalculating reading time…"));
        ReaderUi::ReaderSession::Instance().TidyReadingTime([undo, say, changed](const ReaderApp::TidyReport& report) {
            say(!undo                  ? TidyReportText(report)
                : report.sessions == 1 ? QStringLiteral("Restored original time for 1 session")
                                       : QStringLiteral("Restored original times for %1 sessions").arg(report.sessions));
            changed();
        }, undo);
    };
    AskCard::Question ask;
    ask.title = QStringLiteral("Recalculate reading time?");
    ask.body = QStringLiteral("Recalculates each session using the current idle timeout. Time can only decrease, never increase.");
    ask.accept = QStringLiteral("Recalculate");
    if (ReaderUi::ReaderSession::Instance().Database().HasTidiedTime()) {
        ask.others.append({QStringLiteral("Restore original times"), [run] { run(true); }});
    }
    AskCard::Open(over, ask, [run](const QString&) { run(false); });
}

} // namespace SettingsCards

QString TidyReportText(const ReaderApp::TidyReport& report) {
    const QLocale locale;
    const auto minutes = [&](qint64 ms) { return locale.toString(static_cast<double>(ms) / 60000.0, 'f', 0) + QStringLiteral(" min"); };
    const auto speed = [&](qint64 ms) {
        const std::optional<double> per_hour = ReaderApp::ReadingRules::CharactersPerHour(report.characters, ms);
        return per_hour ? locale.toString(static_cast<qint64>(*per_hour)) + QStringLiteral("/h") : QStringLiteral("–");
    };
    if (report.sessions == 0) {
        return QStringLiteral("No sessions to recalculate");
    }
    return QStringLiteral("%1 sessions checked, %2 shortened: %3 → %4 (%5 → %6 characters per hour)")
        .arg(report.sessions)
        .arg(report.changed)
        .arg(minutes(report.before_ms), minutes(report.after_ms), speed(report.before_ms), speed(report.after_ms));
}

} // namespace Home
