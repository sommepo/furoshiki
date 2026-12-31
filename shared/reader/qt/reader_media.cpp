// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include <QBuffer>
#include <QDateTime>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QMutexLocker>
#include <QSet>
#include <QWaitCondition>
#include <QSaveFile>
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "anki/decks.h"
#include "backlog/new_words.h"
#include "backlog/picture_scroll.h"
#include "reader/qt/host.h"
#include "reader/core/audio_tap.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/word_audio.h"
#include "reader/desktop/media.h"
#include "reader/qt/reader_dialogs.h"
#include "reader/qt/reader_games.h"
#include "reader/qt/reader_media.h"
#include "reader/qt/reader_session.h"
#include "reader/core/console.h"

namespace ReaderUi {

using ReaderApp::AnkiConnectClient;
using ReaderApp::CardContext;
using ReaderApp::Duplicates;
using ReaderApp::LookupResult;
using ReaderApp::PresentedLine;

namespace {

constexpr int LineSettleMs = 1500;
constexpr int Channels = 2;
constexpr int SilenceThreshold = 180;
/// Pre-start lookback when voice trimming is on (catches speech that started before the text settled).
constexpr int VoiceLookbackMs = 600;
constexpr int VoiceLeadPaddingMs = 200;
constexpr int VoiceTailPaddingMs = 280;
/// For how many older pictures at once it is asked whether their line has a new word.
constexpr int PicturesAskedAtOnce = 10;

qint64 Now() {
    return QDateTime::currentMSecsSinceEpoch();
}

/// What a card picture is cut to and written as, read from the settings on the caller's thread.
struct PictureChoice {
    QString format;
    QString crop;
};

PictureChoice ChoiceOf(const ReaderApp::ReaderSettings& settings) {
    return {settings.PictureFormat(), settings.PictureCrop()};
}

/// The card picture as the settings say (ReaderApp::EncodeCardPicture); empty, with the error
/// in the log, when it cannot be written at all.
QByteArray EncodePicture(const QImage& image, const PictureChoice& choice) {
    QByteArray bytes = ReaderApp::EncodeCardPicture(image, choice.format, choice.crop);
    if (bytes.isEmpty()) {
        LOG_ERROR(Frontend, "[Reader] A screenshot could not be encoded");
    }
    return bytes;
}

QString PictureExtension(const QByteArray& bytes) {
    return ReaderApp::PictureExtension(bytes);
}

} // namespace

// ---- MediaCapture ----

namespace {
constexpr QLatin1String LeftNote("/left.json");
QString LeftDirectory() {
    return CacheDirectory() + QStringLiteral("/media-left");
}
} // namespace

void MediaCapture::LeaveClips(const QByteArray& note) {
    QSaveFile out(CacheDirectory() + QStringLiteral("/media") + LeftNote);
    if (out.open(QIODevice::WriteOnly) && out.write(note) == note.size()) {
        out.commit();
    }
}

void MediaCapture::HoldLeftClips() {
    const QString media = CacheDirectory() + QStringLiteral("/media");
    if (QFile::exists(media + LeftNote)) {
        // One rename, whatever the number of clips.
        RemoveLeftClips();
        QDir().rename(media, LeftDirectory());
    }
}

std::pair<QByteArray, QHash<qint64, QString>> MediaCapture::LeftClips() {
    QFile note(LeftDirectory() + LeftNote);
    if (!note.open(QIODevice::ReadOnly)) {
        return {};
    }
    QHash<qint64, QString> files;
    for (const QFileInfo& file : QDir(LeftDirectory()).entryInfoList({QStringLiteral("line-*.ogg")}, QDir::Files)) {
        files.insert(file.completeBaseName().mid(5).toLongLong(), file.filePath());
    }
    return {note.readAll(), files};
}

void MediaCapture::RemoveLeftClips() {
    QDir(LeftDirectory()).removeRecursively();
}

namespace {

/// A kept clip read back: its file as it is, and its samples as the game's audio has them.
MediaCapture::Clip ReadClip(const QString& file) {
    MediaCapture::Clip clip;
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) {
        return clip;
    }
    clip.ogg = in.readAll();
    int channels = 0;
    std::vector<qint16> pcm = ReaderApp::DecodeOggOpus(clip.ogg, channels);
    if (channels == 1) {
        std::vector<qint16> stereo(pcm.size() * 2);
        for (std::size_t i = 0; i < pcm.size(); ++i) {
            stereo[i * 2] = stereo[i * 2 + 1] = pcm[i];
        }
        pcm = std::move(stereo);
    }
    if (pcm.empty()) {
        clip.ogg.clear();
    } else {
        clip.samples = std::make_shared<const std::vector<qint16>>(ReaderApp::PcmTools::Resample(
            pcm, Channels, ReaderApp::OggOpusRate, static_cast<int>(Reader::AudioTap::SampleRate)));
    }
    return clip;
}

} // namespace

MediaCapture::MediaCapture(ReaderApp::ReaderSettings& settings_) : settings{settings_} {
    directory =
        CacheDirectory() + QStringLiteral("/media");
    HoldLeftClips();
    QDir().mkpath(directory);
    background.setMaxThreadCount(1);
    // Screenshots of an earlier run belong to lines that can no longer be matched reliably.
    background.start([dir = directory] {
        for (const QString& name : QDir(dir).entryList(QDir::Files)) {
            QFile::remove(dir + u'/' + name);
        }
    });
}

MediaCapture::~MediaCapture() {
    Rest();
}

void MediaCapture::Rest() {
    resting = true;
    for (QTimer* timer : std::as_const(pending)) {
        timer->stop();
        delete timer;
    }
    pending.clear();
    frame_source = nullptr;
    lines_with_new_words = nullptr;
    on_clip_kept = nullptr;
    background.waitForDone();
    QMutexLocker lock(&held_mutex);
    held = {};
}

QString MediaCapture::FileFor(qint64 backlog_id) const {
    return directory + QStringLiteral("/line-%1.img").arg(backlog_id);
}

void MediaCapture::CaptureForLine(qint64 backlog_id, bool immediately) {
    if (backlog_id < 0 || settings.ScreenshotCacheLines() == 0) {
        return;
    }
    if (captured.contains(backlog_id)) {
        return;
    }
    if (QTimer* waiting = pending.take(backlog_id)) {
        waiting->stop();
        waiting->deleteLater();
    }
    if (immediately) {
        CaptureInto(backlog_id);
        return;
    }
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    pending.insert(backlog_id, timer);
    connect(timer, &QTimer::timeout, this, [this, backlog_id, timer] {
        if (pending.value(backlog_id) == timer) {
            pending.remove(backlog_id);
        }
        timer->deleteLater();
        CaptureInto(backlog_id);
    });
    timer->start(LineSettleMs);
}

void MediaCapture::CaptureInto(qint64 backlog_id) {
    if (!frame_source) {
        return;
    }
    frame_source(settings.ScreenshotMaxWidth(), [this, self = QPointer<MediaCapture>(this), backlog_id](const QImage& image) {
        // A window's picture can take its time, and come once another reading has begun.
        if (!self || resting || image.isNull() || captured.contains(backlog_id)) {
            return;
        }
        captured.append(backlog_id);
        background.start([this, backlog_id, image, file = FileFor(backlog_id), choice = ChoiceOf(settings)] {
            const QByteArray bytes = EncodePicture(image, choice);
            if (!bytes.isEmpty()) {
                // Written under another name first: a card may ask for it at any moment.
                QSaveFile out(file);
                if (out.open(QIODevice::WriteOnly)) {
                    out.write(bytes);
                    out.commit();
                }
                if (IsNewScene(image)) {
                    KeepScene(backlog_id);
                }
            }
        });
        DropPictures();
    });
}

void MediaCapture::DropPictures() {
    const qsizetype any = settings.ScreenshotCacheLines();
    if (resting || captured.size() <= any) {
        return;
    }
    QList<qint64> unknown;
    for (const qint64 id : captured.first(captured.size() - any)) {
        if (!has_new_word.contains(id)) {
            unknown.append(id);
        }
    }
    // Asked for several lines at once, and only once their pictures would go.
    if (!unknown.isEmpty() && !asking_new_words) {
        asking_new_words = unknown.size() >= PicturesAskedAtOnce;
        const auto answered = [this, unknown, self = QPointer<MediaCapture>(this)](const std::optional<QSet<qint64>>& with) {
            if (!self) {
                return;
            }
            asking_new_words = false;
            if (with) {
                for (const qint64 id : unknown) {
                    has_new_word.insert(id, with->contains(id));
                }
                DropPictures();
            }
        };
        if (!lines_with_new_words || (asking_new_words && !lines_with_new_words(unknown, answered))) {
            asking_new_words = false;
            for (const qint64 id : std::as_const(unknown)) {
                has_new_word.insert(id, false);
            }
        }
    }
    std::vector<std::optional<bool>> has;
    for (const qint64 id : std::as_const(captured)) {
        const auto known = has_new_word.constFind(id);
        has.push_back(known == has_new_word.constEnd() ? std::nullopt : std::optional(*known));
    }
    const std::vector<std::size_t> drop =
        NewWords::PicturesToDrop(has, static_cast<std::size_t>(any), static_cast<std::size_t>(std::max<qsizetype>(any, MostPictures)));
    QList<qint64> gone;
    for (auto at = drop.rbegin(); at != drop.rend(); ++at) {
        const qint64 id = captured.takeAt(static_cast<qsizetype>(*at));
        has_new_word.remove(id);
        gone.append(id);
    }
    if (!gone.isEmpty()) {
        background.start([this, gone] {
            for (const qint64 old : gone) {
                Evict(old);
            }
        });
    }
}

