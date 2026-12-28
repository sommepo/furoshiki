// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_source.h"
#include "ocr_local.h"

#include <QDateTime>
#include "hook_processes.h"
#include "library.h"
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

ReaderApp::TextLine LineOf(const QString& text, const QString& speaker, qint64 sequence, qint64 audio) {
    ReaderApp::TextLine line;
    line.sequence = sequence;
    // Where it is in the computer's sound, as cards cut it (loopback_audio.h), from when the box changed.
    line.audio_position = audio;
    line.channel = ReaderApp::ChannelDialogue();
    line.text = text;
    line.speaker = speaker;
    line.source_id = Lines::SourceId(text);
    return line;
}
} // namespace

OcrSource::OcrSource(QObject* parent) : ReaderUi::ReadingSource(parent) {
    tick.setInterval(250); // four pictures a second, as an OCR service's other feeders send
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
                ReaderUi::ReaderSession::Instance().TakeBack(LineOf(*before, {}, 0, -1));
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
        const qint64 audio = inherited_audio >= 0 ? inherited_audio : (audio_began >= 0 && !read.apart ? audio_began : AudioNow());
        handed.insert(read.id, read.text);
        handed_audio.insert(read.id, audio);
        last_id = read.id;
        boxes = read.boxes;
        on_screen = true;
        if (!read.apart) {
            audio_began = -1;
            began_seen = -1;
            gate.ResetChange();
        }
        emit Line(LineOf(read.text, read.speaker, ++sequence, audio));
        if (!read.apart) {
            emit Took(read.text, !replaced.isEmpty());
        }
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

bool OcrSource::Start(const Lines::Title& title_, const Lines::OcrSettings& use, QString& error) {
    Stop();
    if (use.address != Lines::BuiltInAddress && Lines::CleanServiceAddress(use.address).isEmpty()) {
        error = QStringLiteral("OCR isn't set up yet. Choose an engine in Settings › OCR.");
        return false;
    }
    QString why;
    if (use.address == Lines::BuiltInAddress && !LocalOcr::Ready(&why)) {
        error = why;
        return false;
    }
    if (title_.window.isEmpty() || !title_.area.isValid()) {
        error = QStringLiteral("%1 has no window or text area yet. Add it again").arg(title_.title);
        return false;
    }
    title = title_;
    Watch();
    window = {};
    looked.invalidate();
    Look();
    window_there = !window.title.isEmpty();
    if (!window_there) {
        qInfo("ocr: the window \"%s\" isn't open; waiting for it", qUtf8Printable(title.window));
    }
    running = true;
    ++reading;
    sequence = 0;
    began_seen = audio_began = -1;
    gate.Reset();
    handed.clear();
    handed_audio.clear();
    last_id = -1;
    boxes.clear();
    on_screen = false;
    place = QRect();
    client.Set(use);
    emit Began(title.id, title.title);
    // This device's pictures are the ones read there, the title the game played, its area the
    // one in use; then its lines are followed (Chosen).
    client.Choose(title.title, title.area, title.more);
    tick.start();
    emit StatusChanged();
    return true;
}

void OcrSource::Watch() {
    watched = {title.area};
    for (const Lines::Box& box : title.more) {
        if (!box.ask) {
            watched.append(box.rect);
        }
    }
}

void OcrSource::Change(const Lines::Title& title_, const Lines::OcrSettings& use) {
    if (!running) {
        return;
    }
    const bool other = title_.window != title.window || title_.process != title.process;
    title = title_;
    ++reading;
    Watch();
    if (other) {
        window = {};
        looked.invalidate();
        Look();
        window_there = !window.title.isEmpty();
        place = QRect();
    }
    began_seen = audio_began = -1;
    gate.Reset();
    handed.clear();
    handed_audio.clear();
    last_id = -1;
    boxes.clear();
    on_screen = false;
    emit ScreenChanged();
    client.Set(use);
    client.Choose(title.title, title.area, title.more);
    emit StatusChanged();
}

void OcrSource::SetProgram(const QString& process, const QString& path) {
    title.process = process;
    title.path = path;
}

void OcrSource::Look() {
    const Windows::Entry before = window;
    window = Windows::Find(before.title.isEmpty() ? title.window : before.title, before.handle);
    if (!window.title.isEmpty()) {
        window_certain = window_certain || window.title == title.window;
        return;
    }
    window_certain = false;
    window = Windows::Find(title.window);
    if (!window.title.isEmpty()) {
        window_certain = true;
        return;
    }
    // Listing every program costs more than finding a window: once a second while it is not there.
    if (looked.isValid() && looked.elapsed() < 1000) {
        return;
    }
    looked.start();
    if (title.process.isEmpty() && !Lines::EmulatorConsole(title.window, true).isEmpty()) {
        return; // an emulator's title begins the same whichever game it plays
    }
    const QList<Windows::Entry> all = Windows::List();
    const QList<Hooks::Program> programs = title.process.isEmpty() ? QList<Hooks::Program>() : Hooks::Programs();
    QList<Windows::Candidate> open;
    for (const Windows::Entry& one : all) {
        open.append({one.title, Hooks::ProgramOfWindow(programs, one.handle, one.title).name});
    }
    QStringList others;
    for (const Lines::Title& known : Lines::Load(SharedFolder()).titles) {
        if (known.by == QStringLiteral("ocr") && known.id != title.id && known.window != title.window) {
            others.append(known.window);
        }
    }
    if (const int at = Windows::FindRenamed(title.window, title.process, open, others); at >= 0) {
        window = all[at];
        window_certain = !title.process.isEmpty();
        qInfo("ocr: the window \"%s\" is now \"%s\" (found by %s)", qUtf8Printable(title.window), qUtf8Printable(window.title),
              title.process.isEmpty() ? "the start of its title" : qUtf8Printable(title.process));
    }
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
    Look();
    const bool there = !window.title.isEmpty();
    if (there != window_there) {
        window_there = there;
        qInfo("ocr: the window \"%s\" %s", qUtf8Printable(WindowTitle()), there ? "is open" : "isn't open; waiting for it");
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
    // Beside the window's thread: a game that hangs answers when it can, and is not asked again
    // before that.
    if (Windows::Grabbing(window)) {
        return;
    }
    Windows::GrabAside(window, this, [this, asked = reading](const QImage& got) {
        if (running && asked == reading) {
            Pictured(got);
        }
    });
}

void OcrSource::Pictured(const QImage& picture) {
    if (!picture.isNull()) {
        // Track when the watched area first starts changing so audio timestamps do not lag
        // behind OCR's stabiliser and inference latency.
        gate.Want(OcrGate::Signature(picture, watched), QDateTime::currentMSecsSinceEpoch());
        if (gate.BeganAt() >= 0 && gate.BeganAt() != began_seen) {
            began_seen = gate.BeganAt();
            audio_began = AudioChangeStart();
        }
        client.Push(picture);
    }
}

} // namespace Home
