// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QImageWriter>
#include <cmath>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "reader/desktop/backdrop_blur.h"
#include "reader/desktop/media.h"
#include "reader/desktop/tests/test_util.h"

using namespace ReaderApp;

TEST_CASE("PcmTools: resampling keeps the length in time", "[reader][media]") {
    const std::vector<qint16> input{0, 0, 100, -100, 200, -200, 300, -300};
    REQUIRE(PcmTools::Resample(input, 2, 48000, 48000) == input);
    const std::vector<qint16> doubled = PcmTools::Resample(input, 2, 24000, 48000);
    REQUIRE(doubled.size() == 16);
    REQUIRE(doubled[0] == 0);
    REQUIRE(doubled[2] == 50);
    REQUIRE(doubled[3] == -50);
    REQUIRE(doubled[4] == 100);
    REQUIRE(PcmTools::Resample(input, 2, 48000, 24000) ==
            std::vector<qint16>{0, 0, 200, -200});
    REQUIRE(PcmTools::Resample({}, 2, 48000, 24000).empty());
}

TEST_CASE("PcmTools: trailing silence is dropped, with a little kept", "[reader][media]") {
    std::vector<qint16> input(20, 0);
    input[4] = 5000; // frame 2, left
    input[9] = -900; // frame 4, right
    REQUIRE(PcmTools::TrimTrailingSilence(input, 2, 180, 2).size() == 14); // frames 0..6
    REQUIRE(PcmTools::TrimTrailingSilence(input, 2, 180, 99).size() == 20);
    REQUIRE(PcmTools::TrimTrailingSilence(input, 2, 6000, 2).empty());
}

TEST_CASE("PcmTools: a clip is cut to what is said in it", "[reader][media]") {
    constexpr int Rate = 48000;
    const auto tone = [](std::vector<qint16>& samples, int from_ms, int to_ms, int level) {
        for (int i = from_ms * Rate / 1000; i < to_ms * Rate / 1000; ++i) {
            const auto value =
                static_cast<qint16>(level * std::sin(i * 2.0 * 3.141592653589793 * 300 / Rate));
            samples[i * 2] = value;
            samples[i * 2 + 1] = value;
        }
    };
    // Four seconds: a hiss all through, a click at 0.2 s, a voice from 1.0 to 2.5 s.
    std::vector<qint16> clip(Rate * 4 * 2);
    for (std::size_t i = 0; i < clip.size(); ++i) {
        clip[i] = static_cast<qint16>((i * 7919) % 41) - 20;
    }
    tone(clip, 200, 220, 9000);
    tone(clip, 1000, 2500, 6000);
    qint64 first = -1;
    const std::vector<qint16> voice = PcmTools::TrimToVoice(clip, 2, Rate, 180, 150, &first);
    const double seconds = static_cast<double>(voice.size()) / 2 / Rate;
    REQUIRE(seconds > 1.75);
    REQUIRE(seconds < 1.9);
    REQUIRE(first > Rate * 800 / 1000);
    REQUIRE(first < Rate * 900 / 1000);

    // Music under the whole line stays whole; a clip of hiss alone is nothing.
    std::vector<qint16> music(Rate * 2 * 2);
    tone(music, 0, 2000, 5000);
    REQUIRE(PcmTools::TrimToVoice(music, 2, Rate, 180, 150).size() == music.size());
    std::vector<qint16> hiss(Rate * 2 * 2);
    for (std::size_t i = 0; i < hiss.size(); ++i) {
        hiss[i] = static_cast<qint16>((i * 7919) % 41) - 20;
    }
    REQUIRE(PcmTools::TrimToVoice(hiss, 2, Rate, 180, 150).empty());
}

