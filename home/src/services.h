// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QByteArray>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>

/**
 * Companion service addresses announced by a paired save sync server (docs/pairing.md, "The
 * other services"): the study tracker, Furochibi service, playthrough guides, Files downloads, and
 * remote Anki. Addresses are stored per device in QSettings ("services/<name>"), populated from a
 * pairing link or queried from the paired save sync server so one link configures all services.
 * Dev builds only (public builds omit save sync pairing).
 *
 * Requests use the system curl binary (matching hook fetching) so HTTPS works without bundling
 * TLS libraries in Windows packages.
 */
namespace Home::Services {

/// Returns a service base URL without a trailing "/", or empty if unconfigured.
[[nodiscard]] QString Of(const QString& name);
/// Returns all configured services keyed by name.
[[nodiscard]] QMap<QString, QString> All();
/// Saves the given service URLs (keys from PairingServices); omitted entries remain unchanged.
void Keep(const QMap<QString, QString>& services);

/// Result of an HTTP request: response body bytes, or an error string on failure.
struct Answer {
    QByteArray body;
    QString error;
    [[nodiscard]] bool Ok() const {
        return error.isEmpty();
    }
};
/**
 * Sends an HTTP request to `address` (GET, or JSON POST when `body` is non-empty) and invokes
 * `done` on the caller's thread while `context` is alive. Sends `bearer` as a Bearer
 * Authorization header when non-empty. `seconds` sets the timeout.
 */
void Ask(QObject* context, const QString& address, const QByteArray& body, const QString& bearer, int seconds,
         std::function<void(const Answer&)> done);

/// Queries the paired save sync server for `path` (e.g., "/v1/stats"), trying each address in
/// order until one responds within `seconds`.
void AskSync(QObject* context, const QStringList& sync_addresses, const QString& code, const QString& path,
             std::function<void(const Answer&)> done, int seconds = 6);

/// Last device and date a game was read on another machine.
struct Elsewhere {
    QString device;
    QString day; ///< ISO date string ("YYYY-MM-DD")
};
/**
 * Parses GET /v1/stats across all devices and returns the most recent reading device per game ID,
 * excluding this installation (`own`). Records without a device name fall back to the app name.
 */
[[nodiscard]] QHash<QString, Elsewhere> ReadElsewhere(const QByteArray& stats_json, const QString& own);

/// Extracts companion service URLs from a save sync server's GET /v1/pair response.
[[nodiscard]] QMap<QString, QString> FromPairAnswer(const QByteArray& json);
/**
 * Queries the paired save sync server (trying `sync_addresses` in order with `code`) for
 * companion service URLs, stores them, and passes the count found to `done` (-1 if none answered).
 */
void AskPaired(QObject* context, const QStringList& sync_addresses, const QString& code, std::function<void(int)> done);

} // namespace Home::Services
