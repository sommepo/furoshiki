// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include "paint_util.h"
#include "section_menu.h"

namespace Home {

namespace {

// On the page's scale (Colours::scale makes them the window's).
constexpr double WideAt1 = 740, RailAt1 = 190, RowAt1 = 44, EdgeAt1 = 5;
constexpr int MostRows = 8;
constexpr qint64 FreshPress = 250; ///< A held key repeats faster than this (ms)

QString MenuTitle() {
    return QStringLiteral("Game menu");
}

} // namespace

SectionMenu* SectionMenu::Open(QWidget* over, const Colours& colours, std::vector<MenuSection> sections, const QString& section,
                               const QString& row) {
    auto* menu = new SectionMenu(over, MenuTitle(), QStringList(), -1, colours, std::function<void(int)>(), std::function<void(int)>(), QString());
    menu->sections = std::move(sections);
    menu->Place(section, row);
    menu->show();
    menu->raise();
    menu->setFocus(Qt::PopupFocusReason);
    return menu;
}

const std::vector<MenuRow>& SectionMenu::Rows() const {
    static const std::vector<MenuRow> none;
    if (list != nullptr) {
        return *list;
    }
    return section_now >= 0 && section_now < static_cast<int>(sections.size()) ? sections[section_now].rows : none;
}

QString SectionMenu::Section() const {
    return section_now >= 0 && section_now < static_cast<int>(sections.size()) ? sections[section_now].name : QString();
}

QString SectionMenu::Said() const {
    const std::vector<MenuRow>& rows = Rows();
    QString said = (list != nullptr ? title : Section()) + QStringLiteral(" › ");
    if (chosen >= 0 && chosen < static_cast<int>(rows.size())) {
        said += rows[chosen].label;
        if (!rows[chosen].value.isEmpty()) {
            said += QStringLiteral(" · ") + rows[chosen].value;
        }
    }
    return said;
}

void SectionMenu::Place(const QString& section, const QString& row) {
    list = nullptr;
    list_note.clear();
    title = MenuTitle();
    int at_section = 0, at_row = 0;
    for (int s = 0; s < static_cast<int>(sections.size()); ++s) {
        if (!section.isEmpty() && sections[s].name != section) {
            continue;
        }
        const std::vector<MenuRow>& rows = sections[s].rows;
        const auto found = std::find_if(rows.begin(), rows.end(), [&](const MenuRow& one) { return one.label == row; });
        if (found != rows.end()) {
            at_section = s;
            at_row = static_cast<int>(found - rows.begin());
            break;
        }
        if (!section.isEmpty()) {
            at_section = s;
            break;
        }
    }
    section_now = at_section;
    top = target = 0;
    chosen = 0;
    Choose(at_row);
    top = target;
}

void SectionMenu::SetSections(std::vector<MenuSection> now, const QString& section, const QString& row) {
    const QString kept_section = Section();
    const int kept_row = list != nullptr ? row_kept : chosen;
    const QString kept_label = list != nullptr                                 ? row_kept_label
                               : chosen < static_cast<int>(Rows().size()) ? Rows()[chosen].label
                                                                               : QString();
    sections = std::move(now);
    if (!section.isEmpty() || !row.isEmpty()) {
        Place(section, row);
    } else {
        Place(kept_section, kept_label);
        // The row has another name now, or is gone: the one that stands in its place.
        if (Section() == kept_section && (Rows().empty() || Rows()[chosen].label != kept_label)) {
            Choose(kept_row);
            top = target;
        }
    }
    Stay();
}

void SectionMenu::Refresh(std::vector<MenuSection> now) {
    if (!leaving && list == nullptr) {
        SetSections(std::move(now));
    }
}

void SectionMenu::ShowList(const QString& title_, const QStringList& labels, int now, const std::function<void(int)>& picked, const QString& note_) {
    if (list == nullptr) {
        row_kept = chosen;
        row_kept_label = chosen < static_cast<int>(Rows().size()) ? Rows()[chosen].label : QString();
    }
    auto rows = std::make_unique<std::vector<MenuRow>>();
    const QString dot = QStringLiteral("  ·  ");
    for (int i = 0; i < labels.size(); ++i) {
        const qsizetype split = labels[i].indexOf(dot);
        rows->push_back({split < 0 ? labels[i] : labels[i].left(split), split < 0 ? QString() : labels[i].mid(split + dot.size()), false,
                         [picked, i] {
                             if (picked) {
                                 picked(i);
                             }
                         }});
    }
    list = std::move(rows);
    title = title_;
    list_note = note_;
    top = target = 0;
    chosen = 0;
    Choose(now);
    top = target;
    Stay();
}

void SectionMenu::Stay() {
    if (leaving) {
        leaving = false;
        setAttribute(Qt::WA_TransparentForMouseEvents, false);
        setFocus();
    }
    setAccessibleName(title);
    Animate();
}

double SectionMenu::RowTall() const {
    return std::max(RowAt1 * colours.scale, QFontMetricsF(colours.row).height() + 14 * colours.scale);
}

double SectionMenu::RailWide() const {
    double wide = RailAt1 * colours.scale;
    const QFontMetricsF metrics(colours.row);
    for (const MenuSection& section : sections) {
        wide = std::max(wide, metrics.horizontalAdvance(section.name) + 52 * colours.scale);
    }
    return wide;
}

QRectF SectionMenu::Card() const {
    const double edge = 2 * EdgeAt1 * colours.scale;
    const double room = height() * 0.94 - Head() - Foot() - edge;
    // As tall as the rows allow, and never shorter than the sections beside them.
    const int least = std::clamp(static_cast<int>(sections.size()), 3, MostRows);
    const int fit = std::clamp(static_cast<int>(room / RowTall()), least, MostRows);
    const double w = std::min(WideAt1 * colours.scale, width() - 16 * colours.scale);
    const double h = Head() + Foot() + edge + fit * RowTall();
    return {std::round((width() - w) / 2), std::round((height() - h) / 2), w, h};
}

QRectF SectionMenu::Rail(int index) const {
    const QRectF card = Card();
    const double s = colours.scale;
    return {card.left() + 8 * s, card.top() + Head() + EdgeAt1 * s + index * RowTall() + 3 * s, RailWide() - 16 * s, RowTall() - 6 * s};
}

double SectionMenu::NoteTall() const {
    if (list_note.isEmpty()) {
        return 0;
    }
    const double wide = Card().width() - RailWide() - 48 * colours.scale;
    return QFontMetricsF(colours.row)
               .boundingRect(QRectF(0, 0, std::max(80.0, wide), 4000), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, list_note)
               .height() +
           18 * colours.scale;
}

QRectF SectionMenu::RowsArea() const {
    const QRectF card = Card();
    const double edge = EdgeAt1 * colours.scale, over = NoteTall();
    return {card.left() + RailWide(), card.top() + Head() + edge + over, card.width() - RailWide(), card.height() - Head() - Foot() - 2 * edge - over};
}

int SectionMenu::Shown() const {
    return std::max(1, static_cast<int>(RowsArea().height() / RowTall() + 0.01));
}

int SectionMenu::RailAt(const QPointF& at) const {
    for (int i = 0; i < static_cast<int>(sections.size()); ++i) {
        if (Rail(i).contains(at)) {
            return i;
        }
    }
    return -1;
}

int SectionMenu::RowAt(const QPointF& at) const {
    QRectF area = RowsArea();
    area.setHeight(Shown() * RowTall());
    if (!area.contains(at)) {
        return -1;
    }
    const int index = static_cast<int>(std::floor((at.y() - area.top()) / RowTall() + top));
    return index >= 0 && index < static_cast<int>(Rows().size()) ? index : -1;
}

void SectionMenu::Choose(int index) {
    const int count = static_cast<int>(Rows().size());
    chosen = std::clamp(index, 0, std::max(0, count - 1));
    const int shown = Shown();
    if (chosen < target) {
        target = chosen;
    } else if (chosen >= target + shown) {
        target = chosen - shown + 1;
    }
    target = std::clamp(target, 0.0, static_cast<double>(std::max(0, count - shown)));
    Animate();
}

void SectionMenu::Turn(int to) {
    if (to >= 0 && to < static_cast<int>(sections.size()) && (to != section_now || list != nullptr)) {
        Place(sections[to].name, {});
    }
}

void SectionMenu::Take(int index) {
    if (leaving || index < 0 || index >= static_cast<int>(Rows().size())) {
        return;
    }
    chosen = index;
    std::function<void()> take = Rows()[index].take;
    Leave();
    // Drawn whole a moment longer, so that a row that keeps the menu up does not make it flicker.
    left_at += 40;
    QTimer::singleShot(0, parentWidget(), [take = std::move(take)] {
        if (take) {
            take();
        }
    });
}

bool SectionMenu::Key(int key) {
    if (leaving) {
        return true;
    }
    const qint64 at = clock.elapsed();
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Tab: {
        // Round at both ends on a fresh press; a held key stops there.
        const bool fresh = at - stepped_at > FreshPress;
        stepped_at = at;
        const int last = static_cast<int>(Rows().size()) - 1;
        const int next = chosen + (key == Qt::Key_Up ? -1 : 1);
        Choose(fresh && next < 0 ? last : fresh && next > last ? 0 : next);
        return true;
    }
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Q:
    case Qt::Key_E:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown: {
        const bool back = key == Qt::Key_Left || key == Qt::Key_Q || key == Qt::Key_PageUp;
        const bool held = at - turned_at <= FreshPress;
        turned_at = at;
        if (list != nullptr) {
            // Out of the list, one step for each press.
            if (back && !held) {
                turned_back = true;
                Take(0);
            }
            return true;
        }
        if (held && turned_back) {
            return true; // still the press that left the list
        }
        turned_back = false;
        Turn(section_now + (back ? -1 : 1));
        return true;
    }
    case Qt::Key_Home:
        Choose(0);
        return true;
    case Qt::Key_End:
        Choose(static_cast<int>(Rows().size()) - 1);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        Take(chosen);
        return true;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        if (list != nullptr) {
            Take(0);
        } else {
            Leave();
        }
        return true;
    default:
        return true; // nothing reaches the game while the menu is up
    }
}