TEST_CASE("PcmTools: voice trim recovers late starts, soft edges, short lines, BGM and clean cutoffs",
          "[reader][media]") {
    constexpr int Rate = 48000;
    const auto add_tone = [](std::vector<qint16>& samples, int from_ms, int to_ms, double freq_hz,
                             int left_level, int right_level) {
        const int a = from_ms * Rate / 1000;
        const int b = to_ms * Rate / 1000;
        for (int i = a; i < b; ++i) {
            const double s = std::sin(i * 2.0 * 3.141592653589793 * freq_hz / Rate);
            const int l = std::clamp(static_cast<int>(samples[i * 2]) + static_cast<int>(left_level * s),
                                     -32768, 32767);
            const int r = std::clamp(static_cast<int>(samples[i * 2 + 1]) + static_cast<int>(right_level * s),
                                     -32768, 32767);
            samples[i * 2] = static_cast<qint16>(l);
            samples[i * 2 + 1] = static_cast<qint16>(r);
        }
    };

    // 1. Late start recovery: anchor sits at 600 ms (lookback = [0, 600 ms)), voice actually began
    //    at 250 ms (350 ms before anchor) and ended at 1800 ms.
    {
        std::vector<qint16> clip(Rate * 4 * 2, 0);
        add_tone(clip, 250, 1800, 600.0, 6000, 6000);
        VoiceTrimOptions opts;
        opts.anchor_frame = Rate * 600 / 1000;
        qint64 first = -1;
        const auto out = PcmTools::TrimToVoice(clip, 2, Rate, opts, &first);
        const double first_ms = static_cast<double>(first) * 1000.0 / Rate;
        const double end_ms = first_ms + static_cast<double>(out.size()) / 2 * 1000.0 / Rate;
        REQUIRE(first_ms < 120.0); // recovered before 250 ms + 200 ms padding
        REQUIRE(end_ms > 2000.0);
        REQUIRE(end_ms < 2200.0);
    }

    // 2. Previous line in lookback does NOT bleed into current line; padding stays clear of it.
    {
        std::vector<qint16> clip(Rate * 4 * 2, 0);
        add_tone(clip, 50, 480, 500.0, 6000, 6000);   // previous line ended 120 ms before anchor
        add_tone(clip, 700, 2000, 650.0, 6000, 6000); // current line starts 100 ms after anchor
        VoiceTrimOptions opts;
        opts.anchor_frame = Rate * 600 / 1000;
        qint64 first = -1;
        const auto out = PcmTools::TrimToVoice(clip, 2, Rate, opts, &first);
        const double first_ms = static_cast<double>(first) * 1000.0 / Rate;
        const double end_ms = first_ms + static_cast<double>(out.size()) / 2 * 1000.0 / Rate;
        REQUIRE(first_ms >= 480.0); // never steps back into previous line
        REQUIRE(first_ms <= 700.0);
        REQUIRE(end_ms > 2200.0);
        REQUIRE(end_ms < 2400.0);
    }

    // 3. Unvoiced line after a voiced line in lookback returns empty rather than stealing old audio.
    {
        std::vector<qint16> clip(Rate * 3 * 2, 0);
        add_tone(clip, 50, 450, 500.0, 6000, 6000);
        VoiceTrimOptions opts;
        opts.anchor_frame = Rate * 600 / 1000;
        REQUIRE(PcmTools::TrimToVoice(clip, 2, Rate, opts).empty());
    }

    // 4. Soft opening consonant (3.5% of peak) and soft trailing syllable after a 20 ms stop closure.
    {
        std::vector<qint16> clip(Rate * 4 * 2, 0);
        add_tone(clip, 800, 1000, 1200.0, 420, 420);   // quiet onset (~3.5% of 12000)
        add_tone(clip, 1000, 2000, 600.0, 12000, 12000);
        add_tone(clip, 2020, 2220, 1400.0, 420, 420);  // quiet ending after 20 ms closure
        VoiceTrimOptions opts;
        opts.lead_padding_ms = 100;
        opts.tail_padding_ms = 100;
        qint64 first = -1;
        const auto out = PcmTools::TrimToVoice(clip, 2, Rate, opts, &first);
        const double first_ms = static_cast<double>(first) * 1000.0 / Rate;
        const double end_ms = first_ms + static_cast<double>(out.size()) / 2 * 1000.0 / Rate;
        REQUIRE(first_ms <= 740.0);  // includes soft onset at 800 ms + padding
        REQUIRE(end_ms >= 2280.0);   // includes soft ending at 2220 ms + padding
    }

    // 5. Short 0.5 s voice inside a 20 s clip (2.5% of duration: used to fail 95th percentile!).
    {
        std::vector<qint16> clip(Rate * 20 * 2, 0);
        add_tone(clip, 400, 900, 600.0, 7000, 7000);
        VoiceTrimOptions opts;
        qint64 first = -1;
        const auto out = PcmTools::TrimToVoice(clip, 2, Rate, opts, &first);
        const double seconds = static_cast<double>(out.size()) / 2 / Rate;
        REQUIRE(seconds > 0.85);
        REQUIRE(seconds < 1.25);
    }

    // 6. Voice over continuous BGM (bass + moderate stereo music): trailing BGM is trimmed off.
    {
        std::vector<qint16> clip(Rate * 10 * 2, 0);
        // 80 Hz bass + opposing-phase stereo pad at 500 Hz (cancelled in mid) + moderate mono BGM at 440 Hz.
        add_tone(clip, 0, 10000, 80.0, 2500, 2500);
        add_tone(clip, 0, 10000, 500.0, 1500, -1500);
        add_tone(clip, 0, 10000, 440.0, 1000, 1000);
        // Mono voice from 0.5 s to 2.5 s at amplitude 2600 over the BGM.
        add_tone(clip, 500, 2500, 700.0, 2600, 2600);
        VoiceTrimOptions opts;
        qint64 first = -1;
        const auto out = PcmTools::TrimToVoice(clip, 2, Rate, opts, &first);
        const double first_ms = static_cast<double>(first) * 1000.0 / Rate;
        const double end_ms = first_ms + static_cast<double>(out.size()) / 2 * 1000.0 / Rate;
        REQUIRE(first_ms < 400.0);
        REQUIRE(end_ms > 2600.0);
        REQUIRE(end_ms < 3200.0); // 7 seconds of trailing BGM cleanly removed
    }

    // 7. Cutoff drops next-line bleed pressed against a bounded end, and drops SFX after a long pause.
    {
        std::vector<qint16> clip(Rate * 3400 / 1000 * 2, 0);
        add_tone(clip, 200, 2100, 600.0, 6000, 6000);  // line 1
        add_tone(clip, 3100, 3400, 650.0, 6000, 6000); // 300 ms bleed of line 2 after 1.0 s gap
        VoiceTrimOptions opts;
        opts.bounded_end = true;
        qint64 first = -1;
        const auto out = PcmTools::TrimToVoice(clip, 2, Rate, opts, &first);
        const double first_ms = static_cast<double>(first) * 1000.0 / Rate;
        const double end_ms = first_ms + static_cast<double>(out.size()) / 2 * 1000.0 / Rate;
        REQUIRE(end_ms > 2300.0);
        REQUIRE(end_ms < 2600.0); // next-line bleed cleanly cut off
    }
    {
        std::vector<qint16> clip(Rate * 8 * 2, 0);
        add_tone(clip, 200, 1200, 600.0, 6000, 6000);  // clause 1
        add_tone(clip, 2200, 3200, 600.0, 6000, 6000); // clause 2 after 1.0 s dramatic pause (kept!)
        add_tone(clip, 6000, 6600, 700.0, 6000, 6000); // unrelated SFX after 2.8 s silence (dropped!)
        VoiceTrimOptions opts;
        qint64 first = -1;
        const auto out = PcmTools::TrimToVoice(clip, 2, Rate, opts, &first);
        const double first_ms = static_cast<double>(first) * 1000.0 / Rate;
        const double end_ms = first_ms + static_cast<double>(out.size()) / 2 * 1000.0 / Rate;
        REQUIRE(end_ms > 3350.0);
        REQUIRE(end_ms < 3700.0);
    }

    // 8. User-requested lead-in (trim_start = false): keeps frame 0 while still cutting the end.
    {
        std::vector<qint16> clip(Rate * 6 * 2, 0);
        add_tone(clip, 800, 2200, 600.0, 6000, 6000);
        VoiceTrimOptions opts;
        opts.trim_start = false;
        opts.trim_end = true;
        qint64 first = -1;
        const auto out = PcmTools::TrimToVoice(clip, 2, Rate, opts, &first);
        const double end_ms = static_cast<double>(out.size()) / 2 * 1000.0 / Rate;
        REQUIRE(first == 0);
        REQUIRE(end_ms > 2350.0);
        REQUIRE(end_ms < 2700.0);
    }

    // 9. Joined multi-line card (single_utterance = false): preserves reading pauses between lines.
    {
        std::vector<qint16> clip(Rate * 10 * 2, 0);
        add_tone(clip, 400, 1800, 600.0, 6000, 6000);
        add_tone(clip, 4800, 6400, 650.0, 6000, 6000); // 3.0 s pause between two joined lines
        VoiceTrimOptions opts;
        opts.single_utterance = false;
        qint64 first = -1;
        const auto out = PcmTools::TrimToVoice(clip, 2, Rate, opts, &first);
        const double first_ms = static_cast<double>(first) * 1000.0 / Rate;
        const double end_ms = first_ms + static_cast<double>(out.size()) / 2 * 1000.0 / Rate;
        REQUIRE(first_ms < 300.0);
        REQUIRE(end_ms > 6550.0);
        REQUIRE(end_ms < 6900.0);
    }
}

