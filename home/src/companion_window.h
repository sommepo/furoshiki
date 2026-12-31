// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Compact companion window shown alongside an external PC game (hook, window OCR, or incoming
// line feed) instead of the full library window, or opened from the Game menu beside a console's
// game that plays in the program's own window. The top bar displays the title, active text
// source, current line, and line actions; it expands downward into the reading's figures (time
// read, characters, characters per hour, cards) and tabs (Backlog, Cards, Source, Guide) and
// collapses back to the bar at its saved position. The Backlog tab is the program's own backlog
// list (made by the caller), where words are looked up as in the game. Callbacks (Actions) and
// status polling (Info) are injected by the caller; omitted actions (such as Explain and Guide in
// public builds) are hidden automatically. Movement is timed by the clock, not by frames.

#include <climits>
#include <functional>
#include <memory>
#include <vector>
#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QPixmap>
#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>
#include "reader/desktop/screen_text.h"
#include "page_theme.h"

class QTextLayout;
namespace ReaderUi {
class LookupFlow;
}

namespace Home {

class VnGuides;

class CompanionWindow : public QWidget {
    Q_OBJECT

public:
    /// The shelf's theme, as far as the companion is drawn with it.
    struct Look : PageTheme {
        QFont line; ///< The Japanese line's face
    };
    /// What the source says of itself, asked every second.
    struct Info {
        enum State { Waiting, Reading, Fault } state{Waiting};
        QString words;                          ///< "Connected · Rance10.exe"
        QList<QPair<QString, QString>> rows;    ///< Its tab's rows: label, value
        QStringList said;                       ///< What the source said last, oldest first
        // The reading's figures as the statistics count them (paused time and idle time left out).
        qint64 active_ms{-1};                   ///< -1: none kept
        qint64 characters{};
        double per_hour{-1};                    ///< -1: not yet known (the first minute)
        bool paused{};                          ///< The reading clock is paused
        /// Buttons of rows that come and go with the state: a row can have one beside its value.
        struct Press {
            QString row, button;
            std::function<void()> act;
        };
        QList<Press> presses;
        /// Something the user is asked, between the bar and the figures. Empty: nothing.
        QString notice;
        QString notice_yes, notice_no;          ///< Its two buttons
        enum Way { OneWay, ByOcr, ByHook } way{OneWay}; ///< Which of OCR and a text hook reads, where both can be chosen
    };
    struct Actions {
        std::function<Info()> info;
        std::function<void()> card, undo, library, stop;
        std::function<void()> restart;                 ///< None: the source cannot be started again
        QString restart_label, stop_label;             ///< "RELOAD SCRIPT", "STOP HOOK"
        /// One of the things a row of the Source tab can be set to, listed under it.
        struct Option {
            QString label;
            QString side;                              ///< What choosing it brings: "Download · 59 MB"
            bool chosen{};
            std::function<void()> act;
            bool tick{};                               ///< Turned on or off by itself: a tick box, and the list stays open
        };
        /// A row of the Source tab that can be changed there: the button beside it lists `options`
        /// under the row, or does `act` at once where it has none.
        struct Change {
            QString row;                               ///< The row's label, as Info::rows has it
            QString button;
            std::function<QList<Option>()> options;
            std::function<void()> act;
            QString none;                              ///< Said in place of an empty list
            QString waiting;                           ///< The button while the source waits for this row, marked in the accent
        };
        QList<Change> changes;
        std::function<void(bool hook)> read_by;        ///< Reads by a text hook, or by OCR, from now on
        std::function<void(bool yes)> answer;          ///< The answer to Info::notice
        std::function<void()> explain;                 ///< None in a published build
        QString guide_service, game_id;                ///< Neither a service nor `guide`: no guide tab
        std::function<VnGuides*()> guide;              ///< Opens VN Guide's guide of the title, where it has one
        QString game_title;                            ///< The title as its record has it, which the guide service also knows
        QString title_id;                              ///< The title read, to know the same reading taken up again
        QString layer_label;                           ///< "LAYER" (over the game), "TEXT PANEL"
        std::function<bool()> layer_on;
        std::function<void(bool)> set_layer;           ///< None: nothing lies over the game
        std::function<void()> pause;                   ///< Pauses or resumes the reading clock
        /// The Backlog tab's list, made for each reading with this window as its parent, its text
        /// at `text` times its usual size (made again when that changes).
        std::function<QWidget*(QWidget* parent, double text)> backlog;
        /// Whether the library is in front (the Library button then goes back to the game), and
        /// how to go back.
        std::function<bool()> library_shown;
        std::function<void()> back_to_game;
        /// The Menu tab's rows, asked each time it is drawn: the Game menu's rows that a game of
        /// this computer has (a row that opens the settings pages ends with `page` true).
        struct Row {
            QString label;
            std::function<void()> act;
            bool page{};
        };
        std::function<QList<Row>()> menu;
    };
    enum Tab { Backlog, Cards, Source, Guide, Menu };

