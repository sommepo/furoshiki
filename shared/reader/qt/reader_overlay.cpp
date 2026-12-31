// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <QApplication>
#include <QFontMetricsF>
#include <QPainter>
#include <cmath>
#include <QHideEvent>
#include <QResizeEvent>
#include <QShowEvent>
#include <QRadialGradient>
#include <QImage>
#include <QPixmap>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QRegularExpression>
#include "reader/qt/open_line_view.h"
#include "reader/qt/reader_overlay.h"
#include "reader/qt/reader_word_mark.h"
#include "reader/qt/reduced_motion.h"

namespace ReaderUi {

namespace {
constexpr int MessageMs = 3500;

/// One figure of the session line: "1,186" and "字", "6,910" and "/h", "1h05" and "m".
struct Figure {
    QString number;
    QString unit;
    QString label; ///< For the card: "chars", "speed", "time"
};

QList<Figure> Figures(const QString& line) {
    QList<Figure> out;
    static const QRegularExpression split(QStringLiteral("^(.*?)(\\D*)$"));
    for (const QString& part : line.split(QStringLiteral(" · "), Qt::SkipEmptyParts)) {
        const QRegularExpressionMatch match = split.match(part);
        Figure figure{match.captured(1), match.captured(2), {}};
        if (figure.number.isEmpty()) {
            figure.number = part; // no digits: as it is ("paused")
            figure.unit.clear();
        }
        figure.label = figure.unit.contains(QChar(u'字'))         ? QStringLiteral("chars")
                       : figure.unit == QStringLiteral("/h") ? QStringLiteral("speed")
                                                             : QStringLiteral("time");
        out.append(figure);
    }
    return out;
}

QFont SerifFont(qreal pixels, int weight) {
    QFont font;
    QStringList families{QStringLiteral("Noto Serif JP"), QStringLiteral("Noto Serif CJK JP"),
                         QStringLiteral("Yu Mincho"), QStringLiteral("Hiragino Mincho ProN"),
                         QStringLiteral("MS Mincho")};
    families += Style::JapaneseFamilies();
    font.setFamilies(families);
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(pixels))));
    font.setWeight(static_cast<QFont::Weight>(weight));
    return font;
}

/// Two bars, the statistics paused, standing on `baseline` from `left`; returns their width.
qreal DrawPauseBars(QPainter& painter, qreal left, qreal baseline, qreal height, const QColor& colour,
                    bool shadow) {
    const qreal bar = std::max(2.0, height * 0.28);
    const qreal top = baseline - height;
    for (const qreal x : {left, left + bar * 1.6}) {
        if (shadow) {
            painter.fillRect(QRectF(x + 1, top + 1, bar, height), Style::SessionShadow);
        }
        QPainterPath path;
        path.addRoundedRect(QRectF(x, top, bar, height), bar * 0.35, bar * 0.35);
        painter.fillPath(path, colour);
    }
    return bar * 2.6;
}

/// A slip's shadow: a few soft layers under `box`.
void DrawSoftShadow(QPainter& painter, const QRectF& box, qreal radius, qreal size, int alpha) {
    painter.setPen(Qt::NoPen);
    for (int i = 3; i >= 1; --i) {
        const qreal spread = size * 0.12 * i;
        painter.setBrush(QColor(0, 0, 0, alpha / (i + 1)));
        painter.drawRoundedRect(box.adjusted(-spread, -spread + size * 0.18, spread, spread + size * 0.18),
                                radius + spread, radius + spread);
    }
}

