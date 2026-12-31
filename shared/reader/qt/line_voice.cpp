// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/qt/line_voice.h"

#include <algorithm>
#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalBlocker>
#include "reader/core/audio_tap.h"
#include "reader/desktop/media.h"
#include "reader/qt/reader_media.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi {

namespace {

constexpr int Channels = 2;
/// How often the player is asked how far it is, while a line with phrases plays.
constexpr int FollowMs = 33;
/// The mark takes a moment to glide to the next phrase: it sets out this much before the voice.
constexpr double LeadSeconds = 0.06;

[[nodiscard]] int Rate() {
    return static_cast<int>(Reader::AudioTap::SampleRate);
}

} // namespace

LineVoice::LineVoice(QObject* parent) : QObject(parent), player{std::make_unique<ClipPlayer>()} {
    worker.setMaxThreadCount(1);
    follow.setInterval(FollowMs);
    connect(&follow, &QTimer::timeout, this, &LineVoice::Follow);
    connect(player.get(), &ClipPlayer::PlayingChanged, this, [this](bool playing) {
        if (!playing) {
            End();
        }
    });
}

LineVoice::~LineVoice() {
    // The player says that it stopped as it goes, when the rest of this is gone already.
    disconnect(player.get(), nullptr, this, nullptr);
    ++request;
    worker.waitForDone();
}

void LineVoice::Press() {
    if (on) {
        Start();
        return;
    }
    if (making) {
        return;
    }
    auto& session = ReaderSession::Instance();
    MediaCapture* media = session.Media();
    const auto& current = session.Current();
    if (media == nullptr || !current) {
        emit Refused(tr("No lines read yet"));
        return;
    }
    if (!session.Settings().CaptureAudio()) {
        emit Refused(tr("Turn on Record game audio in Settings › Anki to replay lines"));
        return;
    }
    making = true;
    const int mine = ++request;
    const qint64 id = current->backlog_id;
    const QString text = current->line.text;
    media->AudioClip(
        id, current->line.audio_position, session.AudioEndFor(id),
        [this, self = QPointer<LineVoice>(this), mine, id, text](const MediaCapture::Clip& made) {
            if (!self || request != mine) {
                return;
            }
            if (!made.samples) {
                making = false;
                emit Refused(tr("No voice in this line"));
                return;
            }
            worker.start([this, mine, id, text, samples = made.samples]() mutable {
                const std::u16string_view words(reinterpret_cast<const char16_t*>(text.utf16()), static_cast<std::size_t>(text.size()));
                const std::int64_t length = Listen::LengthOfVoice(words, *samples, Channels, Rate());
                std::vector<Listen::Phrase> found = Listen::PhrasesOf(words, *samples, Channels, Rate(), length);
                if (length * Channels < static_cast<std::int64_t>(samples->size())) {
                    std::vector<qint16> part(samples->begin(), samples->begin() + length * Channels);
                    ReaderApp::PcmTools::FadeEdges(part, Channels, Rate() / 100);
                    samples = std::make_shared<const std::vector<qint16>>(std::move(part));
                }
                QMetaObject::invokeMethod(this, [this, mine, id, text, samples, found = std::move(found)] {
                    if (request != mine) {
                        return;
                    }
                    making = false;
                    if (samples->empty()) {
                        emit Refused(tr("No voice in this line"));
                        return;
                    }
                    line = id;
                    text_last = static_cast<int>(text.size()) - 1;
                    clip = samples;
                    phrases = found;
                    at = 0;
                    Start();
                }, Qt::QueuedConnection);
            });
        },
        session.AudioFloorFor(id), false, false);
}

void LineVoice::Start() {
    bool playing = false;
    {
        const QSignalBlocker quiet(player.get());
        player->Stop();
        playing = player->Play(clip);
    }
    if (!playing) {
        End();
        emit Refused(tr("Couldn't play the line: no sound device"));
        return;
    }
    if (HasPhrases()) {
        follow.start();
    }
    if (!on) {
        on = true;
        emit Began();
    } else {
        Follow();
    }
}

void LineVoice::Follow() {
    if (!HasPhrases()) {
        return;
    }
    const auto frame = static_cast<std::int64_t>(static_cast<double>(player->Position()) + LeadSeconds * Rate());
    const auto now = static_cast<int>(Listen::PhraseAt(phrases, frame));
    if (now != at) {
        at = now;
        emit SaidChanged();
    }
}

void LineVoice::End() {
    ++request;
    making = false;
    if (!on) {
        return;
    }
    on = false;
    follow.stop();
    {
        const QSignalBlocker quiet(player.get());
        player->Stop();
    }
    line = -1;
    clip.reset();
    phrases.clear();
    emit Ended();
}

std::optional<LineVoice::Lit> LineVoice::Said() const {
    if (!on) {
        return std::nullopt;
    }
    if (!HasPhrases()) {
        return Lit{line, 0, text_last};
    }
    const Listen::Phrase& phrase = phrases[static_cast<std::size_t>(at)];
    return Lit{line, phrase.first, phrase.last};
}

QString LineVoice::Describe(const QString& file) const {
    const auto seconds = [](std::int64_t frames) { return static_cast<double>(frames) / Rate(); };
    QJsonArray parts;
    for (const Listen::Phrase& phrase : phrases) {
        parts.append(QJsonObject{{QStringLiteral("first"), phrase.first},
                                 {QStringLiteral("last"), phrase.last},
                                 {QStringLiteral("from"), seconds(phrase.from)},
                                 {QStringLiteral("to"), seconds(phrase.to)}});
    }
    QJsonObject out{{QStringLiteral("on"), on},
                    {QStringLiteral("line"), line},
                    {QStringLiteral("playing"), player->IsPlaying()},
                    {QStringLiteral("position"), seconds(player->Position())},
                    {QStringLiteral("at"), at},
                    {QStringLiteral("phrases"), parts}};
    if (clip) {
        out.insert(QStringLiteral("seconds"), seconds(static_cast<std::int64_t>(clip->size()) / Channels));
    }
    if (QFile wav(file); !file.isEmpty() && clip && wav.open(QIODevice::WriteOnly)) {
        const auto bytes = static_cast<quint32>(clip->size() * sizeof(qint16));
        QDataStream head(&wav);
        head.setByteOrder(QDataStream::LittleEndian);
        head.writeRawData("RIFF", 4);
        head << quint32(36 + bytes);
        head.writeRawData("WAVEfmt ", 8);
        head << quint32(16) << quint16(1) << quint16(Channels) << quint32(Rate()) << quint32(Rate() * Channels * 2)
             << quint16(Channels * 2) << quint16(16);
        head.writeRawData("data", 4);
        head << bytes;
        wav.write(reinterpret_cast<const char*>(clip->data()), bytes);
        out.insert(QStringLiteral("file"), file);
    }
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

} // namespace ReaderUi
