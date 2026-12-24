// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_gate.h"

#include <algorithm>
#include <cstdlib>
#include <vector>
#include <QPainter>

namespace Home::OcrGate {

namespace {
constexpr int Wide = 128, Tall = 32;  // each box, however large it is on the screen
constexpr int PixelThreshold = 40;    // as the OCR service's stabiliser has it
constexpr qint64 RestMs = 350;        // this long without a change, the text stands still
} // namespace

QImage Signature(const QImage& picture, const QList<QRectF>& boxes) {
    if (picture.isNull() || boxes.isEmpty()) {
        return {};
    }
    QImage out(Wide, Tall * static_cast<int>(boxes.size()), QImage::Format_Grayscale8);
    out.fill(0);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    for (int i = 0; i < boxes.size(); ++i) {
        const QRectF& box = boxes[i];
        p.drawImage(QRectF(0, i * Tall, Wide, Tall), picture,
                    QRectF(box.x() * picture.width(), box.y() * picture.height(), box.width() * picture.width(), box.height() * picture.height()));
    }
    return out;
}

double ChangedShare(const QImage& before, const QImage& now, const Ocr::Restless* but) {
    if (before.isNull() || now.isNull() || before.size() != now.size() || before.format() != QImage::Format_Grayscale8 ||
        now.format() != QImage::Format_Grayscale8) {
        return 1.0;
    }
    qint64 unlike = 0;
    for (int y = 0; y < now.height(); ++y) {
        const uchar* a = before.constScanLine(y);
        const uchar* b = now.constScanLine(y);
        for (int x = 0; x < now.width(); ++x) {
            if (std::abs(static_cast<int>(a[x]) - static_cast<int>(b[x])) > PixelThreshold &&
                (but == nullptr || !but->Skips(static_cast<std::size_t>(y) * static_cast<std::size_t>(now.width()) + static_cast<std::size_t>(x)))) {
                ++unlike;
            }
        }
    }
    return static_cast<double>(unlike) / (static_cast<double>(now.width()) * now.height());
}

Gate::Gate(qint64 tail_ms_, qint64 keep_ms_) : tail_ms(tail_ms_), keep_ms(keep_ms_), restless(PixelThreshold, Wide * Tall * 6 / 100) {}

bool Gate::Want(const QImage& signature, qint64 now_ms) {
    ++seen;
    if (signature.isNull()) {
        return false;
    }
    look = signature;
    std::vector<uint8_t> pixels;
    pixels.reserve(static_cast<std::size_t>(signature.width()) * static_cast<std::size_t>(signature.height()));
    for (int y = 0; y < signature.height(); ++y) {
        const uchar* row = signature.constScanLine(y);
        pixels.insert(pixels.end(), row, row + signature.width());
    }
    restless.See(pixels, {}, signature.width(), now_ms);
    // Against the look it had when it last changed, so that a slow fade adds up to a change.
    if (ChangedShare(last, signature) >= MinChange) {
        last = signature;
        changed_at = now_ms;
    }
    if (ChangedShare(text, signature, &restless) >= MinChange) {
        text = signature;
        if (text_at < 0 || now_ms - text_at > tail_ms) {
            began_at = now_ms; // after it stood still: something new comes
        }
        text_at = now_ms;
        restless.Moved(now_ms);
    } else if (text_at < 0 || now_ms - text_at >= RestMs) {
        restless.Rested();
    }
    const bool want = sent_at < 0 || (changed_at >= 0 && now_ms - changed_at <= tail_ms) || now_ms - sent_at >= keep_ms;
    if (want) {
        sent_at = now_ms;
        ++passed;
    }
    return want;
}

OnScreen Place(const QRectF& box, const QRectF& picture, const QRectF& upper, const QRectF& lower) {
    if (!box.isValid() || !picture.isValid()) {
        return {};
    }
    const QRectF drawn(picture.x() + box.x() * picture.width(), picture.y() + box.y() * picture.height(), box.width() * picture.width(),
                       box.height() * picture.height());
    const QRectF screens[] = {upper.isValid() ? upper : picture, lower};
    for (int i = 0; i < 2; ++i) {
        const QRectF& screen = screens[i];
        if (screen.isValid() && screen.contains(drawn.center())) {
            return {i, QRectF((drawn.x() - screen.x()) / screen.width(), (drawn.y() - screen.y()) / screen.height(), drawn.width() / screen.width(),
                              drawn.height() / screen.height())};
        }
    }
    return {};
}

} // namespace Home::OcrGate
