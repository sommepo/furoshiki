// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QRadialGradient>
#include <QSemaphore>
#include <QThreadPool>
#include "look_paint.h"

namespace Home::Paint {

namespace {

/// Work on an image's rows shared out among the processor's cores (a large picture only).
void ParallelRows(int rows, long long pixels, const std::function<void(int, int)>& work) {
    static QThreadPool* pool = [] {
        auto* made = new QThreadPool;
        made->setMaxThreadCount(std::clamp(QThread::idealThreadCount() - 1, 1, 7));
        return made;
    }();
    const int parts = pixels < 160000 ? 1 : std::min(rows / 16, pool->maxThreadCount() + 1);
    if (parts <= 1) {
        work(0, rows);
        return;
    }
    const int chunk = (rows + parts - 1) / parts;
    QSemaphore done;
    int started = 0;
    for (int from = chunk; from < rows; from += chunk) {
        const int to = std::min(rows, from + chunk);
        pool->start([&work, &done, from, to] {
            work(from, to);
            done.release();
        });
        ++started;
    }
    work(0, std::min(rows, chunk));
    done.acquire(started);
}

// One pass of a box blur of radius r along rows (horizontal) or columns, on premultiplied
// ARGB, from `in` to `out`.
void BoxPass(const QImage& in, QImage& out, int r, bool horizontal) {
    const int w = in.width(), h = in.height();
    const int window = 2 * r + 1;
    // A sum's average, rounded, from a table: quicker than a division for each channel.
    std::vector<uchar> mean(255 * window + 1);
    for (int n = 0; n <= 255 * window; ++n) {
        mean[n] = static_cast<uchar>((n + window / 2) / window);
    }
    // Shared out among the cores, rows or columns each on their own: the same pixels.
    const uchar* const in_bits = in.constBits();
    uchar* const out_bits = out.bits();
    const qsizetype in_bpl = in.bytesPerLine(), out_bpl = out.bytesPerLine();
    const long long pixels = static_cast<long long>(w) * h * 4;
    if (horizontal) {
        ParallelRows(h, pixels, [&](int from, int to) {
            for (int line = from; line < to; ++line) {
                const uchar* src = in_bits + line * in_bpl;
                uchar* dst = out_bits + line * out_bpl;
                int sum[4] = {0, 0, 0, 0};
                // The edges stand for what is beyond them (clamped).
                for (int i = -r; i <= r; ++i) {
                    const uchar* px = src + std::clamp(i, 0, w - 1) * 4;
                    for (int c = 0; c < 4; ++c) {
                        sum[c] += px[c];
                    }
                }
                for (int i = 0; i < w; ++i) {
                    for (int c = 0; c < 4; ++c) {
                        dst[i * 4 + c] = mean[sum[c]];
                    }
                    const uchar* add = src + std::min(i + r + 1, w - 1) * 4;
                    const uchar* take = src + std::max(i - r, 0) * 4;
                    for (int c = 0; c < 4; ++c) {
                        sum[c] += add[c] - take[c];
                    }
                }
            }
        });
        return;
    }
    // Down the columns: a running sum for each column of a stripe, row by row (along the
    // memory, as the rows are laid out).
    ParallelRows(w, pixels, [&](int from, int to) {
        const int n = (to - from) * 4;
        std::vector<int> sum(n, 0);
        const auto row = [&](int y) { return in_bits + std::clamp(y, 0, h - 1) * in_bpl + from * 4; };
        for (int i = -r; i <= r; ++i) {
            const uchar* px = row(i);
            for (int k = 0; k < n; ++k) {
                sum[k] += px[k];
            }
        }
        for (int y = 0; y < h; ++y) {
            uchar* dst = out_bits + y * out_bpl + from * 4;
            for (int k = 0; k < n; ++k) {
                dst[k] = mean[sum[k]];
            }
            const uchar* add = row(y + r + 1);
            const uchar* take = row(y - r);
            for (int k = 0; k < n; ++k) {
                sum[k] += add[k] - take[k];
            }
        }
    });
}

// A small Gaussian, straight, for a sigma under about two pixels (box blurs are too coarse).
void SmallGauss(QImage& image, double sigma) {
    const int r = std::max(1, static_cast<int>(std::ceil(sigma * 3)));
    std::vector<int> kernel(2 * r + 1);
    double total = 0;
    std::vector<double> raw(2 * r + 1);
    for (int i = -r; i <= r; ++i) {
        raw[i + r] = std::exp(-(i * i) / (2 * sigma * sigma));
        total += raw[i + r];
    }
    for (int i = 0; i <= 2 * r; ++i) {
        kernel[i] = static_cast<int>(std::lround(raw[i] / total * 4096));
    }
    const int w = image.width(), h = image.height();
    const long long pixels = static_cast<long long>(w) * h;
    QImage temp(image.size(), image.format());
    const auto put = [](uchar* dst, const int* sum) {
        for (int c = 0; c < 4; ++c) {
            dst[c] = static_cast<uchar>(std::clamp((sum[c] + 2048) >> 12, 0, 255));
        }
    };
    // Along the rows, into temp; the edges stand for what is beyond them.
    ParallelRows(h, pixels, [&](int from, int to) {
        for (int y = from; y < to; ++y) {
            const uchar* src = image.constScanLine(y);
            uchar* dst = temp.scanLine(y);
            for (int x = 0; x < w; ++x) {
                int sum[4] = {0, 0, 0, 0};
                if (x >= r && x + r < w) {
                    const uchar* px = src + (x - r) * 4;
                    for (int k = 0; k <= 2 * r; ++k, px += 4) {
                        for (int c = 0; c < 4; ++c) {
                            sum[c] += px[c] * kernel[k];
                        }
                    }
                } else {
                    for (int k = -r; k <= r; ++k) {
                        const uchar* px = src + std::clamp(x + k, 0, w - 1) * 4;
                        for (int c = 0; c < 4; ++c) {
                            sum[c] += px[c] * kernel[k + r];
                        }
                    }
                }
                put(dst + x * 4, sum);
            }
        }
    });
    // Down the columns, back into the image.
    ParallelRows(h, pixels, [&](int from, int to) {
        std::vector<const uchar*> lines(2 * r + 1);
        for (int y = from; y < to; ++y) {
            for (int k = -r; k <= r; ++k) {
                lines[k + r] = temp.constScanLine(std::clamp(y + k, 0, h - 1));
            }
            uchar* dst = image.scanLine(y);
            for (int x = 0; x < w * 4; x += 4) {
                int sum[4] = {0, 0, 0, 0};
                for (int k = 0; k <= 2 * r; ++k) {
                    const uchar* px = lines[k] + x;
                    for (int c = 0; c < 4; ++c) {
                        sum[c] += px[c] * kernel[k];
                    }
                }
                put(dst + x, sum);
            }
        }
    });
}

/// A gradient's stops in shares of its length, CSS's way: a stop without a place between its
/// neighbours, none before the one before it, a hard edge where two meet.
QGradientStops Resolve(const QList<Stop>& stops, double length) {
    const int n = static_cast<int>(stops.size());
    std::vector<double> at(n, -1);
    for (int i = 0; i < n; ++i) {
        if (stops[i].place >= 0 || !stops[i].percent) {
            at[i] = stops[i].percent ? stops[i].place : (length > 0 ? stops[i].place / length : 0);
        }
    }
    if (n > 0 && at[0] < 0) {
        at[0] = 0;
    }
    if (n > 1 && at[n - 1] < 0) {
        at[n - 1] = 1;
    }
    for (int i = 1; i < n; ++i) {
        if (at[i] >= 0) {
            at[i] = std::max(at[i], at[i - 1]);
        }
    }
    for (int i = 1; i < n; ++i) {
        if (at[i] < 0) {
            int j = i;
            while (at[j] < 0) {
                ++j;
            }
            for (int k = i; k < j; ++k) {
                at[k] = at[i - 1] + (at[j] - at[i - 1]) * (k - i + 1) / (j - i + 1);
            }
        }
    }
    QGradientStops out;
    double previous = -1;
    for (int i = 0; i < n; ++i) {
        // Qt keeps one colour a place: a hard edge is two places a hair apart.
        double place = std::clamp(at[i], 0.0, 1.0);
        if (place <= previous) {
            place = std::min(1.0, previous + 1e-5);
        }
        previous = place;
        out.append({place, stops[i].colour});
    }
    return out;
}

void PaintLayer(QPainter& p, const QRectF& box, const Layer& layer) {
    switch (layer.kind) {
    case Layer::Colour:
        p.fillRect(box, layer.colour);
        return;
    case Layer::Linear: {
        const double rad = layer.angle * M_PI / 180;
        const QPointF dir(std::sin(rad), -std::cos(rad));
        const double length = std::fabs(box.width() * std::sin(rad)) + std::fabs(box.height() * std::cos(rad));
        const QPointF start = box.center() - dir * (length / 2);
        QLinearGradient gradient(start, start + dir * length);
        gradient.setStops(Resolve(layer.stops, length));
        p.fillRect(box, gradient);
        return;
    }
    case Layer::Radial: {
        // An ellipse to the farthest corner: the farthest sides' ratio, through the corner.
        const double cx = layer.at.x() * box.width(), cy = layer.at.y() * box.height();
        const double rx = std::max(cx, box.width() - cx) * M_SQRT2, ry = std::max(cy, box.height() - cy) * M_SQRT2;
        if (rx <= 0 || ry <= 0) {
            return;
        }
        QRadialGradient gradient(QPointF(0, 0), rx);
        gradient.setStops(Resolve(layer.stops, rx));
        QBrush brush(gradient);
        brush.setTransform(QTransform::fromTranslate(box.left() + cx, box.top() + cy).scale(1, ry / rx));
        p.fillRect(box, brush);
        return;
    }
    }
}

} // namespace

void Blur(QImage& image, double sigma) {
    if (sigma < 0.15 || image.isNull()) {
        return;
    }
    if (image.format() != QImage::Format_ARGB32_Premultiplied) {
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    if (sigma < 2.0) {
        SmallGauss(image, sigma);
        return;
    }
    // Three boxes make a Gaussian (their sizes after W. Jarosz and I. Kutsko).
    const int n = 3;
    const double ideal = std::sqrt(12 * sigma * sigma / n + 1);
    int lower = static_cast<int>(std::floor(ideal));
    if (lower % 2 == 0) {
        --lower;
    }
    const int upper = lower + 2;
    const int m = static_cast<int>(std::lround((12 * sigma * sigma - n * lower * lower - 4 * n * lower - 3 * n) / (-4.0 * lower - 4)));
    QImage temp(image.size(), image.format());
    for (int i = 0; i < n; ++i) {
        const int r = ((i < m ? lower : upper) - 1) / 2;
        BoxPass(image, temp, r, true);
        BoxPass(temp, image, r, false);
    }
}

void PaintFill(QPainter& p, const QRectF& box, const Fill& fill) {
    for (int i = static_cast<int>(fill.layers.size()) - 1; i >= 0; --i) {
        PaintLayer(p, box, fill.layers[i]);
    }
}

QString Fit(const QString& text, const QFont& font, double width) {
    return QFontMetricsF(font).elidedText(text, Qt::ElideRight, width);
}

} // namespace Home::Paint
