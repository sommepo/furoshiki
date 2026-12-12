// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <opus.h>
#include <QBuffer>
#include <QImageWriter>
#include <QStringList>
#include "reader/desktop/media.h"
#include "reader/core/console.h"

namespace ReaderApp {

std::vector<qint16> PcmTools::Resample(const std::vector<qint16>& input, int channels,
                                       int from_rate, int to_rate) {
    if (channels <= 0 || from_rate <= 0 || to_rate <= 0) {
        return {};
    }
    const std::size_t in_frames = input.size() / static_cast<std::size_t>(channels);
    if (in_frames == 0 || from_rate == to_rate) {
        return std::vector<qint16>(input.begin(), input.begin() + in_frames * channels);
    }
    const std::size_t out_frames =
        static_cast<std::size_t>(static_cast<qint64>(in_frames) * to_rate / from_rate);
    std::vector<qint16> out(out_frames * channels);
    const double step = static_cast<double>(from_rate) / to_rate;
    for (std::size_t i = 0; i < out_frames; ++i) {
        const double position = static_cast<double>(i) * step;
        const std::size_t index =
            std::min(static_cast<std::size_t>(std::floor(position)), in_frames - 1);
        const std::size_t next = std::min(index + 1, in_frames - 1);
        const double fraction = position - static_cast<double>(index);
        for (int c = 0; c < channels; ++c) {
            const int a = input[index * channels + c];
            const int b = input[next * channels + c];
            out[i * channels + c] = static_cast<qint16>(a + (b - a) * fraction);
        }
    }
    return out;
}

std::vector<qint16> PcmTools::TrimTrailingSilence(const std::vector<qint16>& input, int channels,
                                                  int threshold, int padding_frames) {
    if (channels <= 0) {
        return {};
    }
    const qint64 frames = static_cast<qint64>(input.size()) / channels;
    qint64 last = -1;
    for (qint64 frame = frames - 1; frame >= 0 && last < 0; --frame) {
        for (int c = 0; c < channels; ++c) {
            if (std::abs(static_cast<int>(input[frame * channels + c])) > threshold) {
                last = frame;
                break;
            }
        }
    }
    if (last < 0) {
        return {};
    }
    const qint64 keep = std::min(last + 1 + padding_frames, frames);
    return std::vector<qint16>(input.begin(), input.begin() + keep * channels);
}

std::vector<qint16> PcmTools::TrimToVoice(const std::vector<qint16>& input, int channels,
                                          int rate, int threshold, int padding_ms,
                                          qint64* first_frame) {
    VoiceTrimOptions options;
    options.threshold = threshold;
    options.lead_padding_ms = padding_ms;
    options.tail_padding_ms = padding_ms;
    return TrimToVoice(input, channels, rate, options, first_frame);
}

std::vector<qint16> PcmTools::TrimToVoice(const std::vector<qint16>& input, int channels,
                                          int rate, const VoiceTrimOptions& options,
                                          qint64* first_frame) {
    if (first_frame) {
        *first_frame = 0;
    }
    if (channels <= 0 || rate <= 0) {
        return {};
    }
    const qint64 frames = static_cast<qint64>(input.size()) / channels;
    const qint64 anchor = std::clamp<qint64>(options.anchor_frame, 0, frames);
    const auto fallback = [&]() -> std::vector<qint16> {
        // Without a clear voice/background separation (steady BGM or very short clip), avoid
        // keeping the entire pre-line lookback buffer; keep a small cushion before `anchor`, or
        // keep from frame 0 when a fixed lead-in is configured.
        const qint64 cushion = static_cast<qint64>(rate) * 100 / 1000;
        const qint64 from = options.trim_start && anchor > 0 ? std::max<qint64>(anchor - cushion, 0) : 0;
        std::vector<qint16> slice(input.begin() + from * channels, input.begin() + frames * channels);
        if (options.trim_end) {
            slice = TrimTrailingSilence(slice, channels, options.threshold,
                                        static_cast<int>(static_cast<qint64>(rate) * options.tail_padding_ms / 1000));
        }
        if (!slice.empty() && first_frame) {
            *first_frame = from;
        }
        return slice;
    };

    const qint64 window = std::max<qint64>(rate / 50, 1); // 20 ms
    const qint64 windows = frames / window;
    if (windows < 4) {
        return fallback();
    }

    // Speech-band (200-3400 Hz) energy on the mid/mono signal attenuates bass/rumble/cymbals and
    // wide stereo BGM while keeping human voices (including deep male voices) intact. Also keep
    // full-band RMS so low-frequency-only clips are not mistaken for silence.
    constexpr double Pi = 3.14159265358979323846;
    const double hp_alpha = 1.0 / (1.0 + 2.0 * Pi * 200.0 / static_cast<double>(rate));
    const double lp_w = 2.0 * Pi * 3400.0 / static_cast<double>(rate);
    const double lp_alpha = lp_w / (1.0 + lp_w);
    double prev_x = 0.0;
    double prev_hp = 0.0;
    double prev_lp = 0.0;

    std::vector<double> loud(static_cast<std::size_t>(windows));
    std::vector<double> full(static_cast<std::size_t>(windows));
    for (qint64 w = 0; w < windows; ++w) {
        double bp_sum = 0.0;
        double full_sum = 0.0;
        const qint64 base = w * window;
        for (qint64 f = 0; f < window; ++f) {
            const std::size_t at = static_cast<std::size_t>((base + f) * channels);
            double mono = 0.0;
            for (int c = 0; c < channels; ++c) {
                const double v = input[at + static_cast<std::size_t>(c)];
                mono += v;
                full_sum += v * v;
            }
            mono /= static_cast<double>(channels);
            const double hp = hp_alpha * (prev_hp + mono - prev_x);
            const double lp = prev_lp + lp_alpha * (hp - prev_lp);
            prev_x = mono;
            prev_hp = hp;
            prev_lp = lp;
            bp_sum += lp * lp;
        }
        loud[static_cast<std::size_t>(w)] = std::sqrt(bp_sum / static_cast<double>(window));
        full[static_cast<std::size_t>(w)] =
            std::sqrt(full_sum / static_cast<double>(window * channels));
    }

    // Measure peak from a fixed top duration (~100 ms, 5th loudest 20 ms window) rather than a
    // percentage of the clip so short lines inside a 20 s buffer are never drowned out by silence
    // while single 20-40 ms clicks are still ignored.
    const std::size_t peak_rank = std::min<std::size_t>(loud.size() / 2, 4);
    std::vector<double> sorted = loud;
    std::sort(sorted.begin(), sorted.end());
    const double quiet = sorted[sorted.size() / 10];
    const double peak = sorted[sorted.size() - 1 - peak_rank];

    std::vector<double> full_sorted = full;
    std::sort(full_sorted.begin(), full_sorted.end());
    const double full_peak = full_sorted[full_sorted.size() - 1 - peak_rank];
    const double abs_high = options.threshold / 3.0;
    const double abs_low = options.threshold / 6.0;
    if (full_peak <= abs_high) {
        return {};
    }
    if (peak <= abs_high) {
        // Sound exists only outside the speech band (for example low-frequency SFX).
        return fallback();
    }
    // Steady music or ambience without clear speech bursts standing above it.
    if (peak < quiet * 1.8) {
        return fallback();
    }

    // Dual-threshold hysteresis: confirm real speech with `high_gate` (>= 60 ms run), then
    // expand each island's edges down to `low_gate` across brief stop-consonant closures (<= 40 ms)
    // so quiet opening consonants and soft trailing syllables are preserved.
    const double high_gate = std::max({quiet * 1.8, peak * 0.06, abs_high});
    const double low_gate = std::max({quiet * 1.25, peak * 0.02, abs_low});
    constexpr qint64 ConfirmRun = 3; // 60 ms
    constexpr qint64 ClosureBridge = 2; // 40 ms

    struct Island {
        qint64 start;
        qint64 end; // inclusive window index
    };
    std::vector<Island> islands;
    qint64 run = 0;
    qint64 seed_start = -1;
    const auto add_seed = [&](qint64 s, qint64 e) {
        // Expand left while within ClosureBridge of a window above low_gate.
        qint64 gap = 0;
        for (qint64 w = s - 1; w >= 0; --w) {
            if (loud[static_cast<std::size_t>(w)] > low_gate) {
                s = w;
                gap = 0;
            } else if (++gap > ClosureBridge) {
                break;
            }
        }
        // Expand right similarly.
        gap = 0;
        for (qint64 w = e + 1; w < windows; ++w) {
            if (loud[static_cast<std::size_t>(w)] > low_gate) {
                e = w;
                gap = 0;
            } else if (++gap > ClosureBridge) {
                break;
            }
        }
        if (!islands.empty() && s <= islands.back().end + 1 + ClosureBridge) {
            islands.back().end = std::max(islands.back().end, e);
        } else {
            islands.push_back(Island{s, e});
        }
    };
    for (qint64 w = 0; w < windows; ++w) {
        if (loud[static_cast<std::size_t>(w)] > high_gate) {
            if (++run == ConfirmRun) {
                seed_start = w - ConfirmRun + 1;
            }
        } else {
            if (seed_start >= 0) {
                add_seed(seed_start, w - 1);
                seed_start = -1;
            }
            run = 0;
        }
    }
    if (seed_start >= 0) {
        add_seed(seed_start, windows - 1);
    }
    if (islands.empty()) {
        return {};
    }

    const qint64 anchor_w = std::clamp<qint64>(anchor / window, 0, windows);
    std::size_t first_idx = islands.size();
    if (options.trim_start) {
        // Prefer an utterance already speaking across `anchor_w` (recovers late start timestamps
        // into the lookback buffer without grabbing a separate earlier line).
        for (std::size_t i = 0; i < islands.size(); ++i) {
            if (islands[i].start <= anchor_w && islands[i].end >= anchor_w) {
                first_idx = i;
                break;
            }
        }
        if (first_idx == islands.size()) {
            // Otherwise take the first speech starting at or after `anchor_w`.
            for (std::size_t i = 0; i < islands.size(); ++i) {
                if (islands[i].start >= anchor_w) {
                    first_idx = i;
                    break;
                }
            }
        }
        if (first_idx == islands.size()) {
            // Everything at/after the line's start was silent (e.g. unvoiced line after a voiced
            // line in lookback): do not steal the previous line's voice.
            return {};
        }
        // Skip a brief leading UI click (< 160 ms) separated by >= 400 ms from real speech (>= 300 ms).
        while (first_idx + 1 < islands.size()) {
            const Island& cur = islands[first_idx];
            const Island& next = islands[first_idx + 1];
            const qint64 cur_len = cur.end - cur.start + 1;
            const qint64 gap = next.start - cur.end - 1;
            const qint64 next_len = next.end - next.start + 1;
            if (cur_len < 8 && gap >= 20 && next_len >= 15 && next.start - anchor_w <= 150) {
                ++first_idx;
            } else {
                break;
            }
        }
    } else {
        // Fixed lead-in configured: keep from frame 0 and anchor end-trimming on the line's speech.
        for (std::size_t i = 0; i < islands.size(); ++i) {
            if (islands[i].end >= anchor_w) {
                first_idx = i;
                break;
            }
        }
        if (first_idx == islands.size()) {
            first_idx = 0;
        }
    }

    // Choose the sentence cutoff point: merge internal clause pauses, stop before long post-line
    // silence (trailing SFX/BGM swells) or a short click/next-line bleed pressed against the end.
    std::size_t last_idx = islands.size() - 1;
    if (options.trim_end) {
        if (!options.single_utterance) {
            last_idx = islands.size() - 1;
        } else {
            constexpr qint64 MaxInternalGap = 90; // 1800 ms
            constexpr qint64 TailBleedGap = 25;   // 500 ms
            const qint64 tail_bleed_max = options.bounded_end ? 20 : 8; // 400 ms bounded / 160 ms unbounded
            last_idx = first_idx;
            qint64 spoken = islands[first_idx].end - islands[first_idx].start + 1;
            for (std::size_t i = first_idx + 1; i < islands.size(); ++i) {
                const qint64 gap = islands[i].start - islands[last_idx].end - 1;
                const qint64 len = islands[i].end - islands[i].start + 1;
                const bool at_tail = i + 1 == islands.size() && islands[i].end >= windows - 5;
                if (spoken >= 12 && gap >= MaxInternalGap) {
                    // Long silence after confirmed speech: only keep a much longer later segment
                    // if what came before was tiny (< 400 ms, e.g. a sound effect before speech).
                    if (spoken < 20 && len >= spoken * 3 && !at_tail) {
                        last_idx = i;
                        spoken += len;
                        continue;
                    }
                    break;
                }
                if (spoken >= 12 && at_tail && gap >= TailBleedGap && len <= tail_bleed_max) {
                    // Short burst at the very end after a clear pause: advance click or next-line bleed.
                    break;
                }
                last_idx = i;
                spoken += len;
            }
        }
    }

    const qint64 lead_pad = static_cast<qint64>(rate) * options.lead_padding_ms / 1000;
    const qint64 tail_pad = static_cast<qint64>(rate) * options.tail_padding_ms / 1000;
    qint64 begin = 0;
    if (options.trim_start) {
        begin = std::max<qint64>(islands[first_idx].start * window - lead_pad, 0);
        // Never let lead padding step back into a skipped earlier line or UI click.
        if (first_idx > 0) {
            const qint64 prev_end = (islands[first_idx - 1].end + 1) * window;
            begin = std::max(begin, prev_end);
        }
    }
    qint64 end = frames;
    if (options.trim_end) {
        end = std::min<qint64>((islands[last_idx].end + 1) * window + tail_pad, frames);
        // Never let tail padding step forward into a dropped click or next-line bleed.
        if (last_idx + 1 < islands.size()) {
            const qint64 next_start = islands[last_idx + 1].start * window;
            end = std::min(end, next_start);
        }
    }
    if (begin >= end) {
        return {};
    }
    if (first_frame) {
        *first_frame = begin;
    }
    return std::vector<qint16>(input.begin() + begin * channels, input.begin() + end * channels);
}

void PcmTools::FadeEdges(std::vector<qint16>& samples, int channels, int frames) {
    if (channels <= 0) {
        return;
    }
    const qint64 total = static_cast<qint64>(samples.size()) / channels;
    const qint64 n = std::min<qint64>(frames, total / 2);
    for (qint64 i = 0; i < n; ++i) {
        const float gain = static_cast<float>(i) / static_cast<float>(n);
        for (int c = 0; c < channels; ++c) {
            const qint64 head = i * channels + c;
            const qint64 tail = (total - 1 - i) * channels + c;
            samples[head] = static_cast<qint16>(samples[head] * gain);
            samples[tail] = static_cast<qint16>(samples[tail] * gain);
        }
    }
}

QRect Letterbox::Bounds(const QImage& source) {
    const QRect full(0, 0, source.width(), source.height());
    if (source.isNull() || source.width() <= 0 || source.height() <= 0) {
        return full;
    }
    const QImage image = source.format() == QImage::Format_RGB32 ||
                                 source.format() == QImage::Format_ARGB32
                             ? source
                             : source.convertToFormat(QImage::Format_RGB32);
    const int width = image.width();
    const int height = image.height();
    const auto row_black = [&image, width](int y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < width; ++x) {
            if ((line[x] & 0x00FFFFFF) != 0) {
                return false;
            }
        }
        return true;
    };
    const auto column_black = [&image](int x, int top, int bottom) {
        for (int y = top; y < bottom; ++y) {
            const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            if ((line[x] & 0x00FFFFFF) != 0) {
                return false;
            }
        }
        return true;
    };
    int top = 0;
    while (top < height && row_black(top)) {
        ++top;
    }
    if (top == height) {
        return full;
    }
    int bottom = height;
    while (bottom > top && row_black(bottom - 1)) {
        --bottom;
    }
    int left = 0;
    while (left < width && column_black(left, top, bottom)) {
        ++left;
    }
    int right = width;
    while (right > left && column_black(right - 1, top, bottom)) {
        --right;
    }
    const QRect trimmed(left, top, right - left, bottom - top);
    const bool keeps_enough = static_cast<qint64>(trimmed.width()) * trimmed.height() * 10 >=
                              static_cast<qint64>(width) * height * 3;
    return keeps_enough ? trimmed : full;
}

