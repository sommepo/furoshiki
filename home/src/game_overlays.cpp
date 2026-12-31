// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QThreadPool>
#include <QWheelEvent>
#include "backlog/backlog_export.h"
#include "downloads.h"
#include "reading_log.h"
#include "saved_pages.h"
#include "game_overlays.h"
#include "session_sound.h"
#include "reader/qt/install.h"
#include "reader/qt/new_word_lines.h"
#include "reader/qt/reader_dialogs.h"
#include "reader/qt/reader_media.h"
#include "reader/qt/reader_session.h"
#include "reader/qt/reader_overlay.h"
#include "paint_util.h"
#include "reader/qt/reduced_motion.h"

namespace Home {

namespace {

constexpr qint64 OpenTime = 190, CloseTime = 120;
/// The Count all tool, among the keys the tools press.
constexpr int CountAllKey = -100;
/// The Search button, and the companion's Deselect.
constexpr int SearchKey = -101, DeselectKey = -102;
/// The names of its keys as MORE shows them.
QString MoreLabel() {
    return ChoicePicker::Cap(QStringLiteral("r3"), QStringLiteral("O")) + QStringLiteral("  MORE");
}
/// How many lines are read at a time, and how many a search shows, its newest.
constexpr int PageLines = 200, SearchLines = 500;
QString ClearLabel() {
    return ChoicePicker::Cap(QStringLiteral("select"), QStringLiteral("DEL")) + QStringLiteral("  CLEAR DUPLICATES");
}
/// A key of the keyboard itself was pressed: the hints name keys, not a controller's buttons.
void KeysInUse(const QKeyEvent* event) {
    if (event->spontaneous() && ChoicePicker::KeysUsed()) {
        ChoicePicker::KeysUsed()();
    }
}
/// The shoulder buttons' hint, or the page keys'.
QString Pages(const QString& what) {
    return ChoicePicker::Cap(QStringLiteral("l1"), QStringLiteral("PGUP")) + QStringLiteral(" / ") +
           ChoicePicker::Cap(QStringLiteral("r1"), QStringLiteral("PGDN")) + QLatin1Char(' ') + what;
}
/// How long after the list was scrolled no word under the pointer is looked up (ms).
constexpr qint64 ScrollPause = 450;
/// A pointer that comes this many letters' widths from where it was in one step may be a finger's
/// tap: its hover lookup waits this long (ms) for the press.
constexpr double JumpLetters = 3.0;
constexpr int JumpWait = 60;
/// While Anki's words are read for the first time: how often it is seen whether they are there (ms),
/// and how many times.
constexpr int DeckAgain = 1000, DeckTries = 15;
/// How often the picture under the popup is made again while the list moves (ms).
constexpr int BehindEvery = 60;

QColor WithAlpha(QColor colour, double alpha) {
    colour.setAlphaF(std::clamp(alpha, 0.0, 1.0) * colour.alphaF());
    return colour;
}

} // namespace

// ============================================================================
// GameBacklogOverlay
// ============================================================================

GameBacklogOverlay* GameBacklogOverlay::Open(QWidget* over, const ChoicePicker::Colours& colours,
                                             std::function<void(const ReaderApp::PresentedLine&)> on_explain) {
    auto* overlay = new GameBacklogOverlay(over, colours, std::move(on_explain));
    overlay->show();
    overlay->raise();
    overlay->setFocus(Qt::PopupFocusReason);
    return overlay;
}

GameBacklogOverlay* GameBacklogOverlay::OpenAt(QWidget* over, const ChoicePicker::Colours& colours, const QString& game,
                                               const QString& text, std::function<void(const ReaderApp::PresentedLine&)> on_explain) {
    auto* overlay = Open(over, colours, std::move(on_explain));
    overlay->of_game = game == ReaderUi::ReaderSession::Instance().GameKey() ? QString() : game;
    overlay->LoadLines();
    if (!text.isEmpty()) {
        overlay->Search(text);
    }
    return overlay;
}

qint64 GameBacklogOverlay::FirstOfSession() const {
    auto& session = ReaderUi::ReaderSession::Instance();
    const QString game = GameKey();
    if (const qint64 first = session.FirstLineOfRun(game); first >= 0 || game == session.GameKey()) {
        return first;
    }
    try {
        return session.Database().FirstLineOfLastSession(game);
    } catch (...) {
        return -1;
    }
}

QString GameBacklogOverlay::GameKey() const {
    return of_game.isEmpty() ? ReaderUi::ReaderSession::Instance().GameKey() : of_game;
}

GameBacklogOverlay* GameBacklogOverlay::Embed(QWidget* parent, const ChoicePicker::Colours& colours,
                                              std::function<void(const QString&)> notify, const QColor& uncounted) {
    auto* list = new GameBacklogOverlay(parent, colours, {});
    list->embedded = true;
    list->uncounted_ink = uncounted;
    list->notify_out = std::move(notify);
    list->setFocusPolicy(Qt::NoFocus);
    list->lookups->open_line = nullptr; // it shows its own game's newest lines
    list->setObjectName(QStringLiteral("companion-backlog"));
    // The system's arrow, its own: without one the list shows whatever the window last set,
    // such as the resize arrows from its edge.
    list->setCursor(Qt::ArrowCursor);
    // The lines are read again a moment after each new one, once the database has it.
    list->reload.setSingleShot(true);
    list->reload.setInterval(250);
    connect(&list->reload, &QTimer::timeout, list, [list] {
        list->follow_pending = true;
        list->Follow(true);
    });
    list->follow_check.setSingleShot(true);
    list->follow_check.setInterval(1000);
    connect(&list->follow_check, &QTimer::timeout, list, [list] { list->Follow(false); });
    connect(&ReaderUi::ReaderSession::Instance(), &ReaderUi::ReaderSession::LinePresented, list, [list] { list->reload.start(); });
    list->LoadLines();
    return list;
}

GameBacklogOverlay::~GameBacklogOverlay() {
    if (stop_finding) {
        *stop_finding = true;
    }
    if (lookups) {
        lookups->notify = [](const QString& text) { ReaderUi::Notify(text); };
        ReaderUi::LookupFlow::Retire(std::move(lookups));
    }
}

GameBacklogOverlay::GameBacklogOverlay(QWidget* over, const ChoicePicker::Colours& colours_,
                                       std::function<void(const ReaderApp::PresentedLine&)> on_explain_)
    : QWidget(over), colours(colours_), on_explain(std::move(on_explain_)) {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    jp_font = QFont(QStringLiteral("Zen Kaku Gothic New"), static_cast<int>(std::lround(24 * s)), QFont::Medium);
    jp_font.setFamilies(ReaderUi::Style::JapaneseFamilies());
    jp_font.setPixelSize(std::max(18, static_cast<int>(std::lround(27 * s))));

    speaker_font = jp_font;
    UseFontChoice();
    speaker_font.setPixelSize(std::max(13, static_cast<int>(std::lround(15 * s))));
    speaker_font.setWeight(QFont::DemiBold);

    meta_font = QFont(QStringLiteral("Chakra Petch"), static_cast<int>(std::lround(11 * s)), QFont::Medium);
    meta_font.setPixelSize(std::max(10, static_cast<int>(std::lround(12 * s))));
    meta_font.setLetterSpacing(QFont::PercentageSpacing, 112);

    setObjectName(QStringLiteral("game-backlog-overlay"));
    setGeometry(over->rect());
    setMouseTracking(true);
    // Use the reader's pointer cursor explicitly; the game window hides its cursor before the
    // first line arrives, so the backlog overlay sets its own.
    setCursor(ReaderUi::Style::PointerCursorOver(over));
    setFocusPolicy(Qt::StrongFocus);
    lookups = std::make_unique<ReaderUi::LookupFlow>(over->window() ? over->window() : over);
    lookups->mark = [this](qint64 id, int first, int last) {
        mark_id = id;
        mark_first = first;
        mark_last = last;
        update();
    };
    lookups->notify = [this](const QString& text) { Notify(text); };
    lookups->open_line = [this](const QString& game, qint64 id) { GoTo(game, id); };
    lookups->over_owner = true;
    lookups->card_of_word = [this](const ReaderApp::PresentedLine& presented, int first, bool made) {
        if (!new_only) {
            return;
        }
        if (!made) {
            const NewWords::Cursor here = CursorNow(1);
            FindNewWords(); // Anki refused it: the word is new still
            back_at = here;
            return;
        }
        // Once the popup is done with the press: the next word's comes up in its place.
        QTimer::singleShot(0, this, [this, at = NewWords::Cursor{presented.backlog_id, first}] {
            const auto place = NewWords::At(new_words, at);
            if (!place) {
                return;
            }
            const std::string key = new_words[place->line].words[place->word].key;
            if (PopupOpen() && mark_id == at.line && mark_first == at.at) {
                DropNewWord(key, at, true);
                return;
            }
            // The player is somewhere else already, and stays there.
            NewWords::Cursor here = CursorNow(1);
            if (here.at >= 0 && here.at != NewWords::Cursor::After) {
                --here.at; // the word in hand is the one gone on to, where it is not the one that went
            }
            DropNewWord(key, here, PopupOpen());
        });
    };
    popup_behind.setSingleShot(true);
    popup_behind.setInterval(BehindEvery);
    connect(&popup_behind, &QTimer::timeout, this, [this] {
        if (PopupOpen()) {
            lookups->RefreshBehind();
        }
    });
    hover_later.setSingleShot(true);
    hover_later.setInterval(JumpWait);
    connect(&hover_later, &QTimer::timeout, this, [this] { HoverLookup(pointer_at); });
    // Do not grab the underlying widget because widget grabs miss core rendering; the caller
    // supplies the game frame via SetGamePicture.
    frames.setInterval(16);
    connect(&frames, &QTimer::timeout, this, [this] {
        const qint64 t = clock.elapsed();
        if (leaving && t - left_at >= CloseTime) {
            frames.stop();
            if (lookups) {
                lookups->Close();
            }
            const bool had_focus = hasFocus();
            hide();
            if (had_focus) {
                if (QWidget* w = parentWidget()) {
                    w->setFocus();
                }
            }
            deleteLater();
            return;
        }
        if (!leaving) {
            LoadMore(); // here, where no caller holds a row's number
        }
        if (std::fabs(scroll_y - scroll_target) > 0.5 && !ReaderUi::ReducedMotion()) {
            scroll_y += (scroll_target - scroll_y) * 0.28;
        } else {
            scroll_y = scroll_target;
        }
        if (!notice.isEmpty() && t >= notice_until) {
            notice.clear();
        }
        update();
        if (!leaving && t >= OpenTime && scroll_y == scroll_target && notice.isEmpty()) {
            frames.stop(); // nothing moves until Animate
        }
    });
    clock.start();
    LoadLines();
    frames.start();
}

void GameBacklogOverlay::SetGamePicture(const QImage& frame, const QRectF& where) {
    if (!colours.blur) {
        return; // with Translucent overlays off nothing of it is drawn
    }
    const QPixmap picture = ChoicePicker::GameBackdrop(frame, where, size(), devicePixelRatioF());
    if (!picture.isNull()) {
        behind = picture;
        if (choices) {
            choices->Place(Card(), behind);
        }
        update();
    }
}

bool GameBacklogOverlay::PopupOpen() const {
    return lookups && lookups->IsOpen();
}

GameBacklogOverlay::Drawn GameBacklogOverlay::DrawnNow() const {
    return {scroll_y, mark_id, mark_first, mark_last, chosen, hover, entries.size(), marked.size(), size()};
}

void GameBacklogOverlay::PadMore(bool down) {
    if (PopupOpen()) {
        lookups->OnPad(down ? ReaderUi::LookupFlow::PadKey::MoreDown : ReaderUi::LookupFlow::PadKey::MoreUp);
    }
}

void GameBacklogOverlay::Animate() {
    if (!frames.isActive()) {
        frames.start();
    }
}

double GameBacklogOverlay::MetaColWidth() const {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    return 172.0 * s;
}

double GameBacklogOverlay::TextWidth() const {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    return std::max(160.0, ListRect().width() - MetaColWidth() - 16.0 * s);
}

void GameBacklogOverlay::LayoutText(QTextLayout& layout, int index, double text_width) const {
    layout.setFont(jp_font);
    QTextOption opt;
    opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    opt.setAlignment(Qt::AlignLeft);
    layout.setTextOption(opt);
    const QString& text = entries[index].line.text;
    layout.setText(text);
    const double leading = std::max(4.0, jp_font.pixelSize() * 0.22);
    // An opening bracket hangs into the margin, so the words after it start where narration and
    // the bracket's own wrapped lines do.
    static const QString opening = QStringLiteral("「『（【〈《〔［｛“‘([");
    const double hang = !text.isEmpty() && opening.contains(text.front()) ? QFontMetricsF(jp_font).horizontalAdvance(text.front()) : 0.0;
    double y = 0.0;
    layout.beginLayout();
    while (true) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) {
            break;
        }
        const double x = line.lineNumber() == 0 ? -hang : 0.0;
        line.setLineWidth(text_width - x);
        line.setPosition(QPointF(x, y));
        y += line.height() + leading;
    }
    layout.endLayout();
}

void GameBacklogOverlay::LoadLines(qint64 keep_id, bool glide) {
    auto& session = ReaderUi::ReaderSession::Instance();
    if (stop_finding) {
        *stop_finding = true;
    }
    new_only = false;
    new_words.clear();
    game_title = of_game.isEmpty() ? session.GameTitle() : session.Database().GameTitle(of_game);
    entries.clear();
    older_left = false;
    newer_left = false;
    found_for = searching ? search->text().trimmed() : QString();
    const QString game = GameKey();
    if (!game.isEmpty()) {
        try {
            auto& database = session.Database();
            QList<ReaderApp::BacklogEntry> found = found_for.isEmpty() ? database.RecentLines(game, PageLines, {}, starred_only)
                                                                       : database.SearchLines(game, found_for, SearchLines, starred_only);
            older_left = found_for.isEmpty() && found.size() >= PageLines;
            QList<ReaderApp::BacklogEntry> after;
            if (older_left && keep_id > 0 && keep_id < found.last().id) {
                // An older line: it and those around it.
                found = database.RecentLines(game, PageLines / 2, keep_id + 1, starred_only);
                older_left = found.size() >= PageLines / 2;
                after = database.LinesAfter(game, keep_id, PageLines / 2, starred_only);
                newer_left = after.size() >= PageLines / 2;
            }
            // Oldest at the top and newest at the bottom.
            std::reverse(found.begin(), found.end());
            entries = found + after;
        } catch (...) {
        }
    }
    chosen = std::max(0, static_cast<int>(entries.size()) - 1);
    if (keep_id > 0) {
        for (int i = 0; i < entries.size(); ++i) {
            if (entries[i].id == keep_id) {
                chosen = i;
                break;
            }
        }
    }
    words_row = -1;
    words.clear();
    word_at = -1;
    LayoutRows();
    // The newest line at the foot of the list, or the line kept in view; never past the end,
    // which a shorter list (a page that grew, repeats cleared) would leave as an empty band.
    const double max_scroll = std::max(0.0, total_height - ListRect().height());
    if (keep_id <= 0) {
        scroll_target = max_scroll;
    } else {
        scroll_target = std::clamp(scroll_target, 0.0, max_scroll);
        EnsureVisible(chosen);
    }
    if (glide) {
        scroll_y = std::clamp(scroll_y, 0.0, max_scroll);
        Animate();
    } else {
        scroll_y = scroll_target;
    }
}

