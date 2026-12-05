// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <exception>
#include <utility>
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
#include <QSaveFile>
// The emulator's own sound library, whichever generation of it the emulator uses (as
// reader_steam.cpp picks it).
#define SDL_MAIN_HANDLED
#if !defined(READER_SDL_MAJOR)
#if __has_include(<SDL3/SDL.h>)
#define READER_SDL_MAJOR 3
#else
#define READER_SDL_MAJOR 2
#endif
#endif
#if READER_SDL_MAJOR == 3
#include <SDL3/SDL.h>
#else
#include <SDL.h>
#endif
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
constexpr int JpegQuality = 88;
constexpr int Channels = 2;
constexpr int SilenceThreshold = 180;
/// Pre-start lookback when voice trimming is on (catches speech that started before the text settled).
constexpr int VoiceLookbackMs = 600;
constexpr int VoiceLeadPaddingMs = 200;
constexpr int VoiceTailPaddingMs = 280;

qint64 Now() {
    return QDateTime::currentMSecsSinceEpoch();
}

/// The picture without the black bars around it, as a JPEG (a PNG where this Qt cannot write
/// JPEG). Empty when it cannot be written at all.
QByteArray EncodePicture(const QImage& image) {
    const QImage trimmed = ReaderApp::Letterbox::Trim(image);
    QByteArray bytes;
    {
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        if (trimmed.save(&buffer, "JPG", JpegQuality) && !bytes.isEmpty()) {
            return bytes;
        }
    }
    bytes.clear();
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!trimmed.save(&buffer, "PNG")) {
        LOG_ERROR(Frontend, "[Reader] A screenshot could not be encoded");
        return {};
    }
    return bytes;
}

QString PictureExtension(const QByteArray& bytes) {
    return bytes.startsWith("\x89PNG") ? QStringLiteral("png") : QStringLiteral("jpg");
}

} // namespace

// ---- MediaCapture ----

