// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QPixmap>
#include <QStringList>
#include <QTimer>
#include <QWidget>

class QLineEdit;
class QPainter;

namespace Home {

/**
 * Every choice at once, over the window: a card with the choices as rows, the one in use marked.
 * A click or Enter takes one, a click outside or Escape leaves it as it was; the wheel and the
 * arrows go along a long list. It covers the window it is opened over and takes its keys until it
 * closes. A setting's list stands at its row, with the page clear round it (Colours::beside); a
 * menu or a question stands in the middle, the window behind it blurred and dimmed.
 */
class ChoicePicker : public QWidget {
public:
    struct Colours {
        QColor card, txt, sel, dim, accent, rule;
        QFont title, row; ///< At the window's size already
        double scale{1}; ///< The window's pixels for one of the page's
        bool blur{true}; ///< Blur the window behind the card
        QRectF beside;   ///< The row the list belongs to, in the window; empty for a card in the middle
    };
    /// What a choice looks like, drawn at the right of its row (a font's letters, a colour on a
    /// word, an icon): `width` on the page's scale; `paint` draws choice `index` into `area`.
    struct Sample {
        double width{};
        std::function<void(QPainter& p, const QRectF& area, int index, const Colours& colours)> paint;
    };

    /// Opens over `over` (its whole area); `picked` hears the index taken, never a cancel.
    /// `focused` (optional) hears the index highlighted as the pointer or keys move over the list,
    /// and -1 when the picker closes without picking.
    /// The foot's words while a controller is the input ("A SELECT · B BACK", its own letters);
    /// empty: the keyboard's. The program sets it.
    static std::function<QString()>& PadFoot() {
        static std::function<QString()> foot;
        return foot;
    }
    static ChoicePicker* Open(QWidget* over, const QString& title, const QStringList& choices, int now,
                              const Colours& colours, std::function<void(int)> picked,
                              std::function<void(int)> focused = {}, const QString& note = {});
    /// Another look while it is up: the theme or the text size it is choosing.
    void SetColours(const Colours& now_);

    /// Each row's sample from now on.
    void SetSample(Sample sample_) {
        sample = std::move(sample_);
        update();
    }
    /// A line to type in above the rows, which are then what `find` says for the words typed (none
    /// for an empty line). The card keeps its size as the rows come and go.
    void SetSearch(const QString& hint, std::function<QStringList(const QString&)> find);
    /// Puts `text` on the line to type in (a page script's word).
    void Type(const QString& text);
    /// A key handed in by the window (a controller's, through its own key handling): true when
    /// the picker took it.
    bool Key(int key);
    /// Taken or left, and fading out.
    [[nodiscard]] bool Leaving() const {
        return leaving;
    }
    /// Over a game: nothing of the window's grab behind the card (it cannot see what the core
    /// draws), until SetGamePicture hands the game's own picture, at `where` in the window.
    void ClearBehind();
    void SetGamePicture(const QImage& frame, const QRectF& where);
    /// The game's picture at `where` in a widget of `size` (its device pixels by `ratio`), black
    /// round it, softened: the ground of the Game menu, the Backlog and Explain Line over a game.
    /// Null when there is no picture.
    static QPixmap GameBackdrop(const QImage& frame, const QRectF& where, const QSize& size, qreal ratio);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    ChoicePicker(QWidget* over, const QString& title, const QStringList& choices, int now, const Colours& colours,
                 std::function<void(int)> picked, std::function<void(int)> focused, const QString& note);
    /// At a row: a smaller list with neither title nor foot.
    [[nodiscard]] bool Beside() const {
        return !colours.beside.isEmpty();
    }
    [[nodiscard]] double RowHeight() const;
    [[nodiscard]] double Head() const;
    [[nodiscard]] double Foot() const;
    void Blur();
    void PlaceSearch();
    [[nodiscard]] double NoteHeight(double card_width) const;
    [[nodiscard]] QRectF Card() const;
    [[nodiscard]] int Visible() const;
    [[nodiscard]] int RowAt(const QPointF& at) const;
    void Show(int index);
    void Take(int index);
    void Leave();

    QString title;
    QString note;
    QStringList choices;
    int now{};
    int chosen{};
    int hover{-1};
    double top{};    ///< The first row shown, in rows (the wheel moves it smoothly)
    double target{}; ///< Where `top` glides to
    Colours colours;
    std::function<void(int)> picked;
    std::function<void(int)> focused;
    QLineEdit* search{}; ///< SetSearch's
    std::function<QStringList(const QString&)> find;
    Sample sample;
    QPixmap behind;
    QElapsedTimer clock;
    QTimer frames;
    bool leaving{};
    qint64 left_at{};
    qint64 stepped_at{-1000}; ///< when up or down last moved the choice (clock), for wrapping
};

} // namespace Home