void GameBacklogOverlay::Prepend(const QList<ReaderApp::BacklogEntry>& older) {
    older_left = older.size() >= PageLines;
    if (older.isEmpty()) {
        return;
    }
    // Newest first as read; what is on the screen stays where it is.
    entries = QList<ReaderApp::BacklogEntry>(older.crbegin(), older.crend()) + entries;
    const double text_w = TextWidth();
    QList<double> tops, heights;
    double y = 0;
    for (int i = 0; i < older.size(); ++i) {
        tops.append(y);
        heights.append(RowHeight(i, text_w));
        y += heights.last();
    }
    for (double& top : row_tops) {
        top += y;
    }
    row_tops = tops + row_tops;
    row_heights = heights + row_heights;
    total_height += y;
    scroll_y += y;
    scroll_target += y;
    const int added = static_cast<int>(older.size());
    chosen += added;
    hover = hover >= 0 ? hover + added : -1;
    words_row = words_row >= 0 ? words_row + added : -1;
}

void GameBacklogOverlay::Append(const QList<ReaderApp::BacklogEntry>& newer) {
    newer_left = newer.size() >= PageLines;
    const double text_w = TextWidth();
    for (const ReaderApp::BacklogEntry& entry : newer) {
        entries.append(entry);
        row_tops.append(total_height);
        row_heights.append(RowHeight(static_cast<int>(entries.size()) - 1, text_w));
        total_height += row_heights.last();
    }
}

void GameBacklogOverlay::LoadMore() {
    if (entries.isEmpty()) {
        return;
    }
    const double view = ListRect().height();
    auto& session = ReaderUi::ReaderSession::Instance();
    try {
        if (older_left && scroll_target < view) {
            Prepend(session.Database().RecentLines(GameKey(), PageLines, entries.first().id, starred_only));
        }
        if (newer_left && scroll_target + view > total_height - view) {
            Append(session.Database().LinesAfter(GameKey(), entries.last().id, PageLines, starred_only));
        }
    } catch (...) {
        older_left = false;
        newer_left = false;
    }
}

void GameBacklogOverlay::PlaceSearch() {
    if (search == nullptr) {
        return;
    }
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    const QRectF c = Card();
    const QFontMetricsF metrics(meta_font);
    const double clear_w = metrics.horizontalAdvance(ClearLabel()) + metrics.horizontalAdvance(MoreLabel()) + (18 + 10 + 18) * s;
    const double w = std::min(300.0 * s, c.width() * 0.28);
    search->setGeometry(QRectF(c.right() - 24 * s - clear_w - 10 * s - w, c.top() + 15 * s, w, 32 * s).toAlignedRect());
}

void GameBacklogOverlay::Search(const QString& text) {
    if (embedded) {
        return; // the companion's window takes no typing
    }
    if (new_only) {
        ShowAllLines(); // the search is through all of them
    }
    if (search == nullptr) {
        const double s = colours.scale > 0 ? colours.scale : 1.0;
        search = new QLineEdit(this);
        search->setPlaceholderText(QStringLiteral("Search backlog"));
        search->setClearButtonEnabled(true);
        search->setFrame(false);
        search->setFont(BacklogFont(font_choice, std::max(12, static_cast<int>(std::lround(16 * s)))));
        search->setStyleSheet(QStringLiteral("QLineEdit { background: %1; color: %2; border: 1px solid %3; padding: 0 %4px; "
                                             "selection-background-color: %5; selection-color: %6; }")
                                  .arg(colours.card.name(QColor::HexArgb), colours.txt.name(), colours.rule.name(QColor::HexArgb),
                                       QString::number(std::lround(8 * s)), colours.accent.name(), colours.card.name()));
        QPalette palette = search->palette();
        palette.setColor(QPalette::PlaceholderText, colours.dim);
        search->setPalette(palette);
        search->installEventFilter(this);
        search_soon.setSingleShot(true);
        search_soon.setInterval(150);
        connect(&search_soon, &QTimer::timeout, this, [this] {
            if (searching && search->text().trimmed() != found_for) {
                if (lookups) {
                    lookups->Close();
                }
                LoadLines();
                update();
            }
        });
        connect(search, &QLineEdit::textChanged, this, [this] { search_soon.start(); });
    }
    searching = true;
    if (!text.isEmpty()) {
        search->setText(text);
    }
    PlaceSearch();
    search->show();
    search->setFocus();
    update();
}

void GameBacklogOverlay::hideEvent(QHideEvent* event) {
    // Its popup is a window of its own, and would stay on the screen without the list.
    if (!event->spontaneous() && lookups) {
        lookups->Close();
    }
    QWidget::hideEvent(event);
}

void GameBacklogOverlay::CentreChosen() {
    if (chosen < 0 || chosen >= row_tops.size()) {
        return;
    }
    const double view = ListRect().height();
    scroll_target = std::clamp(row_tops[chosen] - (view - row_heights[chosen]) / 2, 0.0, std::max(0.0, total_height - view));
    scroll_y = scroll_target;
}

void GameBacklogOverlay::GoTo(const QString& game, qint64 id) {
    if (embedded || leaving) {
        return;
    }
    if (searching) {
        searching = false;
        search_soon.stop();
        search->clear();
        search->hide();
    }
    starred_only = false;
    marked.clear();
    const QString playing = ReaderUi::ReaderSession::Instance().GameKey();
    of_game = game == playing ? QString() : game;
    LoadLines(id);
    CentreChosen();
    setFocus();
    Animate();
    update();
}

void GameBacklogOverlay::CloseSearch() {
    if (!searching) {
        return;
    }
    const bool found = !found_for.isEmpty();
    const qint64 at = found && chosen >= 0 && chosen < entries.size() ? entries[chosen].id : -1;
    searching = false;
    search_soon.stop();
    search->clear();
    search->hide();
    setFocus();
    if (found) {
        LoadLines(at);
        if (at > 0) {
            CentreChosen();
        }
    }
    update();
}

