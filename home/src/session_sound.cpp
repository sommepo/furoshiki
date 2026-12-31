// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "session_sound.h"

#include <memory>
#include <stdexcept>
#include <vector>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QThreadPool>
#include "backlog/backlog_export.h"
#include "backlog/session_audio.h"
#include "sound/speech_detector.h"
#include "downloads.h"
#include "saved_pages.h"
#include "reader/desktop/media.h"
#include "reader/qt/host.h"

namespace Home {

namespace {

constexpr int Rate = ReaderApp::OggOpusRate;
/// Mono, for speech with the game's sound under it.
constexpr int BitRate = 64000;

/// A line's clip as samples; none where there is no clip.
std::vector<qint16> SamplesOf(const VoicedLine& line, int& channels) {
    channels = 0;
    std::vector<qint16> pcm = ReaderApp::DecodeOggOpus(line.ogg, channels);
    if (channels <= 0) {
        pcm.clear();
    }
    return pcm;
}

std::unique_ptr<SpeechDetector> OpenDetector() {
    QFile file(QStringLiteral(":/sound/speech_detector.bin"));
    if (!file.open(QIODevice::ReadOnly)) {
        return nullptr;
    }
    const QByteArray weights = file.readAll();
    return SpeechDetector::Open({weights.constData(), static_cast<std::size_t>(weights.size())});
}

SavedVoices Save(const QString& title, QList<VoicedLine> given) {
    QElapsedTimer took;
    took.start();
    // All the files first: they go when the next game starts. A session's clips are some tens of MB.
    for (VoicedLine& line : given) {
        if (QFile file(line.file); line.ogg.isEmpty() && file.open(QIODevice::ReadOnly)) {
            line.ogg = file.readAll();
        }
    }
    const std::unique_ptr<SpeechDetector> detector = OpenDetector();
    if (!detector) {
        throw std::runtime_error("the speech detector's weights are missing");
    }
    std::vector<SessionAudio::Clip> clips;
    std::vector<std::vector<float>> chances;
    for (const VoicedLine& line : std::as_const(given)) {
        if (QCoreApplication::closingDown()) {
            return {};
        }
        int channels = 0;
        const std::vector<qint16> pcm = SamplesOf(line, channels);
        SessionAudio::Clip clip;
        chances.emplace_back();
        if (channels > 0) {
            const qint64 frames = static_cast<qint64>(pcm.size()) / channels;
            chances.back() = detector->Listen(pcm.data(), frames, channels, Rate);
            clip.seconds = static_cast<double>(frames) / Rate;
            clip.speech = SessionAudio::Speech(chances.back());
        }
        clip.morae = SessionAudio::Morae(line.text.toStdString());
        clip.said = SessionAudio::IsSaid(line.speaker.toStdString(), line.text.toStdString());
        clip.speaker = line.speaker.toStdString();
        clips.push_back(clip);
    }
    const std::vector<bool> voiced = SessionAudio::WithVoice(clips);

    ReaderApp::OggOpusWriter sound(1, BitRate);
    std::vector<SessionAudio::Line> lines;
    qint64 heard = 0, said = 0;
    const std::vector<qint16> pause(static_cast<std::size_t>(Rate) * SessionAudio::PauseMs / 1000);
    for (qsizetype i = 0; i < given.size(); ++i) {
        if (!voiced[static_cast<std::size_t>(i)]) {
            continue;
        }
        if (QCoreApplication::closingDown()) {
            return {};
        }
        int channels = 0;
        const std::vector<qint16> pcm = SamplesOf(given[i], channels);
        if (channels <= 0) {
            continue;
        }
        const qint64 frames = static_cast<qint64>(pcm.size()) / channels;
        const std::vector<qint16> samples =
            SessionAudio::Joined(pcm.data(), channels, Rate, SessionAudio::Spoken(chances[static_cast<std::size_t>(i)], frames, Rate));
        if (samples.empty()) {
            continue;
        }
        if (!lines.empty()) {
            sound.Add(pause.data(), static_cast<qint64>(pause.size()));
        }
        sound.Add(samples.data(), static_cast<qint64>(samples.size()));
        lines.push_back({given[i].speaker.toStdString(), given[i].text.toStdString(), static_cast<qint64>(samples.size())});
        heard += frames;
        said += static_cast<qint64>(samples.size());
    }
    SavedVoices saved;
    saved.lines = static_cast<int>(lines.size());
    if (lines.empty()) {
        return saved;
    }
    const QByteArray ogg = sound.Finish();
    const std::string lyrics = SessionAudio::Lyrics(title.toStdString(), lines, SessionAudio::Starts(lines, Rate), Rate);
    const QString name = QString::fromStdString(BacklogExport::FileName(title.toStdString())) + QStringLiteral(" condensed audio");
    if (!ogg.isEmpty()) {
        saved.path = SaveIn(SavedPages::AudioFolder(), name, {{QStringLiteral(".ogg"), ogg}, {QStringLiteral(".lrc"), QByteArray::fromStdString(lyrics)}});
    }
    LOG_INFO(Frontend, "[Reader] Condensed audio: {} of {} clips, {} s of {}, {} bytes in {} ms", lines.size(), given.size(), said / Rate,
             heard / Rate, ogg.size(), took.elapsed());
    return saved;
}

} // namespace

QList<VoicedLine> VoicedLinesOf(const QList<ReaderApp::BacklogEntry>& entries, const QHash<qint64, QString>& files) {
    QList<VoicedLine> lines;
    for (const ReaderApp::BacklogEntry& entry : entries) {
        if (const auto file = files.constFind(entry.id); file != files.constEnd()) {
            lines.append({entry.line.speaker, entry.line.text, *file, {}});
        }
    }
    return lines;
}

QString SavedVoicesSaid(const SavedVoices& saved) {
    return saved.lines == 0      ? QStringLiteral("No voiced lines found")
           : saved.path.isEmpty() ? QStringLiteral("Couldn't save audio")
                                  : QStringLiteral("Condensed audio saved to the Furoshiki folder");
}

void SaveVoices(QObject* owner, const QString& title, std::function<QList<VoicedLine>()> lines,
                std::function<void(const SavedVoices&)> callback) {
    SaveVoices(owner, [title, lines = std::move(lines)] { return VoicesToSave{title, lines()}; }, std::move(callback));
}

void SaveVoices(QObject* owner, std::function<VoicesToSave()> voices, std::function<void(const SavedVoices&)> callback) {
    QThreadPool::globalInstance()->start([owner = QPointer<QObject>(owner), voices = std::move(voices), callback = std::move(callback)] {
        SavedVoices saved;
        try {
            const VoicesToSave given = voices();
            saved = Save(given.title, given.lines);
        } catch (...) {
            saved.lines = 1; // there may have been voices: not saved, rather than none
        }
        if (QCoreApplication::closingDown()) {
            return;
        }
        QMetaObject::invokeMethod(qApp, [owner, callback, saved] {
            if (owner) {
                callback(saved);
            }
        }, Qt::QueuedConnection);
    });
}

} // namespace Home