QImage Letterbox::Trim(const QImage& image) {
    const QRect bounds = Bounds(image);
    if (bounds.width() == image.width() && bounds.height() == image.height()) {
        return image;
    }
    return image.copy(bounds);
}

QRect Letterbox::CropTo(const QRect& bounds, int across, int down) {
    if (across <= 0 || down <= 0 || bounds.width() <= 0 || bounds.height() <= 0) {
        return bounds;
    }
    const qint64 width = bounds.width(), height = bounds.height();
    // Wider than the shape: as tall as it is, the width cut. Else as wide, the height cut.
    if (width * down > height * across) {
        const int cut = static_cast<int>(height * across / down);
        return width - cut <= 1 ? bounds : QRect(bounds.x() + static_cast<int>((width - cut) / 2), bounds.y(), cut, bounds.height());
    }
    const int cut = static_cast<int>(width * down / across);
    return height - cut <= 1 ? bounds : QRect(bounds.x(), bounds.y() + static_cast<int>((height - cut) / 2), bounds.width(), cut);
}

bool Letterbox::ParseRatio(const QString& text, int& across, int& down) {
    const QStringList parts = text.split(QLatin1Char(':'));
    if (parts.size() != 2) {
        return false;
    }
    bool ok_across = false, ok_down = false;
    across = parts[0].trimmed().toInt(&ok_across);
    down = parts[1].trimmed().toInt(&ok_down);
    return ok_across && ok_down && across > 0 && down > 0 && across <= 100 && down <= 100;
}

