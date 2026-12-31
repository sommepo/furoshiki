// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QFont>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include "page_theme.h"

class QPainter;

namespace Home {

/**
 * A filter of a settings page's table that has too many choices for a row of words: a button that
 * says what is chosen, and under it a menu of every choice with how many rows it has. Choices may be
 * in two groups, which stand side by side (consoles and PC engines). It takes the mouse and the keys
 * for itself; the page draws the list last, over its table, and draws again after each event.
 */
class FilterMenu {
public:
    struct Item {
        QString key;
        QString name;
        int count{}; ///< Below 0: none is shown
        bool second{}; ///< In the second group
    };

    std::function<void(const QString& key)> take; ///< A choice made; an empty key for everything
    std::function<void(int sound)> sound;         ///< 0 a step, 1 taken, 2 closed

    /// What there is to choose, the name and count of everything, and the key chosen now. The groups'
    /// names are shown where both are given.
    void Set(const QString& everything, int total, const QList<Item>& list, const QString& chosen_key, const QString& first_head = {},
             const QString& second_head = {});
    /// The button, `room` wide at most and as wide as its longest name, so that a choice does not
    /// resize it. Returns its right edge.
    double PaintButton(QPainter& p, const QPointF& corner, double tall, double room, const QFont& cells, const ThemeColours& theme);
    /// The menu, if it is open; `floor` is how far down it may go.
    void PaintList(QPainter& p, double floor, const QFont& cells, const QFont& head, const ThemeColours& theme);
    /// No button this time.
    void Leave();

    [[nodiscard]] bool Open() const { return open; }
    void Show();
    void Close() { open = false; }
    /// Whether the press was its own. While it is open, one beside it closes it.
    bool Press(const QPointF& at);
    /// The mouse over the button or the menu; `changed` where it has to be drawn again.
    bool Hover(const QPointF& at, bool& changed);
    /// A key while it is open. One that is not the menu's closes it and is left to the page.
    bool Key(int key);

private:
    [[nodiscard]] double NameWide(const QFont& font) const;
    void Move(int columns, int rows);
    void Take(int index);
    void Play(int which) const;

    QList<Item> items; ///< Everything first, then the first group, then the second
    QList<QRectF> places;
    QString heads[2];
    QRectF button, area;
    int second_from{}; ///< Where the second group begins
    int chosen{};
    int at_item{};
    bool open{};
    bool hot{};
};

} // namespace Home