bool GameBacklogOverlay::eventFilter(QObject* watched, QEvent* event) {
    if (watched == search && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Escape) {
            CloseSearch();
            return true;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Up || key == Qt::Key_Down) {
            // To the lines found.
            if (search->text().trimmed() != found_for) {
                search_soon.stop();
                LoadLines();
                update();
            }
            setFocus();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void GameBacklogOverlay::ToggleMark(int index) {
    if (index < 0 || index >= entries.size()) {
        return;
    }
    const ReaderApp::BacklogEntry& entry = entries[index];
    if (marked.remove(entry.id) == 0) {
        marked.insert(entry.id, entry);
    }
    marked_last = entry.id;
    update();
}

void GameBacklogOverlay::Extend(int index) {
    if (index < 0 || index >= entries.size()) {
        return;
    }
    int from = chosen;
    for (int i = 0; i < entries.size(); ++i) {
        if (!marked.isEmpty() && entries[i].id == marked_last) {
            from = i;
        }
    }
    for (int i = std::max(0, std::min(from, index)); i <= std::max(from, index) && i < entries.size(); ++i) {
        marked.insert(entries[i].id, entries[i]);
    }
    marked_last = entries[index].id;
    update();
}

void GameBacklogOverlay::AddCard() {
    if (!lookups) {
        return;
    }
    std::optional<ReaderApp::PresentedLine> line;
    if (marked.isEmpty()) {
        if (chosen < 0 || chosen >= entries.size()) {
            return;
        }
        line = PresentedFor(chosen);
    } else {
        QList<ReaderApp::PresentedLine> lines;
        for (const ReaderApp::BacklogEntry& entry : std::as_const(marked)) {
            lines.append(PresentedOf(entry));
        }
        line = ReaderApp::PresentedLine::Join(lines);
        marked.clear();
    }
    Notify(QStringLiteral("Adding card…"));
    lookups->MineSentence(*line);
    update();
}

bool GameBacklogOverlay::UseFontChoice() {
    const QString choice = ReaderUi::ReaderSession::Instance().Settings().BacklogFont();
    if (choice == font_choice) {
        return false;
    }
    font_choice = choice;
    const int pixels = jp_font.pixelSize();
    jp_font = BacklogFont(choice, pixels);
    return true;
}

QStringList BacklogFamilies(const QString& choice) {
    // Each choice's own family first; the system's Japanese fonts behind it for what it lacks.
    QStringList families;
    if (choice == QStringLiteral("zen-kaku")) {
        families = {QStringLiteral("Zen Kaku Gothic New")};
    } else if (choice == QStringLiteral("meiryo")) {
        families = {QStringLiteral("Meiryo"), QStringLiteral("Meiryo UI")};
    } else if (choice == QStringLiteral("mincho")) {
        families = {QStringLiteral("Yu Mincho"),         QStringLiteral("Noto Serif JP"), QStringLiteral("Noto Serif CJK JP"),
                    QStringLiteral("Hiragino Mincho ProN"), QStringLiteral("IPAexMincho"),   QStringLiteral("MS Mincho")};
    } else if (choice == QStringLiteral("dot")) {
        // The program's own font, taken in when it is first chosen.
        static const int bundled = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/DotGothic16-Regular.ttf"));
        Q_UNUSED(bundled);
        families = {QStringLiteral("DotGothic16")};
    }
    return families + ReaderUi::Style::JapaneseFamilies();
}

QFont BacklogFont(const QString& choice, int pixels) {
    QFont font;
    font.setFamilies(BacklogFamilies(choice));
    font.setPixelSize(std::max(1, pixels));
    font.setWeight(choice == QStringLiteral("dot") || choice == QStringLiteral("mincho") ? QFont::Normal : QFont::Medium);
    font.setStyleStrategy(choice == QStringLiteral("dot") ? QFont::NoAntialias : QFont::PreferDefault);
    return font;
}

void GameBacklogOverlay::LayoutRows() {
    laid_out_for = size();
    const double text_w = TextWidth();
    row_tops.clear();
    row_heights.clear();
    double y = 0;
    for (int i = 0; i < entries.size(); ++i) {
        row_tops.append(y);
        const double h = RowHeight(i, text_w);
        row_heights.append(h);
        y += h;
    }
    total_height = y;
}

QRectF GameBacklogOverlay::Card() const {
    if (embedded) {
        return QRectF(rect());
    }
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    const double w = std::min(width() - 48.0 * s, std::max(720.0 * s, width() * 0.88));
    const double h = std::min(height() - 48.0 * s, std::max(480.0 * s, height() * 0.86));
    return QRectF((width() - w) * 0.5, (height() - h) * 0.5, w, h);
}

QRectF GameBacklogOverlay::ListRect() const {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    const QRectF c = Card();
    if (embedded) {
        return c.adjusted(0, ToolsHeight() + 4 * s, -12 * s, -4 * s); // the tools above, the scroll bar beside
    }
    return QRectF(c.left() + 20 * s, c.top() + 62 * s, c.width() - 40 * s, c.height() - 118 * s);
}

double GameBacklogOverlay::RowHeight(int index, double text_width) const {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    QTextLayout layout;
    LayoutText(layout, index, text_width);
    const double text_h = layout.boundingRect().height();
    return std::max(76.0 * s, text_h + 28.0 * s);
}

int GameBacklogOverlay::CharOffsetAt(int index, const QPointF& pt, double row_y, double text_x, double text_w) const {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    QTextLayout layout;
    LayoutText(layout, index, text_w);
    const double lx = pt.x() - text_x;
    const double ly = pt.y() - (row_y + 12.0 * s);
    for (int i = 0; i < layout.lineCount(); ++i) {
        const QTextLine line = layout.lineAt(i);
        const QRectF r = line.naturalTextRect();
        if (ly >= r.top() - 4.0 && ly <= r.bottom() + 6.0) {
            if (lx < r.left() - 6.0 || lx > r.right() + 6.0) {
                return -1;
            }
            const int cursor = line.xToCursor(lx, QTextLine::CursorOnCharacter);
            if (cursor >= 0 && cursor < entries[index].line.text.size()) {
                return cursor;
            }
            return -1;
        }
    }
    return -1;
}

QList<QRectF> GameBacklogOverlay::SpanRects(int index, int first, int last, double row_y, double text_x,
                                            double text_w) const {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    QTextLayout layout;
    LayoutText(layout, index, text_w);
    const QString& text = entries[index].line.text;
    const QRectF none(text_x, row_y + 12.0 * s, 40.0 * s, jp_font.pixelSize() + 6.0);
    if (text.isEmpty() || first < 0 || first >= text.size()) {
        return {none};
    }
    const int end = std::clamp(last + 1, first + 1, static_cast<int>(text.size())); // just past the last
    QList<QRectF> rects;
    for (int at = first; at < end;) {
        const QTextLine line = layout.lineForTextPosition(at);
        if (!line.isValid()) {
            break;
        }
        const int line_end = std::min(end, line.textStart() + line.textLength());
        const double x1 = line.cursorToX(at);
        const double x2 = line.cursorToX(line_end);
        rects.append(QRectF(text_x + std::min(x1, x2), row_y + 12.0 * s + line.y(), std::max(12.0, std::fabs(x2 - x1)),
                            line.height()));
        if (line_end <= at) {
            break;
        }
        at = line_end;
    }
    return rects.isEmpty() ? QList<QRectF>{none} : rects;
}

QRectF GameBacklogOverlay::SpanRect(int index, int first, int last, double row_y, double text_x, double text_w) const {
    return SpanRects(index, first, last, row_y, text_x, text_w).first();
}

void GameBacklogOverlay::BuildWordsForChosen() {
    if (chosen < 0 || chosen >= entries.size()) {
        words_row = -1;
        words.clear();
        word_at = -1;
        return;
    }
    if (words_row == chosen) {
        return;
    }
    words_row = chosen;
    word_at = -1;
    const QString& text = entries[chosen].line.text;
    auto& session = ReaderUi::ReaderSession::Instance();
    const QString game = session.NamesKeyOf(GameKey());
    words.clear();
    for (const ReaderApp::LineWord& word : session.Lookup().LineWords(text, 0, game)) {
        words.append({word.first, word.last});
    }
}

bool GameBacklogOverlay::LookUpText(const QString& text) {
    for (int i = static_cast<int>(entries.size()) - 1; i >= 0 && !text.isEmpty(); --i) {
        if (const qsizetype at = entries[i].line.text.indexOf(text); at >= 0) {
            LookupAt(i, static_cast<int>(at));
            return true;
        }
    }
    return false;
}

void GameBacklogOverlay::LookupAt(int index, int offset, bool scroll, int longest) {
    if (!lookups || index < 0 || index >= entries.size()) {
        return;
    }
    chosen = index;
    by_pointer = false;
    if (scroll) {
        EnsureVisible(chosen);
        scroll_y = scroll_target;
    }
    const QRectF lr = ListRect();
    const double text_x = lr.left() + MetaColWidth();
    const double text_w = TextWidth();
    const double ry = lr.top() + row_tops[index] - scroll_y;
    const QRectF wr = SpanRect(index, offset, offset, ry, text_x, text_w);
    ReaderUi::LookupFlow::Anchor anchor;
    anchor.bounds = rect();
    anchor.keep_clear = wr.toAlignedRect();
    anchor.near_x = static_cast<int>(std::lround(wr.left()));
    anchor.owner = this;
    lookups->Lookup(PresentedFor(index), offset, anchor, false, longest);
    update();
}

void GameBacklogOverlay::ToggleCounted(int index) {
    if (index < 0 || index >= entries.size()) {
        return;
    }
    auto& session = ReaderUi::ReaderSession::Instance();
    const qint64 id = entries[index].id;
    const bool next = !entries[index].counted;
    // Through the session, which puts the tracker and its own figures right too.
    session.SetLineCountedLater(id, next, this, [this, id, next](std::optional<bool> changed) {
        if (changed.value_or(false)) {
            for (auto& e : entries) {
                if (e.id == id) {
                    e.counted = next;
                    e.characters = next ? ReaderApp::ReadingRules::CountCharacters(e.line.text) : 0;
                }
            }
            update();
        }
        Notify(LineCountedSaid(changed, next));
    });
}

QString LineCountedSaid(std::optional<bool> changed, bool counted) {
    return !changed  ? QStringLiteral("Couldn't update line stats")
           : !*changed ? QStringLiteral("No countable characters in this line")
           : counted ? QStringLiteral("Line marked as counted for stats")
                     : QStringLiteral("Line marked as uncounted for stats");
}

void GameBacklogOverlay::ToggleStarred(int index) {
    if (index < 0 || index >= entries.size()) {
        return;
    }
    ReaderApp::BacklogEntry& entry = entries[index];
    try {
        ReaderUi::ReaderSession::Instance().Database().SetLineStarred(entry.id, !entry.starred);
        entry.starred = !entry.starred; // among starred lines it stays in the list until that is read again
    } catch (...) {
        Notify(QStringLiteral("Couldn't update star"));
    }
    update();
}

void GameBacklogOverlay::OpenMore() {
    if (embedded || GameKey().isEmpty()) {
        return;
    }
    QStringList rows;
    QList<std::function<void()>> does;
    const auto row = [&](const QString& label, std::function<void()> action) {
        rows.append(label);
        does.append(std::move(action));
    };
    if (starred_only || new_only) {
        row(QStringLiteral("Show all lines"), [this] { ShowAllLines(); });
    }
    if (!new_only && FirstOfSession() > 0 && ReaderUi::NewWordLines::CanBeFound(*lookups, GameKey())) {
        row(QStringLiteral("Show new words"), [this] { ShowNewWords(); });
    }
    if (!starred_only) {
        row(QStringLiteral("Show starred lines"), [this] {
            marked.clear();
            starred_only = true;
            LoadLines();
            update();
        });
    }
#ifndef READER_NO_DEV_FEATURES
    row(QStringLiteral("Choices"), [this] { OpenChoices(); });
#endif
    // Pictures and voices are kept of the last run only, until another game starts.
    const auto& session = ReaderUi::ReaderSession::Instance();
    const bool of_run = session.FirstLineOfRun(GameKey()) >= 0;
    if (const ReaderUi::MediaCapture* media = session.KeptMedia(); of_run && media && media->HasKeptClips()) {
        row(QStringLiteral("Save condensed audio"), [this] { SaveAsAudio(); });
    }
    if (of_run) {
        row(QStringLiteral("Save reading log"), [this] { SaveReadingLog(); });
    }
    if (ReadingLog::Any()) {
        row(QStringLiteral("Open reading logs"), [this] {
            if (!ReadingLog::OpenList()) {
                Notify(QStringLiteral("Couldn't open reading logs. Open them from the Furoshiki folder"));
            }
        });
    }
    if (!QDir(SavedPages::AudioFolder()).isEmpty(QDir::Files)) {
        row(QStringLiteral("Open condensed audio folder"), [this] {
            if (const QString failed = SavedPages::OpenAudioFolder(); !failed.isEmpty()) {
                Notify(failed);
            }
        });
    }
    row(QStringLiteral("Export all lines as text"), [this] { Export(false, false); });
    row(QStringLiteral("Export all lines as CSV"), [this] { Export(false, true); });
    row(QStringLiteral("Export starred lines as text"), [this] { Export(true, false); });
    row(QStringLiteral("Export starred lines as CSV"), [this] { Export(true, true); });
    more = ChoicePicker::Open(this, QStringLiteral("Backlog"), rows, -1, colours, [self = QPointer(this), does](int index) {
        if (self && index >= 0 && index < does.size()) {
            does.at(index)();
        }
    });
}

void GameBacklogOverlay::Exported(const QString& path, const QString& none) {
    exporting = false;
    Notify(!none.isEmpty()  ? none
           : path.isEmpty() ? QStringLiteral("Couldn't save the file")
                            : QStringLiteral("Saved in %1").arg(QFileInfo(path).absoluteDir().dirName()));
}

void GameBacklogOverlay::SaveReadingLog() {
    if (exporting || ReaderUi::ReaderSession::Instance().FirstLineOfRun(GameKey()) < 0) {
        return;
    }
    const auto ask = [this](const QString& title, const QStringList& choices, std::function<void(int)> picked) {
        more = ChoicePicker::Open(this, title, choices, -1, colours, std::move(picked));
    };
    ReadingLog::WithColours(ask, [self = QPointer(this)] {
        // The question may have stood while the game was quit.
        if (!self || self->exporting || ReaderUi::ReaderSession::Instance().FirstLineOfRun(self->GameKey()) < 0) {
            return;
        }
        self->exporting = true;
        ReadingLog::Save(self, ReadingLog::OfRun(), [self](const ReadingLog::Saved& saved) {
            self->exporting = false;
            if (!saved.path.isEmpty() && self->run_saved) {
                self->run_saved(true);
            }
            self->Notify(ReadingLog::Said(saved));
        });
    });
}

void GameBacklogOverlay::OpenChoices() {
    if (embedded || GameKey().isEmpty() || (choices && !choices->Leaving())) {
        return;
    }
    if (lookups && lookups->IsOpen()) {
        lookups->Close();
    }
    choices = ChoicesOverlay::Open(this, Card(), colours, jp_font, behind, GameKey(), game_title,
                                   choices_host && of_game.isEmpty() ? choices_host() : ChoicesHost{});
}

void GameBacklogOverlay::CloseAll() {
    if (more && !more->Leaving()) {
        more->Key(Qt::Key_Escape);
    }
    Leave(); // the choices stay over it until it is gone, so that its lines do not show for a moment
}

void GameBacklogOverlay::ShowAllLines() {
    starred_only = false;
    marked.clear();
    LoadLines(chosen >= 0 && chosen < entries.size() ? entries[chosen].id : -1);
    update();
}

void GameBacklogOverlay::ShowNewWords() {
    if (searching) {
        CloseSearch();
    }
    marked.clear();
    starred_only = false;
    deck_tries = 0;
    any_dealt_with = false;
    FindNewWords();
}

void GameBacklogOverlay::FindNewWords() {
    if (stop_finding) {
        *stop_finding = true;
    }
    if (lookups) {
        lookups->Close();
    }
    new_only = true;
    back_at.reset();
    finding = Finding::UnderWay;
    older_left = newer_left = false;
    entries.clear();
    new_words.clear();
    chosen = 0;
    hover = -1;
    words_row = word_at = -1;
    words.clear();
    scroll_y = scroll_target = 0;
    LayoutRows();
    update();
    auto& session = ReaderUi::ReaderSession::Instance();
    const QString game = GameKey();
    stop_finding = ReaderUi::NewWordLines::Find(
        this, *lookups, game,
        [database = &session.Database(), game, first = FirstOfSession()] {
            return database->LinesAfter(game, first - 1, std::numeric_limits<int>::max());
        },
        [this](const ReaderUi::NewWordLines::Batch& batch) {
            if (!batch.judged) {
                finding = ++deck_tries < DeckTries ? Finding::UnderWay : Finding::NoDeck;
                if (finding == Finding::UnderWay) {
                    QTimer::singleShot(DeckAgain, this, [this, stop = stop_finding] {
                        if (!*stop) {
                            FindNewWords();
                        }
                    });
                }
                update();
                return;
            }
            Append(batch.entries);
            newer_left = false;
            new_words.insert(new_words.end(), batch.words.begin(), batch.words.end());
            if (batch.last) {
                finding = Finding::Done;
            }
            if (back_at) {
                auto place = NewWords::At(new_words, *back_at);
                if (!place && batch.last) {
                    place = NewWords::Step(new_words, *back_at, 1);
                }
                if (place) {
                    GoToNewWord(*place, false);
                }
                if (place || batch.last) {
                    back_at.reset();
                }
            }
            update();
        });
}

NewWords::Cursor GameBacklogOverlay::CursorNow(int by) const {
    const qint64 line = chosen >= 0 && chosen < entries.size() ? entries[chosen].id : -1;
    if (PopupOpen() && mark_id == line && mark_first >= 0) {
        return {line, mark_first};
    }
    if (words_row == chosen && word_at >= 0 && word_at < words.size()) {
        return {line, words[word_at].first};
    }
    return {line, by > 0 ? NewWords::Cursor::Before : NewWords::Cursor::After};
}

std::optional<NewWords::Place> GameBacklogOverlay::NewWordInHand() const {
    return new_only ? NewWords::At(new_words, CursorNow(1)) : std::nullopt;
}

void GameBacklogOverlay::StepNewWord(int by) {
    if (const auto place = NewWords::Step(new_words, CursorNow(by), by)) {
        GoToNewWord(*place, true);
    }
}

void GameBacklogOverlay::GoToNewWord(const NewWords::Place& place, bool look_up) {
    const NewWords::Word& word = new_words[place.line].words[place.word];
    chosen = static_cast<int>(place.line);
    BuildWordsForChosen();
    word_at = -1;
    for (int i = 0; i < words.size(); ++i) {
        if (words[i].first == word.first) {
            word_at = i;
        }
    }
    if (look_up) {
        LookupAt(chosen, word.first, true, word.last - word.first + 1);
    } else {
        EnsureVisible(chosen);
        update();
    }
}

void GameBacklogOverlay::DropNewWord(const std::string& key, NewWords::Cursor from, bool look_up) {
    const auto next = NewWords::Remove(new_words, key, from);
    any_dealt_with = true;
    // The rows of the lines that went.
    std::size_t kept = 0;
    for (int i = 0; i < entries.size();) {
        if (kept < new_words.size() && new_words[kept].id == entries[i].id) {
            ++kept;
            ++i;
        } else {
            marked.remove(entries[i].id);
            entries.removeAt(i);
        }
    }
    hover = words_row = word_at = -1;
    LayoutRows();
    scroll_target = std::clamp(scroll_target, 0.0, std::max(0.0, total_height - ListRect().height()));
    if (next) {
        GoToNewWord(*next, look_up);
    } else {
        chosen = 0;
        lookups->Close();
    }
    Animate();
    update();
}

void GameBacklogOverlay::IgnoreNewWord() {
    const auto place = NewWordInHand();
    if (!place) {
        return;
    }
    const std::string key = new_words[place->line].words[place->word].key;
    ReaderUi::NewWordLines::Ignore(key);
    DropNewWord(key, CursorNow(1), PopupOpen());
    Notify(QStringLiteral("%1 ignored").arg(ReaderUi::NewWordLines::WordOf(key)));
}

void GameBacklogOverlay::Export(bool starred, bool table) {
    const QString game = GameKey();
    if (game.isEmpty() || exporting) {
        return;
    }
    exporting = true;
    ReaderApp::ReaderDatabase* database = &ReaderUi::ReaderSession::Instance().Database();
    // Off the window's thread: a long backlog takes a while to read.
    QThreadPool::globalInstance()->start([self = QPointer(this), database, game, title = game_title, starred, table] {
        QString path;
        bool none = false;
        try {
            const auto entries = database->LinesAfter(game, 0, std::numeric_limits<int>::max(), starred);
            std::vector<BacklogExport::Line> lines;
            lines.reserve(static_cast<std::size_t>(entries.size()));
            for (const ReaderApp::BacklogEntry& entry : entries) {
                const QDateTime when = QDateTime::fromMSecsSinceEpoch(entry.line.timestamp);
                lines.push_back({when.toString(QStringLiteral("yyyy-MM-dd")).toStdString(), when.toString(QStringLiteral("HH:mm:ss")).toStdString(),
                                 entry.line.speaker.toStdString(), entry.line.text.toStdString(), entry.characters, entry.counted, entry.starred});
            }
            none = lines.empty();
            if (!none) {
                const std::string name = BacklogExport::FileName((title.isEmpty() ? game : title).toStdString());
                const std::string out = table ? BacklogExport::Csv(lines) : BacklogExport::Text(title.toStdString(), lines);
                path = SaveToDownloads(QString::fromStdString(name) + (starred ? QStringLiteral(" starred lines") : QStringLiteral(" backlog")) +
                                           (table ? QStringLiteral(".csv") : QStringLiteral(".txt")),
                                       QByteArray::fromStdString(out));
            }
        } catch (...) {
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, path, none, starred] {
                if (self) {
                    self->Exported(path, !none ? QString() : starred ? QStringLiteral("No starred lines") : QStringLiteral("No lines recorded yet"));
                }
            },
            Qt::QueuedConnection);
    });
}

void GameBacklogOverlay::SaveAsAudio() {
    auto& session = ReaderUi::ReaderSession::Instance();
    ReaderUi::MediaCapture* media = session.KeptMedia();
    const qint64 first_line = session.FirstLineOfRun(GameKey());
    if (media == nullptr || first_line < 0 || joining_voices) {
        return;
    }
    joining_voices = true;
    Notify(QStringLiteral("Saving audio\u2026"));
    // What was found or has a new word is here whole; of all lines, and of the starred ones, only a
    // part may have been read in yet.
    QList<ReaderApp::BacklogEntry> shown;
    const bool here = new_only || !found_for.isEmpty();
    if (here) {
        shown = entries;
    }
    const QString game = GameKey();
    const QString title = game_title.isEmpty() ? game : game_title;
    const auto current = session.Current();
    const qint64 newest = current ? current->backlog_id : -1;
    const auto save = [self = QPointer(this), title, game, shown, here, newest, starred = starred_only, first = first_line,
                       database = &session.Database(), files = media->KeptClipFiles()](const ReaderUi::MediaCapture::Clip& last) {
        if (!self) {
            return;
        }
        SaveVoices(self, title, [=, ogg = last.ogg] {
            const QList<ReaderApp::BacklogEntry> all = here ? shown : database->LinesAfter(game, first - 1, std::numeric_limits<int>::max(), starred);
            QList<VoicedLine> lines = VoicedLinesOf(all, files);
            if (!ogg.isEmpty() && !all.isEmpty() && all.last().id == newest) {
                lines.append({all.last().line.speaker, all.last().line.text, {}, ogg});
            }
            return lines;
        }, [self, whole = !here && !starred](const SavedVoices& saved) {
            self->joining_voices = false;
            if (whole && !saved.path.isEmpty() && self->run_saved) {
                self->run_saved(false);
            }
            self->Notify(SavedVoicesSaid(saved));
        });
    };
    // The line on the screen is not kept until the next one comes: its clip is cut from what was heard.
    if (current && !media->HasKeptClip(newest)) {
        media->AudioClip(newest, current->line.audio_position, session.AudioEndFor(newest), save, session.AudioFloorFor(newest));
    } else {
        save({});
    }
}

void GameBacklogOverlay::ClearDuplicates() {
    auto& session = ReaderUi::ReaderSession::Instance();
    const QString game = GameKey();
    if (game.isEmpty() || clear_busy) {
        return;
    }
    // Asked first, with how many would go; the same press again within a few seconds deletes.
    const bool confirmed = clear_until > 0 && clock.elapsed() < clear_until;
    clear_until = 0;
    if (confirmed && lookups && lookups->IsOpen()) {
        lookups->Close();
    }
    const qint64 keep_id = (chosen >= 0 && chosen < entries.size()) ? entries[chosen].id : -1;
    ReaderApp::ReaderDatabase* database = &session.Database();
    clear_busy = true;
    QPointer<GameBacklogOverlay> self(this);
    // Off the GUI thread: a long backlog is a long query. The answer comes back to qApp, which
    // outlives the overlay, and is checked against `self` there.
    QThreadPool::globalInstance()->start([self, database, game, confirmed, keep_id] {
        int count = -1;
        try {
            // The delete goes through the session, so a running game's figures follow it.
            count = confirmed ? ReaderUi::ReaderSession::Instance().ClearDuplicateLines(game) : database->DuplicateLineCount(game);
        } catch (...) {
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, count, confirmed, keep_id] {
                if (!self) {
                    return;
                }
                self->clear_busy = false;
                if (count < 0) {
                    self->Notify(QStringLiteral("Couldn't clear repeated lines"));
                } else if (confirmed) {
                    self->LoadLines(keep_id);
                    self->Notify(count == 1 ? QStringLiteral("Deleted 1 repeated line")
                                            : QStringLiteral("Deleted %1 repeated lines").arg(count));
                } else if (count == 0) {
                    self->Notify(QStringLiteral("No repeated lines"));
                } else {
                    self->Notify(count == 1 ? QStringLiteral("Delete 1 repeated line? Press again to delete")
                                            : QStringLiteral("Delete %1 repeated lines? Press again to delete").arg(count));
                    self->notice_until = self->clear_until = self->clock.elapsed() + 4000;
                }
            },
            Qt::QueuedConnection);
    });
}

