// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Minimal plain ws:// WebSocket client for receiving text lines from an external texthooker
// server (such as ws://localhost:6677). Receives text frames and only sends the HTTP upgrade
// handshake, pong replies, and close frames. Automatically reconnects while open in case the
// server starts later or restarts. Implemented directly over QTcpSocket because Qt WebSockets
// is not bundled in this build.

#include <QByteArray>
#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

namespace Home {

class WsClient : public QObject {
    Q_OBJECT

public:
    explicit WsClient(QObject* parent = nullptr);

    /// Connects to `address` (ws://host:port/path) and retries until closed. Returns false if the URL is invalid.
    bool Open(const QString& address);
    void Close();
    [[nodiscard]] bool Connected() const {
        return upgraded;
    }
    /// Compact status string for logs and tests (e.g., "connected · ws://…", "waiting · ws://… · connection refused").
    [[nodiscard]] QString Status() const;
    /// Human-readable status sentence formatted for display in the UI.
    [[nodiscard]] QString Said() const;
    /// Delay in milliseconds before reconnecting after a connection failure.
    int retry_ms{2000};

    /// Maximum allowed message payload size in bytes; larger messages trigger a disconnect.
    static constexpr qsizetype MaxMessage = 1 << 20;

signals:
    void Text(const QString& text);
    void StatusChanged();

private:
    void Connect();
    void Dropped(const QString& why);
    void Read();
    bool ReadHandshake();
    /// Parses one WebSocket frame from the receive buffer; returns false if incomplete.
    bool ReadFrame();
    void Send(quint8 opcode, const QByteArray& payload);

    QTcpSocket socket;
    QTimer retry;
    QUrl url;
    bool wanted{};
    bool upgraded{};
    bool dropping{};
    QByteArray key;
    QByteArray buffer;
    QByteArray message; ///< Accumulated payload for a fragmented text message
    bool in_text{};
    QString last_error;
};

} // namespace Home