QImage Letterbox::ForCard(const QImage& image, const QString& crop) {
    QRect place = Bounds(image);
    int across = 0, down = 0;
    if (ParseRatio(crop, across, down)) {
        place = CropTo(place, across, down);
    }
    if (place == image.rect()) {
        return image;
    }
    return image.copy(place);
}

QByteArray EncodeCardPicture(const QImage& image, const QString& format, const QString& crop) {
    const QImage picture = Letterbox::ForCard(image, crop);
    QByteArray bytes;
    const auto write = [&picture, &bytes](const char* type, int quality) {
        bytes.clear();
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        return picture.save(&buffer, type, quality) && !bytes.isEmpty();
    };
    // WebP at 80 is about the size of a JPEG at 60 and looks like one at 88.
    if (format == QStringLiteral("webp") && QImageWriter::supportedImageFormats().contains("webp") &&
        write("WEBP", 80)) {
        return bytes;
    }
    if (write("JPG", 88) || write("PNG", -1)) {
        return bytes;
    }
    return {};
}

QString PictureExtension(const QByteArray& bytes) {
    if (bytes.startsWith("\x89PNG")) {
        return QStringLiteral("png");
    }
    if (bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP") {
        return QStringLiteral("webp");
    }
    return QStringLiteral("jpg");
}

