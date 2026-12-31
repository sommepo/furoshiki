// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/qt/open_line_view.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <QFont>
#include <QFontDatabase>
#include <QPainter>
#include "reader/qt/reader_overlay.h"

namespace ReaderUi {

namespace {

QRectF Of(const OpenLine::Box& box) {
    return QRectF(box.x, box.y, box.width, box.height);
}
QRectF Between(const QRectF& from, const QRectF& to, qreal at) {
    return QRectF(from.topLeft() + (to.topLeft() - from.topLeft()) * at,
                  QSizeF(from.width() + (to.width() - from.width()) * at, from.height() + (to.height() - from.height()) * at));
}
/// From 0 to 1 while `progress` goes from `from` to `to`, without a corner at either end.
qreal Ramp(qreal progress, qreal from, qreal to) {
    const qreal t = std::clamp((progress - from) / (to - from), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
qreal Lightness(const QColor& colour) {
    return 0.299 * colour.redF() + 0.587 * colour.greenF() + 0.114 * colour.blueF();
}
QColor Mixed(const QColor& a, const QColor& b, qreal of_b) {
    return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * of_b),
                            static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * of_b),
                            static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * of_b));
}

/// Draws `text` from `at` (its left end, on its base line) in type of exactly `size`: a font has
/// whole sizes only, and the layout measured this one.
void DrawType(QPainter& painter, QFont (*font)(qreal), qreal size, const QPointF& at, const QString& text) {
    constexpr qreal Set = 64;
    painter.save();
    painter.setFont(font(Set));
    painter.translate(at);
    painter.scale(size / Set, size / Set);
    painter.drawText(QPointF(0, 0), text);
    painter.restore();
}

/// The two faces of the popup, which the program carries: the popup's page has its own copy.
void AddFaces() {
    static const bool added = [] {
        for (const char* const file : {":/fonts/ZenKakuGothicNew-Medium.ttf", ":/fonts/SpaceGrotesk-Medium.ttf"}) {
            QFontDatabase::addApplicationFont(QLatin1String(file));
        }
        return true;
    }();
    static_cast<void>(added);
}

/// A box that shows the scene through it is calmer while it is open, so that small type reads well.
constexpr qreal Veil = 0.42;

} // namespace

QFont OpenLineView::ReadingFont(qreal pixels) {
    AddFaces();
    QFont font;
    font.setFamilies(QStringList{QStringLiteral("Zen Kaku Gothic New")} + Style::JapaneseFamilies());
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(pixels))));
    font.setWeight(QFont::Medium);
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

QFont OpenLineView::MeaningFont(qreal pixels) {
    QFont font = ReadingFont(pixels);
    font.setFamilies(QStringList{QStringLiteral("Space Grotesk"), QStringLiteral("Zen Kaku Gothic New")} + Style::JapaneseFamilies());
    return font;
}

void OpenLineView::Set(Content content_) {
    content = std::move(content_);
    runs.clear();
    const auto& letters = content.line.letters;
    const auto& to = content.opened.letters;
    const float scale = content.opened.scale;
    for (int i = 0; i < static_cast<int>(letters.size()); ++i) {
        const auto at = static_cast<std::size_t>(i);
        const QRectF from_box = Of(letters[at].at);
        const QRectF to_box = Of(to[at]);
        if (!runs.empty() && !content.line.vertical && letters[at - 1].row == letters[at].row &&
            content.opened.rows[at - 1] == content.opened.rows[at]) {
            const float was = letters[at].at.x - letters[at - 1].at.x;
            const float is = to[at].x - to[at - 1].x;
            if (std::abs(was * scale - is) < 0.05F) {
                runs.back().last = i;
                runs.back().from = runs.back().from.united(from_box);
                runs.back().to = runs.back().to.united(to_box);
                continue;
            }
        }
        Run run{i, i, from_box, to_box, false};
        // To the start of the next row, against the way of reading: letters flying across the text say nothing.
        run.jumps = !content.line.vertical && to_box.left() < from_box.left() - 3 * from_box.width() &&
                    to_box.center().y() > from_box.center().y() + from_box.height() * 0.5;
        runs.push_back(run);
    }
    // At rest every picture stands on whole pixels of the screen: letters that keep their size are then
    // the game's own, pixel for pixel.
    for (Run& run : runs) {
        const QPointF moved = run.to.topLeft() - run.from.topLeft();
        if (scale > 0.999F) {
            run.to.moveTopLeft(run.from.topLeft() + QPointF(std::round(moved.x() * content.ratio) / content.ratio,
                                                            std::round(moved.y() * content.ratio) / content.ratio));
        }
    }

    panel = QRectF();
    if (content.box_known) {
        const QRectF before = Of(content.line.inside);
        const QRectF after = Of(content.opened.inside);
        panel = content.box.united(content.box.adjusted(0, after.top() - before.top(), 0, after.bottom() - before.bottom()));
    } else {
        for (const Run& run : runs) {
            panel = panel.united(run.from).united(run.to);
        }
        for (const auto* sets : {&content.opened.readings, &content.opened.meanings}) {
            for (const OpenLine::Set& set : *sets) {
                panel = panel.united(Of(set.at));
            }
        }
        const qreal pad = runs.empty() ? 0 : runs.front().from.height() * 0.45;
        panel.adjust(-pad * 1.4, -pad, pad * 1.4, pad);
    }
    area = panel.united(content.picture_at).adjusted(-2, -2, 2, 2);
}