TEST_CASE("PcmTools: the edges are faded", "[reader][media]") {
    std::vector<qint16> samples(16, 1000);
    PcmTools::FadeEdges(samples, 2, 2);
    REQUIRE(samples[0] == 0);
    REQUIRE(samples[2] == 500);
    REQUIRE(samples[4] == 1000);
    REQUIRE(samples[15] == 0);
    REQUIRE(samples[13] == 500);
    REQUIRE(samples[11] == 1000);
}

TEST_CASE("Letterbox: black bars are cut off, a dark picture is left whole", "[reader][media]") {
    QImage image(100, 60, QImage::Format_RGB32);
    image.fill(Qt::black);
    for (int y = 10; y < 50; ++y) {
        for (int x = 20; x < 90; ++x) {
            image.setPixel(x, y, qRgb(30, 60, 90));
        }
    }
    REQUIRE(Letterbox::Bounds(image) == QRect(20, 10, 70, 40));
    REQUIRE(Letterbox::Trim(image).size() == QSize(70, 40));

    QImage dark(100, 60, QImage::Format_RGB32);
    dark.fill(Qt::black);
    dark.setPixel(50, 30, qRgb(255, 255, 255));
    REQUIRE(Letterbox::Bounds(dark) == QRect(0, 0, 100, 60));
    dark.fill(Qt::black);
    REQUIRE(Letterbox::Bounds(dark) == QRect(0, 0, 100, 60));
    REQUIRE(Letterbox::Trim(dark).size() == QSize(100, 60));
}

