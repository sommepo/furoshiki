// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "line_source.h"

#include <QClipboard>
#include <QDateTime>
#include "reader/core/audio_tap.h"
#include "reader/qt/copied_text.h"
#include <QGuiApplication>
#include <QMimeData>

namespace Home {

namespace {
qint64 AudioNow() {
    return Reader::AudioTap::Instance().IsEnabled() ? static_cast<qint64>(Reader::AudioTap::Instance().Position()) : -1;
}

ReaderApp::TextLine LineOf(const QString& text, qint64 sequence, qint64 audio) {
    ReaderApp::TextLine line;
    line.sequence = sequence;
    // Where it is in the computer's sound, as cards cut it (loopback_audio.h), from when the line began.
    line.audio_position = audio;
    line.channel = ReaderApp::ChannelDialogue();
    line.text = text;
    line.source_id = Lines::SourceId(text);
    return line;
}
} // namespace

LineSource::LineSource(QObject* parent) : ReaderUi::ReadingSource(parent) {
    settle.setSingleShot(true);
    settle.setInterval(static_cast<int>(Lines::Feed::SettleMs));
    connect(&settle, &QTimer::timeout, this, [this] {
        if (const auto out = feed.Settle(QDateTime::currentMSecsSinceEpoch())) {
            HandOver(*out);
        }
    });
    connect(&client, &WsClient::Text, this, [this](const QString& frame) { Arrived(Lines::MessageText(frame)); });
    connect(&client, &WsClient::StatusChanged, this, &LineSource::StatusChanged);
    // The clipboard says when it changes; where a system does not say so to a program that is
    // not in front, looking now and then finds it.
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &LineSource::ClipboardChanged);
    clipboard_poll.setInterval(400);
    connect(&clipboard_poll, &QTimer::timeout, this, &LineSource::ClipboardChanged);
}

ReaderUi::ReadingSource::About LineSource::Describe() const {
    return {by, by == QStringLiteral("clipboard") ? QStringLiteral("Clipboard") : QStringLiteral("Texthooker"), false};
}

bool LineSource::Start(const QString& by_, const QString& id_, const QString& title_, const QString& address, QString& error) {
    Stop();
    if (by_ == QStringLiteral("websocket")) {
        if (!client.Open(address)) {
            error = QStringLiteral("\"%1\" isn't a WebSocket address. Enter one such as ws://localhost:6677 in Settings › Integrations › Texthooker address.").arg(address);
            return false;
        }
    } else if (by_ == QStringLiteral("clipboard")) {
        // What was copied before is not this title's.
        clipboard_seen = QGuiApplication::clipboard()->text();
        clipboard_poll.start();
    } else {
        error = QStringLiteral("Couldn't read this game: its text source \"%1\" isn't recognised. Add it again.").arg(by_);
        return false;
    }
    by = by_;
    id = id_;
    title = title_;
    running = true;
    feed.Reset();
    pending_audio = -1;
    handed_audio = -1;
    emit Began(id, title);
    emit StatusChanged();
    return true;
}

void LineSource::Stop() {
    if (!running) {
        return;
    }
    // The line that waited for more of itself is a line.
    settle.stop();
    if (const auto out = feed.Settle(QDateTime::currentMSecsSinceEpoch())) {
        HandOver(*out);
    }
    running = false;
    client.Close();
    clipboard_poll.stop();
    emit Ended();
    emit StatusChanged();
}

QString LineSource::Status() const {
    if (!running) {
        return {};
    }
    return by == QStringLiteral("clipboard") ? QStringLiteral("what is copied") : client.Status();
}

QString LineSource::Said() const {
    if (!running) {
        return {};
    }
    return by == QStringLiteral("clipboard") ? QStringLiteral("Reading Japanese text copied to the clipboard") : client.Said();
}

void LineSource::Arrived(const QString& raw) {
    if (!running) {
        return;
    }
    const bool was_pending = feed.HasPending();
    const qint64 now_audio = AudioNow();
    const QList<Lines::Feed::Out> flushed = feed.Take(raw, QDateTime::currentMSecsSinceEpoch());
    for (const Lines::Feed::Out& out : flushed) {
        HandOver(out);
    }
    if (feed.HasPending()) {
        if (!was_pending || !flushed.isEmpty()) {
            pending_audio = now_audio;
        }
        settle.start();
    }
}

void LineSource::HandOver(const Lines::Feed::Out& out) {
    if (out.takes_back) {
        // It was the beginning of this line: not read twice.
        ReaderUi::ReaderSession::Instance().TakeBack(LineOf(*out.takes_back, 0, -1));
    }
    const qint64 audio = (out.takes_back && handed_audio >= 0) ? handed_audio
                                                               : (pending_audio >= 0 ? pending_audio : AudioNow());
    pending_audio = -1;
    handed_audio = audio;
    emit Line(LineOf(out.text, ++sequence, audio));
}

void LineSource::ClipboardChanged() {
    if (!running || by != QStringLiteral("clipboard")) {
        return;
    }
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    if (data != nullptr && data->hasFormat(QLatin1String(ReaderUi::CopiedFormat))) {
        return; // copied from a popup of this program, not a line of the title
    }
    const QString text = QGuiApplication::clipboard()->text();
    if (text == clipboard_seen) {
        return;
    }
    clipboard_seen = text;
    Arrived(text);
}

} // namespace Home