MediaCapture::MediaCapture(ReaderApp::ReaderSettings& settings_) : settings{settings_} {
    directory =
        CacheDirectory() + QStringLiteral("/media");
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
    for (QTimer* timer : std::as_const(pending)) {
        timer->stop();
        delete timer;
    }
    pending.clear();
    background.waitForDone();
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
    frame_source(settings.ScreenshotMaxWidth(), [this, backlog_id](const QImage& image) {
        if (image.isNull() || captured.contains(backlog_id)) {
            return;
        }
        captured.append(backlog_id);
        QStringList evicted;
        while (captured.size() > settings.ScreenshotCacheLines()) {
            evicted.append(FileFor(captured.takeFirst()));
        }
        background.start([image, file = FileFor(backlog_id), evicted] {
            const QByteArray bytes = EncodePicture(image);
            if (!bytes.isEmpty()) {
                // Written under another name first: a card may ask for it at any moment.
                QSaveFile out(file);
                if (out.open(QIODevice::WriteOnly)) {
                    out.write(bytes);
                    out.commit();
                }
            }
            for (const QString& old : evicted) {
                QFile::remove(old);
            }
        });
    });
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
                 [this, callback = std::move(callback)](const QImage& image) {
                     if (image.isNull()) {
                         callback({});
                         return;
                     }
                     background.start([this, image, callback] {
                         const QByteArray bytes = EncodePicture(image);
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
                             std::optional<qint64> floor, bool single_utterance) {
    if (single_utterance && settings.CaptureAudio() && kept_clips.contains(backlog_id)) {
        // The line's clip was kept as it gave way to the next: read it back (after any write
        // of it, as the pool has one thread) rather than from a history that has moved on.
        background.start([this, file = ClipFileFor(backlog_id), callback = std::move(callback)] {
            Clip clip;
            QFile in(file);
            if (in.open(QIODevice::ReadOnly)) {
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
                    clip.samples = std::make_shared<const std::vector<qint16>>(
                        ReaderApp::PcmTools::Resample(pcm, Channels, ReaderApp::OggOpusRate,
                                                      static_cast<int>(Reader::AudioTap::SampleRate)));
                }
            }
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
    const qint64 to = std::min(
        end.value_or(static_cast<qint64>(Reader::AudioTap::Instance().Position())), limit);
    const bool voice = settings.AudioVoiceTrim();
    const bool trim_start = settings.AudioLeadMs() == 0;
    background.start([this, backlog_id, from, to, anchor, rate, voice, trim_start, bounded_end,
                      single_utterance, callback = std::move(callback)] {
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
            // Cut to what is said (a lead the user asked for is theirs to keep, while the end is
            // still cut to the voice), or to the last sound when voice trim is off.
            ReaderApp::VoiceTrimOptions opts;
            opts.threshold = SilenceThreshold;
            opts.lead_padding_ms = VoiceLeadPaddingMs;
            opts.tail_padding_ms = VoiceTailPaddingMs;
            opts.anchor_frame = anchor;
            opts.trim_start = trim_start;
            opts.trim_end = true;
            opts.bounded_end = bounded_end;
            opts.single_utterance = single_utterance;
            std::vector<s16> trimmed =
                voice ? ReaderApp::PcmTools::TrimToVoice(samples, Channels,
                                                         static_cast<int>(rate), opts)
                      : ReaderApp::PcmTools::TrimTrailingSilence(
                            samples, Channels, SilenceThreshold,
                            static_cast<int>(rate * VoiceTailPaddingMs / 1000));
            if (trimmed.size() >= shortest) {
                ReaderApp::PcmTools::FadeEdges(trimmed, Channels, static_cast<int>(rate / 100));
                clip.ogg = ReaderApp::EncodeOggOpusAt(trimmed, Channels, static_cast<int>(rate));
                LOG_INFO(Frontend, "[Reader] Audio clip: {:.1f} s, {} bytes",
                         static_cast<double>(trimmed.size()) / Channels / static_cast<double>(rate),
                         clip.ogg.size());
                if (!clip.ogg.isEmpty()) {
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

QString MediaCapture::ClipFileFor(qint64 backlog_id) const {
    return directory + QStringLiteral("/line-%1.ogg").arg(backlog_id);
}

void MediaCapture::KeepClip(qint64 backlog_id, qint64 start, qint64 end,
                            std::optional<qint64> floor) {
    if (!settings.CaptureAudio() || backlog_id < 0 || start < 0 || end <= start ||
        kept_clips.contains(backlog_id)) {
        return;
    }
    AudioClip(backlog_id, start, end, [this, backlog_id](const Clip& clip) {
        if (clip.IsEmpty() || kept_clips.contains(backlog_id)) {
            return;
        }
        kept_clips.append(backlog_id);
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
constexpr int QuickReadMs = 5000;
/// Before a local copy of the deck exists: a cold or busy Anki gets more time than 5 s.
constexpr int FirstReadMs = 15000;
// While the copy of the deck is being read: the original AnkiConnect answers one request at a
// time, so the check waits behind a page of notes, and a slow Anki is not an absent one.
constexpr int BehindDeckReadMs = 20000;

/// The Anki setup as it was when a card was asked for: the settings are the main thread's.
struct Setup {
    QString problem; ///< Why no card can be made, or empty
    bool update_existing{}; ///< A word Anki has: its note is brought up to date (ReaderSettings::AnkiUpdateExisting)
    QString url;
    QString key;
    QString deck;
    QString model;
    QMap<QString, QString> templates;
    QStringList tags;
    Duplicates duplicates{Duplicates::RefuseInDeck};
    /// Where a word's recording is asked for, and the folder those had are kept in.
    QStringList word_sources;
    QString word_cache;
    /// The deck existing notes are looked for in, or empty for the whole collection.
    QString scope;
    /// The note type's first field, when the setup screen recorded it.
    QString key_field;
    QString game_title;
    QString game_key;
    QString console;
    int context_lines{};
    /// The game's page, for {url} and for a card that goes through VN Library's media add-on.
    QString game_url;
    /// The field that add-on asked an address for at this Anki address, when it did.
    QString address_field;
    /// Every address Anki may answer at, in the order tried: the setup's (several may stand
    /// there, with spaces or commas between), then the user's Anki on another computer.
    QStringList addresses;

    [[nodiscard]] bool Complete() const {
        return problem.isEmpty() && !deck.isEmpty() && !model.isEmpty() && !templates.isEmpty();
    }
};

Setup Snapshot() {
    auto& session = ReaderSession::Instance();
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
    setup.url = setup.addresses.value(0);
    setup.key = settings.AnkiConnectKey();
    setup.deck = settings.AnkiDeck();
    setup.model = settings.AnkiModel();
    const QMap<QString, QString> mapping =
        ReaderApp::CardBuilder::ParseMapping(settings.AnkiFieldMap());
    for (auto it = mapping.constBegin(); it != mapping.constEnd(); ++it) {
        if (!it.value().trimmed().isEmpty()) {
            setup.templates.insert(it.key(), it.value());
        }
    }
    setup.tags = settings.AnkiTags().split(u' ', Qt::SkipEmptyParts);
#ifdef READER_NO_SAVE_SYNC
    setup.word_sources = ReaderApp::WordAudio::SourcesOf(settings.WordAudioSources());
#else
    setup.word_sources = ReaderApp::WordAudio::SourcesOf(settings.WordAudioSources(), settings.WordAudioLocal());
#endif
    setup.word_cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/word-audio");
    setup.duplicates = settings.AnkiAllowDuplicates()
                           ? Duplicates::Allow
                           : settings.AnkiDuplicatesAnywhere() ? Duplicates::RefuseAnywhere
                                                               : Duplicates::RefuseInDeck;
    setup.scope = settings.AnkiDuplicatesAnywhere() ? QString() : setup.deck;
    setup.update_existing = settings.AnkiUpdateExisting();
    setup.key_field = settings.AnkiKeyField(setup.model);
    setup.game_title = session.GameTitle();
    setup.game_key = session.GameKey();
    setup.console = session.ConsoleName();
    setup.context_lines = settings.CardContextLines();
    setup.game_url = ReaderApp::SourceAddress::Of(session.GameKey());
    setup.address_field = settings.AnkiAddressField(setup.url);
    return setup;
}

QMutex cache_mutex;
/// First fields of note types, as Anki named them.
QHash<QString, QString> key_fields;
std::atomic<qint64> quiet_until{0};

/// The card made last, for taking it back: its note, and what the deck's copy knows it by.
struct LastCard {
    qint64 note{};
    QString url;
    QString key;
    std::optional<ReaderApp::AnkiIndex::Source> source;
    QString value;
};
QMutex last_mutex;
LastCard last_card;

/// What the deck holds, on this computer (ReaderApp::AnkiIndex), and its file.
ReaderApp::AnkiIndex deck_index;
std::atomic<bool> index_busy{false};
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

// ---- Anki at more than one address, and cards that wait for it ----

QString QueueFolder() {
    return ReaderSession::DataDirectory() + QStringLiteral("/card-queue");
}

/// The first of the setup's addresses where Anki answers now, or nothing.
QString Reachable(const Setup& setup) {
    for (const QString& address : setup.addresses) {
        try {
            AnkiConnectClient client(address, setup.key, 900, 4000);
            client.Version();
            return address;
        } catch (const std::exception&) {
            // The next one.
        }
    }
    return {};
}

/// Keeps a card no Anki could be given: its fields as they will be sent, its files beside them
/// under the names the fields say.
Miner::Outcome Queue(const Setup& setup, CardContext card, const QByteArray& picture, const QByteArray& clip) {
    const QString stamp = QString::number(Now());
    const QString prefix = QString::fromLatin1(Reader::ConsoleTraits::MediaPrefix);
    QDir().mkpath(QueueFolder());
    QJsonObject job{{QStringLiteral("deck"), setup.deck},
                    {QStringLiteral("model"), setup.model},
                    {QStringLiteral("tags"), QJsonArray::fromStringList(ReaderApp::CardBuilder::Tags(setup.tags, card))},
                    {QStringLiteral("duplicates"), static_cast<int>(setup.duplicates)}};
    const auto keep = [&](const QByteArray& bytes, const QString& name, const char* as) {
        QSaveFile out(QueueFolder() + QLatin1Char('/') + name);
        if (out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit()) {
            job.insert(QString::fromLatin1(as), name);
            return true;
        }
        return false;
    };
    if (!picture.isEmpty()) {
        const QString name = prefix + QStringLiteral("%1.%2").arg(stamp, PictureExtension(picture));
        if (keep(picture, name, "picture")) {
            card.screenshot_name = name;
        }
    }
    if (!clip.isEmpty()) {
        const QString name = prefix + QStringLiteral("%1.ogg").arg(stamp);
        if (keep(clip, name, "clip")) {
            card.audio_name = name;
        }
    }
    QJsonObject fields;
    const QMap<QString, QString> built = ReaderApp::CardBuilder::Build(setup.templates, card);
    for (auto it = built.constBegin(); it != built.constEnd(); ++it) {
        fields.insert(it.key(), it.value());
    }
    job.insert(QStringLiteral("fields"), fields);
    QSaveFile out(QueueFolder() + QLatin1Char('/') + stamp + QStringLiteral(".json"));
    if (!out.open(QIODevice::WriteOnly) || out.write(QJsonDocument(job).toJson(QJsonDocument::Compact)) < 0 || !out.commit()) {
        return Failed(Miner::tr("Couldn't reach Anki, and couldn't keep the card for later. Check that Anki is open"));
    }
    return Miner::Outcome{Miner::Outcome::Kind::Queued, {}, {}};
}

QStringList QueuedJobs() {
    return QDir(QueueFolder()).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
}

/// Sends the cards that wait to the Anki at `url`, oldest first; stops at the first that
/// Anki cannot be reached for. A card Anki refuses (it has the word by now) is let go.
void Flush(const Setup& setup, const QString& url) {
    for (const QString& name : QueuedJobs()) {
        const QString path = QueueFolder() + QLatin1Char('/') + name;
        QFile in(path);
        if (!in.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QJsonObject job = QJsonDocument::fromJson(in.readAll()).object();
        in.close();
        QStringList files;
        try {
            AnkiConnectClient client(url, setup.key);
            for (const char* which : {"picture", "clip"}) {
                const QString media = job.value(QLatin1String(which)).toString();
                QFile file(QueueFolder() + QLatin1Char('/') + media);
                if (!media.isEmpty() && file.open(QIODevice::ReadOnly)) {
                    client.StoreMedia(file.readAll(), media);
                    files.append(file.fileName());
                }
            }
            QMap<QString, QString> fields;
            const QJsonObject kept = job.value(QStringLiteral("fields")).toObject();
            for (auto it = kept.constBegin(); it != kept.constEnd(); ++it) {
                fields.insert(it.key(), it.value().toString());
            }
            QStringList tags;
            for (const QJsonValue& tag : job.value(QStringLiteral("tags")).toArray()) {
                tags.append(tag.toString());
            }
            client.AddNote(job.value(QStringLiteral("deck")).toString(), job.value(QStringLiteral("model")).toString(), fields, tags,
                           static_cast<Duplicates>(job.value(QStringLiteral("duplicates")).toInt()));
            LOG_INFO(Frontend, "[Reader] A card that waited is in Anki");
        } catch (const ReaderApp::AnkiError& error) {
            if (Reachable(setup).isEmpty()) {
                return; // Anki went away again: the rest wait on
            }
            LOG_WARNING(Frontend, "[Reader] A card that waited was refused and is let go: {}", error.Message().toStdString());
        } catch (const std::exception&) {
            return;
        }
        QFile::remove(path);
        for (const QString& file : std::as_const(files)) {
            QFile::remove(file);
        }
    }
}

/// On a thread of the miner's: looks for the word, stores the media, adds the note.
Miner::Outcome Send(const Setup& given, CardContext card, const QByteArray& picture,
                    const QByteArray& clip) {
    // Where Anki answers now: the setup's address, another of the user's; nowhere: the card waits.
    Setup setup = given;
    setup.url = Reachable(given);
    if (setup.url.isEmpty()) {
        return Queue(given, std::move(card), picture, clip);
    }
    Flush(setup, setup.url);
    try {
        AnkiConnectClient client(setup.url, setup.key);
        // Not every Anki refuses a duplicate when asked to, so look before sending anything,
        // and always look when Update existing card is enabled even if Allow duplicates is on.
        std::optional<NoteKey> key;
        if (ReaderApp::ShouldFindExisting(setup.duplicates, setup.update_existing)) {
            key = KeyOf(client, setup, card);
        }
        if (key) {
            const QList<qint64> existing = client.FindNotes(setup.scope, key->field, key->value);
            if (!existing.isEmpty()) {
                deck_index.Learn(SourceOf(setup, key->field), key->value, existing);
                if (!setup.update_existing) {
                    return Miner::Outcome{Miner::Outcome::Kind::Exists, existing, {}};
                }
                // The newest of them is brought up to date: what this lookup has something for,
                // and never the field Anki tells notes apart by or a field whose only marker is
                // {word-audio}. A field this lookup has nothing for keeps what it holds.
                const QString stamp = QString::number(Now());
                if (!picture.isEmpty()) {
                    card.screenshot_name = client.StoreMedia(
                        picture, QString::fromLatin1(Reader::ConsoleTraits::MediaPrefix) + QStringLiteral("%1.%2").arg(stamp, PictureExtension(picture)));
                }
                if (!clip.isEmpty()) {
                    card.audio_name =
                        client.StoreMedia(clip, QString::fromLatin1(Reader::ConsoleTraits::MediaPrefix) + QStringLiteral("%1.ogg").arg(stamp));
                }
                const QMap<QString, QString> fields = ReaderApp::CardBuilder::UpdateFields(setup.templates, card, key->field);
                const qint64 note = *std::max_element(existing.cbegin(), existing.cend());
                client.UpdateNote(note, fields, ReaderApp::CardBuilder::Tags(setup.tags, card));
                Miner::Outcome outcome{Miner::Outcome::Kind::Updated, existing, {}};
                outcome.picture = picture;
                return outcome;
            }
        }
        const QString stamp = QString::number(Now());
        if (!picture.isEmpty()) {
            card.screenshot_name = client.StoreMedia(
                picture, QString::fromLatin1(Reader::ConsoleTraits::MediaPrefix) + QStringLiteral("%1.%2").arg(stamp, PictureExtension(picture)));
        }
        if (!clip.isEmpty()) {
            card.audio_name =
                client.StoreMedia(clip, QString::fromLatin1(Reader::ConsoleTraits::MediaPrefix) + QStringLiteral("%1.ogg").arg(stamp));
        }
        // The word as somebody says it, when a field asks for it and the card has a word:
        // fetched now, and left out when it cannot be had.
        if (card.word && ReaderApp::CardBuilder::NeedsWordAudio(setup.templates.values())) {
            const QByteArray spoken =
                ReaderApp::WordAudio::Recording(card.word->expression, card.word->reading, setup.word_sources, setup.word_cache);
            if (!spoken.isEmpty()) {
                card.word_audio_name = client.StoreMedia(
                    spoken,
                    ReaderApp::WordAudio::FileName(card.word->expression, card.word->reading));
            }
        }
        const QMap<QString, QString> fields = ReaderApp::CardBuilder::Build(setup.templates, card);
        const ReaderApp::SourceAddress::Added added = ReaderApp::SourceAddress::AddNote(
            [&](const QMap<QString, QString>& with) {
                return client.AddNote(setup.deck, setup.model, with, ReaderApp::CardBuilder::Tags(setup.tags, card), setup.duplicates);
            },
            fields, setup.game_url, setup.game_title, setup.address_field);
        const qint64 id = added.id;
        if (!key) {
            try {
                key = KeyOf(client, setup, card);
            } catch (const ReaderApp::AnkiError&) {
                // The note is in; it just will not be remembered.
            }
        }
        if (key) {
            deck_index.Add(SourceOf(setup, key->field), key->value, id);
        }
        {
            QMutexLocker lock(&last_mutex);
            last_card = LastCard{id, setup.url, setup.key, {}, {}};
            if (key) {
                last_card.source = SourceOf(setup, key->field);
                last_card.value = key->value;
            }
        }
        Miner::Outcome outcome{Miner::Outcome::Kind::Added, {id}, {}};
        outcome.picture = picture;
        if (added.field != setup.address_field) {
            outcome.address_field = added.field;
        }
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
    // Cards that wait for an Anki that answers: tried every minute and a half while there are any.
    retry.setInterval(90000);
    connect(&retry, &QTimer::timeout, this, [this] {
        if (QueuedJobs().isEmpty() || ReaderSession::Instance().Settings().AnkiTransport() != QStringLiteral("ankiconnect")) {
            return;
        }
        const Setup setup = Snapshot();
        worker.start([setup] {
            if (const QString url = Reachable(setup); !url.isEmpty()) {
                Flush(setup, url);
            }
        });
    });
    retry.start();
}

Miner::~Miner() {
    stopping = true;
    worker.waitForDone();
    checker.waitForDone();
    indexer.waitForDone();
}

int Miner::Waiting() {
    return static_cast<int>(QueuedJobs().size());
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
                 std::function<void(const Outcome&)> callback, std::optional<bool> audio_chosen) {
    const Setup setup = Snapshot();
    if (!setup.problem.isEmpty()) {
        callback(Failed(setup.problem));
        return;
    }
    if (!setup.Complete()) {
        callback(Failed(tr("Anki isn't set up yet. Open Anki setup first")));
        return;
    }
    auto& session = ReaderSession::Instance();
    MediaCapture* media = session.Media();
    const qint64 id = presented.backlog_id;
    const bool is_current = session.Current() && session.Current()->backlog_id == id;
    const QStringList templates = setup.templates.values();
    using CardAudio = ReaderApp::ReaderSettings::CardAudio;
    const CardAudio audio = audio_chosen ? (*audio_chosen ? CardAudio::Always : CardAudio::Never)
                                       : session.Settings().CardAudioFor(
                                             session.GameKey(),
                                             ReaderApp::ReaderSettings::CardAudioOfValue(Games::AudioOf(session.GameKey())));
    const bool wants_picture = ReaderApp::CardBuilder::NeedsScreenshot(templates) && media;
    const bool wants_audio = audio != CardAudio::Never &&
                             ReaderApp::CardBuilder::NeedsAudio(templates) && media &&
                             (presented.line.audio_position >= 0 || media->HasKeptClip(id));
    const bool asks = audio == CardAudio::Ask && question;
    if (!wants_audio) {
        // Why a card goes without the line's audio, for the log a user shares (2026-12-03: every
        // card over a PC game on the Deck came without it).
        LOG_INFO(Frontend, "[Reader] Card without sentence audio: {}",
                 audio == CardAudio::Never ? "not asked for"
                 : !ReaderApp::CardBuilder::NeedsAudio(templates) ? "no field takes {audio}"
                 : !media ? "no media capture"
                                                                     : "the line has no place in the audio history");
    }
    const CardContext card = ContextOf(presented, setup, word, first, last);

    // Gather the media (each step may finish later), then hand over to the worker.
    const auto send = [this, setup, card, callback](const QByteArray& picture,
                                                    const QByteArray& clip) {
        worker.start([this, setup, card, picture, clip, callback] {
            const Outcome outcome = Send(setup, card, picture, clip);
            if (outcome.kind == Outcome::Kind::Added || outcome.kind == Outcome::Kind::Updated) {
                quiet_until = 0;
                KeepIndex(SourceOf(setup, FieldOf(setup)), setup.key, setup.model, true);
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
    const auto with_audio = [send, wants_audio, asks, question, callback, id, floor_id,
                             single_utterance,
                             position = presented.line.audio_position](const QByteArray& picture) {
        auto& current_session = ReaderSession::Instance();
        MediaCapture* capture = current_session.Media();
        if (!wants_audio || !capture) {
            send(picture, {});
            return;
        }
        capture->AudioClip(
            id, position, current_session.AudioEndFor(id),
            [send, picture, asks, question, callback](const MediaCapture::Clip& clip) {
                if (clip.IsEmpty()) {
                    LOG_INFO(Frontend, "[Reader] Card without sentence audio: no clip of the line");
                }
                if (clip.IsEmpty() || !asks) {
                    send(picture, clip.ogg);
                    return;
                }
                // The card is not sent before the answer. The picture is the one of the
                // moment the card was asked for.
                question(clip, [send, picture, clip, callback](std::optional<bool> keep) {
                    if (!keep) {
                        callback(Outcome{Outcome::Kind::Cancelled, {}, {}});
                    } else {
                        send(picture, *keep ? clip.ogg : QByteArray());
                    }
                });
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

void Miner::KeepIndex(const ReaderApp::AnkiIndex::Source& source, const QString& key,
                      const QString& model, bool ignore_quiet) {
    const bool load = !index_loaded.exchange(true);
    if (!load && ((!ignore_quiet && Now() < quiet_until.load()) ||
                  (!source.field.isEmpty() &&
                   deck_index.WhatIsDue(source, Now()) == ReaderApp::AnkiIndex::Due::Nothing))) {
        return;
    }
    if (index_busy.exchange(true)) {
        return;
    }
    indexer.start([this, source, load, key, model, ignore_quiet] {
        if (load) {
            // What was read before the app was closed answers until Anki is asked.
            deck_index.Load(IndexFile());
        }
        ReaderApp::AnkiIndex::Source actual = source;
        if (ignore_quiet || Now() >= quiet_until.load()) {
            QElapsedTimer took;
            took.start();
            try {
                AnkiConnectClient client(actual.url, key);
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
                }
            } catch (const std::exception& error) {
                quiet_until = Now() + QuietAfterFailureMs;
                LOG_WARNING(Frontend, "[Reader] Could not read the deck from Anki ({} ms): {}",
                            took.elapsed(), error.what());
            }
        }
        index_busy = false;
    });
}

Miner::Known Miner::KnownNow(const PresentedLine& presented, const LookupResult& word, int first,
                             int last) {
    const Setup setup = Snapshot();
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
    KeepIndex(source, setup.key);
    const auto key = KeyIn(setup, field, ContextOf(presented, setup, word, first, last));
    if (!key) {
        return known;
    }
    const ReaderApp::AnkiIndex::Found found = deck_index.Find(source, key->value);
    known.answer = found.answer;
    known.notes = found.notes;
    return known;
}

void Miner::Confirm(const PresentedLine& presented, const QList<LookupResult>& words, int first,
                    std::function<void(const Confirmed&)> callback, int root_last) {
    const Setup setup = Snapshot();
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
    checker.start([this, setup, cards, callback, generation] {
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
                const QList<QList<qint64>> found = client.FindNotesEach(setup.scope, field, values);
                const ReaderApp::AnkiIndex::Source source = SourceOf(setup, field);
                // The field may have been learnt just now: the copy of the deck can be made.
                if (!field.isEmpty()) {
                    KeepIndex(source, setup.key);
                }
                for (int i = 0; i < asked.size(); ++i) {
                    confirmed.notes[asked.at(i)] = found.at(i);
                    deck_index.Learn(source, values.at(i), found.at(i));
                }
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
                KeepIndex(SourceOf(setup, field), setup.key, setup.model, true);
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
#if READER_SDL_MAJOR == 3
    if (SDL_WasInit(SDL_INIT_AUDIO) == 0 && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
#else
    if (SDL_WasInit(SDL_INIT_AUDIO) == 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
#endif
        LOG_WARNING(Frontend, "[Reader] No sound to listen with: {}", SDL_GetError());
        return false;
    }
    SDL_AudioSpec wanted{};
    wanted.freq = static_cast<int>(Reader::AudioTap::SampleRate);
#if READER_SDL_MAJOR == 3
    wanted.format = SDL_AUDIO_S16;
    wanted.channels = Channels;
    auto* opened = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &wanted, nullptr, nullptr);
    if (!opened) {
        LOG_WARNING(Frontend, "[Reader] No sound device to listen with: {}", SDL_GetError());
        return false;
    }
    stream = opened;
    playing = std::move(samples);
    SDL_PutAudioStreamData(opened, playing->data(), static_cast<int>(playing->size() * sizeof(qint16)));
    SDL_FlushAudioStream(opened);
    SDL_ResumeAudioStreamDevice(opened);
#else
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
#endif
    poll.start();
    emit PlayingChanged(true);
    return true;
}

void ClipPlayer::Stop() {
    if (!IsPlaying()) {
        return;
    }
    poll.stop();
#if READER_SDL_MAJOR == 3
    SDL_DestroyAudioStream(static_cast<SDL_AudioStream*>(stream));
    stream = nullptr;
#else
    SDL_CloseAudioDevice(device);
    device = 0;
#endif
    playing.reset();
    emit PlayingChanged(false);
}

void ClipPlayer::Poll() {
#if READER_SDL_MAJOR == 3
    if (stream && SDL_GetAudioStreamQueued(static_cast<SDL_AudioStream*>(stream)) == 0) {
        Stop();
    }
#else
    if (device != 0 && SDL_GetQueuedAudioSize(device) == 0) {
        Stop();
    }
#endif
}

void Miner::Undo(std::function<void(bool undone, const QString& failure)> callback) {
    LastCard card;
    {
        QMutexLocker lock(&last_mutex);
        card = last_card;
        last_card = LastCard{};
    }
    if (card.note == 0) {
        callback(false, {});
        return;
    }
    worker.start([this, card, callback] {
        QString failure;
        try {
            AnkiConnectClient client(card.url, card.key);
            client.DeleteNotes({card.note});
            if (card.source) {
                // The deck's copy on this computer: the word has no note again.
                deck_index.Learn(*card.source, card.value, {});
            }
        } catch (const ReaderApp::AnkiError& error) {
            failure = error.Message();
        } catch (const std::exception& error) {
            failure = QString::fromUtf8(error.what());
        }
        if (!failure.isEmpty()) {
            // Still the last card: it can be tried again.
            QMutexLocker lock(&last_mutex);
            if (last_card.note == 0) {
                last_card = card;
            }
        }
        QMetaObject::invokeMethod(this, [callback, failure] { callback(failure.isEmpty(), failure); },
                                  Qt::QueuedConnection);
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
            AnkiConnectClient client(setup.url, setup.key);
            client.ShowNotes(notes);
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