bool GameBacklogOverlay::CancelClear() {
    const bool asked = clear_until > 0 && clock.elapsed() < clear_until;
    clear_until = 0;
    if (asked) {
        notice.clear();
        update();
    }
    return asked;
}

void GameBacklogOverlay::Follow(bool line_came) {
    if (!follow_pending) {
        return;
    }
    // Lines being selected for a card keep the list where it is too.
    if (underMouse() || PopupOpen() || !marked.isEmpty()) {
        auto& session = ReaderUi::ReaderSession::Instance();
        if (line_came) {
            // The list stays where it is read: the new lines are added below it. The last two are
            // read again, as a page that grew replaces its line.
            const qint64 keep = chosen >= 0 && chosen < entries.size() ? entries[chosen].id : -1;
            if (entries.size() < 3) {
                LoadLines(keep);
            } else {
                entries.resize(entries.size() - 2);
                LayoutRows();
                newer_left = true;
                while (newer_left) {
                    try {
                        Append(session.Database().LinesAfter(GameKey(), entries.last().id, PageLines, starred_only));
                    } catch (...) {
                        break;
                    }
                }
                chosen = std::min(chosen, static_cast<int>(entries.size()) - 1);
            }
            const double max_scroll = std::max(0.0, total_height - ListRect().height());
            scroll_target = std::clamp(scroll_target, 0.0, max_scroll);
            scroll_y = std::clamp(scroll_y, 0.0, max_scroll);
            Animate();
            update();
        }
        follow_check.start(); // the popup may close with the pointer away
        return;
    }
    follow_pending = false;
    LoadLines(-1, true); // down to the newest line, gliding
    update();
}

double GameBacklogOverlay::ToolsHeight() const {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    return embedded ? 40.0 * s : 0.0;
}

void GameBacklogOverlay::CountAll() {
    QList<qint64> ids;
    for (const auto& e : std::as_const(entries)) {
        if (!e.counted && ReaderApp::ReadingRules::CountCharacters(e.line.text) > 0) {
            ids.append(e.id);
        }
    }
    const bool confirmed = count_all_until > 0 && clock.elapsed() < count_all_until;
    count_all_until = 0;
    if (ids.isEmpty()) {
        Notify(QStringLiteral("Every line shown is counted"));
        return;
    }
    if (!confirmed) {
        Notify(ids.size() == 1 ? QStringLiteral("Count 1 line? Press again to count")
                               : QStringLiteral("Count %1 lines? Press again to count").arg(ids.size()));
        count_all_until = clock.elapsed() + 4000;
        return;
    }
    // One after another beside the window's thread, so the window keeps drawing through a long list.
    QPointer<GameBacklogOverlay> self(this);
    auto left = std::make_shared<QList<qint64>>(ids);
    auto done = std::make_shared<int>(0);
    auto step = std::make_shared<std::function<void()>>();
    *step = [self, left, done, step] {
        if (!self) {
            return;
        }
        if (!left->isEmpty()) {
            ReaderUi::ReaderSession::Instance().SetLineCountedLater(left->takeFirst(), true, self, [done, step](std::optional<bool> changed) {
                *done += changed.value_or(false) ? 1 : 0;
                (*step)();
            });
            return;
        }
        const qint64 keep = self->chosen >= 0 && self->chosen < self->entries.size() ? self->entries[self->chosen].id : -1;
        const double scroll_before = self->scroll_target;
        self->LoadLines(keep);
        self->scroll_target = self->scroll_y = std::clamp(scroll_before, 0.0, std::max(0.0, self->total_height - self->ListRect().height()));
        self->Notify(*done == 1 ? QStringLiteral("Counted 1 line") : QStringLiteral("Counted %1 lines").arg(*done));
        self->update();
        *step = nullptr; // the last step lets go of itself
    };
    (*step)();
}

void GameBacklogOverlay::EnsureVisible(int index) {
    if (entries.isEmpty() || index < 0 || index >= row_tops.size()) {
        return;
    }
    const QRectF lr = ListRect();
    const double top = row_tops[index];
    const double bot = top + row_heights[index];
    const double max_scroll = std::max(0.0, total_height - lr.height());
    if (top < scroll_target + 16) {
        scroll_target = std::clamp(top - 16, 0.0, max_scroll);
    } else if (bot > scroll_target + lr.height() - 16) {
        scroll_target = std::clamp(bot - lr.height() + 16, 0.0, max_scroll);
    }
    Animate();
}

void GameBacklogOverlay::Notify(const QString& text) {
    if (notify_out) {
        notify_out(text);
        return;
    }
    notice = text;
    notice_until = clock.elapsed() + 2400;
    update();
    Animate();
}

ReaderApp::PresentedLine GameBacklogOverlay::PresentedOf(const ReaderApp::BacklogEntry& e) {
    ReaderApp::PresentedLine out;
    out.line = e.line;
    out.accounting.characters = e.characters;
    out.accounting.reread = e.reread;
    out.accounting.counted = e.counted;
    out.backlog_id = e.id;
    out.game = e.game;
    out.first_backlog_id = e.id;
    // The database keeps no place in the audio history: a line of this run has it.
    if (out.line.audio_position < 0) {
        if (const auto recent = ReaderUi::ReaderSession::Instance().RecentLine(e.id)) {
            out.line.audio_position = recent->line.audio_position;
        }
    }
    return out;
}

ReaderApp::PresentedLine GameBacklogOverlay::PresentedFor(int index) const {
    return index >= 0 && index < entries.size() ? PresentedOf(entries[index]) : ReaderApp::PresentedLine{};
}

void GameBacklogOverlay::Replay() {
    if (chosen < 0 || chosen >= entries.size()) {
        return;
    }
    auto& session = ReaderUi::ReaderSession::Instance();
    ReaderUi::MediaCapture* media = session.KeptMedia();
    if (media == nullptr) {
        Notify(QStringLiteral("No audio kept for this line"));
        return;
    }
    const qint64 id = entries[chosen].id;
    if (media->IsPlaying() && playing_id == id) {
        media->StopPlaying();
        playing_id = -1;
        update();
        return;
    }
    if (!session.Settings().CaptureAudio()) {
        Notify(QStringLiteral("Turn on Record game audio in Settings › Anki to replay lines"));
        return;
    }
    const ReaderApp::PresentedLine presented = PresentedFor(chosen);
    playing_id = id;
    QPointer<GameBacklogOverlay> self(this);
    media->PlayLine(id, presented.line.audio_position, session.AudioEndFor(id),
                    [self, id](ReaderUi::MediaCapture::Played played) {
                        if (!self || self->playing_id != id) {
                            return;
                        }
                        using Played = ReaderUi::MediaCapture::Played;
                        if (played != Played::Yes) {
                            self->playing_id = -1;
                            self->Notify(played == Played::NoAudio
                                             ? QStringLiteral("No audio kept for this line")
                                             : QStringLiteral("Couldn't play the line: no sound device"));
                        }
                        self->update();
                    },
                    session.AudioFloorFor(id));
}

ReaderApp::PresentedLine GameBacklogOverlay::SelectedPresented() const {
    return PresentedFor(chosen);
}

void GameBacklogOverlay::Leave() {
    if (embedded) {
        if (lookups && lookups->IsOpen()) {
            lookups->Close();
        }
        return;
    }
    if (lookups && lookups->IsOpen()) {
        lookups->Close();
    }
    if (playing_id >= 0) {
        if (ReaderUi::MediaCapture* media = ReaderUi::ReaderSession::Instance().KeptMedia()) {
            media->StopPlaying();
        }
        playing_id = -1;
    }
    if (!leaving) {
        leaving = true;
        left_at = clock.elapsed();
        Animate();
    }
}