    explicit CompanionWindow(QWidget* parent = nullptr);
    ~CompanionWindow() override;

    /// The lookups of the line in the bar: a word under the pointer or clicked opens the popup.
    [[nodiscard]] ReaderUi::LookupFlow& Lookups() {
        return *lookups;
    }

    void SetLook(const Look& look);
    /// A title begins to be read: its name as the shelf calls it, its cover, what reads it
    /// ("SOURCE", "LINES"; empty for a console's game: no tab of its own); what was read before
    /// goes, unless the same title is read on.
    void Begin(const QString& name, const QPixmap& cover, const QString& source, const Actions& actions);
    void AddLine(const ReaderApp::PresentedLine& presented);
    /// A card made: its line, its word (empty: a sentence card) and where the word stands in the
    /// line (`first` -1: not known), and its picture as a JPEG (empty: none).
    void AddCard(const QString& sentence, const QString& expression, const QString& reading, int first = -1, int length = 0,
                 const QByteArray& picture = {});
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
    [[nodiscard]] Tab CurrentTab() const {
        return tab;
    }
    /// The guide's next step ticked (Ctrl+Shift+N), where there is a guide.
    void GuideTick();
    /// VN Guide's guide has changed: its place is shown again.
    void GuideChanged();
    /// Its place as kept, or at the top right of the screen.
    void Place();
    /// For a test: what it shows, in one line.
    [[nodiscard]] QString Describe() const;
    /// For a test: the control named (a tab's label, "card", "undo", "layer", "pause", "library",
    /// "stop", "restart", "explain", "pin", "close", "toggle"), as a click on it, with the
    /// window unfolded where it must be. False when it has none of that name.
    bool Press(const QString& name);
    /// Looks `wanted` up where the line in the bar has it first, as a click on it; false when it is not there.
    bool LookUpText(const QString& wanted);