// ---- Ogg Opus ----

namespace {

constexpr int OpusRate = 48000;
constexpr int FrameSamples = 960; // 20 ms
constexpr int PacketsPerPage = 50; // one second: well under the 255 segments a page can hold

const std::array<quint32, 256>& CrcTable() {
    static const std::array<quint32, 256> table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 r = i << 24;
            for (int bit = 0; bit < 8; ++bit) {
                r = (r & 0x80000000U) ? (r << 1) ^ 0x04C11DB7U : r << 1;
            }
            t[i] = r;
        }
        return t;
    }();
    return table;
}

void PutLe(QByteArray& out, quint64 value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out.append(static_cast<char>((value >> (8 * i)) & 0xFF));
    }
}

/// One Ogg page holding whole packets.
QByteArray Page(const QList<QByteArray>& packets, quint8 header_type, qint64 granule,
                quint32 serial, quint32 sequence) {
    QByteArray lacing;
    QByteArray body;
    for (const QByteArray& packet : packets) {
        qsizetype left = packet.size();
        while (left >= 255) {
            lacing.append(static_cast<char>(255));
            left -= 255;
        }
        lacing.append(static_cast<char>(left));
        body += packet;
    }
    QByteArray page;
    page.append("OggS", 4);
    page.append('\0'); // version
    page.append(static_cast<char>(header_type));
    PutLe(page, static_cast<quint64>(granule), 8);
    PutLe(page, serial, 4);
    PutLe(page, sequence, 4);
    PutLe(page, 0, 4); // checksum, filled in below
    page.append(static_cast<char>(lacing.size()));
    page += lacing;
    page += body;
    const quint32 crc = OggCrc(page);
    for (int i = 0; i < 4; ++i) {
        page[22 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
    }
    return page;
}

} // namespace