bool GameBacklogOverlay::Key(int key) {
    if (leaving) {
        return true;
    }
    if (more && !more->Leaving()) {
        return more->Key(key);
    }
    if (choices && !choices->Leaving()) {
        return choices->Key(key);
    }
    // While the "Clear duplicates" confirmation is active, any other key cancels it.
    if (key != Qt::Key_Delete && CancelClear()) {
        return true;
    }
    if (lookups && lookups->IsOpen()) {
        using PK = ReaderUi::LookupFlow::PadKey;
        switch (key) {
        case Qt::Key_Escape:
            lookups->Close();
            update();
            return true;
        case Qt::Key_Backspace:
            lookups->OnPad(PK::Close);
            update();
            return true;
        case Qt::Key_Up:
            lookups->OnPad(PK::EntryBefore);
            return true;
        case Qt::Key_Down:
            lookups->OnPad(PK::EntryNext);
            return true;
        case Qt::Key_Left:
        case Qt::Key_Right:
            // On the Kanji tab for a multi-character word, left/right move between kanji
            // characters (matching in-game behavior); otherwise they move to the previous or next word.
            if (lookups->Popup() != nullptr && lookups->Popup()->KanjiRail()) {
                lookups->OnPad(key == Qt::Key_Right ? PK::KanjiNext : PK::KanjiBefore);
                return true;
            }
            if (chosen >= 0 && chosen < entries.size()) {
                BuildWordsForChosen();
                if (!words.isEmpty()) {
                    if (word_at < 0) {
                        word_at = (key == Qt::Key_Right) ? 0 : static_cast<int>(words.size()) - 1;
                    } else {
                        word_at = std::clamp(word_at + (key == Qt::Key_Right ? 1 : -1),
                                             0, static_cast<int>(words.size()) - 1);
                    }
                    LookupAt(chosen, words[word_at].first, true, words[word_at].last - words[word_at].first + 1);
                }
            }
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            lookups->OnPad(PK::ToggleMore);
            return true;
        case Qt::Key_PageUp:
        case Qt::Key_PageDown: {
            const bool next = key == Qt::Key_PageDown;
            if (lookups->OnPad(next ? PK::PartNext : PK::PartBefore)) {
                return true;
            }
            // Among new words the shoulder buttons go from one to the next, and the triggers change
            // the popup's tab, as in Lookup mode.
            if (new_only) {
                StepNewWord(next ? 1 : -1);
            } else {
                lookups->OnPad(next ? PK::TabNext : PK::TabBefore);
            }
            return true;
        }
        case Qt::Key_M:
        case Qt::Key_D:
            if (new_only) {
                lookups->OnPad(key == Qt::Key_D ? PK::TabNext : PK::TabBefore);
            }
            return true;
        case Qt::Key_Delete:
            if (new_only) {
                IgnoreNewWord();
            }
            return true;
        case Qt::Key_Y:
            lookups->OnPad(PK::Card);
            return true;
        case Qt::Key_X:
            lookups->OnPad(PK::CardWithAudio);
            return true;
        default:
            return true;
        }
    }
    switch (key) {
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
    case Qt::Key_H:
        // One thing at a time: the lines selected, the search, then the backlog.
        if (!marked.isEmpty()) {
            marked.clear();
            update();
        } else if (searching) {
            CloseSearch();
        } else if (starred_only || new_only) {
            ShowAllLines();
        } else {
            Leave();
        }
        return true;
    case Qt::Key_M:
        ToggleMark(chosen);
        return true;
    case Qt::Key_Slash:
        Search({});
        return true;
    case Qt::Key_Up:
        if (!entries.isEmpty()) {
            chosen = std::max(0, chosen - 1);
            words_row = -1;
            word_at = -1;
            EnsureVisible(chosen);
            update();
        }
        return true;
    case Qt::Key_Down:
        if (!entries.isEmpty()) {
            chosen = std::min(static_cast<int>(entries.size()) - 1, chosen + 1);
            words_row = -1;
            word_at = -1;
            EnsureVisible(chosen);
            update();
        }
        return true;
    case Qt::Key_Home:
    case Qt::Key_End:
        if (!entries.isEmpty()) {
            chosen = key == Qt::Key_Home ? 0 : static_cast<int>(entries.size()) - 1;
            words_row = -1;
            word_at = -1;
            EnsureVisible(chosen);
            update();
        }
        return true;
    case Qt::Key_PageUp:
        if (new_only) {
            StepNewWord(-1);
        } else if (!entries.isEmpty()) {
            chosen = std::max(0, chosen - 6);
            words_row = -1;
            word_at = -1;
            EnsureVisible(chosen);
            update();
        }
        return true;
    case Qt::Key_PageDown:
        if (new_only) {
            StepNewWord(1);
        } else if (!entries.isEmpty()) {
            chosen = std::min(static_cast<int>(entries.size()) - 1, chosen + 6);
            words_row = -1;
            word_at = -1;
            EnsureVisible(chosen);
            update();
        }
        return true;
    case Qt::Key_Left:
    case Qt::Key_Right:
        if (chosen >= 0 && chosen < entries.size()) {
            BuildWordsForChosen();
            if (!words.isEmpty()) {
                if (word_at < 0) {
                    word_at = (key == Qt::Key_Right) ? 0 : static_cast<int>(words.size()) - 1;
                } else {
                    word_at = std::clamp(word_at + (key == Qt::Key_Right ? 1 : -1),
                                         0, static_cast<int>(words.size()) - 1);
                }
                LookupAt(chosen, words[word_at].first, true, words[word_at].last - words[word_at].first + 1);
            }
        }
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (new_only && word_at < 0) {
            StepNewWord(1); // the line's first new word
        } else if (chosen >= 0 && chosen < entries.size()) {
            BuildWordsForChosen();
            if (!words.isEmpty()) {
                if (word_at < 0 || word_at >= words.size()) {
                    word_at = 0;
                }
                LookupAt(chosen, words[word_at].first, true, words[word_at].last - words[word_at].first + 1);
            } else {
                QApplication::clipboard()->setText(entries[chosen].line.text);
                Notify(QStringLiteral("Copied line to clipboard"));
            }
        }
        return true;
    case Qt::Key_Y:
    case Qt::Key_C:
        ToggleCounted(chosen);
        return true;
    case Qt::Key_S:
        ToggleStarred(chosen);
        return true;
    case Qt::Key_O:
        OpenMore();
        return true;
    case Qt::Key_Delete:
        if (new_only) {
            IgnoreNewWord();
        } else {
            ClearDuplicates();
        }
        return true;
    case Qt::Key_R:
    case Qt::Key_MediaPlay:
        Replay();
        return true;
    case Qt::Key_D:
        AddCard();
        return true;
    case Qt::Key_X:
    case Qt::Key_E:
        if (chosen >= 0 && chosen < entries.size() && on_explain) {
            const auto presented = SelectedPresented();
            on_explain(presented);
        }
        return true;
    default:
        return false;
    }
}

