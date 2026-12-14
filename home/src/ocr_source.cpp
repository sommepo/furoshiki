// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_source.h"
#include "ocr_local.h"

#include <QDateTime>
#include "line_feed.h"
#include "reader/core/audio_tap.h"

namespace Home {

namespace {
qint64 AudioNow() {
    return Reader::AudioTap::Instance().IsEnabled() ? static_cast<qint64>(Reader::AudioTap::Instance().Position()) : -1;
}

qint64 AudioChangeStart() {
    const qint64 now = AudioNow();
    if (now < 0) {
        return -1;
    }
    const qint64 half_tick = static_cast<qint64>(Reader::AudioTap::SampleRate) * 125 / 1000;
    return std::max<qint64>(0, now - half_tick);
}

ReaderApp::TextLine LineOf(const QString& text, qint64 sequence, qint64 audio) {
    ReaderApp::TextLine line;
    line.sequence = sequence;
    // Where it is in the computer's sound, as cards cut it (loopback_audio.h), from when the box changed.
    line.audio_position = audio;
    line.channel = ReaderApp::ChannelDialogue();
    line.text = text;
    line.source_id = Lines::SourceId(text);
    return line;
}
} // namespace

OcrSource::OcrSource(QObject* parent) : ReaderUi::ReadingSource(parent) {
    tick.setInterval(250); // four pictures a second, as every feeder of the helper sends
    connect(&tick, &QTimer::timeout, this, &OcrSource::Tick);
    connect(&client, &OcrClient::StatusChanged, this, &OcrSource::StatusChanged);
    connect(&client, &OcrClient::Chosen, this, [this](bool ok, const QString&) {
        if (running && ok) {
            client.Follow();
        }
    });
    connect(&client, &OcrClient::Line, this, [this](const OcrClient::Read& read, const QList<qint64>& replaced) {
        if (!running) {
            return;
        }
        // A line the game was still writing when it was read: the whole one comes now. Keep
        // the earliest audio position from the replaced partial line(s).
        qint64 inherited_audio = -1;
        for (const qint64 id : replaced) {
            const auto before = handed.constFind(id);
            if (before != handed.constEnd()) {
                ReaderUi::ReaderSession::Instance().TakeBack(LineOf(*before, 0, -1));
                handed.erase(before);
            }
            const auto audio_it = handed_audio.constFind(id);
            if (audio_it != handed_audio.constEnd()) {
                if (*audio_it >= 0 && (inherited_audio < 0 || *audio_it < inherited_audio)) {
                    inherited_audio = *audio_it;
                }
                handed_audio.erase(audio_it);
            }
        }
        const qint64 audio = inherited_audio >= 0 ? inherited_audio : (audio_began >= 0 ? audio_began : AudioNow());
        handed.insert(read.id, read.text);
        handed_audio.insert(read.id, audio);
        last_id = read.id;
        boxes = read.boxes;
        on_screen = true;
        audio_began = -1;
        began_seen = -1;
        gate.ResetChange();
        emit Line(LineOf(read.text, ++sequence, audio));
        emit ScreenChanged();
    });
    connect(&client, &OcrClient::OnScreen, this, [this](qint64 id) {
        const bool now = id >= 0 && id == last_id;
        if (running && now != on_screen) {
            on_screen = now;
            emit ScreenChanged();
        }
    });
}

ReaderUi::ReadingSource::About OcrSource::Describe() const {
    // No game runs in the program's own window: the lines are all there is of it here.
    return {QStringLiteral("ocr"), QStringLiteral("OCR"), false};
}

bool OcrSource::Start(const Lines::Title& title_, const Lines::Helper& helper, QString& error) {
    Stop();
    if (helper.address != Lines::BuiltInAddress && Lines::CleanHelperAddress(helper.address).isEmpty()) {
        error = QStringLiteral("OCR isn't set up yet. Choose an engine in Settings › OCR.");
        return false;
    }
    QString why;
    if (helper.address == Lines::BuiltInAddress && !LocalOcr::Ready(&why)) {
        error = why;
        return false;
    }
    if (title_.window.isEmpty() || !title_.area.isValid()) {
        error = QStringLiteral("%1 has no window or text area yet. Add it again").arg(title_.title);
        return false;
    }
    title = title_;
    watched = {title.area};
    for (const Lines::Box& box : title.more) {
        if (!box.ask) {
            watched.append(box.rect);
        }
    }
    window = Windows::Find(title.window);
    window_there = !window.title.isEmpty();
    running = true;
    sequence = 0;
    began_seen = audio_began = -1;
    gate.Reset();
    handed.clear();
    handed_audio.clear();
    last_id = -1;
    boxes.clear();
    on_screen = false;
    place = QRect();
    client.Set(helper);
    emit Began(title.id, title.title);
    // This device's pictures are the ones read there, the title the game played, its area the
    // one in use; then its lines are followed (Chosen).
    client.Choose(title.title, title.area, title.more);
    tick.start();
    emit StatusChanged();
    return true;
}

void OcrSource::Stop() {
    if (!running) {
        return;
    }
    running = false;
    tick.stop();
    client.Unfollow();
    on_screen = false;
    emit ScreenChanged();
    emit Ended();
    emit StatusChanged();
}

QString OcrSource::Status() const {
    if (!running) {
        return {};
    }
    return window_there ? client.Status() : QStringLiteral("Window \"%1\" isn't open").arg(title.window);
}

QString OcrSource::Said() const {
    if (!running) {
        return {};
    }
    return window_there ? client.Said() : QStringLiteral("Waiting for the window \"%1\" to open").arg(title.window);
}

void OcrSource::Tick() {
    // The same window while it is there; one of its title when it was opened again.
    window = Windows::Find(title.window, window.handle);
    const bool there = !window.title.isEmpty();
    if (there != window_there) {
        window_there = there;
        emit StatusChanged();
    }
    if (!there) {
        return;
    }
    const QRect now = Windows::Place(window);
    if (now != place) {
        place = now;
        emit ScreenChanged();
    }
    const QImage picture = Windows::Grab(window);
    if (!picture.isNull()) {
        // Track when the watched area first starts changing so audio timestamps do not lag
        // behind the OCR helper's stabiliser and inference latency.
        gate.Want(OcrGate::Signature(picture, watched), QDateTime::currentMSecsSinceEpoch());
        if (gate.BeganAt() >= 0 && gate.BeganAt() != began_seen) {
            began_seen = gate.BeganAt();
            audio_began = AudioChangeStart();
        }
        client.Push(picture);
    }
}

} // namespace Home