bool MediaCapture::IsNewScene(const QImage& image) {
    constexpr int Side = PictureScroll::Side;
    // The scenes before the last as well: a talk that cuts between two places is one scene each.
    constexpr qsizetype Compared = 4;
    const QImage top = image.copy(0, 0, image.width(), std::max(1, image.height() * 2 / 3))
                           .scaled(Side, Side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_RGB888);
    QByteArray small;
    for (int row = 0; row < top.height(); ++row) {
        small.append(reinterpret_cast<const char*>(top.constScanLine(row)), Side * 3);
    }
    const auto view = [](const QByteArray& bytes) { return std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())); };
    if (!PictureScroll::OtherScene(view(small), {}) ||
        std::ranges::any_of(last_scenes, [&](const QByteArray& one) { return !PictureScroll::OtherScene(view(small), view(one)); })) {
        return false;
    }
    last_scenes.append(small);
    if (last_scenes.size() > Compared) {
        last_scenes.removeFirst();
    }
    return true;
}

void MediaCapture::KeepScene(qint64 backlog_id) {
    qint64 dropped = -1;
    {
        QMutexLocker lock(&scenes_mutex);
        scenes.append(backlog_id);
        if (scenes.size() > KeptScenes) {
            dropped = scenes.takeFirst();
        }
    }
    if (dropped >= 0 && outlived.remove(dropped)) {
        QFile::remove(FileFor(dropped));
    }
}

void MediaCapture::Evict(qint64 backlog_id) {
    {
        QMutexLocker lock(&scenes_mutex);
        if (scenes.contains(backlog_id)) {
            outlived.insert(backlog_id);
            return;
        }
    }
    QFile::remove(FileFor(backlog_id));
}

MediaCapture::Kept MediaCapture::KeptFiles() const {
    Kept out;
    for (const qint64 id : kept_clips) {
        out.voices.insert(id, ClipFileFor(id));
    }
    QMutexLocker lock(&scenes_mutex);
    for (const qint64 id : scenes) {
        out.scenes.insert(id, FileFor(id));
    }
    return out;
}

