// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <vector>
#include <QColor>
#include <QImage>
#include <QList>
#include <QRectF>
#include <QString>
#include <QStringList>
#include "text/open_line.h"

class QPainter;

namespace ReaderUi {

/**
 * An opened line as it is drawn over the game: the text box without its letters, the letters on
 * their way from where the game has them to where text/open_line.h puts them, and the readings and
 * meanings that come up in the room they make. All places are in the units of the window the game
 * is drawn in. It only draws: open_line_flow.h decides when and what.
 */
class OpenLineView {
public:
    struct Content {
        OpenLine::Line line;
        OpenLine::Opened opened;
        /// What each letter is, for letters drawn in our own type.
        QStringList letters;
        /// For each word of the line: the text of its readings, and its meaning.
        QList<QStringList> readings;
        QStringList meanings;
        /// The box without its letters and the letters alone, as large as `picture_at` says. Null
        /// where the letters could not be cut out: then they are drawn in our own type on a panel.
        QImage ground;
        QImage cut;
        QRectF picture_at;
        /// Where each letter is in `cut`, in its pixels.
        QList<QRectF> places;
        QColor ink;
        QColor average;
        /// The game's text box; the room its letters have where the game does not say its box.
        QRectF box;
        bool box_known{};
        /// The box inside its frame, as it is in the picture.
        QRectF ground_inside;
        /// The same with its frame above and below.
        QRectF ground_framed;
        /// How many pixels of the screen a unit has.
        qreal ratio{1};
    };

    void Set(Content content_);
    [[nodiscard]] const Content& Now() const {
        return content;
    }
    /// Draws it opened by `progress`, from 0 (as the game has it) to 1.
    void Paint(QPainter& painter, qreal progress) const;
    /// All that Paint may draw on.
    [[nodiscard]] QRectF Area() const {
        return area;
    }

    /// The type of readings and meanings; the layout measures with the same.
    [[nodiscard]] static QFont ReadingFont(qreal pixels);
    [[nodiscard]] static QFont MeaningFont(qreal pixels);

private:
    /// Letters that keep their places to each other all the way, drawn as one picture.
    struct Run {
        int first{};
        int last{};
        QRectF from;
        QRectF to;
        /// It goes to another row: it goes out where it was and comes up where it will be.
        bool jumps{};
    };
    void PaintBox(QPainter& painter, qreal eased) const;
    void PaintPanel(QPainter& painter, qreal progress) const;
    void PaintLetters(QPainter& painter, qreal progress, qreal eased) const;
    void PaintHelp(QPainter& painter, qreal progress) const;

    Content content;
    std::vector<Run> runs;
    QRectF area;
    QRectF panel;
};

} // namespace ReaderUi