TEST_CASE("Letterbox: a picture cropped to a ratio keeps its middle", "[reader][media]") {
    // A 20:9 phone screen with a 16:9 game in the middle: the sides go.
    REQUIRE(Letterbox::CropTo(QRect(0, 0, 2400, 1080), 16, 9) == QRect(240, 0, 1920, 1080));
    // A 4:3 picture cropped to 16:9: the top and bottom go.
    REQUIRE(Letterbox::CropTo(QRect(10, 20, 640, 480), 16, 9) == QRect(10, 80, 640, 360));
    // Already that shape, or no ratio: left as it is.
    REQUIRE(Letterbox::CropTo(QRect(0, 0, 1280, 720), 16, 9) == QRect(0, 0, 1280, 720));
    REQUIRE(Letterbox::CropTo(QRect(0, 0, 1281, 720), 16, 9) == QRect(0, 0, 1281, 720));
    REQUIRE(Letterbox::CropTo(QRect(0, 0, 800, 600), 0, 9) == QRect(0, 0, 800, 600));

    int across = 0, down = 0;
    REQUIRE(Letterbox::ParseRatio(QStringLiteral("16:10"), across, down));
    REQUIRE((across == 16 && down == 10));
    REQUIRE_FALSE(Letterbox::ParseRatio(QStringLiteral("bars"), across, down));
    REQUIRE_FALSE(Letterbox::ParseRatio(QStringLiteral("0:9"), across, down));

    // Black bars first, then the ratio: a 16:9 game in a 4:3 window with bars above and below,
    // asked for 4:3, comes out 4:3 from the game's middle.
    QImage image(400, 300, QImage::Format_RGB32);
    image.fill(Qt::black);
    for (int y = 37; y < 262; ++y) {
        for (int x = 0; x < 400; ++x) {
            image.setPixel(x, y, qRgb(30, 60, 90));
        }
    }
    REQUIRE(Letterbox::ForCard(image, QStringLiteral("bars")).size() == QSize(400, 225));
    REQUIRE(Letterbox::ForCard(image, QStringLiteral("4:3")).size() == QSize(300, 225));
}