quint32 OggCrc(const QByteArray& data) {
    const auto& table = CrcTable();
    quint32 crc = 0;
    for (const char byte : data) {
        crc = (crc << 8) ^ table[((crc >> 24) & 0xFF) ^ static_cast<quint8>(byte)];
    }
    return crc;
}

QByteArray EncodeOggOpusAt(const std::vector<qint16>& samples, int channels, int rate,
                           int bitrate) {
    if (rate == OggOpusRate) {
        return EncodeOggOpus(samples, channels, bitrate);
    }
    return EncodeOggOpus(PcmTools::Resample(samples, channels, rate, OggOpusRate), channels,
                         bitrate);
}

QByteArray EncodeOggOpus(const std::vector<qint16>& samples, int channels, int bitrate) {
    if (channels != 1 && channels != 2) {
        return {};
    }
    int error = OPUS_OK;
    OpusEncoder* encoder = opus_encoder_create(OpusRate, channels, OPUS_APPLICATION_AUDIO, &error);
    if (!encoder || error != OPUS_OK) {
        return {};
    }
    opus_encoder_ctl(encoder, OPUS_SET_BITRATE(bitrate));
    opus_int32 lookahead = 0;
    opus_encoder_ctl(encoder, OPUS_GET_LOOKAHEAD(&lookahead));

    const quint32 serial = 0x45524452; // any number: a file has one stream
    quint32 sequence = 0;
    QByteArray out;

    QByteArray head;
    head.append("OpusHead", 8);
    head.append('\1'); // version
    head.append(static_cast<char>(channels));
    PutLe(head, static_cast<quint64>(lookahead), 2); // pre-skip
    PutLe(head, OpusRate, 4);                        // the rate of what was put in
    PutLe(head, 0, 2);                               // output gain
    head.append('\0');                               // channel mapping family: mono or stereo
    out += Page({head}, 0x02, 0, serial, sequence++);

    QByteArray tags;
    tags.append("OpusTags", 8);
    const QByteArray vendor = Reader::ConsoleTraits::AppName;
    PutLe(tags, static_cast<quint64>(vendor.size()), 4);
    tags += vendor;
    PutLe(tags, 0, 4); // no comments
    out += Page({tags}, 0x00, 0, serial, sequence++);

    const qint64 total_frames = static_cast<qint64>(samples.size()) / channels;
    // The decoder throws the encoder's lookahead away at the start, so that much is fed in
    // again at the end for the last of the sound to come out.
    const qint64 to_encode = total_frames + lookahead;
    const qint64 packets = (to_encode + FrameSamples - 1) / FrameSamples;
    std::vector<qint16> frame(static_cast<std::size_t>(FrameSamples) * channels);
    std::array<unsigned char, 4000> packet{};
    QList<QByteArray> pending;
    int segments = 0;
    qint64 position = 0; // samples encoded so far, the lookahead included
    for (qint64 index = 0; index < packets; ++index) {
        std::fill(frame.begin(), frame.end(), qint16{0});
        const qint64 available = std::clamp<qint64>(total_frames - position, 0, FrameSamples);
        if (available > 0) {
            std::copy_n(samples.begin() + position * channels, available * channels,
                        frame.begin());
        }
        const opus_int32 size = opus_encode(encoder, frame.data(), FrameSamples, packet.data(),
                                            static_cast<opus_int32>(packet.size()));
        if (size < 0) {
            opus_encoder_destroy(encoder);
            return {};
        }
        // A page holds at most 255 segments of at most 255 bytes.
        const int needed = size / 255 + 1;
        if (!pending.isEmpty() && (segments + needed > 255 || pending.size() >= PacketsPerPage)) {
            out += Page(pending, 0x00, std::min(position, to_encode), serial, sequence++);
            pending.clear();
            segments = 0;
        }
        pending.append(QByteArray(reinterpret_cast<const char*>(packet.data()), size));
        segments += needed;
        position += FrameSamples;
    }
    // The last page says where the sound truly ends, which tells the decoder how much of the
    // last packet is padding.
    out += Page(pending, 0x04, to_encode, serial, sequence++);
    opus_encoder_destroy(encoder);
    return out;
}