void OpenLineView::Paint(QPainter& painter, qreal progress) const {
    if (runs.empty() || progress <= 0) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal eased = OpenLine::Eased(static_cast<float>(progress));
    if (content.ground.isNull()) {
        PaintPanel(painter, progress);
    } else {
        PaintBox(painter, eased);
    }
    PaintLetters(painter, progress, eased);
    PaintHelp(painter, progress);
    painter.restore();
}

void OpenLineView::PaintBox(QPainter& painter, qreal eased) const {
    const QRectF& at = content.picture_at;
    const QRectF inside = Of(content.line.inside);
    const QRectF open = Between(inside, Of(content.opened.inside), eased);
    const qreal up = inside.top() - open.top();
    const qreal down = open.bottom() - inside.bottom();
    painter.drawImage(at, content.ground, QRectF(content.ground.rect()));
    const qreal per_unit = content.ground.height() / at.height();
    // A box that grows: its frame moves out over the scene, and the line of the picture just inside it
    // is drawn on between, which has the box's colour and its frame at the sides.
    const auto grow = [&](qreal edge, qreal by, bool upwards) {
        const qreal in = upwards ? edge + 3 : edge - 3;
        const qreal strip = std::max(3.0, upwards ? in - content.ground_framed.top() : content.ground_framed.bottom() - in);
        const qreal line = std::clamp((in - at.top()) * per_unit, 0.0, content.ground.height() - 1.0);
        painter.drawImage(QRectF(at.left(), upwards ? in - by : in, at.width(), by + 0.5), content.ground,
                          QRectF(0, line, content.ground.width(), 1));
        painter.drawImage(QRectF(at.left(), upwards ? in - strip - by : in + by, at.width(), strip), content.ground,
                          QRectF(0, upwards ? line - strip * per_unit : line, content.ground.width(), strip * per_unit));
    };
    if (up > 0.01 && content.box_known) {
        grow(inside.top(), up, true);
    }
    if (down > 0.01 && content.box_known) {
        grow(inside.bottom(), down, false);
    }
    // Text without a box of its own gets some calm behind all of it.
    const QRectF calm = content.box_known ? content.ground_inside.adjusted(0, -up, 0, down) : panel;
    // Up to the frame, with a softer edge: a frame that is drawn larger than the console did is soft too.
    const qreal all = Veil * eased;
    const qreal pixel = 1 / content.ratio;
    QColor veil = content.average;
    veil.setAlphaF(static_cast<float>(all / 2));
    painter.fillRect(calm.adjusted(-2 * pixel, -2 * pixel, 2 * pixel, 2 * pixel), veil);
    veil.setAlphaF(static_cast<float>(1 - (1 - all) / (1 - all / 2)));
    painter.fillRect(calm.adjusted(-pixel, -pixel, pixel, pixel), veil);
}

void OpenLineView::PaintPanel(QPainter& painter, qreal progress) const {
    painter.setOpacity(Ramp(progress, 0, 0.45));
    const QColor ground = content.average;
    const QColor edge = Mixed(ground, Lightness(ground) > 0.5 ? QColor(Qt::black) : QColor(Qt::white), 0.28);
    painter.setPen(QPen(edge, 1));
    painter.setBrush(ground);
    painter.drawRect(panel.adjusted(0.5, 0.5, -0.5, -0.5));
    painter.setOpacity(1);
}