/// Draws the session stats line in the top-right corner of `picture`: a pill in the colours and
/// corner of `look` (a popup look's, ReaderController::PopupLook), else in the host's `theme`,
/// else a cream slip. Its figures are set in the theme's family where it has one (Furoshiki's
/// Michroma). Returns the box it drew in.
QRectF DrawSessionLine(QPainter& painter, const QString& line, bool paused, const QRectF& picture,
                       const ReaderOverlay::SessionTheme& theme, const ReaderOverlay::SessionTheme& look,
                       int scale = 100) {
    const qreal size = std::clamp(picture.height() / 45.0, 11.0, 22.0) * (std::clamp(scale, 60, 200) / 100.0);
    const QList<Figure> figures = Figures(line);
    const qreal margin = size * 0.6;
    const ReaderOverlay::SessionTheme& palette = look.active ? look : theme;

    // A row: the pause sign, then each figure with its unit smaller, a separator between. With a
    // family of the host's the figures are set in it, a Japanese unit such as 字 falling back to
    // the gothic faces; Michroma is wide, so a little smaller.
    const auto themed = [&](qreal pixels) {
        QFont font;
        font.setFamilies(QStringList{theme.family} + Style::JapaneseFamilies());
        font.setPixelSize(std::max(1, static_cast<int>(std::lround(pixels))));
        return font;
    };
    const bool own_face = theme.active && !theme.family.isEmpty();
    const QFont number = own_face ? themed(size * 0.86) : SerifFont(size, QFont::DemiBold);
    const QFont unit = own_face ? themed(size * 0.62) : SerifFont(size * 0.72, QFont::DemiBold);
    const QFontMetricsF number_metrics(number), unit_metrics(unit);
    const qreal sep = size * 1.0;
    const qreal bars_height = number_metrics.ascent() * 0.72;
    const qreal bars_width = paused ? std::max(2.0, bars_height * 0.28) * 2.6 + (figures.isEmpty() ? 0 : size * 0.55) : 0;
    qreal width = bars_width;
    for (int i = 0; i < figures.size(); ++i) {
        width += number_metrics.horizontalAdvance(figures[i].number) + unit_metrics.horizontalAdvance(figures[i].unit) +
                 (figures[i].unit.isEmpty() ? 0 : size * 0.1) + (i > 0 ? sep : 0);
    }
    const qreal pad_x = size * 0.7;
    const qreal pad_y = size * 0.28;
    const QRectF box(picture.right() - margin - width - 2 * pad_x, picture.top() + margin, width + 2 * pad_x,
                     number_metrics.height() + 2 * pad_y);
    const qreal baseline = box.top() + pad_y + number_metrics.ascent();
    QColor text_colour, unit_colour, sep_colour, bars_colour;
    if (palette.active) {
        const qreal radius = palette.radius >= 0 ? std::min<qreal>(palette.radius, box.height() / 2) : size * 0.45;
        DrawSoftShadow(painter, box, radius, size, 95);
        QColor bg = palette.bg;
        bg.setAlpha(std::min(bg.alpha(), 204)); // 80% opacity at most
        painter.setPen(QPen(palette.rule, 1));
        painter.setBrush(bg);
        painter.drawRoundedRect(box, radius, radius);
        text_colour = palette.ink;
        unit_colour = palette.muted;
        sep_colour = palette.muted;
        bars_colour = palette.accent;
    } else {
        DrawSoftShadow(painter, box, size * 0.27, size, 80);
        painter.setPen(QPen(QColor(0xD9, 0xD0, 0xBD), 1));
        painter.setBrush(QColor(0xFB, 0xF8, 0xF1));
        painter.drawRoundedRect(box, size * 0.27, size * 0.27);
        text_colour = QColor(0x2A, 0x26, 0x20);
        unit_colour = QColor(0x7A, 0x6E, 0x5A);
        sep_colour = QColor(0xC9, 0xBD, 0xA4);
        bars_colour = QColor(0xB0, 0x78, 0x2A);
    }
    qreal x = box.left() + pad_x;
    if (paused) {
        DrawPauseBars(painter, x, baseline - number_metrics.ascent() * 0.05, bars_height, bars_colour, false);
        x += bars_width;
    }
    for (int i = 0; i < figures.size(); ++i) {
        if (i > 0) {
            const qreal middle = x + sep / 2;
            painter.setFont(number);
            painter.setPen(sep_colour);
            painter.drawText(QPointF(middle - number_metrics.horizontalAdvance(QStringLiteral("·")) / 2, baseline),
                             QStringLiteral("·"));
            x += sep;
        }
        painter.setFont(number);
        painter.setPen(text_colour);
        painter.drawText(QPointF(x, baseline), figures[i].number);
        x += number_metrics.horizontalAdvance(figures[i].number);
        if (!figures[i].unit.isEmpty()) {
            x += size * 0.1;
            painter.setFont(unit);
            painter.setPen(unit_colour);
            painter.drawText(QPointF(x, baseline), figures[i].unit);
            x += unit_metrics.horizontalAdvance(figures[i].unit);
        }
    }
    return box;
}