std::vector<qint16> DecodeOggOpus(const QByteArray& ogg, int& channels) {
    channels = 0;
    // The packets, put together again from the pages' segments.
    QList<QByteArray> packets;
    QByteArray partial;
    qint64 last_granule = -1;
    qsizetype at = 0;
    while (at + 27 <= ogg.size()) {
        if (ogg.mid(at, 4) != "OggS") {
            return {};
        }
        const auto byte = [&](qsizetype i) { return static_cast<quint8>(ogg[i]); };
        qint64 granule = 0;
        for (int i = 7; i >= 0; --i) {
            granule = (granule << 8) | byte(at + 6 + i);
        }
        const int segments = byte(at + 26);
        qsizetype body = at + 27 + segments;
        if (body > ogg.size()) {
            return {};
        }
        for (int i = 0; i < segments; ++i) {
            const int length = byte(at + 27 + i);
            if (body + length > ogg.size()) {
                return {};
            }
            partial += ogg.mid(body, length);
            body += length;
            if (length < 255) {
                packets.append(partial);
                partial.clear();
            }
        }
        if (granule >= 0) {
            last_granule = granule; // a page that ends no packet says -1
        }
        at = body;
    }
    if (packets.size() < 2 || !packets[0].startsWith("OpusHead") || packets[0].size() < 19) {
        return {};
    }
    const QByteArray& head = packets[0];
    channels = static_cast<quint8>(head[9]);
    const int pre_skip = static_cast<quint8>(head[10]) | (static_cast<quint8>(head[11]) << 8);
    if (channels != 1 && channels != 2) {
        channels = 0;
        return {};
    }
    int error = OPUS_OK;
    OpusDecoder* decoder = opus_decoder_create(OpusRate, channels, &error);
    if (!decoder || error != OPUS_OK) {
        channels = 0;
        return {};
    }
    std::vector<qint16> out;
    std::vector<qint16> frame(static_cast<std::size_t>(5760) * channels); // 120 ms, the longest
    for (qsizetype i = 2; i < packets.size(); ++i) {
        const QByteArray& packet = packets[i];
        const int got = opus_decode(decoder, reinterpret_cast<const unsigned char*>(packet.constData()),
                                    static_cast<opus_int32>(packet.size()), frame.data(), 5760, 0);
        if (got < 0) {
            break;
        }
        out.insert(out.end(), frame.begin(), frame.begin() + static_cast<qsizetype>(got) * channels);
    }
    opus_decoder_destroy(decoder);
    // The encoder's lookahead at the start, and the padding of the last packet past where the
    // last page says the sound ends.
    qint64 frames = static_cast<qint64>(out.size()) / channels;
    qint64 end = last_granule >= 0 ? std::min(frames, last_granule) : frames;
    const qint64 start = std::min<qint64>(pre_skip, end);
    return std::vector<qint16>(out.begin() + start * channels, out.begin() + end * channels);
}

} // namespace ReaderApp