QByteArray MediaCapture::ScreenshotFor(qint64 backlog_id) const {
    if (!captured.contains(backlog_id)) {
        return {};
    }
    QFile file(FileFor(backlog_id));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

void MediaCapture::CaptureNow(std::function<void(const QByteArray&)> callback) {
    if (!frame_source) {
        callback({});
        return;
    }
    frame_source(settings.ScreenshotMaxWidth(),
                 [this, self = QPointer<MediaCapture>(this), callback = std::move(callback)](const QImage& image) {
                     if (!self) {
                         return;
                     }
                     if (image.isNull()) {
                         callback({});
                         return;
                     }
                     background.start([this, image, callback, choice = ChoiceOf(settings)] {
                         const QByteArray bytes = EncodePicture(image, choice);
                         QMetaObject::invokeMethod(this, [callback, bytes] { callback(bytes); },
                                                   Qt::QueuedConnection);
                     });
                 });
}

qint64 MediaCapture::ClipStart(qint64 start, std::optional<qint64> floor) const {
    const qint64 rate = Reader::AudioTap::SampleRate;
    if (settings.AudioLeadMs() > 0) {
        const qint64 lead = static_cast<qint64>(settings.AudioLeadMs()) * rate / 1000;
        return std::max<qint64>(start - lead, 0);
    }
    if (settings.AudioVoiceTrim()) {
        const qint64 lookback = static_cast<qint64>(VoiceLookbackMs) * rate / 1000;
        const qint64 earliest = floor ? std::clamp<qint64>(*floor, 0, start) : 0;
        return std::max<qint64>(start - lookback, earliest);
    }
    return std::max<qint64>(start, 0);
}

void MediaCapture::KeepAudioOf(qint64 backlog_id, qint64 start) {
    if (!settings.CaptureAudio() || start < 0 || backlog_id < 0 || holding == backlog_id) {
        return;
    }
    const qint64 rate = Reader::AudioTap::SampleRate;
    const qint64 from = ClipStart(start);
    const qint64 to = start + settings.AudioClipMaxSeconds() * rate;
    if (static_cast<qint64>(Reader::AudioTap::Instance().Position()) < to) {
        return;
    }
    holding = backlog_id;
    background.start([this, backlog_id, from, to] {
        u64 actual = 0;
        std::vector<s16> samples = Reader::AudioTap::Instance().Read(
            static_cast<u64>(from), static_cast<u64>(to), actual);
        if (!samples.empty() && static_cast<qint64>(actual) == from) {
            QMutexLocker lock(&held_mutex);
            held = Held{backlog_id, from, std::move(samples)};
        }
    });
}

void MediaCapture::AudioClip(qint64 backlog_id, qint64 start, std::optional<qint64> end,
                             std::function<void(const Clip&)> callback,
                             std::optional<qint64> floor, bool single_utterance, bool encode) {
    if (single_utterance && settings.CaptureAudio() && kept_clips.contains(backlog_id)) {
        // The line's clip was kept as it gave way to the next: read it back (after any write
        // of it, as the pool has one thread) rather than from a history that has moved on.
        background.start([this, file = ClipFileFor(backlog_id), callback = std::move(callback)] {
            const Clip clip = ReadClip(file);
            QMetaObject::invokeMethod(this, [callback, clip] { callback(clip); },
                                      Qt::QueuedConnection);
        });
        return;
    }
    if (!settings.CaptureAudio() || start < 0) {
        LOG_INFO(Frontend, "[Reader] No clip of line {}: {}", backlog_id,
                 settings.CaptureAudio() ? "it has no place in the audio history" : "game audio is not recorded");
        callback({});
        return;
    }
    const qint64 rate = Reader::AudioTap::SampleRate;
    const qint64 from = ClipStart(start, floor);
    const qint64 anchor = std::max<qint64>(start - from, 0);
    const qint64 limit = start + settings.AudioClipMaxSeconds() * rate;
    const bool bounded_end = end.has_value();
    const qint64 wanted_end = end.value_or(static_cast<qint64>(Reader::AudioTap::Instance().Position()));
    const qint64 to = std::min(wanted_end, limit);
    const bool over = wanted_end > limit;
    const bool voice = settings.AudioVoiceTrim();
    const bool trim_start = settings.AudioLeadMs() == 0;
    background.start([this, backlog_id, from, to, over, anchor, rate, voice, trim_start, bounded_end,
                      single_utterance, encode, callback = std::move(callback)] {
        Clip clip;
        u64 actual = 0;
        std::vector<s16> samples;
        if (to > from) {
            samples = Reader::AudioTap::Instance().Read(static_cast<u64>(from),
                                                        static_cast<u64>(to), actual);
        }
        if (samples.empty() || static_cast<qint64>(actual) > from) {
            // The history has moved past the start of the line: use what was kept.
            QMutexLocker lock(&held_mutex);
            if (held.backlog_id == backlog_id && from >= held.from) {
                const qint64 skip = (from - held.from) * Channels;
                const qint64 avail = static_cast<qint64>(held.samples.size()) - skip;
                const qint64 wanted = std::clamp<qint64>(
                    (to - from) * Channels, 0, std::max<qint64>(avail, 0));
                if (wanted > 0) {
                    samples.assign(held.samples.begin() + skip,
                                   held.samples.begin() + skip + wanted);
                } else {
                    samples.clear();
                }
            } else {
                samples.clear();
            }
        }
        const std::size_t shortest = static_cast<std::size_t>(rate / 5 * Channels);
        if (samples.size() < shortest) {
            LOG_INFO(Frontend, "[Reader] No clip of line {}: {} s of it in the audio history ({} to {}, now {})",
                     backlog_id, static_cast<double>(samples.size()) / Channels / static_cast<double>(rate), from, to,
                     Reader::AudioTap::Instance().Position());
        }
        if (samples.size() >= shortest) {
            // Trim to spoken audio (preserving any configured lead-in while still trimming the
            // tail to speech), or trim trailing silence only when voice trim is disabled.
            ReaderApp::VoiceTrimOptions opts;
            opts.threshold = SilenceThreshold;
            opts.lead_padding_ms = VoiceLeadPaddingMs;
            opts.tail_padding_ms = VoiceTailPaddingMs;
            opts.anchor_frame = anchor;
            opts.trim_start = trim_start;
            opts.trim_end = true;
            opts.bounded_end = bounded_end;
            opts.single_utterance = single_utterance;
            qint64 first_frame = 0;
            std::vector<s16> trimmed =
                voice ? ReaderApp::PcmTools::TrimToVoice(samples, Channels,
                                                         static_cast<int>(rate), opts, &first_frame)
                      : ReaderApp::PcmTools::TrimTrailingSilence(
                            samples, Channels, SilenceThreshold,
                            static_cast<int>(rate * VoiceTailPaddingMs / 1000));
            clip.whole = voice && !over &&
                         first_frame * Channels + static_cast<qint64>(trimmed.size()) < static_cast<qint64>(samples.size());
            clip.cut = over && first_frame * Channels + static_cast<qint64>(trimmed.size()) >= static_cast<qint64>(samples.size());
            if (trimmed.size() >= shortest) {
                ReaderApp::PcmTools::FadeEdges(trimmed, Channels, static_cast<int>(rate / 100));
                if (encode) {
                    clip.ogg = ReaderApp::EncodeOggOpusAt(trimmed, Channels, static_cast<int>(rate));
                }
                LOG_INFO(Frontend, "[Reader] Audio clip: {:.1f} s, {} bytes",
                         static_cast<double>(trimmed.size()) / Channels / static_cast<double>(rate),
                         clip.ogg.size());
                if (!encode || !clip.ogg.isEmpty()) {
                    clip.samples =
                        std::make_shared<const std::vector<qint16>>(std::move(trimmed));
                }
            } else {
                LOG_INFO(Frontend, "[Reader] No clip of line {}: {:.1f} s of it, silent once trimmed{}",
                         backlog_id, static_cast<double>(samples.size()) / Channels / static_cast<double>(rate),
                         voice ? " to a voice" : "");
            }
        }
        QMetaObject::invokeMethod(this, [callback, clip] { callback(clip); },
                                  Qt::QueuedConnection);
    });
}

void MediaCapture::JoinedClip(const QList<qint64>& ids, std::function<void(const Clip&)> callback) {
    QStringList files;
    for (const qint64 id : ids) {
        if (kept_clips.contains(id)) {
            files.append(ClipFileFor(id));
        }
    }
    const auto rate = static_cast<int>(Reader::AudioTap::SampleRate);
    const std::size_t most = static_cast<std::size_t>(settings.AudioClipMaxSeconds()) * rate * Channels;
    background.start([this, files, rate, most, callback = std::move(callback)] {
        Clip joined;
        std::vector<s16> samples;
        for (const QString& file : files) {
            if (const Clip clip = ReadClip(file); clip.samples) {
                samples.insert(samples.end(), clip.samples->begin(), clip.samples->end());
            }
            if (samples.size() > most) {
                joined.cut = true;
                break;
            }
        }
        if (!samples.empty()) {
            joined.ogg = joined.cut ? QByteArray() : ReaderApp::EncodeOggOpusAt(samples, Channels, rate);
            joined.samples = std::make_shared<const std::vector<qint16>>(std::move(samples));
        }
        QMetaObject::invokeMethod(this, [callback, joined] { callback(joined); }, Qt::QueuedConnection);
    });
}

QString MediaCapture::ClipFileFor(qint64 backlog_id) const {
    return directory + QStringLiteral("/line-%1.ogg").arg(backlog_id);
}

QHash<qint64, QString> MediaCapture::KeptClipFiles() const {
    QHash<qint64, QString> files;
    for (const qint64 id : kept_clips) {
        files.insert(id, ClipFileFor(id));
    }
    return files;
}

void MediaCapture::KeepClip(qint64 backlog_id, qint64 start, qint64 end,
                            std::optional<qint64> floor) {
    if (!settings.CaptureAudio() || backlog_id < 0 || start < 0 || end <= start ||
        kept_clips.contains(backlog_id)) {
        return;
    }
    AudioClip(backlog_id, start, end, [this, backlog_id](const Clip& clip) {
        if (resting || clip.IsEmpty() || kept_clips.contains(backlog_id)) {
            return;
        }
        kept_clips.append(backlog_id);
        if (on_clip_kept) {
            on_clip_kept(backlog_id, clip);
        }
        QStringList evicted;
        while (kept_clips.size() > KeptClipLines) {
            evicted.append(ClipFileFor(kept_clips.takeFirst()));
        }
        background.start([file = ClipFileFor(backlog_id), ogg = clip.ogg, evicted] {
            for (const QString& old : evicted) {
                QFile::remove(old);
            }
            QSaveFile out(file);
            if (out.open(QIODevice::WriteOnly) && out.write(ogg) == ogg.size()) {
                out.commit();
            }
        });
    }, floor);
}

void MediaCapture::PlayLine(qint64 backlog_id, qint64 start, std::optional<qint64> end,
                            std::function<void(Played)> callback,
                            std::optional<qint64> floor) {
    StopPlaying();
    if (!kept_clips.contains(backlog_id) && start < 0) {
        callback(Played::NoAudio);
        return;
    }
    const bool kept = kept_clips.contains(backlog_id);
    AudioClip(backlog_id, start, end, [this, backlog_id, kept, callback](const Clip& clip) {
        if (!clip.samples) {
            LOG_INFO(Frontend, "[Reader] Replay of line {}: no audio", backlog_id);
            callback(Played::NoAudio);
            return;
        }
        if (!player) {
            player = std::make_unique<ClipPlayer>();
            connect(player.get(), &ClipPlayer::PlayingChanged, this, [this](bool playing) {
                if (!playing) {
                    emit PlayingEnded();
                }
            });
        }
        const bool played = player->Play(clip.samples);
        LOG_INFO(Frontend, "[Reader] Replay of line {}: {:.1f} s {}, {}", backlog_id,
                 static_cast<double>(clip.samples->size()) / Channels / Reader::AudioTap::SampleRate,
                 kept ? "kept" : "from the history", played ? "playing" : "no sound device");
        callback(played ? Played::Yes : Played::NoDevice);
    }, floor);
}

void MediaCapture::StopPlaying() {
    if (player) {
        player->Stop();
    }
}

bool MediaCapture::IsPlaying() const {
    return player && player->IsPlaying();
}

// ---- Miner ----

namespace {

constexpr qint64 QuietAfterFailureMs = 20000;
constexpr int QuickConnectMs = 1500;
/// How many words Anki is asked about in one request (Miner::NotInAnki).
constexpr qsizetype WordsAtOnce = 100;
constexpr int QuickReadMs = 5000;
/// How long an undo waits for a card that is still being made.
constexpr qint64 UndoWaitsMs = 20000;
/// Before a local copy of the deck exists: a cold or busy Anki gets more time than 5 s.
constexpr int FirstReadMs = 15000;
// While the copy of the deck is being read: the original AnkiConnect answers one request at a
// time, so the check waits behind a page of notes, and a slow Anki is not an absent one.
constexpr int BehindDeckReadMs = 20000;

/// Snapshot of Anki settings captured on the main thread when a card request starts.
struct Setup {
    QString problem; ///< Reason no card can be created, or empty
    bool update_existing{}; ///< Update existing Anki note for this word (ReaderSettings::AnkiUpdateExisting)
    QString url;
    QString key;
    QString deck;
    /// The deck of Anki setup, which `deck` is unless the game has one of its own.
    QString usual_deck;
    QString model;
    QMap<QString, QString> templates;
    QMap<QString, QString> styles; ///< The fields' styles, without the key field: Anki tells notes apart by it
    QStringList tags;
    Duplicates duplicates{Duplicates::RefuseInDeck};
    /// Configured word audio sources and local cache directory.
    QStringList word_sources;
    QString word_cache;
    /// Deck scope for duplicate lookup, or empty to search the entire collection.
    QString scope;
    /// First field of the note type, if recorded during setup.
    QString key_field;
    QString game_title;
    QString game_key;
    QString console;
    int context_lines{};
    /// Game reference URL for {url} and for cards routed through VN Library's media add-on.
    QString game_url;
    /// Field name requested by the VN Library media add-on at this Anki address, if any.
    QString address_field;
    /// Candidate AnkiConnect endpoints in priority order: configured addresses (space- or
    /// comma-separated), followed by any fallback remote Anki address.
    QStringList addresses;

    [[nodiscard]] bool Complete() const {
        return problem.isEmpty() && !deck.isEmpty() && !model.isEmpty() && !templates.isEmpty();
    }
};

QMutex answered_mutex;
/// The address at which Anki answered last.
QString answered;

void Answered(const QString& address) {
    QMutexLocker lock(&answered_mutex);
    answered = address;
}

/// The one of `addresses` to ask first: where Anki answered last, else the first of them.
QString Answering(const QStringList& addresses) {
    QMutexLocker lock(&answered_mutex);
    return addresses.contains(answered) ? answered : addresses.value(0);
}

/// Runs `ask` with the address of the Anki to ask: `first`, and where nothing is there, the
/// others of `addresses` in turn. An Anki that is there and slow, or that says no, is not left
/// for another. Throws what the last one tried threw.
void AskWhereAnkiAnswers(const QStringList& addresses, const QString& first,
                         const std::function<void(const QString&)>& ask) {
    QStringList order = addresses;
    order.removeAll(first);
    order.prepend(first);
    for (qsizetype i = 0; i < order.size(); ++i) {
        const bool last = i + 1 == order.size();
        try {
            ask(order.at(i));
            Answered(order.at(i));
            return;
        } catch (const ReaderApp::AnkiKeyRefused&) {
            if (last) {
                throw;
            }
        } catch (const ReaderApp::AnkiRefused&) {
            throw;
        } catch (const ReaderApp::AnkiError& error) {
            if (last || error.TimedOut()) {
                throw;
            }
        }
    }
}

/// The setup for a card of the game playing, or of `game` where a line out of the backlog is
/// another's (PresentedLine::game).
Setup Snapshot(const QString& of = {}) {
    auto& session = ReaderSession::Instance();
    const QString other = of == session.GameKey() ? QString() : of;
    const ReaderApp::ReaderSettings& settings = session.Settings();
    Setup setup;
    if (settings.AnkiTransport() != QStringLiteral("ankiconnect")) {
        setup.problem = Miner::tr("Anki cards are off. Turn them on in Anki setup");
    } else if (settings.AnkiConnectUrl().trimmed().isEmpty()) {
        setup.problem = Miner::tr("Anki isn't set up yet. Open Anki setup first");
    }
    static const QRegularExpression between(QStringLiteral("[\\s,;]+"));
    setup.addresses = settings.AnkiConnectUrl().split(between, Qt::SkipEmptyParts);
    if (const QString elsewhere = AnkiElsewhere() ? AnkiElsewhere()().trimmed() : QString();
        !elsewhere.isEmpty() && !setup.addresses.contains(elsewhere)) {
        setup.addresses.append(elsewhere);
    }
    setup.url = Answering(setup.addresses);
    setup.key = settings.AnkiConnectKey();
    const AnkiPlace own = AnkiPlaceOfGame() ? AnkiPlaceOfGame()(other) : AnkiPlace{};
    setup.usual_deck = settings.AnkiDeck();
    setup.deck = own.deck.isEmpty() || setup.usual_deck.isEmpty() ? setup.usual_deck : own.deck;
    setup.model = settings.AnkiModel();
    const QMap<QString, QString> mapping =
        ReaderApp::CardBuilder::ParseMapping(settings.AnkiFieldMap());
    for (auto it = mapping.constBegin(); it != mapping.constEnd(); ++it) {
        if (!it.value().trimmed().isEmpty()) {
            setup.templates.insert(it.key(), it.value());
        }
    }
    setup.tags = (settings.AnkiTags() + u' ' + own.tags).split(u' ', Qt::SkipEmptyParts);
    setup.tags.removeDuplicates();
    setup.word_sources = ReaderApp::WordAudio::SourcesOf(settings.WordAudioSources(), settings.WordAudioLocal());
    setup.word_cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/word-audio");
    setup.duplicates = settings.AnkiAllowDuplicates()
                           ? Duplicates::Allow
                           : settings.AnkiDuplicatesAnywhere() ? Duplicates::RefuseAnywhere
                                                               : Duplicates::RefuseInDeck;
    setup.scope = settings.AnkiDuplicatesAnywhere() ? QString()
                                                    : ReaderApp::CardBuilder::ScopeOf(setup.deck, setup.usual_deck);
    setup.update_existing = settings.AnkiUpdateExisting();
    setup.key_field = settings.AnkiKeyField(setup.model);
    setup.styles = ReaderApp::CardBuilder::ParseMapping(settings.AnkiFieldStyles());
    setup.styles.remove(setup.key_field);
    setup.game_title = session.GameTitle();
    setup.game_key = session.GameKey();
    setup.console = session.ConsoleName();
    if (!other.isEmpty()) {
        setup.game_key = other;
        setup.game_title = session.Database().GameTitle(other);
        setup.console = own.console;
    }
    setup.context_lines = settings.CardContextLines();
    setup.game_url = ReaderApp::SourceAddress::Of(setup.game_key);
    setup.address_field = settings.AnkiAddressField(setup.url);
    return setup;
}

QMutex cache_mutex;
/// First fields of note types, as Anki named them.
QHash<QString, QString> key_fields;
std::atomic<qint64> quiet_until{0};

/// A card made here, for taking it back: where it went and what was added, or its id while it
/// waits in the queue. Neither for one that brought a note up to date: what that note held before
/// is not kept, so there is nothing to take back, and no older card is taken back in its place.
struct MadeCard {
    quint64 order{}; ///< its place in the order cards and undos were asked for
    QString waiting;
    QString url;
    QString key;
    QString scope;
    ReaderApp::CardDelivery::Delivered added;

    [[nodiscard]] bool HasNote() const {
        return added.note != 0;
    }
};

/// The cards of every miner: the game's popup, the backlog and a text strip have one each.
QMutex cards_mutex;
QWaitCondition cards_changed;
quint64 asked_for{0};
/// The cards between the press and Anki's answer (or the queue), by their order, but for those
/// whose question about the audio is open.
QSet<quint64> under_way;
/// The cards made last, in their order. Undo takes the newest and forgets those before it.
QList<MadeCard> made;
constexpr qsizetype MostMade = 8;

void AddMade(const MadeCard& card) {
    QMutexLocker lock(&cards_mutex);
    const auto at = std::find_if(made.begin(), made.end(), [&](const MadeCard& one) { return one.order > card.order; });
    made.insert(at, card);
    while (made.size() > MostMade) {
        made.removeFirst();
    }
}

/// One card on its way. It counts as under way from the press until the last copy of what carries
/// it is gone, whatever became of it.
class CardOnItsWay {
public:
    CardOnItsWay() {
        QMutexLocker lock(&cards_mutex);
        order = ++asked_for;
        under_way.insert(order);
    }
    ~CardOnItsWay() {
        Pause();
    }
    CardOnItsWay(const CardOnItsWay&) = delete;
    CardOnItsWay& operator=(const CardOnItsWay&) = delete;
    /// While a question about it is open, it holds nothing up.
    void Pause() {
        QMutexLocker lock(&cards_mutex);
        under_way.remove(order);
        cards_changed.wakeAll();
    }
    void GoOn() {
        QMutexLocker lock(&cards_mutex);
        under_way.insert(order);
    }
    [[nodiscard]] quint64 Order() const {
        return order;
    }

private:
    quint64 order{};
};

ReaderApp::AnkiIndex::Source SourceOf(const Setup& setup, const QString& field);

MadeCard MadeOf(const Setup& setup, quint64 order, const ReaderApp::CardDelivery::Delivered& delivered) {
    MadeCard card;
    card.order = order;
    if (delivered.kind == ReaderApp::CardDelivery::Delivered::Kind::Added && !delivered.guessed) {
        card.url = setup.url;
        card.key = setup.key;
        card.scope = setup.scope;
        card.added = delivered;
    }
    return card;
}

/// A card that waited has left the queue: what is taken back from now on is its note.
void LeftQueue(const Setup& setup, const QString& id, const ReaderApp::CardDelivery::Delivered& delivered) {
    QMutexLocker lock(&cards_mutex);
    for (MadeCard& card : made) {
        if (!id.isEmpty() && card.waiting == id) {
            card = MadeOf(setup, card.order, delivered);
        }
    }
}

/// What the deck holds, on this computer (ReaderApp::AnkiIndex), and its file.
ReaderApp::AnkiIndex deck_index;
std::atomic<bool> index_busy{false};
/// Lookup mode's reviews threshold as last read on the main thread (ReadMinReviews), for the indexer.
std::atomic<int> review_min{0};
std::atomic<bool> index_loaded{false};

QString IndexFile() {
    return ReaderSession::DataDirectory() + QStringLiteral("/anki_index.json");
}

struct NoteKey {
    QString field;
    QString value;
};

/// The field Anki tells notes apart by (the note type's first), when it is known without
/// asking Anki.
QString FieldOf(const Setup& setup) {
    if (!setup.key_field.isEmpty()) {
        return setup.key_field;
    }
    QMutexLocker lock(&cache_mutex);
    return key_fields.value(setup.model);
}

/// What a card made from `card` would put in `field`, or nothing when the mapping leaves that
/// field empty.
std::optional<NoteKey> KeyIn(const Setup& setup, const QString& field, const CardContext& card) {
    const auto found = setup.templates.constFind(field);
    if (field.isEmpty() || found == setup.templates.constEnd()) {
        return std::nullopt;
    }
    const QString value =
        ReaderApp::CardBuilder::Build({{field, *found}}, card).value(field);
    if (value.trimmed().isEmpty()) {
        return std::nullopt;
    }
    return NoteKey{field, value};
}

/// The field, asked of Anki once for a setup saved before the field was recorded.
QString FieldOf(AnkiConnectClient& client, const Setup& setup) {
    QString field = FieldOf(setup);
    if (field.isEmpty()) {
        const QStringList fields = client.FieldNames(setup.model);
        if (fields.isEmpty()) {
            return {};
        }
        field = fields.first();
        QMutexLocker lock(&cache_mutex);
        key_fields.insert(setup.model, field);
    }
    return field;
}

/**
 * The field Anki tells notes apart by and what a card made from `card` would put in it, or
 * nothing when the mapping leaves that field empty.
 */
std::optional<NoteKey> KeyOf(AnkiConnectClient& client, const Setup& setup, const CardContext& card) {
    return KeyIn(setup, FieldOf(client, setup), card);
}

ReaderApp::AnkiIndex::Source SourceOf(const Setup& setup, const QString& field) {
    return {setup.url, setup.scope, field};
}

CardContext ContextOf(const PresentedLine& presented, const Setup& setup,
                      const std::optional<LookupResult>& word, int first, int last) {
    CardContext card;
    card.line = presented.line;
    card.game_title = setup.game_title;
    card.console = setup.console;
    card.game_url = setup.game_url;
    card.word = word;
    card.word_first = first;
    card.word_last = last;
    card.dictionary_kinds = ReaderSession::Instance().Settings().DictionaryKinds();
    card.dictionary_categories = ReaderSession::Instance().Settings().DictionaryCategories();
    const QSet<QString> markers =
        ReaderApp::CardBuilder::MarkersIn(setup.templates.values());
    card.translation = presented.line.meta.value(QStringLiteral("translation"));
    if (card.translation.isEmpty() && markers.contains(QStringLiteral("translation"))) {
        card.translation = ExplainedTranslation(presented.line.text);
    }
    const int wanted = markers.contains(QStringLiteral("context"))
                           ? setup.context_lines
                           : markers.contains(QStringLiteral("previous-sentence")) ? 1 : 0;
    const qint64 before_id =
        presented.first_backlog_id >= 0 ? presented.first_backlog_id : presented.backlog_id;
    if (wanted > 0 && before_id >= 0 && !setup.game_key.isEmpty()) {
        try {
            // A few more than wanted: choices and menus are passed over.
            for (const ReaderApp::BacklogEntry& entry : ReaderSession::Instance().Database().RecentLines(
                     setup.game_key, wanted + 4, before_id)) {
                if (card.before.size() >= wanted) {
                    break;
                }
                if (!entry.line.IsChoice() && !entry.line.IsMenu()) {
                    card.before.prepend(entry.line.text);
                }
            }
        } catch (const std::exception& error) {
            LOG_WARNING(Frontend, "[Reader] The lines before a card: {}", error.what());
        }
    }
    return card;
}

Miner::Outcome Failed(const QString& message) {
    return Miner::Outcome{Miner::Outcome::Kind::Failed, {}, message};
}

/// A refusal as the user is told it: what to change, else Anki's own text.
QString Told(const QString& said, const QString& deck, const QString& note_type) {
    const QString advice = ReaderApp::RefusalAdviceText(said, deck, note_type);
    return advice.isEmpty() ? said : advice;
}

// ---- Anki at more than one address, and cards that wait for it ----

ReaderApp::CardQueue& Queue() {
    static ReaderApp::CardQueue queue(ReaderSession::DataDirectory() + QStringLiteral("/card-queue"));
    return queue;
}

/// Where Anki answers now.
struct Reached {
    /// The first of the setup's addresses that answers, or empty.
    QString address;
    /// With no address: what to say where an Anki is there but refused the key, or empty.
    QString refused;
};

Reached Reachable(const Setup& setup) {
    Reached reached;
    for (const QString& address : setup.addresses) {
        try {
            AnkiConnectClient client(address, setup.key, 900, 4000);
            static_cast<void>(client.Version());
            Answered(address);
            return {address, {}};
        } catch (const ReaderApp::AnkiKeyRefused& error) {
            reached.refused = Miner::tr("%1. Check it in Anki setup").arg(error.Message());
        } catch (const std::exception&) {
            // The next one.
        }
    }
    return reached;
}

/// The card as it is sent: its fields as built, with the names its files are to get in Anki.
/// The same job goes to Anki at once or waits in the queue.
ReaderApp::CardJob JobOf(const Setup& setup, CardContext card, const QByteArray& picture, const QByteArray& clip) {
    const QString stamp = QString::number(Now());
    const QString prefix = QString::fromLatin1(Reader::ConsoleTraits::MediaPrefix);
    ReaderApp::CardJob job;
    job.deck = setup.deck;
    job.model = setup.model;
    job.tags = ReaderApp::CardBuilder::Tags(setup.tags, card);
    job.duplicates = setup.duplicates;
    job.update_existing = setup.update_existing;
    job.scope = setup.scope;
    job.key_field = FieldOf(setup);
    job.templates = setup.templates;
    job.game_url = setup.game_url;
    job.game_title = setup.game_title;
    if (!picture.isEmpty()) {
        job.picture = prefix + QStringLiteral("%1.%2").arg(stamp, PictureExtension(picture));
        card.screenshot_name = job.picture;
    }
    if (!clip.isEmpty()) {
        job.clip = prefix + QStringLiteral("%1.ogg").arg(stamp);
        card.audio_name = job.clip;
    }
    if (card.word && ReaderApp::CardBuilder::NeedsWordAudio(setup.templates.values())) {
        job.word_expression = card.word->expression;
        job.word_reading = card.word->reading;
        job.word_audio = ReaderApp::WordAudio::FileName(job.word_expression, job.word_reading);
        card.word_audio_name = job.word_audio;
    }
    job.fields = ReaderApp::CardBuilder::Build(setup.templates, card, setup.styles);
    return job;
}

ReaderApp::CardDelivery::Options OptionsOf(const Setup& setup) {
    ReaderApp::CardDelivery::Options options;
    options.word_sources = setup.word_sources;
    options.word_cache = setup.word_cache;
    options.address_field = setup.address_field;
    return options;
}

/// What this computer's copy of the deck learns from a card that Anki took.
void Learn(const Setup& setup, const ReaderApp::CardJob& job, const ReaderApp::CardDelivery::Delivered& delivered) {
    using Kind = ReaderApp::CardDelivery::Delivered::Kind;
    if (delivered.key_field.isEmpty() || job.scope != setup.scope) {
        return;
    }
    const ReaderApp::AnkiIndex::Source source = SourceOf(setup, delivered.key_field);
    if (delivered.kind == Kind::Added) {
        deck_index.Add(source, delivered.key_value, delivered.note);
    } else {
        deck_index.Learn(source, delivered.key_value, delivered.existing);
    }
}

/// Sends the cards that wait to the Anki at `setup.url`, oldest first. Stops when Anki stops
/// answering. A card Anki refuses stays in the queue until the user retries or discards it.
void Flush(const Setup& setup) {
    if (Queue().Count() == 0) {
        return;
    }
    AnkiConnectClient client(setup.url, setup.key);
    Queue().Flush(client, OptionsOf(setup),
                  [&](const ReaderApp::CardQueue::Entry& entry, const ReaderApp::CardDelivery::Delivered& delivered) {
                      using Kind = ReaderApp::CardDelivery::Delivered::Kind;
                      LOG_INFO(Frontend, "[Reader] A card that waited: {}",
                               delivered.kind == Kind::Added     ? "added to Anki"
                               : delivered.kind == Kind::Updated ? "its note in Anki was updated"
                                                                 : "Anki has the word already");
                      LeftQueue(setup, entry.id, delivered);
                      Learn(setup, entry.job, delivered);
                  });
    int unanswered = 0;
    for (const ReaderApp::CardQueue::Entry& entry : Queue().Jobs()) {
        unanswered += entry.NeedsAnswer() ? 1 : 0;
    }
    if (unanswered > 0) {
        LOG_WARNING(Frontend, "[Reader] {} waiting card(s) need an answer in Anki setup", unanswered);
    }
}

/// Runs on the miner worker thread: sends the card to the first Anki that answers, or keeps it
/// in the queue when none does.
Miner::Outcome Send(const Setup& given, quint64 order, const CardContext& card, const QByteArray& picture,
                    const QByteArray& clip) {
    Setup setup = given;
    const Reached reached = Reachable(given);
    if (!reached.refused.isEmpty()) {
        // Not kept for later: it would wait with Anki open until the key is right.
        return Failed(reached.refused);
    }
    setup.url = reached.address;
    ReaderApp::CardJob job = JobOf(setup, card, picture, clip);
    const ReaderApp::CardDelivery::Media media{picture, clip};
    if (setup.url.isEmpty()) {
        const QString id = Queue().Keep(job, media);
        if (id.isEmpty()) {
            return Failed(Miner::tr("Couldn't connect to Anki or queue the card. Check that Anki is open."));
        }
        MadeCard waiting;
        waiting.order = order;
        waiting.waiting = id;
        AddMade(waiting);
        return Miner::Outcome{Miner::Outcome::Kind::Queued, {}, {}};
    }
    try {
        Flush(setup);
    } catch (const std::exception& error) {
        LOG_WARNING(Frontend, "[Reader] The cards that waited were not sent: {}", error.what());
    }
    try {
        AnkiConnectClient client(setup.url, setup.key);
        const ReaderApp::CardDelivery::Delivered delivered =
            ReaderApp::CardDelivery::Deliver(client, job, media, OptionsOf(setup));
        if (job.key_field != FieldOf(setup) && !job.key_field.isEmpty()) {
            QMutexLocker lock(&cache_mutex);
            key_fields.insert(setup.model, job.key_field);
        }
        Learn(setup, job, delivered);
        using Kind = ReaderApp::CardDelivery::Delivered::Kind;
        if (delivered.kind == Kind::Exists) {
            return Miner::Outcome{Miner::Outcome::Kind::Exists, delivered.existing, {}};
        }
        if (delivered.kind == Kind::Updated) {
            AddMade(MadeOf(setup, order, delivered));
            Miner::Outcome outcome{Miner::Outcome::Kind::Updated, delivered.existing, {}};
            outcome.picture = picture;
            return outcome;
        }
        AddMade(MadeOf(setup, order, delivered));
        Miner::Outcome outcome{Miner::Outcome::Kind::Added, {delivered.note}, {}};
        outcome.picture = picture;
        outcome.address_field = delivered.address_field;
        outcome.deck = setup.deck == setup.usual_deck ? QString() : setup.deck;
        return outcome;
    } catch (const ReaderApp::AnkiRefused& error) {
        LOG_WARNING(Frontend, "[Reader] Anki refused a card: {}", error.Message().toStdString());
        Miner::Outcome outcome = Failed(Told(error.Message(), job.deck, job.model));
        outcome.says_all = outcome.message != error.Message();
        return outcome;
    } catch (const ReaderApp::AnkiError& error) {
        return Failed(error.Message());
    } catch (const std::exception& error) {
        LOG_ERROR(Frontend, "[Reader] Card failed: {}", error.what());
        return Failed(QString::fromUtf8(error.what()));
    }
}

} // namespace

Miner::Miner(QObject* parent) : QObject(parent) {
    worker.setMaxThreadCount(1);
    checker.setMaxThreadCount(1);
    indexer.setMaxThreadCount(1);
    undoer.setMaxThreadCount(1);
    // Cards that wait for an Anki that answers: tried every minute and a half while there are any.
    retry.setInterval(90000);
    connect(&retry, &QTimer::timeout, this, [this] {
        if (Queue().Count() == 0 || ReaderSession::Instance().Settings().AnkiTransport() != QStringLiteral("ankiconnect")) {
            return;
        }
        const Setup given = Snapshot();
        worker.start([given] {
            Setup setup = given;
            const Reached reached = Reachable(given);
            if (!reached.refused.isEmpty()) {
                LOG_WARNING(Frontend, "[Reader] The cards that waited were not sent: {}", reached.refused.toStdString());
            }
            if (reached.address.isEmpty()) {
                return;
            }
            setup.url = reached.address;
            try {
                Flush(setup);
            } catch (const std::exception& error) {
                LOG_WARNING(Frontend, "[Reader] The cards that waited were not sent: {}", error.what());
            }
        });
    });
    retry.start();
}

Miner::~Miner() {
    stopping = true;
    undoer.waitForDone();
    worker.waitForDone();
    checker.waitForDone();
    indexer.waitForDone();
}

bool Miner::Busy() const {
    return gathering > 0 || worker.activeThreadCount() > 0 || checker.activeThreadCount() > 0 || indexer.activeThreadCount() > 0 ||
           undoer.activeThreadCount() > 0;
}

int Miner::Waiting() {
    return Queue().Count();
}

QList<Miner::Pending> Miner::PendingCards() {
    QList<Pending> out;
    for (const ReaderApp::CardQueue::Entry& entry : Queue().Jobs()) {
        if (!entry.NeedsAnswer()) {
            continue;
        }
        Pending pending;
        pending.id = entry.id;
        pending.title = entry.job.Title();
        pending.deck = entry.job.deck;
        pending.refused = entry.job.refused.isEmpty() ? QString() : Told(entry.job.refused, entry.job.deck, entry.job.model);
        pending.missing_picture = entry.job.missing.contains(QStringLiteral("picture"));
        pending.missing_clip = entry.job.missing.contains(QStringLiteral("clip"));
        out.append(pending);
    }
    return out;
}

std::function<QString()> Miner::AnswerPending(const QString& id, Answer answer) {
    if (answer == Answer::Discard) {
        return [id] {
            Queue().Discard(id);
            return QString();
        };
    }
    const Setup given = Snapshot();
    return [given, id, answer] {
        Setup setup = given;
        const Reached reached = Reachable(given);
        if (reached.address.isEmpty()) {
            return reached.refused.isEmpty() ? tr("Couldn't reach Anki. Check that Anki is open") : reached.refused;
        }
        setup.url = reached.address;
        const auto learn = [&](const ReaderApp::CardQueue::Entry& entry, const ReaderApp::CardDelivery::Delivered& delivered) {
            LeftQueue(setup, entry.id, delivered);
            Learn(setup, entry.job, delivered);
        };
        try {
            AnkiConnectClient client(setup.url, setup.key);
            const QString said = answer == Answer::Retry
                                     ? Queue().Retry(id, client, OptionsOf(setup), learn)
                                     : Queue().SendWithoutMissing(id, client, OptionsOf(setup), learn);
            return Told(said, setup.deck, setup.model);
        } catch (const std::exception& error) {
            return QString::fromUtf8(error.what());
        }
    };
}

void Miner::Forget() {
    // The copy of the deck stays: it is kept per Anki address, deck and field, and one made
    // for another setup is simply not used.
    QMutexLocker lock(&cache_mutex);
    key_fields.clear();
    quiet_until = 0;
}

void Miner::Mine(const PresentedLine& presented, const std::optional<LookupResult>& word,
                 int first, int last, AudioQuestion question,
                 std::function<void(const Outcome&)> callback, std::optional<bool> audio_chosen,
                 std::function<void()> handed_over) {
    const Setup setup = Snapshot(presented.game);
    if (!setup.problem.isEmpty()) {
        callback(Failed(setup.problem));
        return;
    }
    if (!setup.Complete()) {
        callback(Failed(tr("Anki isn't set up yet. Open Anki setup first")));
        return;
    }
    auto& session = ReaderSession::Instance();
    MediaCapture* media = session.KeptMedia();
    const qint64 id = presented.backlog_id;
    const bool is_current = session.Current() && session.Current()->backlog_id == id;
    const QStringList templates = setup.templates.values();
    using CardAudio = ReaderApp::ReaderSettings::CardAudio;
    const CardAudio audio = audio_chosen ? (*audio_chosen ? CardAudio::Always : CardAudio::Never)
                                       : session.Settings().CardAudioFor(
                                             setup.game_key,
                                             ReaderApp::ReaderSettings::CardAudioOfValue(Games::AudioOf(setup.game_key)));
    const bool wants_picture = ReaderApp::CardBuilder::NeedsScreenshot(templates) && media;
    bool wants_audio = audio != CardAudio::Never &&
                             ReaderApp::CardBuilder::NeedsAudio(templates) && media &&
                             (presented.line.audio_position >= 0 || media->HasKeptClip(id));
    const bool asks = audio == CardAudio::Ask && question;
    // Several lines get one stretch of audio, from the first to the end of the last: none where
    // lines were left out between them, or where the stretch is longer than a clip may be.
    const auto note = std::make_shared<QString>();
    const bool joined = presented.joined.size() > 1;
    const QString too_long = tr("Audio left out: longer than the maximum clip length");
    if (wants_audio && joined) {
        if (!session.FollowEachOther(presented.joined)) {
            *note = tr("Audio left out: the lines don't follow each other");
        } else if (const auto last_line = session.RecentLine(id);
                   last_line && last_line->line.audio_position >=
                                    presented.line.audio_position + static_cast<qint64>(session.Settings().AudioClipMaxSeconds()) *
                                                                        Reader::AudioTap::SampleRate) {
            *note = too_long;
        }
        wants_audio = note->isEmpty();
    }
    if (!wants_audio) {
        // Log why sentence audio is omitted to help diagnose missing-audio reports.
        LOG_INFO(Frontend, "[Reader] Card without sentence audio: {}",
                 audio == CardAudio::Never ? "not asked for"
                 : !ReaderApp::CardBuilder::NeedsAudio(templates) ? "no field takes {audio}"
                 : !media ? "no media capture"
                 : joined ? "the lines have no one stretch of audio"
                                                                     : "the line has no place in the audio history");
    }
    CardContext card = ContextOf(presented, setup, word, first, last);
    if (is_current && ScenesOfCards().keep && ReaderApp::CardBuilder::MarkersIn(templates).contains(QStringLiteral("scene"))) {
        card.scene_url = ScenesOfCards().keep(presented.line.text);
        if (!card.scene_url.isEmpty()) {
            callback = [callback = std::move(callback), link = card.scene_url](const Outcome& outcome) {
                using Kind = Outcome::Kind;
                if (outcome.kind != Kind::Added && outcome.kind != Kind::Updated && outcome.kind != Kind::Queued) {
                    ScenesOfCards().drop(link);
                }
                callback(outcome);
            };
        }
    }
    if (std::ranges::any_of(ReaderApp::CardBuilder::MarkersIn(templates),
                            [](const QString& marker) { return marker.startsWith(QStringLiteral("single-")); })) {
        for (const ReaderApp::DictionaryInfo& info : session.Dictionaries().Dictionaries()) {
            if (info.enabled) {
                card.dictionary_titles.append(info.title);
            }
        }
    }

    // Gather the media (each step may finish later), then hand over to the worker.
    // The session's media outlives this miner, so that what it brings may come too late.
    ++gathering;
    const auto on_its_way = std::make_shared<CardOnItsWay>();
    const QPointer<Miner> self(this);
    const auto send = [this, self, setup, card, callback, handed_over, note, on_its_way](const QByteArray& picture,
                                                                       const QByteArray& clip) {
        if (!self) {
            return;
        }
        --gathering;
        if (handed_over) {
            QMetaObject::invokeMethod(this, handed_over, Qt::QueuedConnection);
        }
        worker.start([this, setup, card, picture, clip, callback, note = *note, on_its_way] {
            Outcome outcome = Send(setup, on_its_way->Order(), card, picture, clip);
            on_its_way->Pause();
            outcome.note = note;
            if (outcome.kind == Outcome::Kind::Added || outcome.kind == Outcome::Kind::Updated) {
                quiet_until = 0;
                KeepIndex(setup.addresses, SourceOf(setup, FieldOf(setup)), setup.key, setup.model, true);
            }
            QMetaObject::invokeMethod(
                this,
                [callback, outcome, address = setup.url] {
                    if (!outcome.address_field.isEmpty()) {
                        auto& settings = ReaderSession::Instance().Settings();
                        settings.SetValue(ReaderApp::ReaderSettings::KeyAnkiAddressField,
                                          ReaderApp::ReaderSettings::AddressFieldValue(
                                              address, outcome.address_field));
                        settings.Sync();
                    }
                    callback(outcome);
                },
                Qt::QueuedConnection);
        });
    };
    const bool single_utterance =
        presented.first_backlog_id < 0 || presented.first_backlog_id == id;
    const qint64 floor_id =
        presented.first_backlog_id >= 0 ? presented.first_backlog_id : id;
    const auto with_audio = [this, self, send, on_its_way, wants_audio, asks, question, callback, id, floor_id,
                             single_utterance, joined, lines = presented.joined, note, too_long,
                             position = presented.line.audio_position](const QByteArray& picture) {
        auto& current_session = ReaderSession::Instance();
        MediaCapture* capture = current_session.KeptMedia();
        if (!wants_audio || !capture) {
            send(picture, {});
            return;
        }
        const std::function<void(const MediaCapture::Clip&)> heard =
            [this, self, send, on_its_way, picture, asks, question, callback, joined, note, too_long](const MediaCapture::Clip& clip) {
                if (!self) {
                    return;
                }
                if (joined && clip.cut) {
                    *note = too_long;
                    send(picture, {});
                    return;
                }
                if (clip.IsEmpty()) {
                    LOG_INFO(Frontend, "[Reader] Card without sentence audio: no clip of the line");
                }
                if (clip.IsEmpty() || !asks) {
                    send(picture, clip.ogg);
                    return;
                }
                // The card is not sent before the answer. The picture is the one of the
                // moment the card was asked for.
                on_its_way->Pause();
                question(clip, [this, self, send, picture, clip, callback, on_its_way](std::optional<bool> keep) {
                    if (!keep) {
                        if (self) {
                            --gathering;
                        }
                        callback(Outcome{Outcome::Kind::Cancelled, {}, {}});
                    } else {
                        on_its_way->GoOn();
                        send(picture, *keep ? clip.ogg : QByteArray());
                    }
                });
            };
        capture->AudioClip(
            id, position, current_session.AudioEndFor(id),
            [capture, heard, lines](const MediaCapture::Clip& clip) {
                if (lines.size() > 1 && clip.IsEmpty() && !clip.cut) {
                    capture->JoinedClip(lines, heard); // the history has moved on, or the game was quit
                } else {
                    heard(clip);
                }
            },
            current_session.AudioFloorFor(floor_id), single_utterance);
    };
    if (!wants_picture) {
        with_audio({});
    } else if (is_current) {
        // The scene on screen belongs to the current line; older lines use what was kept.
        media->CaptureNow([with_audio, id](const QByteArray& jpeg) {
            MediaCapture* capture = ReaderSession::Instance().Media();
            with_audio(!jpeg.isEmpty() || !capture ? jpeg : capture->ScreenshotFor(id));
        });
    } else {
        with_audio(media->ScreenshotFor(id));
    }
}

void Miner::KeepIndex(const QStringList& addresses, const ReaderApp::AnkiIndex::Source& source,
                      const QString& key, const QString& model, bool ignore_quiet) {
    const bool load = !index_loaded.exchange(true);
    const int min_reviews = review_min.load();
    if (!load && ((!ignore_quiet && Now() < quiet_until.load()) ||
                  (!source.field.isEmpty() &&
                   deck_index.WhatIsDue(source, Now()) == ReaderApp::AnkiIndex::Due::Nothing &&
                   !deck_index.ReviewIsDue(source, min_reviews, Now())))) {
        return;
    }
    if (index_busy.exchange(true)) {
        return;
    }
    indexer.start([this, addresses, source, load, key, model, ignore_quiet] {
        if (load) {
            // What was read before the app was closed answers until Anki is asked.
            deck_index.Load(IndexFile());
        }
        ReaderApp::AnkiIndex::Source actual = source;
        if (ignore_quiet || Now() >= quiet_until.load()) {
            QElapsedTimer took;
            took.start();
            try {
                AskWhereAnkiAnswers(addresses, source.url, [&](const QString& address) {
                    actual.url = address;
                    AnkiConnectClient client(address, key);
                    if (actual.field.isEmpty() && !model.isEmpty()) {
                        const QStringList fields = client.FieldNames(model);
                        if (!fields.isEmpty()) {
                            actual.field = fields.first();
                            {
                                QMutexLocker lock(&cache_mutex);
                                key_fields.insert(model, actual.field);
                            }
                            const QString learned = actual.field;
                            QMetaObject::invokeMethod(
                                this,
                                [model, learned] {
                                    auto& settings = ReaderSession::Instance().Settings();
                                    if (settings.AnkiKeyField(model).isEmpty()) {
                                        settings.SetValue(ReaderApp::ReaderSettings::KeyAnkiKeyField,
                                                          ReaderApp::ReaderSettings::KeyFieldValue(model, learned));
                                        settings.Sync();
                                    }
                                },
                                Qt::QueuedConnection);
                        }
                    }
                    if (!actual.field.isEmpty()) {
                        const ReaderApp::AnkiIndex::Due due = deck_index.WhatIsDue(actual, Now());
                        if (due != ReaderApp::AnkiIndex::Due::Nothing) {
                            const auto cancelled = [this] { return stopping.load(); };
                            if (due == ReaderApp::AnkiIndex::Due::Fill) {
                                deck_index.Fill(client, actual, Now(), cancelled);
                            } else {
                                deck_index.Refresh(client, actual, Now(), cancelled);
                            }
                            deck_index.Save(IndexFile());
                        }
                        // Which notes have enough reviews, for Lookup mode (ReadMinReviews).
                        const int min = review_min.load();
                        if (deck_index.ReviewIsDue(actual, min, Now())) {
                            deck_index.Review(client, actual, min, Now());
                        }
                    }
                });
            } catch (const std::exception& error) {
                quiet_until = Now() + QuietAfterFailureMs;
                LOG_WARNING(Frontend, "[Reader] Could not read the deck from Anki ({} ms): {}",
                            took.elapsed(), error.what());
            }
        }
        index_busy = false;
    });
}

namespace {

/// What the copy of the deck says of a card with `value` in the field.
void AskCopy(Miner::Known& known, const ReaderApp::AnkiIndex::Source& source, const QString& value, int min_reviews) {
    const ReaderApp::AnkiIndex::Found found = deck_index.Find(source, value);
    known.answer = found.answer;
    known.notes = found.notes;
    if (found.answer == ReaderApp::AnkiIndex::Answer::Present) {
        known.reviewed = deck_index.Reviewed(source, min_reviews, found.notes);
    }
}

} // namespace

Miner::Known Miner::KnownNow(const PresentedLine& presented, const LookupResult& word, int first,
                             int last) {
    const Setup setup = Snapshot(presented.game);
    if (!setup.Complete()) {
        return {};
    }
    Known known{true, ReaderApp::AnkiIndex::Answer::NotReady, {}};
    const QString field = FieldOf(setup);
    if (field.isEmpty()) {
        // Anki is asked for the field first (Confirm); the copy is made after that.
        return known;
    }
    const ReaderApp::AnkiIndex::Source source = SourceOf(setup, field);
    const int min_reviews = ReaderSession::Instance().Settings().ReadMinReviews();
    review_min.store(min_reviews);
    KeepIndex(setup.addresses, source, setup.key);
    const auto key = KeyIn(setup, field, ContextOf(presented, setup, word, first, last));
    if (!key) {
        return known;
    }
    AskCopy(known, source, key->value, min_reviews);
    return known;
}

struct Miner::DeckCheck::Data {
    Setup setup;
    QString field;
    ReaderApp::AnkiIndex::Source source;
    int min_reviews{};
    /// What every word's card has alike.
    CardContext card;
    /// What the cards that wait for Anki have in the field, read by the first question.
    std::once_flag waiting_read;
    QSet<QString> waiting;
};

Miner::DeckCheck Miner::DeckCheckFor(const QString& game) {
    DeckCheck check;
    Setup setup = Snapshot(game);
    if (!setup.Complete()) {
        return check;
    }
    const QString field = FieldOf(setup);
    // Only what the field takes is gathered for a word: not the lines before each line, say.
    setup.templates = {{field, setup.templates.value(field)}};
    check.data = std::make_shared<DeckCheck::Data>();
    DeckCheck::Data& data = *check.data;
    data.card = ContextOf({}, setup, std::nullopt, 0, 0);
    data.min_reviews = ReaderSession::Instance().Settings().ReadMinReviews();
    data.field = field;
    data.source = SourceOf(setup, field);
    review_min.store(data.min_reviews);
    KeepIndex(setup.addresses, data.source, setup.key, setup.model);
    data.setup = std::move(setup);
    return check;
}

bool Miner::DeckCheck::Ready() const {
    return data != nullptr && !data->field.isEmpty() && deck_index.ReadyFor(data->source);
}

Miner::Known Miner::DeckCheck::Of(const PresentedLine& presented, const LookupResult& word, int first, int last) const {
    if (!data) {
        return {};
    }
    std::call_once(data->waiting_read, [this] {
        for (const ReaderApp::CardQueue::Entry& entry : Queue().Jobs()) {
            data->waiting.insert(ReaderApp::AnkiIndex::Normal(entry.job.fields.value(data->field)));
        }
    });
    Known known{true, ReaderApp::AnkiIndex::Answer::NotReady, {}, {}};
    CardContext card = data->card;
    card.line = presented.line;
    card.word = word;
    card.word_first = first;
    card.word_last = last;
    const auto key = KeyIn(data->setup, data->field, card);
    if (!key) {
        return known;
    }
    if (data->waiting.contains(ReaderApp::AnkiIndex::Normal(key->value))) {
        known.answer = ReaderApp::AnkiIndex::Answer::Present;
        return known;
    }
    AskCopy(known, data->source, key->value, data->min_reviews);
    return known;
}

void Miner::NotInAnki(const QList<ReaderApp::LookedUpWord>& words,
                      std::function<void(std::optional<QList<ReaderApp::LookedUpWord>>, const QString&)> callback) {
    Setup setup = Snapshot();
    if (!setup.Complete()) {
        callback(std::nullopt, tr("Set up Anki first"));
        return;
    }
    if (words.isEmpty()) {
        callback(words, {});
        return;
    }
    // The usual deck, whatever game is playing; the others set for consoles and games after it.
    QStringList others;
    if (!setup.scope.isEmpty()) {
        setup.deck = setup.usual_deck;
        setup.scope = setup.usual_deck;
        std::vector<std::string> set;
        for (const QString& deck : AnkiDecksOfGames() ? AnkiDecksOfGames()() : QStringList()) {
            set.push_back(deck.toStdString());
        }
        for (const std::string& deck : ::Anki::OtherDecks(setup.usual_deck.toStdString(), set)) {
            others.append(QString::fromStdString(deck));
        }
    }
    KeepIndex(setup.addresses, SourceOf(setup, FieldOf(setup)), setup.key, setup.model, true);
    CardContext card = ContextOf({}, setup, std::nullopt, 0, 0);
    // On the thread that reads the deck, and so after it.
    indexer.start([this, setup, card, words, others, callback]() mutable {
        setup.url = Answering(setup.addresses);
        const QString field = FieldOf(setup);
        const ReaderApp::AnkiIndex::Source source = SourceOf(setup, field);
        const QString unreached = tr("Couldn't check Anki. Open Anki and try again");
        QString problem;
        QList<ReaderApp::LookedUpWord> absent;
        QStringList values; // what a card of each absent word would have in the field
        for (const ReaderApp::LookedUpWord& word : words) {
            if (stopping || !deck_index.ReadyFor(source)) {
                problem = unreached;
                break;
            }
            LookupResult result;
            result.expression = word.expression;
            result.reading = word.reading;
            result.matched_text = word.expression;
            card.word = result;
            const auto key = KeyIn(setup, field, card);
            if (!key) {
                problem = tr("Lookup records need the word in the note type's first field");
                break;
            }
            if (deck_index.Find(source, key->value).answer == ReaderApp::AnkiIndex::Answer::Absent) {
                absent.append(word);
                values.append(key->value);
            }
        }
        try {
            AnkiConnectClient client(setup.url, setup.key);
            for (const QString& deck : std::as_const(others)) {
                QList<ReaderApp::LookedUpWord> left;
                QStringList left_values;
                for (qsizetype from = 0; from < values.size() && problem.isEmpty(); from += WordsAtOnce) {
                    if (stopping) {
                        problem = unreached;
                        break;
                    }
                    const QList<QList<qint64>> found = client.FindNotesEach(deck, field, values.mid(from, WordsAtOnce));
                    for (qsizetype i = 0; i < found.size(); ++i) {
                        if (found.at(i).isEmpty()) {
                            left.append(absent.at(from + i));
                            left_values.append(values.at(from + i));
                        }
                    }
                }
                absent = left;
                values = left_values;
            }
        } catch (const std::exception& error) {
            LOG_WARNING(Frontend, "[Reader] Could not ask Anki about the words looked up often: {}", error.what());
            problem = unreached;
        }
        QMetaObject::invokeMethod(
            this,
            [callback, absent, problem] {
                callback(problem.isEmpty() ? std::make_optional(absent) : std::nullopt, problem);
            },
            Qt::QueuedConnection);
    });
}

void Miner::Confirm(const PresentedLine& presented, const QList<LookupResult>& words, int first,
                    std::function<void(const Confirmed&)> callback, int root_last) {
    const Setup setup = Snapshot(presented.game);
    if (!setup.Complete() || words.isEmpty()) {
        callback(Confirmed{true, QList<std::optional<QList<qint64>>>(words.size())});
        return;
    }
    QList<CardContext> cards;
    for (const LookupResult& word : words) {
        const int last = root_last >= 0 ? root_last
                                        : first + static_cast<int>(word.matched_text.size()) - 1;
        cards.append(ContextOf(presented, setup, word, first, last));
    }
    const int generation = ++confirm_generation;
    checker.start([this, setup = Setup(setup), cards, callback, generation]() mutable {
        Confirmed confirmed{false, QList<std::optional<QList<qint64>>>(cards.size())};
        if (generation != confirm_generation.load()) {
            QMetaObject::invokeMethod(this, [callback, confirmed] { callback(confirmed); },
                                      Qt::QueuedConnection);
            return;
        }
        const bool behind_deck_read = index_busy.load();
        const QString known_field = FieldOf(setup);
        const bool has_index = !known_field.isEmpty() && deck_index.ReadyFor(SourceOf(setup, known_field));
        QString field = known_field;
        qint64 field_ms = -1;
        QElapsedTimer took;
        took.start();
        try {
            if (Now() >= quiet_until.load()) {
                const int read_timeout = behind_deck_read ? BehindDeckReadMs
                                                          : (!has_index ? FirstReadMs : QuickReadMs);
                AskWhereAnkiAnswers(setup.addresses, setup.url, [&](const QString& address) {
                    setup.url = address;
                    AnkiConnectClient client(setup.url, setup.key, QuickConnectMs, read_timeout);
                    if (field.isEmpty()) {
                        QElapsedTimer field_timer;
                        field_timer.start();
                        field = FieldOf(client, setup);
                        field_ms = field_timer.elapsed();
                        if (!field.isEmpty()) {
                            const QString model = setup.model;
                            const QString learned = field;
                            QMetaObject::invokeMethod(
                                this,
                                [model, learned] {
                                    auto& settings = ReaderSession::Instance().Settings();
                                    if (settings.AnkiKeyField(model).isEmpty()) {
                                        settings.SetValue(ReaderApp::ReaderSettings::KeyAnkiKeyField,
                                                          ReaderApp::ReaderSettings::KeyFieldValue(model, learned));
                                        settings.Sync();
                                    }
                                },
                                Qt::QueuedConnection);
                        }
                    }
                    QStringList values;
                    QList<int> asked;
                    for (int i = 0; i < cards.size(); ++i) {
                        if (const auto key = KeyIn(setup, field, cards.at(i))) {
                            values.append(key->value);
                            asked.append(i);
                        }
                    }
                    const ReaderApp::AnkiIndex::Source source = SourceOf(setup, field);
                    const QList<QList<qint64>> found = deck_index.Ask(client, source, values);
                    // The field may have been learnt just now: the copy of the deck can be made.
                    if (!field.isEmpty()) {
                        KeepIndex(setup.addresses, source, setup.key);
                    }
                    for (int i = 0; i < asked.size(); ++i) {
                        confirmed.notes[asked.at(i)] = found.at(i);
                    }
                });
                confirmed.reached = true;
            }
        } catch (const ReaderApp::AnkiError& error) {
            // An Anki that is not there is asked again later, not for every word looked up. One
            // that was busy reading the deck for the app is asked again at the next word.
            if (!behind_deck_read) {
                quiet_until = Now() + QuietAfterFailureMs;
            }
            LOG_WARNING(Frontend, "[Reader] Could not ask Anki about a word ({} words, {} ms{}{}): {}",
                        cards.size(), took.elapsed(),
                        field_ms >= 0 ? QStringLiteral(", modelFieldNames %1 ms").arg(field_ms).toStdString() : "",
                        behind_deck_read ? ", while the deck was being read" : "", error.what());
            // TCP connected so Anki is open, just slow: start building the local deck copy with
            // its 30 s client so future lookups answer locally without hitting live checks.
            if (error.TimedOut()) {
                KeepIndex(setup.addresses, SourceOf(setup, field), setup.key, setup.model, true);
            }
            confirmed = Confirmed{false, QList<std::optional<QList<qint64>>>(cards.size())};
        } catch (const std::exception& error) {
            if (!behind_deck_read) {
                quiet_until = Now() + QuietAfterFailureMs;
            }
            LOG_WARNING(Frontend, "[Reader] Could not ask Anki about a word ({} words, {} ms{}): {}",
                        cards.size(), took.elapsed(),
                        behind_deck_read ? ", while the deck was being read" : "", error.what());
            confirmed = Confirmed{false, QList<std::optional<QList<qint64>>>(cards.size())};
        }
        QMetaObject::invokeMethod(this, [callback, confirmed] { callback(confirmed); },
                                  Qt::QueuedConnection);
    });
}

// ---- ClipPlayer ----

ClipPlayer::ClipPlayer(QObject* parent) : QObject(parent) {
    poll.setInterval(100);
    connect(&poll, &QTimer::timeout, this, &ClipPlayer::Poll);
}

ClipPlayer::~ClipPlayer() {
    Stop();
}

bool ClipPlayer::Play(std::shared_ptr<const std::vector<qint16>> samples) {
    Stop();
    if (!samples || samples->empty()) {
        return false;
    }
    if (SDL_WasInit(SDL_INIT_AUDIO) == 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        LOG_WARNING(Frontend, "[Reader] No sound to listen with: {}", SDL_GetError());
        return false;
    }
    SDL_AudioSpec wanted{};
    wanted.freq = static_cast<int>(Reader::AudioTap::SampleRate);
    wanted.format = AUDIO_S16SYS;
    wanted.channels = static_cast<Uint8>(Channels);
    wanted.samples = 2048;
    SDL_AudioSpec got{};
    device = SDL_OpenAudioDevice(nullptr, 0, &wanted, &got, 0);
    if (device == 0) {
        LOG_WARNING(Frontend, "[Reader] No sound device to listen with: {}", SDL_GetError());
        return false;
    }
    playing = std::move(samples);
    SDL_QueueAudio(device, playing->data(),
                   static_cast<Uint32>(playing->size() * sizeof(qint16)));
    SDL_PauseAudioDevice(device, 0);
    began.start();
    poll.start();
    emit PlayingChanged(true);
    return true;
}

void ClipPlayer::Stop() {
    if (!IsPlaying()) {
        return;
    }
    poll.stop();
    // Quiet at once, and closed elsewhere: closing waits until the device has played what it took.
    SDL_PauseAudioDevice(device, 1);
    SDL_ClearQueuedAudio(device);
    QThreadPool::globalInstance()->start([closing = device] { SDL_CloseAudioDevice(closing); });
    device = 0;
    playing.reset();
    emit PlayingChanged(false);
}

qint64 ClipPlayer::Position() const {
    if (device == 0 || !playing) {
        return 0;
    }
    // The device takes the sound in pieces of 2048 frames: the clock says where within one, and
    // the pieces taken keep it right where the device stood still.
    const qint64 taken = static_cast<qint64>((playing->size() * sizeof(qint16) - SDL_GetQueuedAudioSize(device)) /
                                             (sizeof(qint16) * Channels));
    return std::min(taken, began.elapsed() * static_cast<qint64>(Reader::AudioTap::SampleRate) / 1000);
}

void ClipPlayer::Poll() {
    if (device != 0 && SDL_GetQueuedAudioSize(device) == 0) {
        Stop();
    }
}

void Miner::Undo(std::function<void(bool undone, const QString& failure)> callback) {
    quint64 press = 0;
    {
        QMutexLocker lock(&cards_mutex);
        press = ++asked_for;
    }
    undoer.start([this, callback, press] {
        const auto say = [this, callback](bool undone, const QString& failure) {
            QMetaObject::invokeMethod(this, [callback, undone, failure] { callback(undone, failure); }, Qt::QueuedConnection);
        };
        MadeCard card;
        {
            // The cards asked for before the press first. One asked for after it is not meant.
            QMutexLocker lock(&cards_mutex);
            QElapsedTimer waited;
            waited.start();
            while (std::ranges::any_of(under_way, [press](quint64 order) { return order < press; })) {
                if (stopping || waited.hasExpired(UndoWaitsMs)) {
                    lock.unlock();
                    say(false, tr("a card is still being added. Try again in a moment"));
                    return;
                }
                cards_changed.wait(&cards_mutex, 100);
            }
            while (!made.isEmpty() && made.first().order < press) {
                card = made.takeFirst();
            }
        }
        if (!card.waiting.isEmpty()) {
            say(Queue().Discard(card.waiting), {});
            return;
        }
        if (!card.HasNote()) {
            say(false, {});
            return;
        }
        QString failure;
        try {
            AnkiConnectClient client(card.url, card.key);
            if (ReaderApp::CardDelivery::TakeBack(client, card.added) == ReaderApp::CardDelivery::Taken::Changed) {
                say(false, tr("it was changed in Anki after it was added"));
                return;
            }
            if (!card.added.key_field.isEmpty()) {
                // The deck's copy on this computer loses this note alone: an older note for the
                // same word is still in Anki.
                deck_index.Remove({card.url, card.scope, card.added.key_field}, card.added.note);
            }
        } catch (const ReaderApp::AnkiError& error) {
            failure = error.Message();
        } catch (const std::exception& error) {
            failure = QString::fromUtf8(error.what());
        }
        if (!failure.isEmpty()) {
            AddMade(card); // it can be tried again
        }
        say(failure.isEmpty(), failure);
    });
}

void Miner::ShowNotes(const QList<qint64>& notes, std::function<void(const QString&)> callback) {
    const Setup setup = Snapshot();
    if (!setup.problem.isEmpty()) {
        callback(setup.problem);
        return;
    }
    worker.start([this, setup, notes, callback] {
        QString failure;
        try {
            AskWhereAnkiAnswers(setup.addresses, setup.url, [&](const QString& address) {
                AnkiConnectClient(address, setup.key).ShowNotes(notes);
            });
        } catch (const ReaderApp::AnkiError& error) {
            failure = error.Message();
        } catch (const std::exception& error) {
            failure = QString::fromUtf8(error.what());
        }
        QMetaObject::invokeMethod(this, [callback, failure] { callback(failure); },
                                  Qt::QueuedConnection);
    });
}

} // namespace ReaderUi
