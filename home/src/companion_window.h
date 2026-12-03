// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The companion (the maintainer, 2026-12-02): while a PC title is read (a hook, a window read by
// OCR, lines sent to Furoshiki), the game is another program's window, so Furoshiki's own window
// becomes this small one beside it instead of the library. Its bar has the title, how it is
// read, the line being read and the line's buttons; it unfolds downward into tabs (the lines
// read, the cards made, the source, the guide) and folds back into the bar, with the bar where it
// was. What it does is the program's: it is handed the actions (Actions) and asked what the
// source says (Info), and the actions it is not handed are not shown (Explain and the guide are
// not in a published build).

#include <climits>
#include <functional>
#include <vector>
#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QPixmap>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>
#include "reader/desktop/screen_text.h"

namespace Home {

class CompanionWindow : public QWidget {
    Q_OBJECT

public:
    /// The shelf's theme, as far as the companion is drawn with it.
    struct Look {
        QColor ground, raised, ink, muted, accent, rule;
        std::function<QFont(int face, double px, double spacing)> font; ///< 0 display, 1 text, 2 mono
        QFont line;                                                      ///< The Japanese line's face
    };
    /// What the source says of itself, asked every second.
    struct Info {
        enum State { Waiting, Reading, Fault } state{Waiting};
        QString words;                          ///< "Connected · Rance10.exe"
        QList<QPair<QString, QString>> rows;    ///< Its tab's rows: label, value
        QStringList said;                       ///< What the source said last, oldest first
    };
    struct Actions {
        std::function<Info()> info;
        std::function<void()> card, undo, library, stop;
        std::function<void()> restart;                 ///< None: the source cannot be started again
        QString restart_label, stop_label;             ///< "RELOAD SCRIPT", "STOP HOOK"
        std::function<void()> explain;                 ///< None in a published build
        QString guide_service, game_id;                ///< No service: no guide tab
        QString title_id;                              ///< The title read, to know the same reading taken up again
        QString layer_label;                           ///< "LAYER" (over the game), "TEXT PANEL"
        std::function<bool()> layer_on;
        std::function<void(bool)> set_layer;           ///< None: nothing lies over the game
        std::function<bool()> click_on;
        std::function<void(bool)> set_click;
    };
    enum Tab { Backlog, Cards, Source, Guide };

    explicit CompanionWindow(QWidget* parent = nullptr);

    void SetLook(const Look& look);
    /// A title begins to be read: its name as the shelf calls it, its cover, what reads it
    /// ("HOOK", "OCR", "LINES"); what was read before goes.
    void Begin(const QString& name, const QPixmap& cover, const QString& source, const Actions& actions);
    void AddLine(const ReaderApp::PresentedLine& presented);
    void AddCard(const QString& sentence, const QString& expression, const QString& reading);
    /// The newest card was taken back.
    void TakeCard();
    /// A few words in the bar for a moment (how a card ended).
    void Say(const QString& text);
    /// Unfolded into its tabs, or folded into the bar; with the movement, or at once.
    void SetOpen(bool open, bool animate = true);
    [[nodiscard]] bool IsOpen() const {
        return open;
    }
    void SetTab(Tab tab);
    /// The guide's next step ticked (Ctrl+Shift+N), where there is a guide.
    void GuideTick();
    /// Its place as kept, or at the top right of the screen.
    void Place();
    /// For a test: what it shows, in one line.
    [[nodiscard]] QString Describe() const;
    /// For a test: the control named (a tab's label, "card", "undo", "layer", "click", "library",
    /// "stop", "restart", "explain", "pin", "close", "toggle"), as a click on it, with the
    /// window unfolded where it must be. False when it has none of that name.
    bool Press(const QString& name);

    static constexpr int Width = 680;
    static constexpr int BarHeight = 116;
    static constexpr int OpenHeight = 680;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    struct Line {
        QString speaker, text;
        int characters{};
    };
    struct Card {
        QString expression, reading, sentence;
        qint64 at{}; ///< ms since the reading began
    };
    struct Hit {
        QRectF area;
        QString name;
        std::function<void()> act;
    };
    [[nodiscard]] QList<Tab> Tabs() const;
    [[nodiscard]] QString TabLabel(Tab tab) const;
    void PaintBar(QPainter& p);
    void PaintBody(QPainter& p, double shown);
    void PaintBacklog(QPainter& p, const QRectF& area);
    void PaintCards(QPainter& p, const QRectF& area);
    void PaintSource(QPainter& p, const QRectF& area);
    void PaintGuide(QPainter& p, const QRectF& area);
    /// A framed button with a label; `filled` in the accent. Clickable as `name`.
    void Button(QPainter& p, const QRectF& area, const QString& label, const QString& name, std::function<void()> act,
                bool filled = false, const QColor& ink = QColor());
    void IconButton(QPainter& p, const QRectF& area, int icon, const QString& name, std::function<void()> act, bool filled);
    void Tick();
    void AskGuide();
    void TickStep(int index);
    void Resize(double openness_);
    void Keep();
    void SetOnTop(bool on);
    [[nodiscard]] QString Elapsed(qint64 ms) const;

    Look look;
    Actions actions;
    Info info;
    QString name, source, said;
    QElapsedTimer said_at;
    QPixmap cover;
    QList<Line> lines;  ///< Newest first
    QList<Card> cards;  ///< Newest first
    qint64 characters{};
    QElapsedTimer since;
    Tab tab{Backlog};
    bool open{true};
    double openness{1}; ///< 0 the bar, 1 unfolded
    int bar_y{INT_MIN}; ///< Where the user left the bar; the unfolded window may stand higher (Resize)
    double scroll{};    ///< How far the tab's list is moved up, in pixels
    double scroll_max{};
    bool on_top{true};
    QVariantAnimation fold;
    QTimer tick;
    std::vector<Hit> hits;
    QString hovered;
    bool dragging{};
    QPoint drag_from, drag_origin;
    // The guide (the dev line's): the section the checklist stands at.
    struct Step {
        QString id, text;
        bool done{};
    };
    QString guide_slug, guide_head, guide_said;
    QList<Step> guide_steps;
    bool guide_asking{};
    QElapsedTimer guide_asked;
};

} // namespace Home