void OpenLineView::PaintLetters(QPainter& painter, qreal progress, qreal eased) const {
    const bool cut = !content.cut.isNull() && content.places.size() == static_cast<qsizetype>(content.line.letters.size());
    const qreal per_x = cut ? content.cut.width() / content.picture_at.width() : 1;
    const qreal per_y = cut ? content.cut.height() / content.picture_at.height() : 1;
    const auto draw = [&](const Run& run, const QRectF& where, qreal opacity) {
        if (opacity <= 0) {
            return;
        }
        painter.setOpacity(opacity);
        if (cut) {
            const qreal scale = where.height() / run.from.height();
            QRectF source;
            for (int i = run.first; i <= run.last; ++i) {
                source = source.united(content.places.at(i));
            }
            const QPointF from(content.picture_at.left() + source.left() / per_x, content.picture_at.top() + source.top() / per_y);
            painter.drawImage(QRectF(where.topLeft() + (from - run.from.topLeft()) * scale,
                                     QSizeF(source.width() / per_x, source.height() / per_y) * scale),
                              content.cut, source);
            return;
        }
        const qreal scale = where.height() / run.from.height();
        for (int i = run.first; i <= run.last; ++i) {
            const QRectF cell = Of(content.line.letters[static_cast<std::size_t>(i)].at);
            const QRectF at(where.left() + (cell.left() - run.from.left()) * scale, where.top() + (cell.top() - run.from.top()) * scale,
                            cell.width() * scale, cell.height() * scale);
            painter.save();
            painter.setFont(ReadingFont(std::min(cell.height(), std::max(cell.width(), cell.height() * 0.8)) * 0.94));
            painter.setPen(content.ink);
            // Set at the size it had and drawn smaller, so that its shape does not change on the way.
            painter.translate(at.center());
            painter.scale(scale, scale);
            painter.drawText(QRectF(-cell.width(), -cell.height(), cell.width() * 2, cell.height() * 2), Qt::AlignCenter,
                             content.letters.value(i));
            painter.restore();
        }
    };
    const qreal shown = cut ? 1.0 : Ramp(progress, 0, 0.35);
    for (const Run& run : runs) {
        if (run.jumps) {
            const QPointF step(run.from.height() * 0.4, 0);
            draw(run, run.from.translated(step * eased), 1 - Ramp(progress, 0, 0.45));
            draw(run, run.to.translated(-step * (1 - eased)), Ramp(progress, 0.45, 1));
        } else {
            draw(run, Between(run.from, run.to, eased), shown);
        }
    }
    painter.setOpacity(1);
}

void OpenLineView::PaintHelp(QPainter& painter, qreal progress) const {
    // They come up out of the word they belong to, once it has made most of the room.
    const qreal shown = Ramp(progress, 0.42, 1);
    if (shown <= 0) {
        return;
    }
    const qreal ratio = content.ratio;
    const auto snapped = [ratio](qreal value) { return std::round(value * ratio) / ratio; };
    painter.setOpacity(shown);
    painter.setPen(content.ink);
    for (const OpenLine::Set& set : content.opened.readings) {
        const QString text = content.readings.value(set.word).value(set.reading);
        const QRectF at = Of(set.at);
        if (content.line.vertical) {
            painter.setFont(ReadingFont(set.size));
            const qreal step = at.height() / std::max<qsizetype>(1, text.size());
            for (qsizetype i = 0; i < text.size(); ++i) {
                painter.drawText(QRectF(at.left() - set.size - (1 - shown) * set.size * 0.4, at.top() + static_cast<qreal>(i) * step - step / 2,
                                        set.size * 3, step * 2),
                                 Qt::AlignCenter, text.mid(i, 1));
            }
            continue;
        }
        DrawType(painter, &ReadingFont, set.size,
                 QPointF(at.left(), snapped(at.top() + set.size * 0.88) + (1 - shown) * set.size * 0.4), text);
    }
    QColor quiet = Mixed(content.ink, content.average, 0.14);
    painter.setPen(quiet);
    for (const OpenLine::Set& set : content.opened.meanings) {
        const QRectF at = Of(set.at);
        DrawType(painter, &MeaningFont, set.size,
                 QPointF(at.left(), snapped(at.top() + set.size * 0.82) - (1 - shown) * set.size * 0.4), content.meanings.value(set.word));
    }
    painter.setOpacity(1);
}

} // namespace ReaderUi