void GameBacklogOverlay::paintEvent(QPaintEvent*) {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    const qint64 elapsed = clock.elapsed();
    const double alpha = ReaderUi::ShownNow(leaving, leaving ? 1.0 - EaseOut(static_cast<double>(elapsed - left_at) / CloseTime)
                                                             : EaseOut(static_cast<double>(elapsed) / OpenTime));
    if (UseFontChoice()) {
        LayoutRows(); // the setting changed while it was open: other letters, other heights
    }
    if (lookups && lookups->IsPaintingBehind()) {
        behind_popup = DrawnNow();
    } else if (PopupOpen() && !popup_behind.isActive() && !(behind_popup == DrawnNow())) {
        popup_behind.start();
    }
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.setOpacity(alpha);
    const QRectF c = Card();
    btn_hits.clear();
    count_hits.clear();
    star_hits.clear();
    mark_hits.clear();
    const QFontMetricsF mfm(meta_font);
    const QString card_label = marked.size() > 1 ? QStringLiteral("ADD CARD (%1 LINES)").arg(marked.size()) : QStringLiteral("ADD CARD");
    if (embedded) {
        p.fillRect(rect(), colours.card);
        // The tools: the chosen line counted or not, every line shown counted, repeats cleared.
        p.setFont(meta_font);
        const double th = ToolsHeight();
        const double bh = 28 * s;
        const double by = (th - bh) / 2;
        const auto tool = [&](double x, const QString& label, int key, bool right) {
            const double w = mfm.horizontalAdvance(label) + 22 * s;
            const QRectF r(right ? x - w : x, by, w, bh);
            p.setPen(QPen(colours.rule, 1));
            p.setBrush(r.contains(mapFromGlobal(QCursor::pos())) ? WithAlpha(colours.txt, 0.06) : QColor(Qt::transparent));
            p.drawRect(r.adjusted(0.5, 0.5, -0.5, -0.5));
            p.setBrush(Qt::NoBrush);
            p.setPen(colours.txt);
            p.drawText(r, Qt::AlignCenter, label);
            btn_hits.append({r, key});
            return r;
        };
        double tx = 0;
        if (!marked.isEmpty()) {
            tx = tool(tx, card_label, Qt::Key_D, false).right() + 8 * s;
            tool(tx, QStringLiteral("DESELECT"), DeselectKey, false);
        } else if (chosen >= 0 && chosen < entries.size()) {
            tx = tool(tx, entries[chosen].counted ? QStringLiteral("UNCOUNT LINE") : QStringLiteral("COUNT LINE"), Qt::Key_Y, false).right() + 8 * s;
        }
        const bool any_uncounted = std::any_of(entries.cbegin(), entries.cend(), [](const ReaderApp::BacklogEntry& e) { return !e.counted; });
        if (any_uncounted && marked.isEmpty()) {
            tool(tx, QStringLiteral("COUNT ALL"), CountAllKey, false);
        }
        tool(c.right() - 12 * s, QStringLiteral("CLEAR DUPLICATES"), Qt::Key_Delete, true);
        p.fillRect(QRectF(0, th - 1, width(), 1), colours.rule);
    } else {
    if (colours.blur && !behind.isNull()) {
        p.drawPixmap(rect(), behind);
    }
    p.fillRect(rect(), QColor(0, 0, 0, colours.blur ? 120 : 155));

    const double rad = 12.0 * s;
    p.setPen(QPen(colours.rule, 1));
    p.setBrush(colours.card);
    p.drawRoundedRect(c.adjusted(0.5, 0.5, -0.5, -0.5), rad, rad);
    p.setBrush(Qt::NoBrush);

    // Header
    p.setFont(colours.title);
    p.setPen(colours.txt);
    const QString page = new_only ? QStringLiteral("NEW WORDS") : starred_only ? QStringLiteral("STARRED LINES") : QStringLiteral("BACKLOG");
    const QString head = game_title.isEmpty() ? page : page + QStringLiteral("  ·  ") + game_title.toUpper();
    // Among new words neither the search nor Clear duplicates applies: their places are empty.
    const double clear_w = new_only ? -10 * s : mfm.horizontalAdvance(ClearLabel()) + 18 * s;
    const double search_w = new_only ? -10 * s : searching ? search->width() : mfm.horizontalAdvance(QStringLiteral("SEARCH")) + 18 * s;
    const double more_w = mfm.horizontalAdvance(MoreLabel()) + 18 * s;
    const double head_w = c.width() - (24 + 24 + 10 + 10 + 120 + 8) * s - clear_w - more_w - search_w;
    p.drawText(QRectF(c.left() + 24 * s, c.top() + 14 * s, head_w, 34 * s), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(colours.title).elidedText(head, Qt::ElideRight, head_w));

    p.setFont(meta_font);
    // Search, Clear duplicates and More in the header
    const QRectF more_r(c.right() - 24 * s - more_w, c.top() + 17 * s, more_w, 28 * s);
    p.setPen(QPen(colours.rule, 1));
    p.drawRoundedRect(more_r, 6.0 * s, 6.0 * s);
    p.setPen(colours.txt);
    p.drawText(more_r, Qt::AlignCenter, MoreLabel());
    btn_hits.append({more_r, Qt::Key_O});
    const QRectF clear_r(more_r.left() - 10 * s - clear_w, more_r.top(), clear_w, more_r.height());
    if (!new_only) {
        p.setPen(QPen(colours.rule, 1));
        p.drawRoundedRect(clear_r, 6.0 * s, 6.0 * s);
        p.setPen(colours.txt);
        p.drawText(clear_r, Qt::AlignCenter, ClearLabel());
        btn_hits.append({clear_r, Qt::Key_Delete});
    }
    const QRectF search_r(clear_r.left() - 10 * s - search_w, clear_r.top(), search_w, clear_r.height());
    if (!searching && !new_only) {
        p.setPen(QPen(colours.rule, 1));
        p.drawRoundedRect(search_r, 6.0 * s, 6.0 * s);
        p.setPen(colours.txt);
        p.drawText(search_r, Qt::AlignCenter, QStringLiteral("SEARCH"));
        btn_hits.append({search_r, SearchKey});
    }

    p.setPen(colours.dim);
    const QString count_txt = new_only ? QString()
                              : entries.isEmpty()
                                  ? (found_for.isEmpty() ? QStringLiteral("EMPTY") : QString())
                              : found_for.isEmpty()
                                  ? QString() // only the newest lines are loaded at first, so a count would say little
                                  : QStringLiteral("%1 / %2").arg(chosen + 1).arg(entries.size());
    p.drawText(QRectF(search_r.left() - 120 * s, c.top() + 14 * s, 106 * s, 34 * s),
               Qt::AlignRight | Qt::AlignVCenter, count_txt);
    p.fillRect(QRectF(c.left() + 20 * s, c.top() + 54 * s, c.width() - 40 * s, 1), colours.rule);
    }

    // Scrollable lines list
    const QRectF lr = ListRect();
    const double meta_col = MetaColWidth();
    const double text_w = TextWidth();
    p.save();
    p.setClipRect(lr);
    if (entries.isEmpty()) {
        p.setFont(jp_font);
        p.setPen(colours.dim);
        p.drawText(lr, Qt::AlignCenter, new_only ? (finding == Finding::UnderWay ? (deck_tries > 0 ? QStringLiteral("Reading your Anki deck…") : QString())
                                                    : finding == Finding::NoDeck ? QStringLiteral("Couldn't check Anki. Open Anki and try again")
                                                    : any_dealt_with             ? QStringLiteral("No new words left")
                                                                                 : QStringLiteral("No new words in this session"))
                                            : !found_for.isEmpty() ? QStringLiteral("No lines found")
                                            : starred_only ? QStringLiteral("No starred lines") : QStringLiteral("No lines recorded yet"));
    } else {
        for (int i = 0; i < entries.size(); ++i) {
            const double ry = lr.top() + row_tops[i] - scroll_y;
            const double rh = row_heights[i];
            if (ry + rh < lr.top() || ry > lr.bottom()) {
                continue;
            }
            const bool is_chosen = (i == chosen);
            const bool is_hover = (i == hover);
            // A line not counted for the statistics: a wash and an edge in the pause colour.
            const bool marked_uncounted = uncounted_ink.isValid() && !entries[i].counted;
            if (marked_uncounted) {
                p.fillRect(QRectF(lr.left(), ry, lr.width(), rh - 1), WithAlpha(uncounted_ink, is_chosen ? 0.16 : 0.10));
            }
            if (is_chosen) {
                QLinearGradient wash(lr.left(), ry, lr.right(), ry);
                wash.setColorAt(0.0, WithAlpha(colours.accent, 0.16));
                wash.setColorAt(0.7, WithAlpha(colours.accent, 0.05));
                wash.setColorAt(1.0, WithAlpha(colours.accent, 0.0));
                p.fillRect(QRectF(lr.left(), ry, lr.width(), rh - 1), wash);
                p.fillRect(QRectF(lr.left(), ry + 4 * s, 3.0 * s, rh - 8 * s), marked_uncounted ? uncounted_ink : colours.accent);
            } else if (is_hover) {
                p.fillRect(QRectF(lr.left(), ry, lr.width(), rh - 1), WithAlpha(colours.txt, 0.04));
            }
            if (marked_uncounted && !is_chosen) {
                p.fillRect(QRectF(lr.left(), ry + 4 * s, 3.0 * s, rh - 8 * s), WithAlpha(uncounted_ink, 0.85));
            }
            const auto& e = entries[i];
            const bool is_marked = marked.contains(e.id);
            if (is_marked && !is_chosen) {
                p.fillRect(QRectF(lr.left(), ry, lr.width(), rh - 1), WithAlpha(colours.accent, 0.08));
            }
            if (is_marked || is_hover || is_chosen || !marked.isEmpty()) {
                // The box that selects the line for a card of several.
                const QRectF box(lr.left() + meta_col - 34 * s, ry + 10 * s, 16 * s, 16 * s);
                p.setPen(QPen(is_marked ? colours.accent : colours.dim, 1));
                p.setBrush(is_marked ? colours.accent : QColor(Qt::transparent));
                p.drawRoundedRect(box, 3 * s, 3 * s);
                p.setBrush(Qt::NoBrush);
                if (is_marked) {
                    p.setPen(QPen(colours.card, 2 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.drawPolyline(QPolygonF({box.topLeft() + QPointF(4, 8.5) * s, box.topLeft() + QPointF(7, 11.5) * s,
                                              box.topLeft() + QPointF(12, 5) * s}));
                }
                mark_hits.append({box.adjusted(-8 * s, -8 * s, 8 * s, 8 * s), i});
            }
            if (e.starred || is_hover || is_chosen) {
                // The star: filled on a line that has one.
                const QPointF at(lr.left() + meta_col - 52 * s, ry + 18 * s);
                QPolygonF star;
                for (int k = 0; k < 10; ++k) {
                    const double r = (k % 2 == 0 ? 9.0 : 3.9) * s;
                    const double turn = (k * 36.0 - 90.0) * std::numbers::pi / 180.0;
                    star.append(at + QPointF(r * std::cos(turn), r * std::sin(turn)));
                }
                p.setPen(QPen(e.starred ? colours.accent : colours.dim, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(e.starred ? colours.accent : QColor(Qt::transparent));
                p.drawPolygon(star);
                p.setBrush(Qt::NoBrush);
                star_hits.append({QRectF(at - QPointF(10, 16) * s, QSizeF(20, 32) * s), i});
            }
            const QString when = QDateTime::fromMSecsSinceEpoch(e.line.timestamp).toString(QStringLiteral("HH:mm"));
            p.setFont(meta_font);
            p.setPen(is_chosen ? colours.txt : colours.dim);
            p.drawText(QRectF(lr.left() + 14 * s, ry + 10 * s, meta_col - 22 * s, 18 * s),
                       Qt::AlignLeft | Qt::AlignTop, when);
            double badge_y = ry + 30 * s;
            if (!e.line.speaker.isEmpty()) {
                p.setFont(speaker_font);
                p.setPen(is_chosen ? colours.accent : WithAlpha(colours.accent, 0.82));
                const QString sp = QFontMetricsF(speaker_font).elidedText(e.line.speaker, Qt::ElideRight, meta_col - 22 * s);
                p.drawText(QRectF(lr.left() + 14 * s, ry + 28 * s, meta_col - 22 * s, 22 * s),
                           Qt::AlignLeft | Qt::AlignTop, sp);
                badge_y = ry + 52 * s;
            }
            // A line left out of the statistics says so. A counted one, the usual case, has the same
            // switch (a click, or Y) only while it is chosen or under the pointer.
            if (!e.counted || is_chosen || is_hover) {
                const QString badge = e.counted ? QStringLiteral("COUNTED") : QStringLiteral("UNCOUNTED");
                p.setFont(meta_font);
                const double bw = mfm.horizontalAdvance(badge) + 12 * s;
                const QRectF br(lr.left() + 14 * s, badge_y, bw, 19 * s);
                if (marked_uncounted) {
                    p.setBrush(Qt::NoBrush);
                    p.setPen(QPen(WithAlpha(uncounted_ink, 0.7), 1));
                    p.drawRoundedRect(br, 4.0 * s, 4.0 * s);
                    p.setPen(uncounted_ink);
                } else {
                    p.setBrush(Qt::NoBrush);
                    p.setPen(QPen(WithAlpha(colours.dim, 0.5), 1));
                    p.drawRoundedRect(br, 4.0 * s, 4.0 * s);
                    p.setPen(colours.dim);
                }
                p.drawText(br, Qt::AlignCenter, badge);
                count_hits.append({br, i});
            }

            // Japanese text via QTextLayout with optional word highlight
            QTextLayout layout;
            LayoutText(layout, i, text_w);
            const double tx = lr.left() + meta_col;
            const double ty = ry + 12.0 * s;
            // The word looked up (both ends included), else the word the controller is on.
            const auto mark_word = [&](int first, int last, double alpha) {
                p.setBrush(WithAlpha(colours.accent, alpha));
                p.setPen(Qt::NoPen);
                for (const QRectF& hr : SpanRects(i, first, last, ry, tx, text_w)) {
                    p.drawRoundedRect(hr.adjusted(-2, -1, 2, 1), 4.0 * s, 4.0 * s);
                }
                p.setBrush(Qt::NoBrush);
            };
            for (qsizetype at = found_for.isEmpty() ? -1 : e.line.text.indexOf(found_for, 0, Qt::CaseInsensitive); at >= 0;
                 at = e.line.text.indexOf(found_for, at + found_for.size(), Qt::CaseInsensitive)) {
                mark_word(static_cast<int>(at), static_cast<int>(at + found_for.size()) - 1, 0.18);
            }
            if (new_only && static_cast<std::size_t>(i) < new_words.size()) {
                for (const NewWords::Word& word : new_words[static_cast<std::size_t>(i)].words) {
                    mark_word(word.first, word.last, 0.18);
                }
            }
            if (mark_id == e.id && mark_first >= 0 && mark_last >= mark_first) {
                mark_word(mark_first, mark_last, 0.28);
            } else if (is_chosen && words_row == i && word_at >= 0 && word_at < words.size()) {
                mark_word(words[word_at].first, words[word_at].last, 0.22);
            }
            p.setPen(is_chosen ? colours.txt : WithAlpha(colours.txt, 0.78));
            layout.draw(&p, QPointF(tx, ty));
            p.fillRect(QRectF(lr.left(), ry + rh - 1, lr.width(), 1), WithAlpha(colours.rule, 0.5));
        }
    }
    p.restore();

    // Scrollbar indicator
    if (total_height > lr.height() + 1) {
        const double track_x = lr.right() + 6 * s;
        const double frac = scroll_y / std::max(1.0, total_height - lr.height());
        const double thumb_h = std::max(24.0 * s, lr.height() * (lr.height() / total_height));
        const double thumb_y = lr.top() + frac * (lr.height() - thumb_h);
        p.fillRect(QRectF(track_x, lr.top(), 2.0 * s, lr.height()), WithAlpha(colours.rule, 0.6));
        p.fillRect(QRectF(track_x, thumb_y, 2.5 * s, thumb_h), colours.accent);
    }
    if (embedded) {
        return; // the companion has the foot
    }

    // Footer bar + clickable/controller hints (buttons right-aligned first so notice never overlaps them)
    const double foot_y = c.bottom() - 48 * s;
    p.fillRect(QRectF(c.left() + 20 * s, foot_y, c.width() - 40 * s, 1), colours.rule);
    struct Hint {
        QString label;
        int key;
    };
    QList<Hint> hints;
    hints.append({ChoicePicker::Cap(QStringLiteral("south"), QStringLiteral("ENTER")) + QStringLiteral("  LOOK UP"), Qt::Key_Return});
    hints.append({ChoicePicker::Cap(QStringLiteral("start"), QStringLiteral("R")) + QStringLiteral("  REPLAY"), Qt::Key_R});
    const bool sel_counted = (chosen >= 0 && chosen < entries.size()) && entries[chosen].counted;
    if (new_only) {
        hints.append({ChoicePicker::Cap(QStringLiteral("select"), QStringLiteral("DEL")) + QStringLiteral("  IGNORE WORD"), Qt::Key_Delete});
    } else {
        hints.append({ChoicePicker::Cap(QStringLiteral("north"), QStringLiteral("Y")) + (sel_counted ? QStringLiteral("  UNCOUNT") : QStringLiteral("  COUNT")), Qt::Key_Y});
    }
    if (on_explain) {
        hints.append({ChoicePicker::Cap(QStringLiteral("west"), QStringLiteral("X")) + QStringLiteral("  EXPLAIN"), Qt::Key_X});
    }
    const bool sel_starred = chosen >= 0 && chosen < entries.size() && entries[chosen].starred;
    hints.append({ChoicePicker::Cap(QStringLiteral("l3"), QStringLiteral("S")) + (sel_starred ? QStringLiteral("  UNSTAR") : QStringLiteral("  STAR")), Qt::Key_S});
    const bool sel_marked = chosen >= 0 && chosen < entries.size() && marked.contains(entries[chosen].id);
    hints.append({ChoicePicker::Cap(QStringLiteral("l2"), QStringLiteral("M")) + (sel_marked ? QStringLiteral("  DESELECT") : QStringLiteral("  SELECT")), Qt::Key_M});
    hints.append({ChoicePicker::Cap(QStringLiteral("r2"), QStringLiteral("D")) + QStringLiteral("  ") + card_label, Qt::Key_D});
    hints.append({ChoicePicker::Cap(QStringLiteral("east"), QStringLiteral("ESC")) +
                      (!marked.isEmpty()          ? QStringLiteral("  DESELECT ALL")
                       : searching                ? QStringLiteral("  END SEARCH")
                       : starred_only || new_only ? QStringLiteral("  ALL LINES")
                                                  : QStringLiteral("  CLOSE")),
                  Qt::Key_Escape});
    if (new_only && entries.isEmpty()) {
        hints = {hints.last()}; // only the way back
    } else if (new_only && PopupOpen()) {
        // The buttons are the popup's then.
        hints.clear();
        hints.append({ChoicePicker::Cap(QStringLiteral("west"), QStringLiteral("X")) + QStringLiteral("  ADD CARD"), Qt::Key_X});
        hints.append({ChoicePicker::Cap(QStringLiteral("select"), QStringLiteral("DEL")) + QStringLiteral("  IGNORE WORD"), Qt::Key_Delete});
        hints.append({ChoicePicker::Cap(QStringLiteral("south"), QStringLiteral("ESC")) + QStringLiteral("  CLOSE"), Qt::Key_Backspace});
    }
    p.setFont(meta_font);
    double rx = c.right() - 24 * s;
    for (int i = static_cast<int>(hints.size()) - 1; i >= 0; --i) {
        const double bw = mfm.horizontalAdvance(hints[i].label) + 18 * s;
        const QRectF br(rx - bw, foot_y + 10 * s, bw, 28 * s);
        p.setPen(QPen(colours.rule, 1));
        p.drawRoundedRect(br, 6.0 * s, 6.0 * s);
        p.setPen(colours.txt);
        p.drawText(br, Qt::AlignCenter, hints[i].label);
        btn_hits.append({br, hints[i].key});
        rx -= bw + 10 * s;
    }
    const double left_w = std::max(0.0, rx - (c.left() + 24 * s) - 8 * s);
    if (!notice.isEmpty()) {
        p.setPen(colours.accent);
        p.drawText(QRectF(c.left() + 24 * s, foot_y + 8 * s, left_w, 32 * s),
                   Qt::AlignLeft | Qt::AlignVCenter, mfm.elidedText(notice, Qt::ElideRight, left_w));
    } else if (lookups && lookups->IsOpen()) {
        p.setPen(colours.dim);
        p.drawText(QRectF(c.left() + 24 * s, foot_y + 8 * s, left_w, 32 * s),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   mfm.elidedText(new_only ? Pages(QStringLiteral("NEW WORD")) + QStringLiteral("  ·  ") + ChoicePicker::Cap(QStringLiteral("l2"), QStringLiteral("M")) +
                                                      QStringLiteral(" / ") + ChoicePicker::Cap(QStringLiteral("r2"), QStringLiteral("D")) + QStringLiteral(" TAB")
                                           : QStringLiteral("↑ / ↓ ENTRY  ·  ") + Pages(QStringLiteral("TAB")) + QStringLiteral("  ·  ") +
                                                 ChoicePicker::Cap(QStringLiteral("north"), QStringLiteral("Y")) + QStringLiteral(" CARD  ·  ") +
                                                 ChoicePicker::Cap(QStringLiteral("south"), QStringLiteral("ENTER")) + QStringLiteral(" MORE  ·  ") +
                                                 ChoicePicker::Cap(QStringLiteral("east"), QStringLiteral("ESC")) + QStringLiteral(" CLOSE"), Qt::ElideRight, left_w));
    } else {
        // As many hints as there is room for beside the buttons, each whole.
        QStringList hints{QStringLiteral("↑ / ↓ LINE"), QStringLiteral("← / → WORD"), Pages(QStringLiteral("PAGE"))};
        if (new_only) {
            hints = entries.isEmpty() ? QStringList() : QStringList{Pages(QStringLiteral("NEW WORD")), QStringLiteral("↑ / ↓ LINE")};
        }
        QString hint = hints.join(QStringLiteral("  ·  "));
        while (hints.size() > 1 && mfm.horizontalAdvance(hint) > left_w) {
            hints.removeLast();
            hint = hints.join(QStringLiteral("  ·  "));
        }
        p.setPen(colours.dim);
        p.drawText(QRectF(c.left() + 24 * s, foot_y + 8 * s, left_w, 32 * s),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   hint);
    }
}

void GameBacklogOverlay::mouseMoveEvent(QMouseEvent* event) {
    if (embedded && event->position().y() < ToolsHeight() + 8) {
        update(); // the tools' hover
    }
    const int prev_hover = hover;
    const auto [row, offset] = RowAndCharacterAt(event->position());
    hover = row;
    const double letter = jp_font.pixelSize();
    const bool jumped = QLineF(pointer_at, event->position()).length() > JumpLetters * letter;
    pointer_at = event->position();
    hover_later.stop();
    if (tapped_out && QLineF(*tapped_out, pointer_at).length() > letter) {
        tapped_out.reset();
    }
    // Look up the word under the pointer on hover, matching in-game behavior according to the
    // reader's hover lookup setting: always, with Shift held, or on click only.
    const QString hover_lookup = ReaderUi::ReaderSession::Instance().Settings().HoverLookup();
    // Not while the list is being scrolled, nor for a moment after: the words passing under the
    // pointer are not the ones wanted.
    const bool scrolling = clock.elapsed() - wheel_at < ScrollPause;
    const bool wanted = !scrolling && !tapped_out && (hover_lookup == QStringLiteral("always") ||
                                       (hover_lookup == QStringLiteral("shift") && (event->modifiers() & Qt::ShiftModifier) != 0));
    if (lookups && wanted && hover >= 0 && offset >= 0 && event->buttons() == Qt::NoButton) {
        if (jumped && !embedded) {
            hover_later.start();
        } else {
            HoverLookup(pointer_at);
        }
        lookups->PointerMoved(true);
    } else if (lookups && lookups->IsOpen()) {
        // Keep an open popup visible when moving off text unless auto-close on leave is enabled.
        lookups->PointerMoved(false);
    }
    if (hover != prev_hover) {
        update();
    }
}

std::pair<int, int> GameBacklogOverlay::RowAndCharacterAt(const QPointF& at) const {
    const QRectF lr = ListRect();
    if (lr.contains(at)) {
        const double y = at.y() - lr.top() + scroll_y;
        for (int i = 0; i < row_tops.size(); ++i) {
            if (y >= row_tops[i] && y < row_tops[i] + row_heights[i]) {
                return {i, CharOffsetAt(i, at, lr.top() + row_tops[i] - scroll_y, lr.left() + MetaColWidth(), TextWidth())};
            }
        }
    }
    return {-1, -1};
}

bool GameBacklogOverlay::OnPopupsWord(const QPointF& at) const {
    const auto [row, offset] = RowAndCharacterAt(at);
    return row >= 0 && offset >= 0 && lookups && lookups->IsAbout(entries[row].id, offset);
}

void GameBacklogOverlay::HoverLookup(const QPointF& at) {
    const auto [row, offset] = RowAndCharacterAt(at);
    if (leaving || !lookups || row < 0 || offset < 0 || lookups->IsAbout(entries[row].id, offset)) {
        return;
    }
    words_row = -1;
    word_at = -1;
    LookupAt(row, offset, false);
    by_pointer = true;
}

void GameBacklogOverlay::mousePressEvent(QMouseEvent* event) {
    if (!embedded && (event->button() == Qt::RightButton || event->button() == Qt::BackButton)) {
        Key(Qt::Key_Escape); // back, as on the other windows over a game
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF pt = event->position();
    hover_later.stop();
    pointer_at = pt;
    if (new_only && PopupOpen()) {
        // The buttons below are about the word of the popup.
        const auto on = std::find_if(btn_hits.cbegin(), btn_hits.cend(), [&pt](const BtnHit& b) { return b.rect.contains(pt); });
        if (on != btn_hits.cend() && (on->key == Qt::Key_X || on->key == Qt::Key_Delete)) {
            const int key = on->key; // the buttons are drawn again as it is done
            Key(key);
            return;
        }
    }
    if (!embedded && PopupOpen() && (event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) == 0) {
        // Beside the open popup: the press closes it and does nothing to what lies beneath, a line's
        // words among them. The word it came up for under a resting pointer keeps it, once.
        if (by_pointer && OnPopupsWord(pt)) {
            by_pointer = false;
            return;
        }
        lookups->Close();
        tapped_out = pt;
        update();
        return;
    }
    tapped_out.reset();
    // While the "Clear duplicates" confirmation is active, clicking outside its button cancels it.
    const bool on_clear = std::any_of(btn_hits.cbegin(), btn_hits.cend(), [&pt](const BtnHit& b) {
        return b.key == Qt::Key_Delete && b.rect.contains(pt);
    });
    if (!on_clear && CancelClear()) {
        return;
    }
    if (!Card().contains(pt)) {
        Leave();
        return;
    }
    for (const auto& b : btn_hits) {
        if (b.rect.contains(pt)) {
            if (b.key == CountAllKey) {
                CountAll();
            } else if (b.key == SearchKey) {
                Search({});
            } else if (b.key == DeselectKey) {
                marked.clear();
                update();
            } else {
                Key(b.key);
            }
            return;
        }
    }
    for (const auto& ch : count_hits) {
        if (ch.rect.contains(pt)) {
            chosen = ch.row;
            ToggleCounted(ch.row);
            return;
        }
    }
    const QRectF lr = ListRect();
    for (const auto& star : star_hits) {
        if (star.rect.contains(pt) && lr.contains(pt)) {
            chosen = star.row;
            ToggleStarred(star.row);
            return;
        }
    }
    for (const auto& mh : mark_hits) {
        if (mh.rect.contains(pt) && lr.contains(pt)) {
            if ((event->modifiers() & Qt::ShiftModifier) != 0) {
                Extend(mh.row);
            } else {
                ToggleMark(mh.row);
            }
            return;
        }
    }
    if (lr.contains(pt)) {
        const double y = pt.y() - lr.top() + scroll_y;
        const double text_x = lr.left() + MetaColWidth();
        const double text_w = TextWidth();
        for (int i = 0; i < row_tops.size(); ++i) {
            if (y >= row_tops[i] && y < row_tops[i] + row_heights[i]) {
                const double ry = lr.top() + row_tops[i] - scroll_y;
                const int offset = CharOffsetAt(i, pt, ry, text_x, text_w);
                if ((event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) != 0) {
                    if ((event->modifiers() & Qt::ShiftModifier) != 0) {
                        Extend(i);
                    } else {
                        ToggleMark(i);
                    }
                    chosen = i;
                    words_row = -1;
                    word_at = -1;
                    if (lookups && lookups->IsOpen()) {
                        lookups->Close();
                    }
                    return;
                }
                chosen = i;
                words_row = -1;
                word_at = -1;
                EnsureVisible(chosen);
                if (offset >= 0) {
                    LookupAt(i, offset);
                } else {
                    if (lookups && lookups->IsOpen()) {
                        lookups->Close();
                    }
                    update();
                }
                return;
            }
        }
    }
}

void GameBacklogOverlay::wheelEvent(QWheelEvent* event) {
    if (embedded && (event->modifiers() & Qt::ControlModifier) != 0) {
        event->ignore(); // the window it is part of has Ctrl and the wheel (the text's size)
        return;
    }
    wheel_at = clock.elapsed();
    if (embedded && lookups && lookups->IsOpen()) {
        lookups->Close(); // its word has moved away
    }
    const QRectF lr = ListRect();
    const double max_scroll = std::max(0.0, total_height - lr.height());
    scroll_target = std::clamp(scroll_target - event->angleDelta().y() * 0.6, 0.0, max_scroll);
    update();
    Animate();
}

void GameBacklogOverlay::keyPressEvent(QKeyEvent* event) {
    // Every key stays here while the backlog is open: none reaches the game's screen under it
    // (F11, F5 and F8, F1).
    event->accept();
    KeysInUse(event);
    const int key = event->key();
    if (key == Qt::Key_F && (event->modifiers() & Qt::ControlModifier) != 0) {
        Search({});
        return;
    }
    if ((event->modifiers() & Qt::ShiftModifier) != 0 && (key == Qt::Key_Up || key == Qt::Key_Down) && !PopupOpen()) {
        // The line in hand and the one gone to are selected.
        if (marked.isEmpty()) {
            Extend(chosen);
        }
        Key(key);
        Extend(chosen);
        return;
    }
    Key(key);
}

void GameBacklogOverlay::leaveEvent(QEvent*) {
    hover_later.stop();
    if (hover >= 0) {
        hover = -1;
        update();
    }
    if (lookups && lookups->IsOpen()) {
        lookups->PointerMoved(false);
    }
    if (embedded) {
        update(); // the tools' hover goes
        // Once the pointer is off it and its popup has closed, the list goes back down to the
        // newest line, with the lines that came while it was read.
        QTimer::singleShot(400, this, [this] {
            follow_pending = true;
            Follow(false);
        });
    }
}

void GameBacklogOverlay::resizeEvent(QResizeEvent*) {
    // The rows are laid out again only for a new size: the first resize comes as the overlay is
    // shown, after the constructor read and laid out the lines for this one.
    if (size() != laid_out_for) {
        LayoutRows();
        scroll_target = std::clamp(scroll_target, 0.0, std::max(0.0, total_height - ListRect().height()));
        EnsureVisible(chosen);
        scroll_y = scroll_target;
    }
    if (search != nullptr) {
        PlaceSearch();
    }
    if (choices) {
        choices->Place(Card(), behind);
    }
    update();
}

// ============================================================================
// GameExplainOverlay
// ============================================================================

#ifndef READER_NO_EXPLAIN

GameExplainOverlay* GameExplainOverlay::Open(QWidget* over, const ChoicePicker::Colours& colours,
                                             const ReaderApp::PresentedLine& presented,
                                             std::function<void(const ReaderApp::PresentedLine&)> on_card) {
    auto* overlay = new GameExplainOverlay(over, colours, presented, std::move(on_card));
    overlay->show();
    overlay->raise();
    overlay->setFocus(Qt::PopupFocusReason);
    return overlay;
}

GameExplainOverlay::GameExplainOverlay(QWidget* over, const ChoicePicker::Colours& colours_,
                                       const ReaderApp::PresentedLine& presented_,
                                       std::function<void(const ReaderApp::PresentedLine&)> on_card_)
    : QWidget(over), colours(colours_), presented(presented_), on_card(std::move(on_card_)) {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    jp_font = QFont(QStringLiteral("Zen Kaku Gothic New"), static_cast<int>(std::lround(20 * s)), QFont::Medium);
    jp_font.setFamilies(ReaderUi::Style::JapaneseFamilies());
    jp_font.setPixelSize(std::max(15, static_cast<int>(std::lround(22 * s))));

    body_font = jp_font;
    body_font.setPixelSize(std::max(13, static_cast<int>(std::lround(16 * s))));
    body_font.setWeight(QFont::Normal);

    seg_font = jp_font;
    seg_font.setPixelSize(std::max(14, static_cast<int>(std::lround(18 * s))));
    seg_font.setWeight(QFont::DemiBold);

    meta_font = QFont(QStringLiteral("Chakra Petch"), static_cast<int>(std::lround(11 * s)), QFont::Medium);
    meta_font.setPixelSize(std::max(10, static_cast<int>(std::lround(12 * s))));
    meta_font.setLetterSpacing(QFont::PercentageSpacing, 112);

    setObjectName(QStringLiteral("game-explain-overlay"));
    setGeometry(over->rect());
    setMouseTracking(true);
    setCursor(ReaderUi::Style::PointerCursorOver(over));
    setFocusPolicy(Qt::StrongFocus);
    // The game's own picture is handed by the program (SetGamePicture), as the backlog's.
    frames.setInterval(16);
    connect(&frames, &QTimer::timeout, this, [this] {
        const qint64 t = clock.elapsed();
        if (leaving && t - left_at >= CloseTime) {
            frames.stop();
            const bool had_focus = hasFocus();
            hide();
            if (had_focus) {
                if (QWidget* w = parentWidget()) {
                    w->setFocus();
                }
            }
            deleteLater();
            return;
        }
        if (std::fabs(scroll_y - scroll_target) > 0.5 && !ReaderUi::ReducedMotion()) {
            scroll_y += (scroll_target - scroll_y) * 0.28;
        } else {
            scroll_y = scroll_target;
        }
        if (!notice.isEmpty() && t >= notice_until) {
            notice.clear();
        }
        update();
        if (!leaving && t >= OpenTime && scroll_y == scroll_target && notice.isEmpty()) {
            frames.stop(); // nothing moves until Animate
        }
    });
    clock.start();
    Fetch(false);
    frames.start();
}

void GameExplainOverlay::SetGamePicture(const QImage& frame, const QRectF& where) {
    if (!colours.blur) {
        return; // with Translucent overlays off nothing of it is drawn
    }
    const QPixmap picture = ChoicePicker::GameBackdrop(frame, where, size(), devicePixelRatioF());
    if (!picture.isNull()) {
        behind = picture;
        update();
    }
}

void GameExplainOverlay::Animate() {
    if (!frames.isActive()) {
        frames.start();
    }
}

void GameExplainOverlay::Fetch(bool force) {
    auto& session = ReaderUi::ReaderSession::Instance();
    const QString cache_file = ReaderUi::ReaderSession::DataDirectory() + QStringLiteral("/explanations.json");
    if (!force) {
        if (const auto kept = ReaderApp::Explain::Cache(cache_file).Of(presented.line.text)) {
            answer = *kept;
            has_answer = true;
            asking = false;
            update();
            return;
        }
    }
    asking = true;
    has_answer = false;
    scroll_y = scroll_target = 0;
    update();

    ReaderApp::Explain::Request request;
    request.line = presented.line.text;
    // A line out of the backlog may be of a game that is not running.
    const QString game_id = presented.game.isEmpty() ? session.GameKey() : presented.game;
    request.title = game_id == session.GameKey() ? session.GameTitle() : session.Database().GameTitle(game_id);
    if (presented.backlog_id >= 0 && !game_id.isEmpty()) {
        try {
            const qint64 before = presented.first_backlog_id >= 0 ? presented.first_backlog_id : presented.backlog_id;
            for (const ReaderApp::BacklogEntry& entry : session.Database().RecentLines(game_id, 3, before)) {
                request.before.prepend(entry.line.text);
            }
        } catch (...) {
        }
    }
    ReaderApp::Explain::Setup setup;
    setup.command = session.Settings().ExplainCommand();
    setup.model = session.Settings().ExplainModel();
    const QString service = ReaderUi::ExplainService() ? ReaderUi::ExplainService()() : QString();
    QPointer<GameExplainOverlay> alive(this);
    QThreadPool::globalInstance()->start([alive, request, setup, service, game_id, cache_file] {
        ReaderApp::Explain::Answer res;
        if (!service.isEmpty()) {
            res = ReaderApp::Explain::AskService(service, request, game_id);
        }
        if (service.isEmpty() || !res.error.isEmpty()) {
            const ReaderApp::Explain::Answer here = ReaderApp::Explain::Ask(setup, request);
            if (here.error.isEmpty() || service.isEmpty()) {
                res = here;
            }
        }
        ReaderApp::Explain::Cache(cache_file).Keep(request.line, res);
        // To qApp, which outlives the overlay: `alive` is read on the GUI thread only, where the
        // overlay may have gone meanwhile.
        QMetaObject::invokeMethod(
            qApp,
            [alive, res] {
                if (!alive) {
                    return;
                }
                alive->answer = res;
                alive->asking = false;
                alive->has_answer = true;
                alive->scroll_y = alive->scroll_target = 0;
                alive->update();
            },
            Qt::QueuedConnection);
    });
}

QRectF GameExplainOverlay::Card() const {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    const double w = std::min(width() - 48.0 * s, std::max(680.0 * s, width() * 0.80));
    const double h = std::min(height() - 48.0 * s, std::max(460.0 * s, height() * 0.82));
    return QRectF((width() - w) * 0.5, (height() - h) * 0.5, w, h);
}

QRectF GameExplainOverlay::BodyRect() const {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    const QRectF c = Card();
    const QFontMetricsF jfm(jp_font);
    const double line_h = jfm.boundingRect(QRectF(0, 0, c.width() - 56 * s, 2000), Qt::TextWordWrap | Qt::AlignLeft, presented.line.text).height();
    const double source_bottom = c.top() + 66 * s + (presented.line.speaker.isEmpty() ? 0.0 : 22.0 * s) + std::max(32.0 * s, line_h) + 18.0 * s;
    return QRectF(c.left() + 24 * s, source_bottom, c.width() - 48 * s, std::max(80.0 * s, c.bottom() - 56 * s - source_bottom));
}

void GameExplainOverlay::Notify(const QString& text) {
    notice = text;
    notice_until = clock.elapsed() + 2400;
    update();
    Animate();
}

void GameExplainOverlay::Leave() {
    if (!leaving) {
        leaving = true;
        left_at = clock.elapsed();
        Animate();
    }
}

bool GameExplainOverlay::Key(int key) {
    if (leaving) {
        return true;
    }
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    const QRectF br = BodyRect();
    const double max_scroll = std::max(0.0, content_height - br.height());
    switch (key) {
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
    case Qt::Key_E:
        Leave();
        return true;
    case Qt::Key_Up:
        scroll_target = std::clamp(scroll_target - 56.0 * s, 0.0, max_scroll);
        update();
        Animate();
        return true;
    case Qt::Key_Down:
        scroll_target = std::clamp(scroll_target + 56.0 * s, 0.0, max_scroll);
        update();
        Animate();
        return true;
    case Qt::Key_PageUp:
        scroll_target = std::clamp(scroll_target - br.height() * 0.75, 0.0, max_scroll);
        update();
        Animate();
        return true;
    case Qt::Key_PageDown:
        scroll_target = std::clamp(scroll_target + br.height() * 0.75, 0.0, max_scroll);
        update();
        Animate();
        return true;
    case Qt::Key_X:
    case Qt::Key_R:
        if (!asking) {
            Fetch(true);
        }
        return true;
    case Qt::Key_Y:
    case Qt::Key_D:
        if (has_answer && answer.error.isEmpty() && on_card) {
            on_card(presented);
            Notify(QStringLiteral("Sending card with translation…"));
        }
        return true;
    default:
        return false;
    }
}

void GameExplainOverlay::paintEvent(QPaintEvent*) {
    const double s = colours.scale > 0 ? colours.scale : 1.0;
    const qint64 elapsed = clock.elapsed();
    const double alpha = ReaderUi::ShownNow(leaving, leaving ? 1.0 - EaseOut(static_cast<double>(elapsed - left_at) / CloseTime)
                                                             : EaseOut(static_cast<double>(elapsed) / OpenTime));
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.setOpacity(alpha);
    if (colours.blur && !behind.isNull()) {
        p.drawPixmap(rect(), behind);
    }
    p.fillRect(rect(), QColor(0, 0, 0, colours.blur ? 120 : 155));

    const QRectF c = Card();
    const double rad = 12.0 * s;
    p.setPen(QPen(colours.rule, 1));
    p.setBrush(colours.card);
    p.drawRoundedRect(c.adjusted(0.5, 0.5, -0.5, -0.5), rad, rad);
    p.setBrush(Qt::NoBrush);

    // Header
    p.setFont(colours.title);
    p.setPen(colours.txt);
    p.drawText(QRectF(c.left() + 24 * s, c.top() + 14 * s, c.width() - 48 * s, 34 * s),
               Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("EXPLAIN LINE"));
    p.fillRect(QRectF(c.left() + 20 * s, c.top() + 54 * s, c.width() - 40 * s, 1), colours.rule);

    // Source line band
    double sy = c.top() + 66 * s;
    if (!presented.line.speaker.isEmpty()) {
        p.setFont(meta_font);
        p.setPen(colours.accent);
        p.drawText(QRectF(c.left() + 24 * s, sy, c.width() - 48 * s, 20 * s), Qt::AlignLeft | Qt::AlignTop, presented.line.speaker);
        sy += 22 * s;
    }
    p.setFont(jp_font);
    p.setPen(colours.txt);
    const QRectF line_br = QFontMetricsF(jp_font).boundingRect(QRectF(0, 0, c.width() - 56 * s, 2000), Qt::TextWordWrap | Qt::AlignLeft, presented.line.text);
    p.drawText(QRectF(c.left() + 24 * s, sy, c.width() - 56 * s, line_br.height() + 8 * s),
               Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, presented.line.text);

    const QRectF br = BodyRect();
    p.fillRect(QRectF(c.left() + 20 * s, br.top() - 10 * s, c.width() - 40 * s, 1), colours.rule);

    // Scrollable explanation body
    p.save();
    p.setClipRect(br);
    double y = 0;
    const double w = br.width() - 12 * s;
    if (asking) {
        p.setFont(body_font);
        p.setPen(colours.dim);
        p.drawText(br, Qt::AlignCenter, QStringLiteral("Asking…"));
        content_height = br.height();
    } else if (!answer.error.isEmpty()) {
        p.setFont(body_font);
        p.setPen(colours.accent);
        p.drawText(QRectF(br.left(), br.top() + 8 * s, w, br.height()), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, answer.error);
        content_height = br.height();
    } else if (has_answer) {
        const QFontMetricsF bfm(body_font);
        const QFontMetricsF sfm(seg_font);
        const QFontMetricsF mfm(meta_font);

        if (!answer.translation.isEmpty()) {
            p.setFont(meta_font);
            p.setPen(colours.accent);
            p.drawText(QRectF(br.left(), br.top() + y - scroll_y, w, 18 * s), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("TRANSLATION"));
            y += 22 * s;
            p.setFont(jp_font);
            p.setPen(colours.txt);
            const double th = QFontMetricsF(jp_font).boundingRect(QRectF(0, 0, w, 2000), Qt::TextWordWrap | Qt::AlignLeft, answer.translation).height();
            p.drawText(QRectF(br.left(), br.top() + y - scroll_y, w, th + 6 * s), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, answer.translation);
            y += th + 20 * s;
        }

        if (!answer.segments.isEmpty()) {
            p.setFont(meta_font);
            p.setPen(colours.accent);
            p.drawText(QRectF(br.left(), br.top() + y - scroll_y, w, 18 * s), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("BREAKDOWN"));
            y += 24 * s;
            for (const auto& seg : answer.segments) {
                const QString head_str = seg.reading.isEmpty() || seg.reading == seg.text
                                             ? seg.text
                                             : QStringLiteral("%1  (%2)").arg(seg.text, seg.reading);
                const double head_h = sfm.boundingRect(QRectF(0, 0, w - 16 * s, 2000), Qt::TextWordWrap | Qt::AlignLeft, head_str).height();
                const double gloss_h = seg.gloss.isEmpty() ? 0.0 : bfm.boundingRect(QRectF(0, 0, w - 16 * s, 2000), Qt::TextWordWrap | Qt::AlignLeft, seg.gloss).height();
                const QString gram_str = seg.grammar.join(QStringLiteral("  ·  "));
                const double gram_h = gram_str.isEmpty() ? 0.0 : mfm.boundingRect(QRectF(0, 0, w - 16 * s, 2000), Qt::TextWordWrap | Qt::AlignLeft, gram_str).height();
                const double box_h = 12 * s + head_h + (gloss_h > 0 ? gloss_h + 4 * s : 0) + (gram_h > 0 ? gram_h + 6 * s : 0) + 10 * s;

                const double draw_y = br.top() + y - scroll_y;
                if (draw_y + box_h >= br.top() && draw_y <= br.bottom()) {
                    p.fillRect(QRectF(br.left(), draw_y, w, box_h), WithAlpha(colours.txt, 0.04));
                    p.fillRect(QRectF(br.left(), draw_y, 2.5 * s, box_h), WithAlpha(colours.accent, 0.7));
                    double iy = draw_y + 8 * s;
                    p.setFont(seg_font);
                    p.setPen(colours.txt);
                    p.drawText(QRectF(br.left() + 12 * s, iy, w - 16 * s, head_h + 4 * s), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, head_str);
                    iy += head_h + 4 * s;
                    if (!seg.gloss.isEmpty()) {
                        p.setFont(body_font);
                        p.setPen(WithAlpha(colours.txt, 0.85));
                        p.drawText(QRectF(br.left() + 12 * s, iy, w - 16 * s, gloss_h + 4 * s), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, seg.gloss);
                        iy += gloss_h + 6 * s;
                    }
                    if (!gram_str.isEmpty()) {
                        p.setFont(meta_font);
                        p.setPen(colours.dim);
                        p.drawText(QRectF(br.left() + 12 * s, iy, w - 16 * s, gram_h + 4 * s), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, gram_str);
                    }
                }
                y += box_h + 8 * s;
            }
            y += 8 * s;
        }

        if (!answer.note.isEmpty()) {
            p.setFont(meta_font);
            p.setPen(colours.accent);
            p.drawText(QRectF(br.left(), br.top() + y - scroll_y, w, 18 * s), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("NOTE"));
            y += 22 * s;
            p.setFont(body_font);
            p.setPen(WithAlpha(colours.txt, 0.88));
            const double nh = bfm.boundingRect(QRectF(0, 0, w, 2000), Qt::TextWordWrap | Qt::AlignLeft, answer.note).height();
            p.drawText(QRectF(br.left(), br.top() + y - scroll_y, w, nh + 6 * s), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, answer.note);
            y += nh + 16 * s;
        }
        content_height = y;
    }
    p.restore();

    if (content_height > br.height() + 1) {
        const double track_x = br.right() + 6 * s;
        const double frac = scroll_y / std::max(1.0, content_height - br.height());
        const double thumb_h = std::max(24.0 * s, br.height() * (br.height() / content_height));
        const double thumb_y = br.top() + frac * (br.height() - thumb_h);
        p.fillRect(QRectF(track_x, br.top(), 2.0 * s, br.height()), WithAlpha(colours.rule, 0.6));
        p.fillRect(QRectF(track_x, thumb_y, 2.5 * s, thumb_h), colours.accent);
    }

    // Footer (buttons right-aligned first so notice never overlaps them)
    const double foot_y = c.bottom() - 48 * s;
    p.fillRect(QRectF(c.left() + 20 * s, foot_y, c.width() - 40 * s, 1), colours.rule);
    btn_hits.clear();
    struct Hint {
        QString label;
        int key;
    };
    QList<Hint> hints;
    if (!asking) {
        hints.append({ChoicePicker::Cap(QStringLiteral("west"), QStringLiteral("R")) + QStringLiteral("  ASK AGAIN"), Qt::Key_X});
    }
    if (has_answer && answer.error.isEmpty() && on_card) {
        hints.append({ChoicePicker::Cap(QStringLiteral("north"), QStringLiteral("D")) + QStringLiteral("  ADD CARD"), Qt::Key_Y});
    }
    hints.append({ChoicePicker::Cap(QStringLiteral("east"), QStringLiteral("ESC")) + QStringLiteral("  CLOSE"), Qt::Key_Escape});
    p.setFont(meta_font);
    const QFontMetricsF mfm(meta_font);
    double rx = c.right() - 24 * s;
    for (int i = static_cast<int>(hints.size()) - 1; i >= 0; --i) {
        const double bw = mfm.horizontalAdvance(hints[i].label) + 18 * s;
        const QRectF br_hit(rx - bw, foot_y + 10 * s, bw, 28 * s);
        p.setPen(QPen(colours.rule, 1));
        p.drawRoundedRect(br_hit, 6.0 * s, 6.0 * s);
        p.setPen(colours.txt);
        p.drawText(br_hit, Qt::AlignCenter, hints[i].label);
        btn_hits.append({br_hit, hints[i].key});
        rx -= bw + 10 * s;
    }
    const double left_w = std::max(0.0, rx - (c.left() + 24 * s) - 8 * s);
    if (!notice.isEmpty()) {
        p.setPen(colours.accent);
        p.drawText(QRectF(c.left() + 24 * s, foot_y + 8 * s, left_w, 32 * s),
                   Qt::AlignLeft | Qt::AlignVCenter, mfm.elidedText(notice, Qt::ElideRight, left_w));
    } else {
        p.setPen(colours.dim);
        p.drawText(QRectF(c.left() + 24 * s, foot_y + 8 * s, left_w, 32 * s),
                   Qt::AlignLeft | Qt::AlignVCenter, mfm.elidedText(QStringLiteral("↑ / ↓ SCROLL  ·  ") + Pages(QStringLiteral("PAGE")), Qt::ElideRight, left_w));
    }
}

void GameExplainOverlay::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::RightButton || event->button() == Qt::BackButton) {
        Leave();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF pt = event->position();
    if (!Card().contains(pt)) {
        Leave();
        return;
    }
    for (const auto& b : btn_hits) {
        if (b.rect.contains(pt)) {
            Key(b.key);
            return;
        }
    }
}

void GameExplainOverlay::wheelEvent(QWheelEvent* event) {
    const QRectF br = BodyRect();
    const double max_scroll = std::max(0.0, content_height - br.height());
    scroll_target = std::clamp(scroll_target - event->angleDelta().y() * 0.6, 0.0, max_scroll);
    update();
    Animate();
}

void GameExplainOverlay::keyPressEvent(QKeyEvent* event) {
    // Every key stays here while Explain Line is open, as in the backlog.
    KeysInUse(event);
    Key(event->key());
    event->accept();
}

void GameExplainOverlay::resizeEvent(QResizeEvent*) {
    update();
}

#endif // READER_NO_EXPLAIN

} // namespace Home