void SectionMenu::mouseMoveEvent(QMouseEvent* event) {
    // Rows that change under a pointer at rest do not take the choice from the keys.
    const QPointF at = event->position();
    const bool moved = at != pointer_at;
    pointer_at = at;
    const int row = RowAt(at);
    if (moved && row >= 0) {
        chosen = row;
    }
    setCursor(row >= 0 || RailAt(at) >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void SectionMenu::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::RightButton || event->button() == Qt::BackButton || !Card().contains(event->position())) {
        Leave(); // a click outside: as it was
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (const int section = RailAt(event->position()); section >= 0) {
        Turn(section);
    } else {
        Take(RowAt(event->position()));
    }
}

void SectionMenu::wheelEvent(QWheelEvent* event) {
    const double most = std::max(0, static_cast<int>(Rows().size()) - Shown());
    target = std::round(std::clamp(target - event->angleDelta().y() / 120.0, 0.0, most));
    Animate();
}

void SectionMenu::resizeEvent(QResizeEvent*) {
    Choose(chosen);
}

void SectionMenu::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QRectF card = Card();
    const double s = colours.scale;
    // A list's title says where the player is now, so it is drawn as text and not as a caption.
    const QColor caption = colours.dim;
    colours.dim = list != nullptr ? colours.txt : caption;
    PaintGround(p, card);
    colours.dim = caption;

    const auto fill = [&](const QRectF& area, double round, const QColor& colour) {
        QPainterPath shape;
        shape.addRoundedRect(area, round * s, round * s);
        p.fillPath(shape, colour);
    };
    const QFontMetricsF metrics(colours.row);
    const QColor soft = Faded(colours.txt, 0.72);

    // The sections, the one in hand marked.
    p.setFont(colours.row);
    for (int i = 0; i < static_cast<int>(sections.size()); ++i) {
        const QRectF area = Rail(i);
        if (i == section_now) {
            fill(area, 7, Faded(colours.txt, 0.10));
        }
        p.setPen(i == section_now || area.contains(pointer_at) ? colours.sel : soft);
        p.drawText(area.adjusted(16 * s, 0, -8 * s, 0), Qt::AlignLeft | Qt::AlignVCenter, sections[i].name);
    }
    const double foot_top = card.bottom() - Foot();
    p.fillRect(QRectF(card.left() + RailWide(), card.top() + Head(), 1, foot_top - card.top() - Head()), Faded(colours.rule, 0.6));
    p.fillRect(QRectF(card.left() + 1, foot_top, card.width() - 2, 1), Faded(colours.rule, 0.6));

    const QRectF area = RowsArea();
    if (!list_note.isEmpty()) {
        p.setPen(colours.txt);
        p.drawText(QRectF(area.left() + 24 * s, area.top() - NoteTall(), area.width() - 48 * s, NoteTall()),
                   Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignVCenter, list_note);
    }

    // The rows, clipped to their place.
    const std::vector<MenuRow>& rows = Rows();
    const int shown = Shown(), count = static_cast<int>(rows.size());
    const QRectF place(area.left(), area.top(), area.width(), shown * RowTall());
    p.save();
    p.setClipRect(place);
    for (int i = std::max(0, static_cast<int>(std::floor(top))); i < std::min(count, static_cast<int>(top) + shown + 1); ++i) {
        const QRectF row(place.left() + 8 * s, place.top() + (i - top) * RowTall() + 3 * s, place.width() - 16 * s, RowTall() - 6 * s);
        if (i == chosen) {
            fill(row, 7, Faded(colours.accent, 0.16));
        }
        const QRectF inside = row.adjusted(16 * s, 0, -16 * s, 0);
        double wide = inside.width();
        if (rows[i].opens) {
            const QPointF at(inside.right() - 1 * s, inside.center().y());
            QPainterPath arrow;
            arrow.moveTo(at + QPointF(-5, -5) * s);
            arrow.lineTo(at);
            arrow.lineTo(at + QPointF(-5, 5) * s);
            p.setPen(QPen(soft, 1.8 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(arrow);
            wide -= 24 * s;
        }
        if (!rows[i].value.isEmpty()) {
            // The label comes first; a long value has what it leaves, and at least two fifths.
            const double room = std::max(inside.width() * 0.4, inside.width() - metrics.horizontalAdvance(rows[i].label) - 24 * s);
            const QString value = metrics.elidedText(rows[i].value, Qt::ElideRight, room);
            p.setPen(rows[i].value == QStringLiteral("ON") ? colours.sel : soft);
            p.drawText(inside, Qt::AlignRight | Qt::AlignVCenter, value);
            wide -= metrics.horizontalAdvance(value) + 20 * s;
        }
        p.setPen(i == chosen ? colours.sel : colours.txt);
        p.drawText(QRectF(inside.left(), inside.top(), wide, inside.height()), Qt::AlignLeft | Qt::AlignVCenter,
                   metrics.elidedText(rows[i].label, Qt::ElideRight, wide));
    }
    p.restore();

    // A thin bar where there are more rows than room.
    if (count > shown) {
        const double tall = place.height() * shown / count;
        const double y = place.top() + (place.height() - tall) * (top / (count - shown));
        fill(QRectF(card.right() - 6 * s, y + 4 * s, 3 * s, tall - 8 * s), 1.5, Faded(colours.dim, 0.8));
    }

    const bool turns = list == nullptr && sections.size() > 1;
    const QString pad = PadKeys() ? PadKeys()(turns) : QString();
    PaintFoot(p, card,
              !pad.isEmpty() ? pad
              : turns        ? QStringLiteral("ENTER SELECT · ← → SECTION · ESC BACK")
                             : QStringLiteral("ENTER SELECT · ESC BACK"),
              true);
}

} // namespace Home
