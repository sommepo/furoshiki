// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include "choice_picker.h"
#include "paint_util.h"
#include "reader/qt/reduced_motion.h"

namespace Home {

namespace {

double Scale = 1; ///< Of the picker open (one at a time)

// On the page's scale (Colours::scale makes them the window's).
constexpr double RowAt1 = 44;
constexpr double HeadAt1 = 56;  ///< The title's band above the rows
constexpr double FootAt1 = 40;  ///< The keys' line below them
constexpr double SideAt1 = 24;  ///< Inside the card, left and right
constexpr double FieldAt1 = 52; ///< The line to type in, where there is one (SetSearch)
constexpr double BesideRowAt1 = 32, BesideEdgeAt1 = 6; ///< The same of a list at its row
constexpr int SearchRows = 7;   ///< The rows such a card has room for
constexpr qint64 OpenTime = 190, CloseTime = 120;

double Side() {
    return SideAt1 * Scale;
}

QColor WithAlpha(QColor colour, double alpha) {
    colour.setAlphaF(std::clamp(alpha, 0.0, 1.0) * colour.alphaF());
    return colour;
}

} // namespace

double ChoicePicker::RowHeight() const {
    if (!Beside()) {
        return RowAt1 * Scale;
    }
    return std::max(BesideRowAt1 * Scale, QFontMetricsF(colours.row).height() + 8 * Scale);
}

double ChoicePicker::Head() const {
    return (Beside() ? BesideEdgeAt1 : HeadAt1) * Scale;
}

double ChoicePicker::Foot() const {
    return (Beside() ? BesideEdgeAt1 : FootAt1) * Scale;
}

void ChoicePicker::SetColours(const Colours& now_) {
    const QRectF beside = colours.beside;
    colours = now_;
    colours.beside = beside;
    Scale = colours.scale > 0 ? colours.scale : 1;
    update();
}

ChoicePicker* ChoicePicker::Open(QWidget* over, const QString& title, const QStringList& choices, int now,
                                 const Colours& colours, std::function<void(int)> picked,
                                 std::function<void(int)> focused, const QString& note) {
    auto* picker = new ChoicePicker(over, title, choices, now, colours, std::move(picked), std::move(focused), note);
    picker->show();
    picker->raise();
    picker->setFocus(Qt::PopupFocusReason);
    return picker;
}

ChoicePicker::ChoicePicker(QWidget* over, const QString& title_, const QStringList& choices_, int now_,
                           const Colours& colours_, std::function<void(int)> picked_,
                           std::function<void(int)> focused_, const QString& note_)
    // None in use (-1, a list of actions): no mark, the first in hand.
    : QWidget(over), title(title_), chosen(std::clamp(now_, 0, std::max(0, static_cast<int>(choices_.size()) - 1))), colours(colours_), note(note_),
      choices(choices_), now(now_ < 0 ? -1 : chosen), picked(std::move(picked_)), focused(std::move(focused_)) {
    Scale = colours.scale > 0 ? colours.scale : 1;
    setObjectName(QStringLiteral("choice-picker"));
    setGeometry(over->rect());
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(title);
    Blur();
    // The one in use in the middle of the list, where the list is longer than the card.
    top = target = std::clamp(chosen - Visible() / 2.0 + 0.5, 0.0, std::max(0.0, static_cast<double>(choices.size() - Visible())));
    top = target = std::floor(top);
    frames.setInterval(16);
    connect(&frames, &QTimer::timeout, this, [this] {
        const qint64 t = clock.elapsed();
        if (leaving && t - left_at >= CloseTime) {
            frames.stop();
            const bool had_focus = hasFocus();
            hide();
            if (had_focus) {
                if (QWidget* window = parentWidget()) {
                    window->setFocus();
                }
            }
            deleteLater();
            return;
        }
        top += (target - top) * (ReaderUi::ReducedMotion() ? 1.0 : 0.35);
        if (std::abs(target - top) < 0.002) {
            top = target;
        }
        update();
        if (!leaving && t >= OpenTime && top == target) {
            frames.stop();
        }
    });
    clock.start();
    frames.start();
}

namespace {
/// Softened: drawn small and back again twice, which reads as a blur and costs nothing next to
/// a real one.
QImage Softened(QImage image) {
    const QSize full = image.size();
    for (const int by : {6, 14}) {
        const QSize small(std::max(1, full.width() / by), std::max(1, full.height() / by));
        image = image.scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                    .scaled(full, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return image;
}
} // namespace

void ChoicePicker::Blur() {
    // The window as it is, softened (not drawn with Translucent overlays off).
    if (!colours.blur || Beside()) {
        return;
    }
    QWidget* window = parentWidget();
    const QPixmap shot = window->grab();
    if (shot.isNull()) {
        return;
    }
    behind = QPixmap::fromImage(Softened(shot.toImage()));
    behind.setDevicePixelRatio(shot.devicePixelRatio());
}

void ChoicePicker::ClearBehind() {
    behind = QPixmap();
    update();
}

void ChoicePicker::SetGamePicture(const QImage& frame, const QRectF& where) {
    if (!colours.blur) {
        return; // with Translucent overlays off nothing of it is drawn
    }
    const QPixmap picture = GameBackdrop(frame, where, size(), devicePixelRatioF());
    if (picture.isNull()) {
        return;
    }
    behind = picture;
    update();
}

QPixmap ChoicePicker::GameBackdrop(const QImage& frame, const QRectF& where, const QSize& size, qreal ratio) {
    if (frame.isNull() || !where.isValid() || size.isEmpty()) {
        return {};
    }
    // The game's picture where the window shows it, black round it (the bars beside a game).
    QImage canvas(QSize(qRound(size.width() * ratio), qRound(size.height() * ratio)), QImage::Format_RGB32);
    canvas.fill(Qt::black);
    {
        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(QRectF(where.x() * ratio, where.y() * ratio, where.width() * ratio, where.height() * ratio), frame);
    }
    QPixmap out = QPixmap::fromImage(Softened(canvas));
    out.setDevicePixelRatio(ratio);
    return out;
}

void ChoicePicker::SetSearch(const QString& hint, std::function<QStringList(const QString&)> find_) {
    find = std::move(find_);
    search = new QLineEdit(this);
    search->setPlaceholderText(hint);
    search->setFrame(false);
    search->setFont(colours.row);
    search->setStyleSheet(QStringLiteral("QLineEdit { background: transparent; color: %1; border: none; padding: 0; "
                                         "selection-background-color: %2; selection-color: %3; }")
                              .arg(colours.txt.name(), colours.accent.name(), colours.card.name()));
    QPalette palette = search->palette();
    palette.setColor(QPalette::PlaceholderText, colours.dim);
    search->setPalette(palette);
    search->installEventFilter(this);
    connect(search, &QLineEdit::textChanged, this, [this](const QString& text) {
        choices = find(text);
        chosen = 0;
        hover = -1;
        top = target = 0;
        update();
    });
    PlaceSearch();
    search->show();
    search->setFocus();
}

void ChoicePicker::Type(const QString& text) {
    if (search != nullptr) {
        search->setText(text);
    }
}

void ChoicePicker::PlaceSearch() {
    if (search != nullptr) {
        const QRectF card = Card();
        search->setGeometry(QRectF(card.left() + Side(), card.top() + Head() + 6 * Scale, card.width() - 2 * Side(), (FieldAt1 - 12) * Scale).toAlignedRect());
    }
}

bool ChoicePicker::eventFilter(QObject* watched, QEvent* event) {
    // While typing, the keys of the list are the list's and every other one the line's.
    if (watched == search && event->type() == QEvent::KeyPress) {
        switch (const int key = static_cast<QKeyEvent*>(event)->key()) {
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Tab:
        case Qt::Key_PageUp:
        case Qt::Key_PageDown:
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
            return Key(key);
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

double ChoicePicker::NoteHeight(double card_width) const {
    if (search != nullptr) {
        return FieldAt1 * Scale;
    }
    if (note.isEmpty()) {
        return 0;
    }
    QFont font = colours.row;
    if (font.pixelSize() > 0) {
        font.setPixelSize(std::max(1, static_cast<int>(std::lround(font.pixelSize() * 0.85))));
    } else if (font.pointSizeF() > 0) {
        font.setPointSizeF(font.pointSizeF() * 0.85);
    }
    const QRectF bounds = QFontMetricsF(font).boundingRect(
        QRectF(0, 0, std::max(120.0, card_width - 2 * Side()), 400 * Scale),
        Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, note);
    return bounds.height() + 24 * Scale;
}

int ChoicePicker::Visible() const {
    const double w = std::clamp(note.isEmpty() ? 400 * Scale : 480 * Scale, 400 * Scale, std::max(400 * Scale, width() * 0.7));
    const double extra = NoteHeight(w);
    // At a row: under it, or over it where there is more room.
    const double ceiling = !Beside() ? height() * 0.74
                                     : std::max({height() - colours.beside.bottom() - 14 * Scale, colours.beside.top() - 14 * Scale, Head() + Foot() + RowHeight()});
    const double room = ceiling - Head() - extra - Foot();
    return std::clamp(static_cast<int>(room / RowHeight()), 1, search != nullptr ? SearchRows : std::max(1, static_cast<int>(choices.size())));
}

QRectF ChoicePicker::Card() const {
    const QFontMetricsF row(colours.row);
    const QFontMetricsF head(colours.title);
    if (Beside()) {
        double wide = 160 * Scale;
        for (const QString& choice : choices) {
            wide = std::max(wide, row.horizontalAdvance(choice) + 62 * Scale + (sample.paint ? (sample.width + 24) * Scale : 0.0));
        }
        const double w = std::min(wide, std::max(200 * Scale, width() * 0.6));
        const double h = Head() + Visible() * RowHeight() + Foot();
        const double under = colours.beside.bottom() + 2 * Scale;
        const double y = under + h <= height() - 8 * Scale ? under : colours.beside.top() - 2 * Scale - h >= 8 * Scale ? colours.beside.top() - 2 * Scale - h
                                                                                                              : std::max(8 * Scale, height() - h - 8 * Scale);
        return {std::clamp(colours.beside.right() - 26 * Scale - w, 8 * Scale, std::max(8 * Scale, width() - w - 8 * Scale)), y, w, h};
    }
    double widest = head.horizontalAdvance(title.toUpper()) + 2 * Side();
    for (const QString& choice : choices) {
        widest = std::max(widest, row.horizontalAdvance(choice) + 2 * Side() + 44 * Scale +
                                      (sample.paint ? (sample.width + 24) * Scale : 0.0));
    }
    if (search != nullptr) {
        widest = 560 * Scale;
    } else if (!note.isEmpty()) {
        widest = std::max(widest, 480 * Scale);
    }
    const double w = std::clamp(widest, 400 * Scale, std::max(400 * Scale, width() * 0.7));
    const double h = Head() + NoteHeight(w) + Visible() * RowHeight() + Foot();
    return {(width() - w) / 2, (height() - h) / 2, w, h};
}

int ChoicePicker::RowAt(const QPointF& at) const {
    const QRectF card = Card();
    const double note_h = NoteHeight(card.width());
    const QRectF list(card.left(), card.top() + Head() + note_h, card.width(), Visible() * RowHeight());
    if (!list.contains(at)) {
        return -1;
    }
    const int index = static_cast<int>(std::floor((at.y() - list.top()) / RowHeight() + top));
    return index >= 0 && index < choices.size() ? index : -1;
}

void ChoicePicker::Show(int index) {
    if (choices.isEmpty()) {
        return;
    }
    const int prev = chosen;
    chosen = std::clamp(index, 0, static_cast<int>(choices.size()) - 1);
    if (chosen != prev && focused) {
        focused(chosen);
    }
    const int visible = Visible();
    if (chosen < target) {
        target = chosen;
    } else if (chosen >= target + visible) {
        target = chosen - visible + 1;
    }
    if (!frames.isActive()) {
        frames.start();
    }
    update();
}

void ChoicePicker::Take(int index) {
    if (leaving || index < 0 || index >= choices.size()) {
        return;
    }
    chosen = index;
    now = index; // marked as taken while the card fades
    auto then = std::move(picked);
    picked = nullptr;
    focused = nullptr; // taken, not cancelled
    Leave();
    if (then) {
        then(index);
    }
}

void ChoicePicker::Leave() {
    if (leaving) {
        return;
    }
    if (search != nullptr) {
        search->hide();
        setFocus(); // given back to the window as the card goes
    }
    leaving = true;
    left_at = clock.elapsed();
    if (focused) {
        auto notify = std::move(focused);
        focused = nullptr;
        notify(-1);
    }
    setAttribute(Qt::WA_TransparentForMouseEvents);
    frames.start();
}

bool ChoicePicker::Key(int key) {
    if (leaving) {
        return true;
    }
    const int page = std::max(1, Visible() - 1);
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Tab: {
        // A fresh press past either end goes round to the other end; a held key (its repeats
        // come every 85 ms or faster) stops there, so holding down does not loop for ever.
        const qint64 at = clock.elapsed();
        const bool fresh = at - stepped_at > 250;
        stepped_at = at;
        const int last = static_cast<int>(choices.size()) - 1;
        const int next = chosen + (key == Qt::Key_Up ? -1 : 1);
        Show(fresh && next < 0 ? last : fresh && next > last ? 0 : next);
        return true;
    }
    case Qt::Key_PageUp:
    case Qt::Key_Q:
    case Qt::Key_Left:
        Show(chosen - page);
        return true;
    case Qt::Key_PageDown:
    case Qt::Key_E:
    case Qt::Key_Right:
        Show(chosen + page);
        return true;
    case Qt::Key_Home:
        Show(0);
        return true;
    case Qt::Key_End:
        Show(static_cast<int>(choices.size()) - 1);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        Take(chosen);
        return true;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        Leave();
        return true;
    default:
        return true; // nothing reaches the page while the card is up
    }
}

void ChoicePicker::keyPressEvent(QKeyEvent* event) {
    if (event->spontaneous() && KeysUsed()) {
        KeysUsed()();
        update();
    }
    Key(event->key());
}

void ChoicePicker::resizeEvent(QResizeEvent*) {
    PlaceSearch();
    Show(chosen);
}

void ChoicePicker::mouseMoveEvent(QMouseEvent* event) {
    const int at = RowAt(event->position());
    if (at != hover) {
        hover = at;
        if (at >= 0 && at != chosen) {
            chosen = at;
            if (focused) {
                focused(chosen);
            }
        }
        update();
    }
    setCursor(at >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void ChoicePicker::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::RightButton || event->button() == Qt::BackButton || !Card().contains(event->position())) {
        Leave(); // a click outside: as it was
        return;
    }
    if (event->button() == Qt::LeftButton) {
        Take(RowAt(event->position()));
    }
}

void ChoicePicker::wheelEvent(QWheelEvent* event) {
    const double rows = -event->angleDelta().y() / 120.0;
    target = std::clamp(target + rows, 0.0, std::max(0.0, static_cast<double>(choices.size() - Visible())));
    target = std::round(target);
    if (!frames.isActive()) {
        frames.start();
    }
}

void ChoicePicker::PaintGround(QPainter& p, const QRectF& card) {
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const qint64 t = clock.elapsed();
    const double shown = ReaderUi::ShownNow(leaving, leaving ? 1 - EaseOut(static_cast<double>(t - left_at) / CloseTime) : EaseOut(static_cast<double>(t) / OpenTime));

    // The window behind, blurred and dimmed as the card comes.
    p.setOpacity(shown);
    if (colours.blur && !behind.isNull()) {
        p.drawPixmap(rect(), behind);
    }
    if (!Beside()) {
        p.fillRect(rect(), QColor(0, 0, 0, colours.blur ? 110 : 145));
    }

    // The card rises a little into place.
    p.translate(0, (1 - shown) * (Beside() ? -5 : 14) * Scale);
    QPainterPath outline;
    const double round = (Beside() ? 8 : 12) * Scale;
    outline.addRoundedRect(card, round, round);
    for (int i = 4; i >= 1; --i) {
        QPainterPath shade;
        const double by = i * 4 * Scale;
        shade.addRoundedRect(card.adjusted(-by, -by + 8 * Scale, by, by + 8 * Scale), round + by, round + by);
        p.fillPath(shade, QColor(0, 0, 0, 16));
    }
    p.fillPath(outline, colours.card);
    p.setPen(QPen(WithAlpha(colours.rule, 0.8), 1));
    p.drawPath(outline);

    if (!Beside()) {
        p.setFont(colours.title);
        p.setPen(colours.dim);
        p.drawText(QRectF(card.left() + Side(), card.top(), card.width() - 2 * Side(), Head()), Qt::AlignLeft | Qt::AlignVCenter,
                   title.toUpper());
        p.fillRect(QRectF(card.left() + Side(), card.top() + Head() - 1, card.width() - 2 * Side(), 1), colours.rule);
    }
}

void ChoicePicker::PaintFoot(QPainter& p, const QRectF& card, const QString& keys, bool as_given) {
    p.setFont(colours.title);
    p.setPen(WithAlpha(colours.dim, 0.8));
    const QString pad_foot = !as_given && PadFoot() ? PadFoot()() : QString();
    p.drawText(QRectF(card.left() + Side(), card.bottom() - Foot(), card.width() - 2 * Side(), Foot()), Qt::AlignLeft | Qt::AlignVCenter,
               pad_foot.isEmpty() ? keys : pad_foot);
}

void ChoicePicker::Animate() {
    if (!frames.isActive()) {
        frames.start();
    }
    update();
}

void ChoicePicker::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QRectF card = Card();
    PaintGround(p, card);

    // A note if given, and a rule under it.
    const double note_h = NoteHeight(card.width());
    if (note_h > 0) {
        QFont note_font = colours.row;
        if (note_font.pixelSize() > 0) {
            note_font.setPixelSize(std::max(1, static_cast<int>(std::lround(note_font.pixelSize() * 0.85))));
        } else if (note_font.pointSizeF() > 0) {
            note_font.setPointSizeF(note_font.pointSizeF() * 0.85);
        }
        p.setFont(note_font);
        p.setPen(colours.txt);
        // (Empty where the line to type in stands here.)
        p.drawText(QRectF(card.left() + Side(), card.top() + Head() + 10 * Scale, card.width() - 2 * Side(), note_h - 20 * Scale),
                   Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignVCenter, note);
        p.fillRect(QRectF(card.left() + Side(), card.top() + Head() + note_h - 1, card.width() - 2 * Side(), 1), WithAlpha(colours.rule, 0.5));
    }

    if (search != nullptr && choices.isEmpty() && !search->text().trimmed().isEmpty()) {
        p.setFont(colours.row);
        p.setPen(colours.dim);
        p.drawText(QRectF(card.left() + Side(), card.top() + Head() + note_h, card.width() - 2 * Side(), RowHeight()), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("No results"));
    }

    // The rows, clipped to the list.
    const QRectF list(card.left(), card.top() + Head() + note_h, card.width(), Visible() * RowHeight());
    p.save();
    p.setClipRect(list);
    p.setFont(colours.row);
    const int first = std::max(0, static_cast<int>(std::floor(top)));
    const int last = std::min(static_cast<int>(choices.size()) - 1, first + Visible() + 1);
    for (int i = first; i <= last; ++i) {
        const double gap = Beside() ? 0 : 3 * Scale, inset = (Beside() ? 6 : 8) * Scale;
        const QRectF row(list.left() + inset, list.top() + (i - top) * RowHeight() + gap, list.width() - 2 * inset, RowHeight() - 2 * gap);
        if (i == chosen) {
            QPainterPath lit;
            lit.addRoundedRect(row, (Beside() ? 4 : 7) * Scale, (Beside() ? 4 : 7) * Scale);
            p.fillPath(lit, WithAlpha(colours.accent, Beside() ? 0.26 : 0.16));
        }
        if (i == now) {
            // A tick: at the left in a card, at the right in a list at its row.
            const QPointF at(Beside() ? row.right() - 16 * Scale : row.left() + 18 * Scale, row.center().y());
            QPainterPath tick;
            tick.moveTo(at + QPointF(-4.5, 0.2) * Scale);
            tick.lineTo(at + QPointF(-1.4, 3.4) * Scale);
            tick.lineTo(at + QPointF(4.8, -3.6) * Scale);
            p.setPen(QPen(colours.sel, 1.8 * Scale, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(tick);
        }
        const double label_left = (Beside() ? 12 : 36) * Scale;
        double label_width = row.width() - (Beside() ? 40 : 50) * Scale;
        if (sample.paint) {
            const QRectF area(row.right() - (Beside() ? 32 : 14) * Scale - sample.width * Scale, row.top() + 3 * Scale, sample.width * Scale,
                              row.height() - 6 * Scale);
            p.save();
            p.setClipRect(area.adjusted(-2 * Scale, -2 * Scale, 2 * Scale, 2 * Scale), Qt::IntersectClip);
            sample.paint(p, area, i, colours);
            p.restore();
            p.setFont(colours.row);
            label_width -= (sample.width + 16) * Scale;
        }
        p.setPen(i == now || i == chosen ? colours.sel : colours.txt);
        p.drawText(QRectF(row.left() + label_left, row.top(), label_width, row.height()), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetricsF(colours.row).elidedText(choices[i], Qt::ElideRight, label_width));
    }
    p.restore();

    // A thin bar where the list is longer than the card.
    if (choices.size() > Visible()) {
        const double share = static_cast<double>(Visible()) / choices.size();
        const double h = list.height() * share;
        const double y = list.top() + (list.height() - h) * (top / std::max(1.0, static_cast<double>(choices.size() - Visible())));
        QPainterPath bar;
        bar.addRoundedRect(QRectF(card.right() - 8 * Scale, y + 4 * Scale, 3 * Scale, h - 8 * Scale), 1.5 * Scale, 1.5 * Scale);
        p.fillPath(bar, WithAlpha(colours.dim, 0.6));
    }

    if (!Beside()) {
        PaintFoot(p, card, QStringLiteral("ENTER SELECT · ESC BACK"));
    }
}

} // namespace Home
