// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include "filter_menu.h"
#include "paint_util.h"
#include "panel_paint.h"

namespace Home {
namespace {

/// The menu's own type, whatever menu text is chosen: the largest that a table's small type has.
QFont Face(const QFont& cells) {
    QFont font = cells;
    const int size = std::max(cells.pixelSize(), 13);
    font.setPixelSize(size);
    font.setLetterSpacing(QFont::AbsoluteSpacing, size * 0.08);
    return font;
}

} // namespace

void FilterMenu::Set(const QString& everything, int total, const QList<Item>& list, const QString& chosen_key, const QString& first_head,
                     const QString& second_head) {
    items = {{QString(), everything, total, false}};
    for (const bool second : {false, true}) {
        if (second) {
            second_from = static_cast<int>(items.size());
        }
        for (const Item& item : list) {
            if (item.second == second) {
                items.append(item);
            }
        }
    }
    heads[0] = first_head;
    heads[1] = second_head;
    chosen = 0;
    for (int i = 1; i < items.size(); ++i) {
        chosen = items[i].key == chosen_key ? i : chosen;
    }
    at_item = std::clamp(at_item, 0, static_cast<int>(items.size()) - 1);
}

double FilterMenu::NameWide(const QFont& font) const {
    const QFontMetricsF metrics(font);
    double wide = 0;
    for (const Item& item : items) {
        wide = std::max(wide, metrics.horizontalAdvance(item.name));
    }
    return wide;
}

double FilterMenu::PaintButton(QPainter& p, const QPointF& corner, double tall, double room, const QFont& cells, const ThemeColours& theme) {
    const QFont font = Face(cells);
    button = QRectF(corner, QSizeF(std::min(room, NameWide(font) + 42), tall));
    p.setPen(QPen(open || hot ? theme.ink : theme.rule, 1));
    p.setBrush(hot ? QBrush(Faded(theme.ink, 0.08)) : QBrush(Qt::NoBrush));
    p.drawRect(button.adjusted(0.5, 0.5, -0.5, -0.5));
    Put(p, font, button.left() + 10, Middle(font, button.center().y()), Fit(items.value(chosen).name, font, button.width() - 36), theme.ink);
    const double x = button.right() - 15, y = button.center().y() + (open ? 2 : -2), tip = open ? -4 : 4;
    QPainterPath arrow;
    arrow.moveTo(x - 4, y);
    arrow.lineTo(x, y + tip);
    arrow.lineTo(x + 4, y);
    p.setPen(QPen(theme.ink, 1.3));
    p.setBrush(Qt::NoBrush);
    p.drawPath(arrow);
    return button.right();
}

void FilterMenu::PaintList(QPainter& p, double floor, const QFont& cells, const QFont& head, const ThemeColours& theme) {
    if (!open) {
        return;
    }
    const QFont font = Face(cells);
    const int count = static_cast<int>(items.size()), firsts = second_from - 1, seconds = count - second_from;
    const bool headed = !heads[0].isEmpty();
    const int columns = std::max(1, (firsts > 0 ? 1 : 0) + (seconds > 0 ? 1 : 0)), longest = std::max(firsts, seconds);
    const double top = button.bottom() + 3, above = headed ? 60 : 28;
    const double tall = std::clamp((floor - top - above - 6) / std::max(1, longest), 12.0, 22.0);
    const double column = std::max(NameWide(font) + (items[0].count >= 0 ? QFontMetricsF(font).horizontalAdvance(QStringLiteral("0000")) : 0) + 30, (button.width() - 12) / columns);
    area = QRectF(button.left(), top, columns * column + (columns - 1) * 6 + 12, longest > 0 ? above + longest * tall + 6 : 34);
    p.fillRect(area, theme.ground);
    if (theme.raised.alpha() > 0) {
        p.fillRect(area, theme.raised);
    }
    p.setPen(QPen(theme.ink, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(area.adjusted(0.5, 0.5, -0.5, -0.5));
    places.clear();
    const auto line = [&](const QRectF& row, int index) {
        const bool on = index == chosen;
        if (on || index == at_item) {
            p.fillRect(row, on ? theme.ink : Faded(theme.ink, 0.12));
        }
        if (index == at_item) {
            p.fillRect(QRectF(row.left(), row.top(), 3, row.height()), theme.accent);
        }
        const double base = Middle(font, row.center().y());
        Put(p, font, row.left() + 9, base, items[index].name, on ? theme.ground : theme.ink);
        if (items[index].count >= 0) {
            Put(p, font, row.right() - 9, base, QString::number(items[index].count), on ? theme.ground : theme.muted, 1);
        }
        places.append(row);
    };
    double x = area.left() + 6;
    line(QRectF(x, top + 6, area.width() - 12, 22), 0);
    for (const bool second : {false, true}) {
        const int from = second ? second_from : 1, to = second ? count : second_from;
        if (from == to) {
            continue;
        }
        if (headed) {
            Put(p, head, x + 9, top + 50, heads[second ? 1 : 0], theme.muted);
        }
        for (int i = from; i < to; ++i) {
            line(QRectF(x, top + above + (i - from) * tall, column, tall), i);
        }
        x += column + 6;
    }
}

void FilterMenu::Leave() {
    open = hot = false;
    button = {};
}

void FilterMenu::Show() {
    open = true;
    at_item = chosen;
    Play(1);
}

bool FilterMenu::Press(const QPointF& at) {
    if (button.contains(at)) {
        if (open) {
            open = false;
            Play(2);
        } else {
            Show();
        }
        return true;
    }
    if (!open) {
        return false;
    }
    if (!area.contains(at)) {
        open = false;
        Play(2);
        return true;
    }
    for (int i = 0; i < places.size(); ++i) {
        if (places[i].contains(at)) {
            Take(i);
            break;
        }
    }
    return true;
}

bool FilterMenu::Hover(const QPointF& at, bool& changed) {
    const bool on_button = button.contains(at);
    changed = changed || on_button != hot;
    hot = on_button;
    if (!open) {
        return hot;
    }
    for (int i = 0; i < places.size(); ++i) {
        if (places[i].contains(at)) {
            changed = changed || at_item != i;
            at_item = i;
            return true;
        }
    }
    return hot;
}

bool FilterMenu::Key(int key) {
    if (!open) {
        return false;
    }
    switch (key) {
    case Qt::Key_Up: Move(0, -1); return true;
    case Qt::Key_Down: Move(0, 1); return true;
    case Qt::Key_Left: Move(-1, 0); return true;
    case Qt::Key_Right: Move(1, 0); return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space: Take(at_item); return true;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        open = false;
        Play(2);
        return true;
    default: open = false; return false;
    }
}

void FilterMenu::Move(int columns, int rows) {
    const int last = static_cast<int>(items.size()) - 1, before = at_item;
    const bool second = at_item >= second_from;
    if (columns > 0 && at_item > 0 && !second && second_from <= last) {
        at_item = std::min(second_from + at_item - 1, last);
    } else if (columns < 0 && second && second_from > 1) {
        at_item = std::min(at_item - second_from + 1, second_from - 1);
    } else if (rows < 0) {
        at_item = at_item == second_from ? 0 : std::max(0, at_item - 1);
    } else if (rows > 0 && (at_item == 0 || at_item != second_from - 1)) {
        at_item = std::min(at_item + 1, last);
    }
    if (at_item != before) {
        Play(0);
    }
}

void FilterMenu::Take(int index) {
    open = false;
    Play(1);
    if (take) {
        take(QString(items.value(index).key));
    }
}

void FilterMenu::Play(int which) const {
    if (sound) {
        sound(which);
    }
}

} // namespace Home