/// Where a message's text is drawn in its box: as wide as the text was measured at, so it breaks
/// into the same lines. In an area cut to the measured width, a rounding difference wraps the last
/// word onto a line past the box's height, which Qt does not draw.
QRectF MessageTextArea(const QRectF& box, qreal width, qreal height) {
    QRectF area(0, 0, width, height + 1);
    area.moveCenter(box.center());
    return area;
}

} // namespace

QStringList Style::JapaneseFamilies() {
    return {QStringLiteral("Yu Gothic UI"),      QStringLiteral("Meiryo UI"),
            QStringLiteral("Meiryo"),            QStringLiteral("Noto Sans CJK JP"),
            QStringLiteral("Noto Sans JP"),      QStringLiteral("Hiragino Sans"),
            QStringLiteral("IPAexGothic"),       QStringLiteral("MS UI Gothic"),
            QStringLiteral("sans-serif")};
}

void Style::DrawOpenBook(QPainter& painter, const QRectF& area, const QColor& colour,
                         qreal width) {
    const qreal dip = area.height() * 0.22;
    QPainterPath pages;
    pages.moveTo(area.center().x(), area.top() + dip);
    pages.quadTo(area.left() + area.width() * 0.25, area.top() - dip * 0.4, area.left(),
                 area.top() + dip * 0.5);
    pages.lineTo(area.left(), area.bottom() - dip * 0.5);
    pages.quadTo(area.left() + area.width() * 0.25, area.bottom() - dip * 1.4, area.center().x(),
                 area.bottom());
    pages.quadTo(area.right() - area.width() * 0.25, area.bottom() - dip * 1.4, area.right(),
                 area.bottom() - dip * 0.5);
    pages.lineTo(area.right(), area.top() + dip * 0.5);
    pages.quadTo(area.right() - area.width() * 0.25, area.top() - dip * 0.4, area.center().x(),
                 area.top() + dip);
    pages.lineTo(area.center().x(), area.bottom());
    painter.save();
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(colour, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(pages);
    painter.restore();
}

// Under X11 a window manager may put a frame of its own around this window without giving
// the frame the window's "lets the pointer through": Openbox does (Batocera), and the frame
// then takes every click on the game, so no word can be clicked. With
// READER_OVERLAY_UNMANAGED=1 in the environment the window manager is kept out of it; the
// layer then lies above every window on the screen for as long as it is shown.
static Qt::WindowFlags OverlayFlags() {
    Qt::WindowFlags flags = Qt::Tool | Qt::FramelessWindowHint | Qt::WindowTransparentForInput |
                            Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint;
    if (qEnvironmentVariableIntValue("READER_OVERLAY_UNMANAGED") != 0) {
        flags |= Qt::X11BypassWindowManagerHint;
    }
    return flags;
}

ReaderOverlay::ReaderOverlay(QWidget* parent) : QWidget(parent, OverlayFlags()) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    message_timer.setSingleShot(true);
    connect(&message_timer, &QTimer::timeout, this, [this] {
        message.clear();
        update();
        emit ContentChanged();
    });
    glide_timer.setTimerType(Qt::PreciseTimer);
    glide_timer.setInterval(1000 / 120);
    connect(&glide_timer, &QTimer::timeout, this, &ReaderOverlay::GlideFrame);
    crt_frame.ready = [this] {
        update();
        emit ContentChanged();
    };
    // The CRT settings may change in their page at any time: a look now and then is enough.
    frame_timer.setInterval(400);
    connect(&frame_timer, &QTimer::timeout, this, &ReaderOverlay::RefreshFrame);
    frame_timer.start();
}

void ReaderOverlay::RefreshFrame() {
    if (session_picture.isValid()) {
        crt_frame.Update(size(), session_picture, devicePixelRatioF());
    }
}