TEST_CASE("EncodeCardPicture: WebP where chosen, a JPEG otherwise, cut as asked", "[reader][media]") {
    QImage image(640, 480, QImage::Format_RGB32);
    image.fill(Qt::black);
    for (int y = 60; y < 420; ++y) {
        for (int x = 0; x < 640; ++x) {
            image.setPixel(x, y, qRgb((x * 7) % 256, (y * 3) % 256, (x + y) % 256));
        }
    }
    const QByteArray jpeg = EncodeCardPicture(image, QStringLiteral("jpeg"), QStringLiteral("bars"));
    REQUIRE(PictureExtension(jpeg) == QStringLiteral("jpg"));
    REQUIRE(QImage::fromData(jpeg).size() == QSize(640, 360));
    const QByteArray cut = EncodeCardPicture(image, QStringLiteral("jpeg"), QStringLiteral("4:3"));
    REQUIRE(QImage::fromData(cut).size() == QSize(480, 360));
    if (QImageWriter::supportedImageFormats().contains("webp")) {
        const QByteArray webp = EncodeCardPicture(image, QStringLiteral("webp"), QStringLiteral("16:9"));
        REQUIRE(PictureExtension(webp) == QStringLiteral("webp"));
        REQUIRE(QImage::fromData(webp).size() == QSize(640, 360));
        REQUIRE(webp.size() < jpeg.size());
    } else {
        WARN("This Qt has no WebP plugin: only the JPEG fallback was tested");
        REQUIRE(PictureExtension(EncodeCardPicture(image, QStringLiteral("webp"), QStringLiteral("bars"))) == QStringLiteral("jpg"));
    }
}

TEST_CASE("EncodeOggOpus: a clip becomes a well-formed Ogg Opus stream", "[reader][media]") {
    // One second of a 440 Hz tone, stereo.
    std::vector<qint16> samples(48000 * 2);
    for (int i = 0; i < 48000; ++i) {
        const auto value = static_cast<qint16>(8000 * std::sin(i * 2.0 * 3.141592653589793 * 440 / 48000));
        samples[i * 2] = value;
        samples[i * 2 + 1] = value;
    }
    const QByteArray ogg = EncodeOggOpus(samples, 2);
    REQUIRE(ogg.size() > 2000);
    REQUIRE(ogg.size() < 40000); // a tenth of the 192,000 bytes that went in, or less

    // Walk the pages: each begins with OggS, carries a sound checksum and follows the last.
    int pages = 0;
    qsizetype at = 0;
    qint64 last_granule = -1;
    quint8 last_type = 0;
    while (at < ogg.size()) {
        REQUIRE(ogg.mid(at, 4) == QByteArray("OggS"));
        const quint8 type = static_cast<quint8>(ogg.at(at + 5));
        qint64 granule = 0;
        for (int i = 7; i >= 0; --i) {
            granule = (granule << 8) | static_cast<quint8>(ogg.at(at + 6 + i));
        }
        quint32 sequence = 0;
        quint32 stored = 0;
        for (int i = 3; i >= 0; --i) {
            sequence = (sequence << 8) | static_cast<quint8>(ogg.at(at + 18 + i));
            stored = (stored << 8) | static_cast<quint8>(ogg.at(at + 22 + i));
        }
        REQUIRE(sequence == static_cast<quint32>(pages));
        const int segments = static_cast<quint8>(ogg.at(at + 26));
        qsizetype body = 0;
        for (int i = 0; i < segments; ++i) {
            body += static_cast<quint8>(ogg.at(at + 27 + i));
        }
        const qsizetype size = 27 + segments + body;
        QByteArray page = ogg.mid(at, size);
        for (int i = 0; i < 4; ++i) {
            page[22 + i] = 0;
        }
        REQUIRE(OggCrc(page) == stored);
        if (pages == 0) {
            REQUIRE(type == 0x02);
            REQUIRE(ogg.mid(at + 28, 8) == QByteArray("OpusHead"));
            REQUIRE(ogg.at(at + 28 + 9) == 2); // channels
        } else if (pages == 1) {
            REQUIRE(ogg.mid(at + 28, 8) == QByteArray("OpusTags"));
        }
        last_granule = granule;
        last_type = type;
        at += size;
        ++pages;
    }
    REQUIRE(at == ogg.size());
    REQUIRE(pages >= 3);
    REQUIRE(last_type == 0x04);
    // The stream is as long as what went in, plus what the decoder skips at the start.
    REQUIRE(last_granule >= 48000);
    REQUIRE(last_granule < 48000 + 1000);

    REQUIRE(EncodeOggOpus(samples, 3).isEmpty());
    // Nothing in: still a stream that ends properly.
    REQUIRE(EncodeOggOpus({}, 2).contains("OpusHead"));
}