    // Sizes at the usual text size: the window is resized by its edges, and the bar grows
    // with the text.
    /// The colour of a paused reading: the pause button, the figures, lines left uncounted.
    static QColor PauseInk(const QColor& ground);
    static constexpr int Width = 680;
    static constexpr int BarHeight = 116;
    static constexpr int FiguresHeight = 70;
    static constexpr int NoticeHeight = 98;
    static constexpr int OpenHeight = 680;
    static constexpr int MinWidth = 520;
    /// The bar grows to show a long line whole, up to this many rows.
    static constexpr int MostLineRows = 6;
    /// The text sizes offered, as times the usual.
    static constexpr double TextSizes[] = {0.85, 1.0, 1.15, 1.3, 1.5, 1.75, 2.0};
    /// The text one size larger (`step` 1) or smaller (-1).
    void StepText(int step);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    struct Line {
        QString speaker, text;
        int characters{};
    };
    struct Card {
        QString expression, reading, sentence;
        int first{-1}, length{}; ///< The word's place in `sentence`
        QPixmap picture;          ///< Made small, for the list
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
    /// The bar and the notice under it, which both stand while the companion is folded.
    [[nodiscard]] int Head() const;
    void PaintNotice(QPainter& p, const QRectF& area);
    /// The companion's height follows a notice that came or went.
    void TakeInfo();
    void PaintFigures(QPainter& p, const QRectF& area);
    void PaintBody(QPainter& p, double shown);
    void PaintBacklog(QPainter& p, const QRectF& area);
    void PaintCards(QPainter& p, const QRectF& area);
    void PaintSource(QPainter& p, const QRectF& area);
    void PaintGuide(QPainter& p, const QRectF& area);
    void PaintMenu(QPainter& p, const QRectF& area);
    /// A framed button with a label; `filled` in the accent. Clickable as `name`.
    void Button(QPainter& p, const QRectF& area, const QString& label, const QString& name, std::function<void()> act,
                bool filled = false, const QColor& ink = QColor());
    void IconButton(QPainter& p, const QRectF& area, int icon, const QString& name, std::function<void()> act, bool filled,
                    const QColor& ink = QColor());
    void Tick();
    void AskGuide();
    /// Lays out the bar's line `width` wide at the text's size (line_layout); its rows.
    int LayOutLine(double width);
    /// The place in the bar's line under `at`, or -1.
    [[nodiscard]] int OffsetAt(const QPointF& at) const;
    [[nodiscard]] QList<QRectF> RowsOf(int first, int last) const;
    bool LookUpAt(int offset, bool quiet = false);
    void TickStep(int index);
    void Resize(double openness_);
    /// The bar's height for the text size.
    [[nodiscard]] int Bar() const;
    /// The least height unfolded.
    [[nodiscard]] int MinOpenHeight() const;
    /// Which edges the pointer at `at` would resize: 1 left, 2 right, 4 bottom; 0 none.
    [[nodiscard]] int EdgesAt(const QPointF& at) const;
    /// The Backlog tab's list made again (a new text size).
    void MakeBacklog();
    /// The Backlog tab's list placed over the tab's area, shown while the window is unfolded on it.
    void PlaceBacklog();
    [[nodiscard]] QRectF ContentArea() const;
    /// The frames run for `ms` more (a movement under way).
    void Animate(qint64 ms);
    /// The amber of a paused reading and the red of a fault, dark enough to read on a light theme.
    [[nodiscard]] QColor Amber() const {
        return PauseInk(look.ground);
    }
    [[nodiscard]] QColor Red() const;
    /// The options of the row in hand asked for again.
    void AskOptions();
    /// How far a movement begun at `at` (the clock's ms) has gone over `ms`, eased: 0 to 1.
    [[nodiscard]] double Progress(qint64 at, double ms) const;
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
    QWidget* backlog_view{}; ///< The Backlog tab's list (Actions::backlog)
    QList<Card> cards;  ///< Newest first
    qint64 characters{};
    QElapsedTimer since;
    Tab tab{Backlog};
    bool open{true};
    double openness{1}; ///< 0 the bar, 1 unfolded
    int bar_y{INT_MIN}; ///< Saved vertical position of the collapsed bar; expanded window may shift upward in Resize()
    double scroll{};    ///< How far the tab's list is moved up, in pixels
    double scroll_max{};
    bool on_top{true};
    QVariantAnimation fold;
    QTimer tick;
    std::vector<Hit> hits;
    QString hovered;
    QString changing;                ///< The Source tab's row whose options are listed; empty: none
    QList<Actions::Option> options;  ///< Those options, asked for when opened and each second
    bool dragging{};
    QPoint drag_from, drag_origin;
    int resizing{};          ///< The edges being dragged (EdgesAt), 0: none
    qint64 wheel_at{-100000}; ///< When a tab's list was last scrolled (clock): a click just after it ticks no step
    QRect resize_origin;
    int open_width{Width};   ///< Its width, as resized
    int open_height{OpenHeight}; ///< Its height unfolded, as resized
    double text{1.0};        ///< The text's size, as times the usual
    // The guide: the section the checklist stands at, or the route.
    struct Step {
        QString id, text, note; ///< What to do, and the note under it
        QString group;          ///< The part of the section it is in, shown over its first step
        QString where;          ///< The place in the game it is done, shown over its first step there
        bool done{};
    };
    QString guide_slug, guide_head, guide_said;
    QList<Step> guide_steps;
    QPointer<VnGuides> own_guide; ///< VN Guide's, once it was opened
    bool guide_asking{};
    QElapsedTimer guide_asked;
    // Movement, by the clock: a new line comes in, the tab's mark slides, the characters count up,
    // the cards figure lights when a card is made.
    QElapsedTimer clock;
    QTimer frames;
    qint64 frames_until{};
    qint64 line_at{-100000};
    QString line_before;
    double mark_x{-1}, mark_w{}, mark_from_x{}, mark_from_w{};
    qint64 mark_at{-100000};
    qint64 count_from{}, count_to{}, count_at{-100000};
    qint64 card_at{-100000};
    std::unique_ptr<ReaderUi::LookupFlow> lookups;
    ReaderApp::PresentedLine shown_line; ///< The line in the bar, as the session presented it
    std::unique_ptr<QTextLayout> line_layout;
    QPointF line_origin;          ///< Where line_layout was drawn last
    int line_rows{2};             ///< Rows the bar has room for: it grows for a long line, never shrinks while a reading lasts
    int mark_first{-1}, mark_last{-1}; ///< The word the popup is about, in shown_line
    int hovered_offset{-1};
};

} // namespace Home
