// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Send changed regions until the OCR stabiliser sees a stable frame.
// Periodic unchanged frames keep the feed alive. Map the resulting character
// coordinates from the full image to individual console screens.

#include <QImage>
#include <QList>
#include <QRectF>
#include "ocr/ocr_watch.h"

namespace Home::OcrGate {

/// What stands in `boxes` (0-1 of the picture), small and grey: one image to compare with the
/// next picture's. Null for no picture or no box.
[[nodiscard]] QImage Signature(const QImage& picture, const QList<QRectF>& boxes);
/// The share of `now` that is unlike `before` (1 when they cannot be compared), without what `but` skips.
[[nodiscard]] double ChangedShare(const QImage& before, const QImage& now, const Ocr::Restless* but = nullptr);
/// Less than this share is movement (a cursor that blinks), not new text: the stabiliser's own figure.
inline constexpr double MinChange = 0.004;

/// Whether the picture taken now is sent.
class Gate {
public:
    /// How long pictures go on being sent after the last change (the OCR service waits 0.4 s for the
    /// text to stand still, and reads a box that never does after 2.5 s), and how often one is
    /// sent while nothing changes.
    explicit Gate(qint64 tail_ms = 1500, qint64 keep_ms = 10000);

    /// `signature` is of the picture taken at `now_ms`. True: send it.
    bool Want(const QImage& signature, qint64 now_ms);
    /// The picture Want said to send did not go (the one before is still on its way): asked again.
    void Missed() {
        sent_at = -1;
    }
    void Reset() {
        *this = Gate(tail_ms, keep_ms);
    }
    /// Marks the current line as delivered so the next change begins a fresh timestamp even within `tail_ms`.
    void ResetChange() {
        changed_at = -1;
        text_at = -1;
        began_at = -1;
        delivered = look;
    }
    /// Whether the boxes look as they did when their line was delivered (ResetChange).
    [[nodiscard]] bool AsDelivered() const {
        return !delivered.isNull() && ChangedShare(delivered, look, &restless) < MinChange;
    }
    /// When the change that goes on now (or went on last) began; -1: none yet. A symbol that goes on
    /// moving in a box is none, though its pictures are sent.
    [[nodiscard]] qint64 BeganAt() const {
        return began_at;
    }
    /// Pictures looked at and pictures let through, since Reset.
    [[nodiscard]] int Seen() const {
        return seen;
    }
    [[nodiscard]] int Passed() const {
        return passed;
    }

private:
    qint64 tail_ms, keep_ms;
    QImage look;           ///< The newest signature
    QImage last;           ///< As it was at the last change of any kind
    QImage text;           ///< As it was at the last change of more than a symbol
    QImage delivered;
    Ocr::Restless restless;
    qint64 changed_at{-1}, text_at{-1}, began_at{-1}, sent_at{-1};
    int seen{}, passed{};
};

/// A place on one of the console's screens.
struct OnScreen {
    int screen{-1}; ///< 0 the (upper) screen, 1 the lower; -1: on neither
    QRectF rect;    ///< 0-1 of that screen
};
/// Where `box` (0-1 of the whole picture, which is drawn in `picture` of the window) is on the
/// console's screens (`upper` and `lower`, where they are drawn in the window; `lower` empty
/// for a console with one): the screen its middle is on. A console whose one screen is the
/// whole picture gives the box back.
[[nodiscard]] OnScreen Place(const QRectF& box, const QRectF& picture, const QRectF& upper, const QRectF& lower);

} // namespace Home::OcrGate