TEST_CASE("EncodeOggOpusAt: a clip at the PSP's rate lasts as long as it did", "[reader][media]") {
    // Two seconds of a tone at 44.1 kHz, stereo. Taken for 48 kHz as it is, it would last
    // 1.84 seconds and sound a tenth too high (a card made on Windows did).
    const int rate = 44100;
    std::vector<qint16> samples(static_cast<std::size_t>(rate) * 2 * 2);
    for (int i = 0; i < rate * 2; ++i) {
        const auto value = static_cast<qint16>(8000 * std::sin(i * 2.0 * 3.141592653589793 * 440 / rate));
        samples[i * 2] = value;
        samples[i * 2 + 1] = value;
    }
    const auto seconds = [](const QByteArray& ogg) {
        const qsizetype last = ogg.lastIndexOf("OggS");
        REQUIRE(last >= 0);
        qint64 granule = 0;
        for (int i = 7; i >= 0; --i) {
            granule = (granule << 8) | static_cast<quint8>(ogg.at(last + 6 + i));
        }
        // The granule counts 48 kHz samples, the encoder's lead-in among them.
        return static_cast<double>(granule) / OggOpusRate;
    };
    const double there = seconds(EncodeOggOpusAt(samples, 2, rate));
    CHECK(there > 1.98);
    CHECK(there < 2.05);
    // The same samples said to be at 48 kHz already are that much shorter.
    const double wrong = seconds(EncodeOggOpusAt(samples, 2, OggOpusRate));
    CHECK(wrong > 1.82);
    CHECK(wrong < 1.87);
}

TEST_CASE("DecodeOggOpus: a kept clip plays back as long and as loud as it was", "[reader][media]") {
    // A second and a half of a tone at 48 kHz, stereo, as a line's clip is encoded.
    const int frames = OggOpusRate * 3 / 2;
    std::vector<qint16> samples(static_cast<std::size_t>(frames) * 2);
    for (int i = 0; i < frames; ++i) {
        const auto value = static_cast<qint16>(8000 * std::sin(i * 2.0 * 3.141592653589793 * 440 / OggOpusRate));
        samples[i * 2] = value;
        samples[i * 2 + 1] = value;
    }
    int channels = 0;
    const std::vector<qint16> back = DecodeOggOpus(EncodeOggOpus(samples, 2), channels);
    REQUIRE(channels == 2);
    // The encoder's lead-in and the last packet's padding are taken off again.
    CHECK(back.size() == samples.size());
    int loudest = 0;
    for (const qint16 value : back) {
        loudest = std::max(loudest, std::abs(static_cast<int>(value)));
    }
    CHECK(loudest > 6500);
    CHECK(loudest < 9500);
    // What is not an Ogg Opus file gives nothing.
    CHECK(DecodeOggOpus(QByteArray("not a clip"), channels).empty());
    CHECK(channels == 0);
    CHECK(DecodeOggOpus({}, channels).empty());
}

TEST_CASE("Blurred: an edge is spread, a flat picture and its size are kept", "[reader][media]") {
    QImage flat(40, 30, QImage::Format_RGB32);
    flat.fill(QColor(30, 60, 90));
    const QImage same = ReaderApp::Blurred(flat, 4.0);
    REQUIRE(same.size() == flat.size());
    REQUIRE(same.pixel(0, 0) == flat.pixel(0, 0));
    REQUIRE(same.pixel(20, 15) == flat.pixel(20, 15));

    // Black on the left, white on the right: after the blur the edge is a slope, the far ends
    // still black and white, and nothing is brighter or darker than before.
    QImage edge(80, 20, QImage::Format_RGB32);
    for (int y = 0; y < edge.height(); ++y) {
        for (int x = 0; x < edge.width(); ++x) {
            edge.setPixel(x, y, x < 40 ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
        }
    }
    const QImage soft = ReaderApp::Blurred(edge, 4.0);
    REQUIRE(qRed(soft.pixel(0, 10)) == 0);
    REQUIRE(qRed(soft.pixel(79, 10)) == 255);
    REQUIRE(qRed(soft.pixel(38, 10)) > 40);
    REQUIRE(qRed(soft.pixel(41, 10)) < 215);
    for (int x = 1; x < edge.width(); ++x) {
        REQUIRE(qRed(soft.pixel(x, 10)) >= qRed(soft.pixel(x - 1, 10)));
    }
    // Too small a radius, and no picture: as they came.
    REQUIRE(ReaderApp::Blurred(edge, 0.2).pixel(39, 10) == edge.pixel(39, 10));
    REQUIRE(ReaderApp::Blurred(QImage(), 4.0).isNull());
}