void ReaderOverlay::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    RefreshFrame();
}

QRect ReaderOverlay::CursorArea() const {
    if (!cursor_visible) {
        return {};
    }
    if (cursor_character) {
        return cursor_character->adjusted(-6, -6, 6, 6).toAlignedRect();
    }
    const qreal reach = Style::PointerSize(this) * 1.5 + 4;
    return QRectF(cursor_position - QPointF(reach, reach), QSizeF(reach * 2, reach * 2)).toAlignedRect();
}

void ReaderOverlay::SetMarks(const QList<QRectF>& marks_) {
    if (marks == marks_) {
        return;
    }
    // To another word it glides; a mark the window's new size moved is simply there.
    const bool glide = mark_glide.Visible() && size() == marks_size;
    marks = marks_;
    marks_size = size();
    mark_glide.SetTarget(marks, glide);
    if (ReducedMotion()) {
        mark_glide.Settle();
    }
    if (mark_glide.Moving() && !glide_timer.isActive()) {
        glide_clock.start();
        glide_timer.start();
    }
    update();
    emit ContentChanged();
}

void ReaderOverlay::GlideFrame() {
    // Only where the mark was and is: the rest of the window (the frame) stands still.
    QRectF dirty;
    for (const QRectF& rect : mark_glide.Drawn()) {
        dirty = dirty.united(rect);
    }
    const bool moving = mark_glide.Advance(static_cast<qreal>(glide_clock.restart()) / 1000);
    for (const QRectF& rect : mark_glide.Drawn()) {
        dirty = dirty.united(rect);
    }
    // An underline stands outside its row, below it or to its right (reader_word_mark.h: a gap of
    // 2 and up to 6 thick), so those two sides take more.
    update(dirty.adjusted(-4, -4, 10, 10).toAlignedRect());
    if (!moving) {
        glide_timer.stop();
        // A mark faded out: the window may go.
        emit ContentChanged();
    }
}

void ReaderOverlay::SetMarkStyle(const QString& style, const QColor& colour, bool vertical) {
    if (mark_style == style && mark_colour == colour && mark_vertical == vertical) {
        return;
    }
    mark_style = style;
    mark_colour = colour;
    mark_vertical = vertical;
    update();
}

void ReaderOverlay::SetOutlines(const QList<ReaderApp::PlacedText>& texts) {
    QList<QRectF> boxes;
    QList<QRectF> cells;
    for (const ReaderApp::PlacedText& text : texts) {
        boxes.append(text.box);
        for (const ReaderApp::PlacedText::Glyph& character : text.characters) {
            cells.append(character.drawn);
        }
    }
    if (boxes == outline_boxes && cells == outline_cells) {
        return;
    }
    outline_boxes = boxes;
    outline_cells = cells;
    update();
    emit ContentChanged();
}

namespace {
ReaderOverlay::SessionTheme& HeldSessionTheme() {
    static ReaderOverlay::SessionTheme theme;
    return theme;
}
ReaderOverlay::SessionTheme& HeldSessionPopup() {
    static ReaderOverlay::SessionTheme popup;
    return popup;
}
bool SameTheme(const ReaderOverlay::SessionTheme& a, const ReaderOverlay::SessionTheme& b) {
    return a.active == b.active && a.bg == b.bg && a.ink == b.ink && a.muted == b.muted && a.accent == b.accent &&
           a.rule == b.rule && a.family == b.family && a.radius == b.radius;
}
} // namespace

void ReaderOverlay::SetSessionTheme(const SessionTheme& theme) {
    HeldSessionTheme() = theme;
    // Every overlay that shows the session line draws it again in the new look.
    for (QWidget* widget : QApplication::allWidgets()) {
        auto* overlay = qobject_cast<ReaderOverlay*>(widget);
        if (overlay != nullptr && (!overlay->session_line.isEmpty() || overlay->session_paused)) {
            overlay->update();
        }
    }
}

