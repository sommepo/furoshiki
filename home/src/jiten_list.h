// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The user's own list on Jiten (Settings › Integrations › Jiten): a title's status set from its
// game page, and the characters read sent after a game where the user has switched that on. The
// rules are in shared/jiten; this sends the requests. Nothing is sent without a key.

#include <functional>
#include <optional>
#include <QObject>
#include <QString>
#include "jiten/jiten_account.h"

class QNetworkAccessManager;

namespace Home {

class JitenList : public QObject {
public:
    explicit JitenList(QObject* parent);

    [[nodiscard]] static bool HasKey();
    /// Keeps a key; an empty one forgets it. False for something that is no key.
    static bool SetKey(const QString& typed);
    [[nodiscard]] static bool SendsCharacters();
    static void SetSendsCharacters(bool on);

    /// The status a title has now; `error` is said when it could not be had.
    void Status(qint64 deck, std::function<void(std::optional<JitenAccount::Status>, const QString& error)> done);
    void SetStatus(qint64 deck, JitenAccount::Status status, JitenAccount::Status before, std::function<void(const QString& error)> done);
    /// The characters read so far, where the rules let them be sent (JitenAccount::ToSend). A
    /// failure is only logged: the next game sends the same total again.
    void SendCharacters(qint64 deck, qint64 read);

private:
    void Ask(const char* verb, const std::string& path, const std::string& body, std::function<void(const QByteArray&, const QString& error)> done);

    QNetworkAccessManager* net;
};

} // namespace Home
