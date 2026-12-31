// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <vector>
#include <QByteArray>
#include <QImage>
#include <QRect>

struct OpusEncoder;

namespace ReaderApp {

/// Options for PcmTools::TrimToVoice.
struct VoiceTrimOptions {
    int threshold{180};        ///< Peak amplitude floor below which audio counts as silence
    int lead_padding_ms{200};  ///< Breathing room kept before detected speech start
    int tail_padding_ms{280};  ///< Breathing room kept after detected speech end
    qint64 anchor_frame{0};    ///< Where the line's timestamp sits in `input` (frames before it are lookback)
    bool trim_start{true};     ///< False when using a fixed lead-in (keep from frame 0, still trim end)
    bool trim_end{true};       ///< Cut after the line's voice ends
    bool bounded_end{false};   ///< True when `input` ends at the next line (drop short tail click/bleed)
    bool single_utterance{true}; ///< False for joined multi-line cards (keep pauses between lines)
};

/// Helpers for interleaved 16-bit PCM.
namespace PcmTools {
/**
 * Resamples interleaved PCM with linear interpolation. Good enough for speech taken from a
 * console's mix, and cheap.
 */
[[nodiscard]] std::vector<qint16> Resample(const std::vector<qint16>& input, int channels,
                                           int from_rate, int to_rate);
/**
 * Drops near-silent audio from the end, keeping `padding_frames` after the last frame louder
 * than `threshold`. Empty when everything is silent.
 */
[[nodiscard]] std::vector<qint16> TrimTrailingSilence(const std::vector<qint16>& input,
                                                      int channels, int threshold,
                                                      int padding_frames);
/**
 * The part of a clip in which something is said: speech-band (200-3400 Hz) loudness in 20 ms
 * windows with dual-threshold hysteresis so quiet opening/closing consonants are kept, lookback
 * across `anchor_frame` when speech started before the line's timestamp, and cutoff before long
 * trailing gaps or end-of-clip advance clicks/bleed. A clip of steady music all through is kept
 * from near `anchor_frame`; one with nothing above `threshold` is empty. `first_frame`, when
 * given, is told where the kept part began.
 */
[[nodiscard]] std::vector<qint16> TrimToVoice(const std::vector<qint16>& input, int channels,
                                              int rate, const VoiceTrimOptions& options,
                                              qint64* first_frame = nullptr);
[[nodiscard]] std::vector<qint16> TrimToVoice(const std::vector<qint16>& input, int channels,
                                              int rate, int threshold, int padding_ms,
                                              qint64* first_frame = nullptr);
/// Fades the first and last `frames` frames to avoid clicks at the clip's edges.
void FadeEdges(std::vector<qint16>& samples, int channels, int frames);
} // namespace PcmTools

/// Removes the black bars the screen layout leaves around the game picture.
namespace Letterbox {
/**
 * The picture without its pure-black border rows and columns. A picture that is mostly black
 * (a fade, a dark scene) is left whole rather than cropped to a sliver.
 */
[[nodiscard]] QRect Bounds(const QImage& image);
/// `image` cropped to Bounds; the same picture when there is nothing to remove.
[[nodiscard]] QImage Trim(const QImage& image);
/**
 * The largest rectangle of the shape `across`:`down` in the middle of `bounds`: the sides cut
 * off a picture wider than that shape, the top and bottom off one taller. `bounds` itself when
 * the shape is not a ratio (0 or less) or already fits within a pixel.
 */
[[nodiscard]] QRect CropTo(const QRect& bounds, int across, int down);
/// A ratio as the settings write it ("16:9"); false for anything else ("bars", "").
[[nodiscard]] bool ParseRatio(const QString& text, int& across, int& down);
/// Trim, then CropTo the ratio in `crop` where it is one.
[[nodiscard]] QImage ForCard(const QImage& image, const QString& crop);
} // namespace Letterbox

/**
 * A card's picture: the black bars cut off (and cut to `crop`'s ratio, Letterbox::ForCard),
 * written as a WebP where `format` is "webp" and Qt has its WebP plugin, else as a JPEG, else
 * as a PNG. Empty when it cannot be written at all.
 */
[[nodiscard]] QByteArray EncodeCardPicture(const QImage& image, const QString& format, const QString& crop);
/// "webp", "png" or "jpg": the file type of a picture by its first bytes.
[[nodiscard]] QString PictureExtension(const QByteArray& bytes);

/**
 * Encodes interleaved 16-bit stereo or mono PCM at 48 kHz as an Ogg Opus file: what Anki on a
 * computer and AnkiDroid both play, at a tenth of the size of the same clip uncompressed.
 * Empty when the encoder cannot be set up.
 */
[[nodiscard]] QByteArray EncodeOggOpus(const std::vector<qint16>& samples, int channels,
                                       int bitrate = 96000);
/// The rate EncodeOggOpus takes its samples at.
constexpr int OggOpusRate = 48000;
/// The same, given the sound a piece at a time: a long one never has to be in memory as PCM.
class OggOpusWriter {
public:
    explicit OggOpusWriter(int channels, int bitrate = 96000);
    ~OggOpusWriter();
    OggOpusWriter(const OggOpusWriter&) = delete;
    OggOpusWriter& operator=(const OggOpusWriter&) = delete;

    void Add(const qint16* samples, qint64 frames);
    /// The whole file, once; empty when the encoder could not be set up or failed.
    [[nodiscard]] QByteArray Finish();

private:
    void EncodeFrame();

    OpusEncoder* encoder{};
    int channels;
    qint64 lookahead{};
    qint64 added{};    ///< Samples given so far
    qint64 position{}; ///< Samples encoded so far, the lookahead included
    std::vector<qint16> frame;
    QByteArray out;
    QList<QByteArray> pending; ///< The packets of the page being filled
    int segments{};
    quint32 sequence{};
};
/**
 * The same for PCM at another rate, brought to 48 kHz first. The PSP mixes at 44.1 kHz: its
 * samples handed to EncodeOggOpus as they are play a tenth too fast and too high.
 */
[[nodiscard]] QByteArray EncodeOggOpusAt(const std::vector<qint16>& samples, int channels,
                                         int rate, int bitrate = 96000);

/**
 * Decodes an Ogg Opus file as EncodeOggOpus writes it (one stream, mono or stereo) into
 * interleaved 16-bit PCM at 48 kHz; `channels` receives its channel count. Empty when the file
 * is not one: a line's clip kept for the backlog is played from it.
 */
[[nodiscard]] std::vector<qint16> DecodeOggOpus(const QByteArray& ogg, int& channels);

/// The checksum Ogg pages carry. For tests of the container.
[[nodiscard]] quint32 OggCrc(const QByteArray& data);

} // namespace ReaderApp