void ReaderOverlay::SetSessionPopup(const SessionTheme& popup) {
    if (SameTheme(HeldSessionPopup(), popup)) {
        return;
    }
    HeldSessionPopup() = popup;
    for (QWidget* widget : QApplication::allWidgets()) {
        auto* overlay = qobject_cast<ReaderOverlay*>(widget);
        if (overlay != nullptr && (!overlay->session_line.isEmpty() || overlay->session_paused)) {
            overlay->update();
        }
    }
}

void ReaderOverlay::PaintSessionSample(QPainter& painter, const SessionTheme& look, const QRectF& area) {
    if (area.width() <= 0 || area.height() <= 0) {
        return;
    }
    // Drawn as over a game 990 pixels high (the figures' largest size), on a picture of its own,
    // then that box with its shadow scaled into `area`, kept to its shape and right-aligned.
    const QString line = QStringLiteral("1,234字 · 5,430/h · 12m");
    QImage image(1400, 420, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QRectF box;
    {
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        box = DrawSessionLine(p, line, false, QRectF(0, 0, image.width(), 990), HeldSessionTheme(), look);
    }
    const QRectF source = box.adjusted(-14, -10, 14, 20).intersected(QRectF(image.rect()));
    if (source.isEmpty()) {
        return;
    }
    const qreal scale = std::min(area.width() / source.width(), area.height() / source.height());
    const QSizeF size = source.size() * scale;
    const QRectF target(area.right() - size.width(), area.center().y() - size.height() / 2, size.width(), size.height());
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(target, image, source);
    painter.restore();
}

void ReaderOverlay::SetSessionLine(const QString& text, const QRectF& picture, bool paused,
                                   const QString& style, int scale) {
    if (session_line == text && session_picture == picture && session_paused == paused &&
        session_style == style && session_scale == scale) {
        return;
    }
    session_paused = paused;
    session_style = style;
    session_scale = scale;
    session_line = text;
    session_picture = picture;
    RefreshFrame();
    update();
    emit ContentChanged();
}

void ReaderOverlay::SetCursor(bool visible, const QPointF& position,
                              const std::optional<QRectF>& character) {
    if (cursor_visible == visible && cursor_position == position &&
        cursor_character == character) {
        return;
    }
    const QRect before = CursorArea();
    cursor_visible = visible;
    cursor_position = position;
    cursor_character = character;
    update(before.united(CursorArea()));
    emit ContentChanged();
}

void ReaderOverlay::ShowMessage(const QString& text, const QRectF& picture) {
    message = text;
    message_picture = picture;
    message_timer.start(MessageMs);
    update();
    emit ContentChanged();
}

bool ReaderOverlay::HasContent() const {
    return !marks.isEmpty() || mark_glide.Visible() || !crt_frame.Image().isNull() || !outline_boxes.isEmpty() || !session_line.isEmpty() || session_paused ||
           cursor_visible || !message.isEmpty() || hud != nullptr || opened != nullptr;
}

void ReaderOverlay::SetOpened(const OpenLineView* view, qreal progress) {
    if (opened == view && opened_progress == progress) {
        return;
    }
    const bool changed = (opened != nullptr) != (view != nullptr);
    const QRectF before = opened != nullptr ? opened->Area() : opened_area;
    opened = view;
    opened_progress = progress;
    opened_area = view != nullptr ? view->Area() : QRectF();
    update(before.united(opened_area).toAlignedRect().adjusted(-2, -2, 2, 2));
    if (changed) {
        emit ContentChanged();
    }
}

void ReaderOverlay::SetHud(std::function<void(QPainter& painter, const QRect& window)> paint) {
    const bool changed = (hud != nullptr) != (paint != nullptr);
    hud = std::move(paint);
    update();
    if (changed) {
        emit ContentChanged();
    }
}

void ReaderOverlay::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), Qt::transparent);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    Paint(painter);
    painter.end();
    emit Painted();
}

void ReaderOverlay::Paint(QPainter& painter) {
    if (!crt_frame.Image().isNull()) {
        painter.drawImage(QPointF(0, 0), crt_frame.Image());
    }
    painter.setRenderHint(QPainter::Antialiasing);

    if (!outline_boxes.isEmpty()) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0x4F, 0xC3, 0xF7, 0xCC), 1.5));
        for (const QRectF& box : std::as_const(outline_boxes)) {
            painter.drawRect(box);
        }
        painter.setPen(QPen(QColor(0xFF, 0x52, 0x52, 0xCC), 1.0));
        for (const QRectF& cell : std::as_const(outline_cells)) {
            painter.drawRect(cell);
        }
    }

    if (opened != nullptr) {
        opened->Paint(painter, opened_progress);
    }

    painter.setOpacity(mark_glide.Opacity());
    WordMark::Draw(painter, mark_glide.Drawn(), mark_style, mark_colour, mark_vertical);
    painter.setOpacity(1);

    QFont font = painter.font();
    font.setFamilies(Style::JapaneseFamilies());

    if ((!session_line.isEmpty() || session_paused) && session_picture.isValid()) {
        const QRectF visible_picture = session_picture.intersected(QRectF(rect()));
        if (visible_picture.isValid()) {
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing);
            DrawSessionLine(painter, session_line, session_paused, visible_picture,
                            HeldSessionTheme(), HeldSessionPopup(), session_scale);
            painter.restore();
        }
    }

    if (!message.isEmpty() && message_picture.isValid() && HeldSessionTheme().active) {
        // In the program's own look: a slip of small spaced capitals near the top edge, as quiet
        // as the session line beside it, wrapping long messages instead of clipping them.
        const ReaderOverlay::SessionTheme& theme = HeldSessionTheme();
        const qreal size = std::clamp(message_picture.height() / 64.0, 9.0, 14.0);
        QFont quiet = font;
        if (!theme.family.isEmpty()) {
            QStringList families = Style::JapaneseFamilies();
            families.prepend(theme.family);
            quiet.setFamilies(families);
        }
        quiet.setPixelSize(static_cast<int>(std::lround(size)));
        quiet.setLetterSpacing(QFont::AbsoluteSpacing, size * 0.14);
        quiet.setHintingPreference(QFont::PreferNoHinting);
        painter.setFont(quiet);
        const QFontMetricsF metrics(quiet, this);
        const QString text = message.toUpper();
        const qreal pad_x = size * 0.9;
        const qreal pad_y = size * 0.5;
        const qreal widest = std::max(1.0, message_picture.width() * 0.78 - 2 * pad_x);
        const QRectF text_bounds = metrics.boundingRect(QRectF(0, 0, widest, 10000),
                                                        Qt::AlignCenter | Qt::TextWordWrap, text);
        QRectF box(0, 0, text_bounds.width() + 2 * pad_x, text_bounds.height() + 2 * pad_y);
        box.moveCenter(QPointF(message_picture.center().x(), 0));
        box.moveTop(message_picture.top() + size * 0.9);
        QColor ground = theme.bg;
        ground.setAlpha(204);
        painter.setPen(QPen(theme.rule, 1));
        painter.setBrush(ground);
        painter.drawRoundedRect(box, size * 0.3, size * 0.3);
        painter.setPen(theme.ink);
        painter.drawText(MessageTextArea(box, widest, text_bounds.height()), Qt::AlignCenter | Qt::TextWordWrap, text);
    } else if (!message.isEmpty() && message_picture.isValid()) {
        font.setPixelSize(std::clamp(static_cast<int>(message_picture.height() / 36.0), 13, 26));
        painter.setFont(font);
        const QFontMetricsF metrics(font, this);
        const qreal pad = metrics.height() * 0.5;
        const qreal widest = message_picture.width() * 0.9 - 2 * pad;
        const QRectF text_bounds = metrics.boundingRect(QRectF(0, 0, widest, 10000),
                                                        Qt::AlignCenter | Qt::TextWordWrap, message);
        QRectF box(0, 0, text_bounds.width() + 2 * pad, text_bounds.height() + 2 * pad);
        // At the top: a game's text box is at the bottom as a rule.
        box.moveCenter(QPointF(message_picture.center().x(), 0));
        box.moveTop(message_picture.top() + metrics.height() * 2.2);
        painter.setPen(QPen(Style::Outline, 1));
        QColor background = Style::PopupBackground;
        background.setAlpha(0xF2);
        painter.setBrush(background);
        painter.drawRoundedRect(box, 6, 6);
        painter.setPen(Style::Text);
        painter.drawText(MessageTextArea(box, widest, text_bounds.height()), Qt::AlignCenter | Qt::TextWordWrap,
                         message);
    }

    if (cursor_visible) {
        painter.setBrush(Qt::NoBrush);
        if (cursor_character) {
            // On a character the cursor is a frame around it.
            const QRectF frame = cursor_character->adjusted(-2, -2, 2, 2);
            painter.setPen(QPen(Style::CursorEdge, 4));
            painter.drawRoundedRect(frame, 3, 3);
            painter.setPen(QPen(Style::Accent, 2));
            painter.drawRoundedRect(frame, 3, 3);
        } else {
            if (Style::SystemPointerOver(this)) {
                Style::DrawArrow(painter, cursor_position, Style::PointerSize(this));
            } else {
                Style::DrawPointer(painter, cursor_position, Style::PointerSize(this));
            }
        }
    }
    if (hud) {
        painter.save();
        hud(painter, rect());
        painter.restore();
    }
}

// The console's look (PaintPopup*, DrawPointer) is in reader_look.cpp.

QCursor Style::PointerCursor(qreal size, qreal ratio) {
    const int side = std::max(8, static_cast<int>(std::ceil(size * ratio)));
    QPixmap picture(side, side);
    picture.fill(Qt::transparent);
    {
        QPainter painter(&picture);
        painter.setRenderHint(QPainter::Antialiasing);
        DrawPointer(painter, QPointF(side / 2.0, side / 2.0), side);
    }
    picture.setDevicePixelRatio(ratio);
    return QCursor(picture, static_cast<int>(size / 2), static_cast<int>(size / 2));
}

bool Style::SystemPointerOver(const QWidget* over) {
    return over != nullptr && over->window() != nullptr && over->window()->property("readerSystemPointer").toBool();
}

QCursor Style::PointerCursorOver(const QWidget* over) {
    return SystemPointerOver(over) ? QCursor(Qt::ArrowCursor)
                                   : PointerCursor(PointerSize(over), over != nullptr ? over->devicePixelRatioF() : 1.0);
}

void Style::DrawArrow(QPainter& painter, const QPointF& tip, qreal size) {
    // The usual mouse pointer on a grid 12 wide and 19 high, its tip at the place it points at.
    static constexpr std::array<std::pair<double, double>, 7> Outline{
        {{0, 0}, {0, 16}, {3.8, 12.6}, {6.3, 18.4}, {8.8, 17.3}, {6.3, 11.7}, {11.4, 11.7}}};
    const qreal unit = size * 0.8 / 19;
    QPolygonF arrow;
    for (const auto& [x, y] : Outline) {
        arrow << tip + QPointF(x, y) * unit;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Qt::black, unit * 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::white);
    painter.drawPolygon(arrow);
    painter.restore();
}

qreal Style::PointerSize(const QWidget* over) {
    // A window may set its own size (a small window beside a game, which changes its height):
    // the pointer then stays one size however the window is resized.
    if (over != nullptr && over->window() != nullptr) {
        if (const QVariant own = over->window()->property("readerPointerSize"); own.isValid()) {
            return own.toReal();
        }
    }
    // seen from a sofa as well as from a desk
    return std::max(30.0, (over != nullptr ? over->height() : 720) / 20.0);
}

void ReaderOverlay::showEvent(QShowEvent* event) {
    // The game's picture is under this window, in the main window: its pointer is the console's,
    // unless the window keeps the system's (its "readerSystemPointer" property: a PC game's,
    // whose pointer is the game's mouse).
    if (QWidget* host = parentWidget()) {
        if (host->window()->property("readerSystemPointer").toBool()) {
            host->unsetCursor();
        } else {
            host->setCursor(Style::PointerCursor(Style::PointerSize(this), devicePixelRatioF()));
        }
    }
    QWidget::showEvent(event);
}

void ReaderOverlay::hideEvent(QHideEvent* event) {
    if (QWidget* host = parentWidget()) {
        host->unsetCursor();
    }
    QWidget::hideEvent(event);
}

} // namespace ReaderUi
