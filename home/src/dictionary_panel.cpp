// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QFileInfo>
#include <QClipboard>
#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include "dictionary_setup.h"
#include "library.h"
#include <algorithm>
#include <cmath>
#include <QGuiApplication>
#include <QHash>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QVariant>
#include <QWheelEvent>
#include "dictionary_panel.h"
#include "paint_util.h"
#include "panel_paint.h"
#include "reader/qt/reduced_motion.h"

namespace Home {
namespace {

// The panel's own measures, in the sheet's units (the page is 1280×720; the panel's place on it
// is HomeWindow's, some 800×548). They grow with the menus' text.
double ToolbarTall() { return U(30); }
double ButtonTall() { return std::round(U(24)); }
double RowTall() { return std::round(U(25)); }
double FootTall() { return U(54); }
constexpr double Bar = 10; ///< The scroll bar's room at the right
double CheckWide() { return U(26); }
double PlaceRight() { return U(62); }
double TitleLeft() { return U(74); }
double SwitchEdge() { return U(40); } ///< From the right: where a row's switch begins to take clicks

QString Count(qint64 n) {
    return n <= 0 ? QString() : QLocale(QLocale::English).toString(n);
}

} // namespace

DictionaryPanel::DictionaryPanel(QWidget* parent, DictionaryShelf* shelf_) : QWidget(parent), shelf(shelf_) {
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus); // the page keeps the keys and hands them on (Key)
    search = new QLineEdit(this);
    search->setPlaceholderText(QStringLiteral("Search dictionaries"));
    search->setClearButtonEnabled(true);
    search->setFrame(false);
    search->installEventFilter(this);
    kind_menu.take = [this](const QString& name) { ChooseKind(name); };
    cards_menu.take = [this](const QString& key) {
        cards = key;
        first = 0;
        Filter();
        update();
    };
    kind_menu.sound = cards_menu.sound = [this](int which) { Play(which); };
    connect(search, &QLineEdit::textChanged, this, [this] {
        first = 0;
        Filter();
        update();
    });
    shelf->ask_replace = [this](const QList<DictionaryReplace>& found, ReplaceAnswer take) {
        AskReplace(found, std::move(take));
    };
    drag_tick.setInterval(15);
    connect(&drag_tick, &QTimer::timeout, this, [this] { DragStep(); });
    Reload();
}

void DictionaryPanel::SortBy(SortColumn column) {
    sort_down = column == sort_by && column != ByPlace ? !sort_down : column == ByEntries || column == ByPictures;
    sort_by = column;
    Filter();
    Play(0);
    update();
}

void DictionaryPanel::BeginDrag() {
    // The marked rows with the one pressed (never a names dictionary), else that one alone.
    drag_ids.clear();
    if (marked.contains(press_id)) {
        for (int i : shown) {
            if (marked.contains(all[i].id) && !all[i].names) {
                drag_ids.append(all[i].id);
            }
        }
    }
    if (drag_ids.isEmpty()) {
        drag_ids.append(press_id);
    }
    drag_rest.clear();
    slide.clear();
    rest_gap = -1;
    for (int i = 0; i < shown.size(); ++i) {
        const qint64 id = all[shown[i]].id;
        slide.insert(id, i); // from where each row was drawn, so that the others slide to theirs
        if (!drag_ids.contains(id)) {
            drag_rest.append(id);
        } else if (rest_gap < 0) {
            rest_gap = static_cast<int>(drag_rest.size()); // the gap opens where the first row taken was
        }
    }
    const int row = RowAt(press_at.y());
    drag_grab = row >= 0 ? press_at.y() - (ListTop() + (row - first) * RowTall()) : RowTall() / 2;
    dragging = true;
    scroll_carry = 0;
    drag_last = QDateTime::currentMSecsSinceEpoch();
    drag_tick.start();
    setCursor(Qt::ClosedHandCursor);
    if (say) {
        say(drag_ids.size() == 1 ? QStringLiteral("Drop to reorder · Esc cancels")
                                 : QStringLiteral("Moving %1 dictionaries · Esc cancels").arg(drag_ids.size()));
    }
}

void DictionaryPanel::DragStep() {
    if (!dragging) {
        drag_tick.stop();
        return;
    }
    // By the clock, never by the ticks: the same speeds on any machine.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const double dt = std::clamp((now - drag_last) / 1000.0, 0.0, 0.1);
    drag_last = now;
    // Held within a row of either end, or past it, the list scrolls: faster the further in.
    const double top = ListTop(), bottom = ListTop() + Rows() * RowTall();
    double speed = 0;
    if (drag_y < top + RowTall()) {
        speed = -(6 + 30 * std::min(1.5, (top + RowTall() - drag_y) / RowTall()));
    } else if (drag_y > bottom - RowTall()) {
        speed = 6 + 30 * std::min(1.5, (drag_y - (bottom - RowTall())) / RowTall());
    }
    const int most = std::max(0, DragSlots() - Rows());
    if (speed == 0 || (speed < 0 && first == 0) || (speed > 0 && first >= most)) {
        scroll_carry = 0;
    } else {
        scroll_carry += speed * dt;
        while (scroll_carry <= -1 && first > 0) {
            --first;
            scroll_carry += 1;
        }
        while (scroll_carry >= 1 && first < most) {
            ++first;
            scroll_carry -= 1;
        }
    }
    // The slot under the middle of the row carried is where the gap is.
    const double middle = drag_y - drag_grab + RowTall() / 2;
    rest_gap = std::clamp(first + static_cast<int>(std::floor((middle - top) / RowTall())), 0, static_cast<int>(drag_rest.size()));
    // The others ease to their places, a gap's height apart around it.
    const double ease = ReaderUi::ReducedMotion() ? 1 : 1 - std::exp(-dt / 0.05);
    for (int k = 0; k < drag_rest.size(); ++k) {
        const double want = k + (k >= rest_gap ? 1 : 0);
        double& at = slide[drag_rest[k]];
        at += (want - at) * ease;
        if (std::abs(want - at) < 0.002) {
            at = want;
        }
    }
    update();
}

void DictionaryPanel::EndDrag(bool drop) {
    drag_tick.stop();
    const bool was = dragging;
    dragging = false;
    if (was && say) {
        say({}); // how to drop is over with the drag
    }
    if (was && drop && rest_gap >= 0) {
        // Before the row that the gap is above, or after the last one.
        int gap = static_cast<int>(shown.size());
        if (rest_gap < drag_rest.size()) {
            for (int i = 0; i < shown.size(); ++i) {
                gap = all[shown[i]].id == drag_rest[rest_gap] ? i : gap;
            }
        }
        DropAt(drag_ids, gap);
    } else if (was) {
        Play(2);
    }
    first = std::clamp(first, 0, std::max(0, static_cast<int>(shown.size()) - Rows()));
    drag_ids.clear();
    drag_rest.clear();
    slide.clear();
    rest_gap = -1;
    drop_gap = -1;
    press_id = -1;
    drag_said = false;
    unsetCursor();
    update();
}

void DictionaryPanel::SetStyle(const Style& style_) {
    style = style_;
    style.mono = GrownFont(style.mono, 10.5, 0.12);
    style.head = GrownFont(style.head, 9, 0.14);
    QFont font = style.row;
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(style.row.pixelSize() * style.scale))));
    search->setFont(font);
    search->setStyleSheet(QStringLiteral("QLineEdit { background: %1; color: %2; border: 1px solid %3; padding: 0 %4px; "
                                         "selection-background-color: %5; selection-color: %6; }")
                              .arg(style.raised.alpha() > 0 ? style.raised.name(QColor::HexArgb) : style.ground.name(QColor::HexArgb),
                                   style.ink.name(), style.rule.name(), QString::number(std::lround(8 * style.scale)),
                                   style.accent.name(), style.ground.name()));
    QPalette palette = search->palette();
    palette.setColor(QPalette::PlaceholderText, style.muted);
    search->setPalette(palette);
    PlaceSearch();
    update();
}

void DictionaryPanel::SetActive(bool on) {
    if (active != on) {
        active = on;
        update();
    }
}

double DictionaryPanel::Width() const {
    return width() / std::max(0.01, style.scale);
}

double DictionaryPanel::Height() const {
    return height() / std::max(0.01, style.scale);
}

void DictionaryPanel::resizeEvent(QResizeEvent*) {
    PlaceSearch();
}

void DictionaryPanel::hideEvent(QHideEvent* event) {
    kind_menu.Close();
    cards_menu.Close();
    if (dragging) {
        EndDrag(false);
    }
    if (moving) {
        EndMove(true);
    }
    if (!event->spontaneous()) {
        // The page is left: what was new has been seen, and its changes are not undone any more.
        history.Clear();
        if (!shelf->Work().busy) {
            arrived.clear();
        }
    }
}

namespace {
const QString UpdatesWord = QStringLiteral("CHECK FOR UPDATES"), UpdatesShort = QStringLiteral("UPDATES");
const QString RecommendedWord = QStringLiteral("RECOMMENDED…");
const QString FasterWord = QStringLiteral("FASTER IMPORTS"), AdvancedWord = QStringLiteral("ADVANCED");
const QString ImportWord = QStringLiteral("IMPORT…"), SetupWord = QStringLiteral("SETUP…");

bool Offered(DictionaryShelf* shelf) {
    const QList<RecommendedEntry> list = shelf->Recommended();
    return std::any_of(list.cbegin(), list.cend(), [](const RecommendedEntry& one) { return one.chosen; });
}
} // namespace

void DictionaryPanel::PlaceSearch() {
    const double s = style.scale;
    // Leave room for the right-aligned toolbar buttons so the search box never overlaps them.
    double wide = 320.0;
    if (shelf != nullptr && width() > 0) {
        const QFontMetricsF fm(style.mono);
        const QFontMetricsF small(style.mono_small);
        const auto button = [&](const QString& text) { return fm.horizontalAdvance(text) + U(20); };
        const auto toggle = [&](const QString& text) { return small.horizontalAdvance(text) + U(36); };
        const bool recommended = Offered(shelf);
        const auto with = [&](bool short_words, bool switches) {
            return button(ImportWord) + 8 + button(SetupWord) + 14 + (switches ? toggle(FasterWord) + 14 + toggle(AdvancedWord) + 14 : 0) +
                   (recommended ? button(RecommendedWord) + 8 : 0) + button(short_words ? UpdatesShort : UpdatesWord);
        };
        const double room = Width() - Bar - 16.0;
        // Short words where the full ones leave the search too little room, then the switches on
        // a line of their own.
        tight = room - with(false, true) < 170.0;
        wrapped = tight && room - with(true, true) < 140.0;
        if (wrapped) {
            tight = room - with(false, false) < U(170.0);
        }
        wide = std::clamp(room - with(tight, !wrapped), 0.0, U(320.0));
    }
    search->setVisible(wide >= 60.0);
    search->setGeometry(QRectF(0, 0, wide * s, ToolbarTall() * s).toRect());
}

DictionaryPanel::Kind DictionaryPanel::KindOf(const DictionaryEntry& entry) {
    // A guess from what a dictionary says of itself: Yomitan's index has no kind.
    if (entry.names) {
        return Names;
    }
    const QString said = entry.title + QLatin1Char(' ') + entry.description;
    static const QRegularExpression grammar(QStringLiteral("grammar|文法|文型|dojg|表現文型"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression pitch(QStringLiteral("pitch|accent|アクセント|高低"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kanji(QStringLiteral("kanji|漢字"), QRegularExpression::CaseInsensitiveOption);
    if (entry.terms == 0 && entry.metas > 0) {
        // Its rows say what they are; the words are only a guess for a dictionary read without
        // the engine, or one whose rows are neither.
        if (entry.meta_mode == QStringLiteral("pitch")) {
            return Pitch;
        }
        if (entry.meta_mode == QStringLiteral("freq")) {
            return Frequency;
        }
        return !entry.frequency_mode.isEmpty() || !pitch.match(said).hasMatch() ? Frequency : Pitch;
    }
    if (entry.terms == 0 && entry.metas == 0) {
        return Kanji; // characters only (its kanji banks)
    }
    // Resolve term dictionary kind from the explicit override, falling back to title heuristics.
    if (entry.kind == QStringLiteral("word")) {
        return Words;
    }
    if (entry.kind == QStringLiteral("grammar")) {
        return Grammar;
    }
    if (entry.kind == QStringLiteral("kanji")) {
        return Kanji;
    }
    if (entry.kind == QStringLiteral("name")) {
        return Names;
    }
    if (grammar.match(said).hasMatch()) {
        return Grammar;
    }
    if (kanji.match(entry.title).hasMatch() && entry.terms < 20000) {
        return Kanji;
    }
    return Words;
}

QString DictionaryPanel::KindName(Kind kind) {
    static const char* const names[] = {"Words", "Grammar", "Kanji", "Frequency", "Pitch", "Names"};
    return QString::fromLatin1(names[kind]);
}

void DictionaryPanel::Reload() {
    QSet<qint64> prev_order_set;
    for (const DictionaryEntry& entry : all) {
        if (!entry.names) {
            prev_order_set.insert(entry.id);
        }
    }
    all = shelf->List();
    kinds.clear();
    places.clear();
    QSet<qint64> present, next_order_set;
    int place = 0;
    for (const DictionaryEntry& entry : all) {
        kinds.insert(entry.id, KindOf(entry));
        if (!entry.names) {
            places.insert(entry.id, ++place);
            next_order_set.insert(entry.id);
        }
        present.insert(entry.id);
    }
    if (prev_order_set != next_order_set) {
        if (moving) {
            moving = false;
            moving_ids.clear();
            moving_from.clear();
        }
    }
    marked.intersect(present);
    if (!present.contains(current)) {
        current = -1;
    }
    // An import: what was there when it began; each dictionary since then is NEW, the newest in
    // hand and in sight, until the next one or until the page is left.
    const DictionaryWork work = shelf->Work();
    qint64 newest = -1;
    if (work.busy && !importing) {
        importing = true;
        before_import = present;
        if (!work.checking && !work.doing.startsWith(QStringLiteral("Deleting"))) {
            arrived.clear();
        }
    } else if (importing) {
        for (const DictionaryEntry& entry : all) {
            if (!before_import.contains(entry.id) && !arrived.contains(entry.id)) {
                arrived.insert(entry.id);
                newest = entry.id;
            }
        }
        if (!work.busy) {
            importing = false;
            before_import.clear();
        }
    }
    arrived.intersect(present);
    Filter();
    if (newest >= 0 && !moving && marked.isEmpty()) {
        current = newest;
        Keep();
    }
    if (moving) {
        Keep(); // the rows being moved stay in sight as they go
    }
    PlaceSearch();
    update();
}

void DictionaryPanel::Filter() {
    shown.clear();
    const QString wanted = search->text().trimmed();
    for (int i = 0; i < all.size(); ++i) {
        const DictionaryEntry& entry = all[i];
        const Kind its = kinds.value(entry.id);
        if (kind < 0 ? entry.names : its != kind) {
            continue; // a game's names dictionaries only where asked for: Furoshiki keeps them itself
        }
        if ((state == OnOnly && !entry.enabled) || (state == OffOnly && entry.enabled)) {
            continue;
        }
        if (!cards.isEmpty() && entry.category != cards) {
            continue;
        }
        if (!wanted.isEmpty()) {
            const QString said = entry.title + QLatin1Char(' ') + entry.author + QLatin1Char(' ') + entry.revision + QLatin1Char(' ') +
                                 entry.description + QLatin1Char(' ') + KindName(its);
            bool all_words = true;
            for (const QString& word : wanted.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                all_words = all_words && said.contains(word, Qt::CaseInsensitive);
            }
            if (!all_words) {
                continue;
            }
        }
        shown.append(i);
    }
    if (sort_by != ByPlace) {
        const auto key = [this](const DictionaryEntry& entry) -> QVariant {
            switch (sort_by) {
            case ByTitle: return entry.title.toLower();
            case ByKind: return static_cast<int>(kinds.value(entry.id));
            case ByCards: return entry.category;
            case ByFold: return entry.fold;
            case ByEntries: return entry.terms + entry.metas + entry.kanji;
            case ByPictures: return entry.media;
            case ByOn: return entry.enabled ? 0 : 1;
            default: return {};
            }
        };
        std::stable_sort(shown.begin(), shown.end(), [this, &key](int a, int b) {
            const QVariant x = key(all[a]), y = key(all[b]);
            const int order = QVariant::compare(x, y) == QPartialOrdering::Less ? -1 : QVariant::compare(x, y) == QPartialOrdering::Greater ? 1 : 0;
            return sort_down ? order > 0 : order < 0;
        });
    }
    bool still = false;
    for (int i : shown) {
        still = still || all[i].id == current;
    }
    if (!still) {
        current = shown.isEmpty() ? -1 : all[shown.first()].id;
    }
    first = std::clamp(first, 0, std::max(0, static_cast<int>(shown.size()) - Rows()));
}

const DictionaryEntry* DictionaryPanel::EntryOf(qint64 id) const {
    for (const DictionaryEntry& entry : all) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

QList<qint64> DictionaryPanel::Target() const {
    // Return marked rows in list order, or the focused row if none are marked.
    QList<qint64> out;
    for (const DictionaryEntry& entry : all) {
        if (marked.contains(entry.id)) {
            out.append(entry.id);
        }
    }
    if (out.isEmpty() && current >= 0) {
        out.append(current);
    }
    return out;
}

QList<qint64> DictionaryPanel::Order() const {
    QList<qint64> out;
    for (const DictionaryEntry& entry : all) {
        if (!entry.names) {
            out.append(entry.id);
        }
    }
    return out;
}

int DictionaryPanel::Rows() const {
    return std::max(1, static_cast<int>((Height() - FootTall() - ListTop()) / RowTall()));
}

int DictionaryPanel::RowAt(double y) const {
    if (y < ListTop()) {
        return -1;
    }
    const int row = first + static_cast<int>((y - ListTop()) / RowTall());
    return row < shown.size() && row < first + Rows() ? row : -1;
}

QPointF DictionaryPanel::Sheet(const QPointF& at) const {
    return at / std::max(0.01, style.scale);
}

void DictionaryPanel::Play(int which) const {
    if (sound) {
        sound(which);
    }
}

bool DictionaryPanel::Empty() const {
    return kind < 0 && !shelf->Work().busy && shelf->Problems().isEmpty() &&
           std::all_of(all.cbegin(), all.cend(), [](const DictionaryEntry& entry) { return entry.names; });
}

double DictionaryPanel::Banner() const {
    return shelf->Work().busy || !shelf->Problems().isEmpty() ? U(60) : 0;
}

double DictionaryPanel::ChipsTop() const {
    return ToolbarTall() + 16;
}

double DictionaryPanel::HeadTop() const {
    return ChipsTop() + U(wrapped ? 60 : 32) + Banner();
}

double DictionaryPanel::ListTop() const {
    return HeadTop() + U(18);
}

void DictionaryPanel::Keep() {
    int at = -1;
    for (int i = 0; i < shown.size(); ++i) {
        at = all[shown[i]].id == current ? i : at;
    }
    if (at >= 0) {
        first = std::clamp(first, at - Rows() + 1, at);
    }
    first = std::clamp(first, 0, std::max(0, static_cast<int>(shown.size()) - Rows()));
}

void DictionaryPanel::SetCurrent(int index, bool extend) {
    if (shown.isEmpty()) {
        return;
    }
    index = std::clamp(index, 0, static_cast<int>(shown.size()) - 1);
    const qint64 id = all[shown[index]].id;
    if (extend) {
        // From where the range began to here, marked (as Shift does in a list on a computer).
        int from = index;
        for (int i = 0; i < shown.size(); ++i) {
            from = all[shown[i]].id == (anchor >= 0 ? anchor : current) ? i : from;
        }
        for (int i = std::min(from, index); i <= std::max(from, index); ++i) {
            marked.insert(all[shown[i]].id);
        }
    } else {
        anchor = id;
    }
    current = id;
    Keep();
    update();
}

void DictionaryPanel::ToggleMark(qint64 id) {
    if (!marked.remove(id)) {
        marked.insert(id);
    }
    anchor = id;
    update();
}

void DictionaryPanel::MarkAll(bool on) {
    if (on) {
        for (int i : shown) {
            marked.insert(all[i].id);
        }
    } else {
        marked.clear();
    }
    update();
}

void DictionaryPanel::Switch(const QList<qint64>& ids, bool on) {
    if (ids.isEmpty() || shelf->Work().busy) {
        Play(3);
        return;
    }
    Play(0);
    shelf->SetEnabled(ids, on);
}

void DictionaryPanel::Move(const QList<qint64>& ids, int how, int steps) {
    if (shelf->Work().busy) {
        Play(3);
        return;
    }
    QList<qint64> order = Order();
    const QSet<qint64> chosen(ids.begin(), ids.end());
    if (how == -2 || how == 2) {
        QList<qint64> them, rest;
        for (qint64 id : order) {
            (chosen.contains(id) ? them : rest).append(id);
        }
        order = how == -2 ? them + rest : rest + them;
    } else if (how == -1) {
        for (int s = 0; s < std::max(1, steps); ++s) {
            for (int i = 1; i < order.size(); ++i) {
                if (chosen.contains(order[i]) && !chosen.contains(order[i - 1])) {
                    order.swapItemsAt(i, i - 1);
                }
            }
        }
    } else {
        for (int s = 0; s < std::max(1, steps); ++s) {
            for (int i = static_cast<int>(order.size()) - 2; i >= 0; --i) {
                if (chosen.contains(order[i]) && !chosen.contains(order[i + 1])) {
                    order.swapItemsAt(i, i + 1);
                }
            }
        }
    }
    if (order == Order()) {
        Play(3);
        return;
    }
    Play(0);
    if (moving) {
        shelf->Reorder(order); // a step of a move: the move as a whole is undone (EndMove)
    } else {
        Reordered(order);
    }
}

void DictionaryPanel::Reordered(const QList<qint64>& order) {
    if (shelf->Work().busy) {
        return;
    }
    history.Changed(Order(), order);
    shelf->Reorder(order);
}

void DictionaryPanel::Undo() {
    const std::optional<QList<qint64>> before = shelf->Work().busy ? std::nullopt : history.Undo(Order());
    Play(before ? 2 : 3);
    if (before) {
        shelf->Reorder(*before);
    }
}

void DictionaryPanel::Redo() {
    const std::optional<QList<qint64>> after = shelf->Work().busy ? std::nullopt : history.Redo(Order());
    Play(after ? 1 : 3);
    if (after) {
        shelf->Reorder(*after);
    }
}

void DictionaryPanel::BeginMove() {
    if (shelf->Work().busy) {
        Play(3);
        return;
    }
    if (sort_by != ByPlace) {
        // Rows move in the order a lookup goes in.
        sort_by = ByPlace;
        Filter();
    }
    // Move marked rows (or the focused row), excluding managed names dictionaries.
    moving_ids.clear();
    for (qint64 id : Target()) {
        if (const DictionaryEntry* entry = EntryOf(id); entry != nullptr && !entry->names) {
            moving_ids.append(id);
        }
    }
    if (moving_ids.isEmpty()) {
        Play(3);
        return;
    }
    moving = true;
    moving_from = Order();
    if (!moving_ids.contains(current)) {
        current = moving_ids.first();
    }
    Keep();
    Play(1);
    update();
}

void DictionaryPanel::EndMove(bool keep) {
    if (!moving) {
        return;
    }
    moving = false;
    if (!keep) {
        shelf->Reorder(moving_from);
        Play(2);
    } else {
        history.Changed(moving_from, Order());
        Play(1);
    }
    update();
}

bool DictionaryPanel::MoveKey(int key) {
    // While moving, the keys move the rows, live; Enter sets them down, Esc cancels.
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
        Move(moving_ids, key == Qt::Key_Up ? -1 : 1);
        break;
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
    case Qt::Key_Q:
    case Qt::Key_E:
        Move(moving_ids, key == Qt::Key_PageUp || key == Qt::Key_Q ? -1 : 1, 10);
        break;
    case Qt::Key_Home:
    case Qt::Key_End:
        Move(moving_ids, key == Qt::Key_Home ? -2 : 2);
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
    case Qt::Key_M:
        EndMove(true);
        break;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        EndMove(false);
        break;
    default:
        break;
    }
    return true;
}

void DictionaryPanel::SortByKind() {
    // Words, grammar, kanji, pitch, frequency: each type's own order kept.
    if (!ask || shelf->Work().busy) {
        return;
    }
    ask(QStringLiteral("SORT BY POPUP CATEGORY"),
        {QStringLiteral("Words, grammar, kanji, pitch, frequency"), QStringLiteral("Words, grammar, frequency, pitch, kanji"), QStringLiteral("Cancel")}, -1,
        [this](int index) {
            if (index < 0 || index > 1) {
                return;
            }
            static const int first_rank[KindCount] = {0, 1, 2, 4, 3, 9};  // Words, Grammar, Kanji, Frequency, Pitch, Names
            static const int second_rank[KindCount] = {0, 1, 4, 2, 3, 9};
            const int* rank = index == 0 ? first_rank : second_rank;
            QList<qint64> order = Order();
            std::stable_sort(order.begin(), order.end(), [this, rank](qint64 a, qint64 b) { return rank[kinds.value(a)] < rank[kinds.value(b)]; });
            if (order == Order()) {
                if (say) {
                    say(QStringLiteral("Dictionaries are already in that order"));
                }
                return;
            }
            Reordered(order);
            if (say) {
                say(QStringLiteral("Sorted by popup category · Press Ctrl+Z to undo"));
            }
        });
}

void DictionaryPanel::DropAt(const QList<qint64>& ids, int gap) {
    if (shelf->Work().busy) {
        return;
    }
    // The rows dragged go before the row shown at `gap` (after the last visible row at its end).
    const qint64 before = gap >= 0 && gap < shown.size() ? all[shown[gap]].id : -1;
    const QSet<qint64> chosen(ids.begin(), ids.end());
    QList<qint64> rest, them;
    for (qint64 id : Order()) {
        (chosen.contains(id) ? them : rest).append(id);
    }
    if (them.isEmpty() || chosen.contains(before)) {
        return;
    }
    int at = -1;
    if (before >= 0) {
        at = static_cast<int>(rest.indexOf(before));
        if (at < 0) {
            return;
        }
    } else {
        // Dropped after the last shown row: place right after the last shown non-dragged row.
        at = static_cast<int>(rest.size());
        for (int i = static_cast<int>(shown.size()) - 1; i >= 0; --i) {
            const int pos = static_cast<int>(rest.indexOf(all[shown[i]].id));
            if (pos >= 0) {
                at = pos + 1;
                break;
            }
        }
    }
    QList<qint64> order = rest.mid(0, at) + them + rest.mid(at);
    if (order != Order()) {
        Play(1);
        Reordered(order);
    }
}

void DictionaryPanel::Card(AskCard::Question question, std::function<void()> yes) {
    if (entered) {
        entered();
    }
    question.page = this;
    AskCard::Open(parentWidget(), question, [yes = std::move(yes)](const QString&) {
        if (yes) {
            yes();
        }
    });
}

void DictionaryPanel::AskDelete(const QList<qint64>& ids) {
    if (ids.isEmpty() || shelf->Work().busy) {
        Play(3);
        return;
    }
    QStringList names;
    qint64 entries = 0;
    for (const qint64 id : ids) {
        if (const DictionaryEntry* entry = EntryOf(id)) {
            names.append(entry->title);
            entries += entry->terms + entry->metas + entry->kanji;
        }
    }
    AskCard::Question question;
    question.careful = true;
    if (names.size() == 1) {
        question.title = QStringLiteral("Delete %1?").arg(QuotedName(names.first()));
        question.body = (entries == 1  ? QStringLiteral("Its entry will be removed from this computer.")
                         : entries > 1 ? QStringLiteral("Its %1 entries will be removed from this computer.").arg(Count(entries))
                                       : QStringLiteral("It will be removed from this computer.")) +
                        QStringLiteral(" This can't be undone.");
    } else {
        question.title = QStringLiteral("Delete %1 dictionaries?").arg(names.size());
        question.body = QStringLiteral("%1 will be removed from this computer. This can't be undone.").arg(QuotedNames(names));
    }
    question.accept = QStringLiteral("Delete");
    Card(question, [this, ids] {
        for (const qint64 id : ids) {
            marked.remove(id);
        }
        shelf->Delete(ids);
    });
}

void DictionaryPanel::AskRecommended() {
    const QList<RecommendedEntry> offered = shelf->Recommended();
    if (offered.isEmpty() || shelf->Work().busy) {
        Play(3);
        return;
    }
    AskCard::Question question;
    question.title = QStringLiteral("Download recommended dictionaries?");
    for (const RecommendedEntry& one : offered) {
        question.options.append({one.name, QStringLiteral("%1 · %2 MB").arg(one.gives.toUpper()).arg(one.megabytes), one.chosen});
    }
    question.accept = QStringLiteral("Download");
    question.chosen = [this, offered](const QList<bool>& chosen) {
        QStringList names;
        for (int i = 0; i < offered.size(); ++i) {
            if (chosen.value(i)) {
                names.append(offered[i].name);
            }
        }
        shelf->DownloadRecommended(names);
    };
    Card(question);
}

namespace {
/// What the file brings, short enough to stand beside the title: "2024.1 → 2025.1", or for another
/// edition the part of its title that is new, "→ [2026-12-24]".
QString NewVersion(const DictionaryReplace& one) {
    constexpr qsizetype Most = 24;
    const QString arrow = QStringLiteral("→ ");
    if (one.title != one.new_title) {
        qsizetype same = 0;
        while (same < std::min(one.title.size(), one.new_title.size()) && one.title[same] == one.new_title[same]) {
            ++same;
        }
        const QString part = one.new_title.mid(one.new_title.left(same).lastIndexOf(QLatin1Char(' ')) + 1);
        return part.size() <= Most ? arrow + part : QString();
    }
    if (one.new_revision.isEmpty() || one.new_revision.size() > Most) {
        return {};
    }
    const QString both = one.revision + QLatin1Char(' ') + arrow + one.new_revision;
    return one.revision.isEmpty() || both.size() > Most ? arrow + one.new_revision : both;
}
} // namespace

void DictionaryPanel::AskReplace(const QList<DictionaryReplace>& found, ReplaceAnswer take) {
    if (!isVisible()) {
        take(std::nullopt); // nobody is there to ask: nothing is replaced
        return;
    }
    const bool older = std::any_of(found.cbegin(), found.cend(), [](const DictionaryReplace& one) { return one.older; });
    const bool editions = std::any_of(found.cbegin(), found.cend(), [](const DictionaryReplace& one) { return one.title != one.new_title; });
    AskCard::Question question;
    question.accept = QStringLiteral("Replace");
    question.cancelled = [take] { take(std::nullopt); };
    question.careful = older;
    if (editions) {
        question.others = {{QStringLiteral("Keep both"), [take] { take(QList<qint64>()); }}};
    }
    if (found.size() == 1) {
        const DictionaryReplace& one = found.first();
        question.title = QStringLiteral("Replace %1?").arg(QuotedName(one.title));
        const QString what = editions ? QuotedName(one.new_title)
                             : one.new_revision.isEmpty() ? QStringLiteral("The new file")
                                                          : QStringLiteral("Version %1").arg(one.new_revision);
        const QString of = editions || one.revision.isEmpty() ? QStringLiteral("it")
                                                              : QStringLiteral("version %1").arg(one.revision);
        question.body = (one.older ? QStringLiteral("This file is older than the installed one. ") : QString()) +
                        QStringLiteral("%1 will replace %2 and keep its name and category. The old one stays until the new one is ready.").arg(what, of);
        Card(question, [take, id = one.id] { take(QList<qint64>{id}); });
        return;
    }
    question.title = QStringLiteral("Replace %1 dictionaries?").arg(found.size());
    question.body = QStringLiteral("The new dictionaries will replace the old ones and keep their names and categories. Each old one stays until the new one is ready.");
    constexpr qsizetype MostRows = 6;
    if (found.size() > MostRows) {
        // Too many for a switch each: the newer files replace, an older one never does unasked.
        QStringList names;
        QList<qint64> ids;
        for (const DictionaryReplace& one : found) {
            if (!one.older) {
                names.append(one.title);
                ids.append(one.id);
            }
        }
        if (ids.isEmpty()) {
            take(std::nullopt);
            return;
        }
        question.title = QStringLiteral("Replace %1 dictionaries?").arg(ids.size());
        question.body = QuotedNames(names) + QStringLiteral(". ") + question.body;
        question.careful = false;
        Card(question, [take, ids] { take(ids); });
        return;
    }
    for (const DictionaryReplace& one : found) {
        question.options.append({one.title, one.older ? QStringLiteral("OLDER FILE") : NewVersion(one).toUpper(), !one.older});
    }
    question.chosen = [take, found](const QList<bool>& chosen) {
        QList<qint64> ids;
        for (int i = 0; i < found.size(); ++i) {
            if (chosen.value(i)) {
                ids.append(found[i].id);
            }
        }
        take(ids);
    };
    Card(question);
}

void DictionaryPanel::SetType(const QString& type) {
    static const QHash<QString, QString> keys{{QStringLiteral("words"), QStringLiteral("word")},
                                              {QStringLiteral("grammar"), QStringLiteral("grammar")},
                                              {QStringLiteral("kanji"), QStringLiteral("kanji")},
                                              {QStringLiteral("names"), QStringLiteral("name")}};
    shelf->SetKind(TypeTarget(Target()), keys.value(type.trimmed().toLower()));
}

QList<qint64> DictionaryPanel::TypeTarget(const QList<qint64>& ids) const {
    // Those whose entries the popup shows in a tab: not frequency, pitch or kanji-bank
    // dictionaries, and not a game's names dictionary, which is always names.
    QList<qint64> out;
    for (qint64 id : ids) {
        const DictionaryEntry* entry = EntryOf(id);
        if (entry != nullptr && entry->terms > 0 && !entry->names && !entry->kind.isEmpty()) {
            out.append(id);
        }
    }
    return out;
}

void DictionaryPanel::AskType(const QList<qint64>& ids) {
    const QList<qint64> target = TypeTarget(ids);
    if (target.isEmpty() || !ask) {
        Play(3);
        return;
    }
    static const QStringList keys{QString(), QStringLiteral("word"), QStringLiteral("grammar"), QStringLiteral("kanji"),
                                  QStringLiteral("name")};
    static const Kind kinds_of[] = {Words, Words, Grammar, Kanji, Names};
    const DictionaryEntry* one = target.size() == 1 ? EntryOf(target.first()) : nullptr;
    QStringList said;
    int now = -1;
    for (int i = 0; i < keys.size(); ++i) {
        if (i == 0) {
            said.append(one != nullptr ? QStringLiteral("Automatic (%1)").arg(KindName(kinds_of[std::max<int>(1, static_cast<int>(keys.indexOf(one->kind_auto)))]))
                                       : QStringLiteral("Automatic"));
        } else {
            said.append(KindName(kinds_of[i]));
        }
    }
    if (one != nullptr) {
        now = one->kind_chosen ? static_cast<int>(keys.indexOf(one->kind)) : 0;
    }
    const QString title = one != nullptr ? one->title.toUpper() : QStringLiteral("POPUP CATEGORY · %1 SELECTED").arg(target.size());
    ask(title, said, now, [this, target](int index) {
        if (index >= 0 && index < keys.size()) {
            Play(1);
            shelf->SetKind(target, keys[index]);
        }
    });
}

void DictionaryPanel::AskOwn(qint64 id, bool css) {
    const DictionaryEntry* one = EntryOf(id);
    if (one == nullptr) {
        return;
    }
    AskCard::Question question;
    question.title = css ? QStringLiteral("Custom CSS") : QStringLiteral("Name in the popup");
    question.body = one->title;
    question.field = css ? AskCard::Field::Lines : AskCard::Field::Line;
    question.text = css ? one->own_css : one->own_name.isEmpty() ? one->title : one->own_name;
    if (!css) {
        question.hint = QStringLiteral("Leave blank to use the dictionary's own name");
    }
    question.page = this;
    if (entered) {
        entered();
    }
    AskCard::Open(parentWidget(), question, [this, id, css, title = one->title](const QString& text) {
        if (css) {
            shelf->SetOwnCss(id, text);
        } else {
            shelf->SetOwnName(id, text.trimmed() == title ? QString() : text.trimmed());
        }
    });
}

void DictionaryPanel::AskReimport() {
    // The page's choice box has a title and choices only: they say it all. An installed
    // dictionary imported again keeps everything and learns where its updates are.
    if (!ask || !import_ask) {
        return;
    }
    QTimer::singleShot(0, this, [this] {
        ask(QStringLiteral("IMPORT AGAIN TO CHECK FOR UPDATES"), {QStringLiteral("Import…"), QStringLiteral("Not now")}, -1,
            [this](int index) {
                if (index == 0) {
                    QTimer::singleShot(0, this, [this] { import_ask(); });
                }
            });
    });
}

void DictionaryPanel::AskFold(const QList<qint64>& ids) {
    const QList<qint64> target = TypeTarget(ids);
    if (target.isEmpty() || !ask) {
        Play(3);
        return;
    }
    static const QStringList keys{QString(), QStringLiteral("open"), QStringLiteral("folded")};
    const DictionaryEntry* one = target.size() == 1 ? EntryOf(target.first()) : nullptr;
    const int now = one != nullptr ? std::max<int>(0, static_cast<int>(keys.indexOf(one->fold))) : -1;
    const QString title = one != nullptr ? QStringLiteral("COLLAPSIBLE DICTIONARY · %1").arg(one->title.toUpper())
                                         : QStringLiteral("COLLAPSIBLE DICTIONARIES · %1 SELECTED").arg(target.size());
    ask(title, {QStringLiteral("Automatic"), QStringLiteral("Always expanded"), QStringLiteral("Always collapsed")}, now,
        [this, target](int index) {
            if (index >= 0 && index < keys.size()) {
                Play(1);
                shelf->SetFold(target, keys[index]);
            }
        });
}

void DictionaryPanel::SetCards(const QString& category) {
    shelf->SetCategory(CardsTarget(Target()), category.trimmed().toLower());
}

/// Returns true when the LANGUAGE and COLLAPSIBLE columns and language filters should be shown:
/// either the ADVANCED toggle is enabled or a language filter is still active.
bool DictionaryPanel::CardsUsed() const {
    return !cards.isEmpty() || shelf->ShowCategories();
}

QList<qint64> DictionaryPanel::CardsTarget(const QList<qint64>& ids) const {
    QList<qint64> out;
    for (qint64 id : ids) {
        const DictionaryEntry* entry = EntryOf(id);
        if (entry != nullptr && entry->terms > 0) {
            out.append(id);
        }
    }
    return out;
}

void DictionaryPanel::AskCards(const QList<qint64>& ids) {
    const QList<qint64> target = CardsTarget(ids);
    if (target.isEmpty() || !ask) {
        Play(3);
        return;
    }
    static const QStringList keys{QString(), QStringLiteral("none"), QStringLiteral("monolingual"), QStringLiteral("bilingual"),
                                  QStringLiteral("exclude")};
    const DictionaryEntry* one = target.size() == 1 ? EntryOf(target.first()) : nullptr;
    // Automatic is what the title says: said for one dictionary, as Type… says it.
    const QString by_title = one == nullptr ? QString()
                             : one->category_auto == QStringLiteral("monolingual") ? QStringLiteral("Automatic (Monolingual)")
                             : one->category_auto == QStringLiteral("bilingual") ? QStringLiteral("Automatic (Bilingual)")
                                                                                 : QStringLiteral("Automatic (No category)");
    const QStringList said{one != nullptr ? by_title : QStringLiteral("Automatic"), QStringLiteral("No category"),
                           QStringLiteral("Monolingual"), QStringLiteral("Bilingual"), QStringLiteral("Never on cards")};
    const int now = one == nullptr ? -1
                    : !one->category_chosen ? 0 : one->category.isEmpty() ? 1 : static_cast<int>(keys.indexOf(one->category));
    const QString title = one != nullptr ? QStringLiteral("LANGUAGE CATEGORY · %1").arg(one->title.toUpper())
                                         : QStringLiteral("LANGUAGE CATEGORIES · %1 SELECTED").arg(target.size());
    ask(title, said, now, [this, target](int index) {
        if (index >= 0 && index < keys.size()) {
            Play(1);
            shelf->SetCategory(target, keys[index]);
        }
    });
}

void DictionaryPanel::Actions() {
    // Open the action menu for marked rows (or the focused row) on right-click or controller confirm.
    const QList<qint64> target = Target();
    if (target.isEmpty() || !ask || shelf->Work().busy) {
        Play(3);
        return;
    }
    const DictionaryEntry* here = EntryOf(current);
    bool any_on = false, any_off = false, movable = false;
    for (qint64 id : target) {
        if (const DictionaryEntry* entry = EntryOf(id)) {
            any_on = any_on || entry->enabled;
            any_off = any_off || !entry->enabled;
            movable = movable || !entry->names;
        }
    }
    QStringList said;
    QList<std::function<void()>> does;
    const auto add = [&](const QString& name, std::function<void()> act) {
        said.append(name);
        does.append(std::move(act));
    };
    if (here != nullptr) {
        add(marked.contains(current) ? QStringLiteral("Deselect") : QStringLiteral("Select"),
            [this] { ToggleMark(current); });
    }
    if (any_off) {
        add(QStringLiteral("Turn on"), [this, target] { Switch(target, true); });
    }
    if (any_on) {
        add(QStringLiteral("Turn off"), [this, target] { Switch(target, false); });
    }
    if (movable) {
        add(QStringLiteral("Move…"), [this] { BeginMove(); });
        add(QStringLiteral("Move to top"), [this, target] { Move(target, -2); });
        add(QStringLiteral("Move to bottom"), [this, target] { Move(target, 2); });
    }
    if (!TypeTarget(target).isEmpty()) {
        add(QStringLiteral("Popup categories…"), [this, target] { QTimer::singleShot(0, this, [this, target] { AskType(target); }); });
    }
    if (!TypeTarget(target).isEmpty()) {
        add(QStringLiteral("Collapsible dictionaries…"), [this, target] { QTimer::singleShot(0, this, [this, target] { AskFold(target); }); });
    }
    if (TypeTarget(target).size() == 1) {
        const qint64 one = TypeTarget(target).first();
        add(QStringLiteral("Name in the popup…"), [this, one] { QTimer::singleShot(0, this, [this, one] { AskOwn(one, false); }); });
        add(QStringLiteral("Custom CSS…"), [this, one] { QTimer::singleShot(0, this, [this, one] { AskOwn(one, true); }); });
    }
    if (!CardsTarget(target).isEmpty()) {
        add(QStringLiteral("Language categories…"), [this, target] { QTimer::singleShot(0, this, [this, target] { AskCards(target); }); });
    }
    add(QStringLiteral("Delete…"), [this, target] { QTimer::singleShot(0, this, [this, target] { AskDelete(target); }); });
    add(QStringLiteral("Select all shown"), [this] { MarkAll(true); });
    if (history.CanUndo(Order())) {
        add(QStringLiteral("Undo order change"), [this] { Undo(); });
    }
    if (history.CanRedo(Order())) {
        add(QStringLiteral("Redo order change"), [this] { Redo(); });
    }
    add(QStringLiteral("Sort by popup category…"), [this] { QTimer::singleShot(0, this, [this] { SortByKind(); }); });
    if (!marked.isEmpty()) {
        add(QStringLiteral("Deselect all"), [this] { MarkAll(false); });
    }
    const QString title = !marked.isEmpty() ? QStringLiteral("%1 SELECTED").arg(marked.size())
                                            : here != nullptr ? here->title.toUpper() : QString();
    ask(title, said, -1, [does](int index) {
        if (index >= 0 && index < does.size()) {
            does[index]();
        }
    });
}

bool DictionaryPanel::Key(int key) {
    const Qt::KeyboardModifiers held = QGuiApplication::keyboardModifiers();
    const bool shift = held & Qt::ShiftModifier, ctrl = held & Qt::ControlModifier, alt = held & Qt::AltModifier;
    if (dragging) {
        if (key == Qt::Key_Escape) {
            EndDrag(false); // the rows back where they were
        }
        return true;
    }
    if (moving) {
        return MoveKey(key);
    }
    if (kind_menu.Key(key) || cards_menu.Key(key)) {
        update();
        return true;
    }
    if (Empty()) {
        switch (key) {
        case Qt::Key_Left:
        case Qt::Key_Right:
            if (const int to = key == Qt::Key_Left && Offered(shelf) ? 0 : 1; to != empty_at) {
                empty_at = to;
                Play(0);
                update();
            }
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            PressEmpty(empty_at);
            return true;
        case Qt::Key_I:
            PressEmpty(1);
            return true;
        case Qt::Key_Up:
        case Qt::Key_Down:
            return true;
        default:
            return false;
        }
    }
    int at = -1;
    for (int i = 0; i < shown.size(); ++i) {
        at = all[shown[i]].id == current ? i : at;
    }
    switch (key) {
    case Qt::Key_Y:
        if (ctrl) {
            Redo();
        }
        return true;
    case Qt::Key_M:
        BeginMove();
        return true;
    case Qt::Key_Z:
        if (ctrl && shift) {
            Redo();
        } else if (ctrl) {
            Undo();
        }
        return true;
    case Qt::Key_Up:
    case Qt::Key_Down:
        if (alt) {
            Move(Target(), key == Qt::Key_Up ? -1 : 1);
            return true;
        }
        if ((key == Qt::Key_Up && at <= 0) || (key == Qt::Key_Down && at >= shown.size() - 1)) {
            return true;
        }
        SetCurrent(at + (key == Qt::Key_Up ? -1 : 1), shift);
        Play(0);
        return true;
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
        if (ctrl || alt || shift) {
            SetCurrent(at + (key == Qt::Key_PageUp ? -Rows() : Rows()), shift);
            Play(0);
            return true;
        }
        return false; // the page's: along the sections
    case Qt::Key_Home:
    case Qt::Key_End:
        if (!shown.isEmpty()) {
            SetCurrent(key == Qt::Key_Home ? 0 : static_cast<int>(shown.size()) - 1, shift);
            Play(0);
        }
        return true;
    case Qt::Key_Space:
        if (current >= 0) {
            ToggleMark(current);
            Play(1);
        }
        return true;
    case Qt::Key_A:
        if (ctrl) {
            MarkAll(true);
            Play(1);
            return true;
        }
        return true;
    case Qt::Key_Left:
    case Qt::Key_Right:
        Switch(Target(), key == Qt::Key_Right);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (updates_open && !shelf->PendingUpdates().isEmpty()) {
            updates_open = false;
            Play(1);
            shelf->ApplyUpdates();
            update();
            return true;
        }
        Actions();
        return true;
    case Qt::Key_Backspace:
    case Qt::Key_Delete:
        AskDelete(Target());
        return true;
    case Qt::Key_Slash:
    case Qt::Key_F:
        search->setFocus();
        search->selectAll();
        Play(1);
        return true;
    case Qt::Key_I:
        if (!shelf->Work().busy && import_ask) {
            Play(1);
            import_ask();
        } else {
            Play(3);
        }
        return true;
    case Qt::Key_Escape:
        if (updates_open) {
            updates_open = false;
            update();
            Play(2);
            return true;
        }
        if (problems_open) {
            problems_open = false;
            update();
            Play(2);
            return true;
        }
        if (!shelf->Work().busy && !shelf->Problems().isEmpty()) {
            shelf->ClearProblems(); // what the import could not take put away, as its CLOSE
            Play(2);
            return true;
        }
        if (!marked.isEmpty()) {
            MarkAll(false); // the marks first; again, and out to the sections
            Play(2);
            return true;
        }
        return false;
    default:
        return false;
    }
}

QList<QPair<QString, int>> DictionaryPanel::KeyHints() const {
    if (updates_open && !shelf->PendingUpdates().isEmpty()) {
        return {{QStringLiteral("ENTER UPDATE"), Qt::Key_Return},
                {QStringLiteral("ESC NOT NOW"), Qt::Key_Escape}};
    }
    if (moving) {
        return {{QStringLiteral("↑"), Qt::Key_Up},
                {QStringLiteral("↓ MOVE"), Qt::Key_Down},
                {QStringLiteral("PGUP/PGDN JUMP 10"), Qt::Key_PageDown},
                {QStringLiteral("HOME/END TOP/BOTTOM"), Qt::Key_Home},
                {QStringLiteral("ENTER DONE"), Qt::Key_Return},
                {QStringLiteral("ESC CANCEL"), Qt::Key_Escape}};
    }
    if (Empty()) {
        return {{QStringLiteral("←"), Qt::Key_Left},
                {QStringLiteral("→ CHOOSE"), Qt::Key_Right},
                {QStringLiteral("ENTER SELECT"), Qt::Key_Return},
                {QStringLiteral("I IMPORT"), Qt::Key_I},
                {QStringLiteral("ESC SECTIONS"), Qt::Key_Escape}};
    }
    return {{QStringLiteral("↑"), Qt::Key_Up},
            {QStringLiteral("↓ ROW"), Qt::Key_Down},
            {QStringLiteral("SPACE MARK"), Qt::Key_Space},
            {QStringLiteral("←"), Qt::Key_Left},
            {QStringLiteral("→ OFF/ON"), Qt::Key_Right},
            {QStringLiteral("ENTER ACTIONS"), Qt::Key_Return},
            {QStringLiteral("M MOVE"), Qt::Key_M},
            {QStringLiteral("/ SEARCH"), Qt::Key_Slash},
            {QStringLiteral("I IMPORT"), Qt::Key_I},
            {marked.isEmpty() ? QStringLiteral("ESC SECTIONS") : QStringLiteral("ESC UNMARK"), Qt::Key_Escape}};
}

void DictionaryPanel::PressEmpty(int which) {
    if (which == 0 && Offered(shelf)) {
        Play(1);
        shelf->DownloadRecommended();
    } else if (import_ask) {
        Play(1);
        import_ask();
    }
}

void DictionaryPanel::Search(const QString& text) {
    search->setText(text);
}

void DictionaryPanel::ChooseKind(const QString& name) {
    kind = -1;
    for (int k = 0; k < KindCount; ++k) {
        if (KindName(static_cast<Kind>(k)).compare(name, Qt::CaseInsensitive) == 0) {
            kind = k;
        }
    }
    first = 0;
    Filter();
    update();
}

void DictionaryPanel::ClickAt(const QPointF& sheet, const QString& modifiers) {
    const Qt::KeyboardModifiers held = modifiers == QStringLiteral("ctrl")    ? Qt::ControlModifier
                                       : modifiers == QStringLiteral("shift") ? Qt::ShiftModifier
                                                                               : Qt::NoModifier;
    const QPointF at = sheet * style.scale;
    QMouseEvent press(QEvent::MouseButtonPress, at, mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, held);
    mousePressEvent(&press);
    QMouseEvent release(QEvent::MouseButtonRelease, at, mapToGlobal(at), Qt::LeftButton, Qt::NoButton, held);
    mouseReleaseEvent(&release);
}

void DictionaryPanel::HoverAt(const QPointF& sheet) {
    const QPointF at = sheet * style.scale;
    QMouseEvent move(QEvent::MouseMove, at, mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    mouseMoveEvent(&move);
}

void DictionaryPanel::DragAt(const QPointF& from, const QPointF& to) {
    const QPointF a = from * style.scale;
    QMouseEvent press(QEvent::MouseButtonPress, a, mapToGlobal(a), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    mousePressEvent(&press);
    for (int step = 1; step <= 8; ++step) {
        const QPointF at = (from + (to - from) * step / 8.0) * style.scale;
        QMouseEvent move(QEvent::MouseMove, at, mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        mouseMoveEvent(&move);
    }
    const QPointF b = to * style.scale;
    QMouseEvent release(QEvent::MouseButtonRelease, b, mapToGlobal(b), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    mouseReleaseEvent(&release);
}

void DictionaryPanel::HoldAt(const QPointF& from, const QPointF& to) {
    const QPointF a = from * style.scale;
    QMouseEvent press(QEvent::MouseButtonPress, a, mapToGlobal(a), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    mousePressEvent(&press);
    for (int step = 1; step <= 8; ++step) {
        const QPointF at = (from + (to - from) * step / 8.0) * style.scale;
        QMouseEvent move(QEvent::MouseMove, at, mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        mouseMoveEvent(&move);
    }
}

void DictionaryPanel::Release() {
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(), QPointF(), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    mouseReleaseEvent(&release);
}

bool DictionaryPanel::eventFilter(QObject* watched, QEvent* event) {
    if (watched == search && event->type() == QEvent::FocusIn && MenuOpen()) {
        kind_menu.Close();
        cards_menu.Close();
        update();
    }
    if (watched == search && event->type() == QEvent::KeyPress) {
        // The search's own keys; leaving it gives the keys back to the page and the list.
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            if (!search->text().isEmpty()) {
                search->clear();
            } else {
                parentWidget()->setFocus();
            }
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter || key->key() == Qt::Key_Down || key->key() == Qt::Key_Tab) {
            parentWidget()->setFocus();
            if (entered) {
                entered();
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void DictionaryPanel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.scale(style.scale, style.scale);
    const double W = Width(), H = Height();
    const double right = W - Bar; // the columns' right edge
    hits.clear();
    const auto button = [&](double x_right, double y, const QString& text, bool strong, bool enabled, std::function<void()> act) {
        // A word in a box: the page's buttons (strong: the accent's). Returns its left edge.
        const double wide = QFontMetricsF(style.mono).horizontalAdvance(text) + U(20);
        const QRectF box(x_right - wide, y, wide, ButtonTall());
        const bool over = enabled && hover_hit == hits.size();
        if (strong && enabled) {
            p.fillRect(box, over ? style.ink : style.accent);
        } else {
            p.setPen(QPen(enabled ? (over ? style.ink : style.rule) : Faded(style.rule, 0.5), 1));
            p.setBrush(over ? QBrush(Faded(style.ink, 0.08)) : QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        Put(p, style.mono, box.center().x(), Middle(style.mono, box.center().y()), text,
            strong && enabled ? (over ? style.ground : OnAccent(style)) : enabled ? style.ink : Faded(style.muted, 0.6), 2);
        hits.append({box, enabled ? std::move(act) : std::function<void()>()});
        return box.left();
    };
    const auto toggle = [&](double x_right, double y, const QString& text, bool on, bool enabled, std::function<void()> act) {
        // A word and a small switch, as a row's: the page's own settings. Returns its left edge.
        const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(text) + U(36);
        const QRectF box(x_right - wide, y, wide, ButtonTall());
        const bool over = enabled && hover_hit == hits.size();
        Put(p, style.mono_small, box.left(), Middle(style.mono_small, box.center().y()), text,
            !enabled ? Faded(style.muted, 0.6) : over || on ? style.ink : style.muted);
        PaintSwitch(p, QRectF(box.right() - U(SwitchWide), box.center().y() - U(SwitchTall) / 2, U(SwitchWide), U(SwitchTall)), on, style, enabled);
        hits.append({box.adjusted(-4, 0, 4, 0), enabled ? std::move(act) : std::function<void()>()});
        return box.left();
    };
    const auto chip = [&](double x, double y, const QString& text, qint64 n, bool on, std::function<void()> act) {
        // A filter: its word and how many, the chosen one in ink over a rule of the accent.
        const QString said = n >= 0 ? QStringLiteral("%1 %2").arg(text).arg(n) : text;
        const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(said);
        const bool over = hover_hit == hits.size();
        Put(p, style.mono_small, x, y, said, on ? style.ink : over ? style.ink : style.muted);
        if (on) {
            p.fillRect(QRectF(x, y + 5, wide, 2), style.accent);
        }
        hits.append({QRectF(x - 6, y - U(14), wide + 12, U(24)), std::move(act)});
        return wide + U(18);
    };

    // The toolbar: the search (a line of its own, placed by PlaceSearch) and what is done to all of them.
    const DictionaryWork work = shelf->Work();
    const bool editable = !work.busy && !moving;
    const bool empty = Empty();
    const double bar_y = (ToolbarTall() - ButtonTall()) / 2;
    double x = right;
    x = button(x, bar_y, ImportWord, true, editable, [this] {
            Play(1);
            if (import_ask) {
                import_ask();
            }
        }) - 8;
    // The whole setup as a file, for another device or a fresh install (dictionary_setup.h).
    x = button(x, bar_y, SetupWord, false, editable, [this] {
            Play(1);
            if (!ask || !setup_file) {
                return;
            }
            QTimer::singleShot(0, this, [this] {
                ask(QStringLiteral("DICTIONARY SETUP"), {QStringLiteral("Export setup…"), QStringLiteral("Import setup…")}, -1,
                    [this](int index) {
                        if (index == 0 || index == 1) {
                            QTimer::singleShot(0, this, [this, index] {
                                setup_file(index == 0, [this, index](const QString& path) {
                                    if (index == 0) {
                                        ExportSetup(path);
                                    } else {
                                        ImportSetup(path);
                                    }
                                });
                            });
                        }
                    });
            });
        }) - 14;
    // The page's own switches: several dictionaries imported at once, and the advanced columns and
    // filters. Beside the buttons, or under the filters where large text leaves no room.
    const auto switches = [&](double from, double y, bool from_left) {
        const bool faster = shelf->FasterImports(), categories = shelf->ShowCategories();
        const auto flip_faster = [this, faster] {
            Play(1);
            shelf->SetFasterImports(!faster);
            update();
        };
        const auto flip_categories = [this, categories] {
            Play(1);
            shelf->SetShowCategories(!categories);
            if (categories) {
                cards.clear();
            }
            Filter();
            update();
        };
        if (from_left) {
            const auto wide = [&](const QString& text) { return QFontMetricsF(style.mono_small).horizontalAdvance(text) + U(36); };
            toggle(from + wide(AdvancedWord), y, AdvancedWord, categories, !moving, flip_categories);
            toggle(from + wide(AdvancedWord) + U(24) + wide(FasterWord), y, FasterWord, faster, editable, flip_faster);
            return from;
        }
        const double left = toggle(from, y, FasterWord, faster, editable, flip_faster) - 14;
        return toggle(left, y, AdvancedWord, categories, !moving, flip_categories) - 14;
    };
    if (!wrapped) {
        x = switches(x, bar_y, false);
    } else if (!empty) {
        switches(0, ChipsTop() + U(27), true);
    }
    if (Offered(shelf)) {
        x = button(x, bar_y, RecommendedWord, false, editable, [this] {
            Play(1);
            AskRecommended();
        }) - 8;
    }
    // Update check / apply button. Always visible: checks for newer revisions on updatable
    // dictionaries, opens the update preview once updates are found, or prompts to re-import
    // dictionaries imported before update URLs were stored (re-importing records their update URLs
    // via DictionaryLibrary::AddUpdateAddressesLocked).
    {
        const int found = static_cast<int>(shelf->UpdatesFound().size());
        if (found == 0 && updates_open) {
            updates_open = false;
        }
        button(x, bar_y, found > 0 ? QStringLiteral("UPDATE %1").arg(found) : tight ? UpdatesShort : UpdatesWord, found > 0, editable,
               [this, found] {
                   Play(1);
                   if (found > 0) {
                       problems_open = false;
                       updates_open = !updates_open;
                   } else if (shelf->Updatable()) {
                       shelf->CheckUpdates();
                   } else if (std::none_of(all.cbegin(), all.cend(), [](const DictionaryEntry& e) { return !e.names; })) {
                       if (say) {
                           say(QStringLiteral("No dictionaries yet"));
                       }
                   } else {
                       AskReimport();
                   }
               });
    }

    // The filters: what kind, then on or off; each with how many it has.
    int per_kind[KindCount] = {};
    int on_count = 0, others = 0;
    for (const DictionaryEntry& entry : all) {
        ++per_kind[kinds.value(entry.id)];
        if (!entry.names) {
            ++others;
            on_count += entry.enabled ? 1 : 0;
        }
    }
    if (empty) {
        kind_menu.Leave();
        cards_menu.Leave();
        PaintEmpty(p, per_kind[Names]);
        return;
    }
    const double chips = ChipsTop() + U(12), chips_right = wrapped ? ChipsTop() + U(27) + ButtonTall() / 2 + QFontMetricsF(style.mono_small).capHeight() / 2 : chips;
    {
        // What kind and, with the advanced columns, which language: a menu each (filter_menu.h). A
        // language that no dictionary has is not in it.
        QList<FilterMenu::Item> list;
        for (int k = 0; k < KindCount; ++k) {
            if (per_kind[k] > 0 || kind == k) {
                list.append({KindName(static_cast<Kind>(k)), KindName(static_cast<Kind>(k)).toUpper(), per_kind[k]});
            }
        }
        kind_menu.Set(QStringLiteral("ALL TYPES"), others, list, kind < 0 ? QString() : KindName(static_cast<Kind>(kind)));
        const double after = kind_menu.PaintButton(p, QPointF(0, ChipsTop() - U(4)), ButtonTall(), right / 3, style.mono_small, style);
        static const std::pair<const char*, const char*> languages[] = {
            {"monolingual", "MONOLINGUAL"}, {"bilingual", "BILINGUAL"}, {"exclude", "NO CARDS"}};
        list.clear();
        for (const auto& [key, name] : languages) {
            const int count = !CardsUsed() ? 0 : static_cast<int>(std::count_if(all.cbegin(), all.cend(), [&](const DictionaryEntry& entry) {
                return entry.category == QLatin1String(key);
            }));
            if (count > 0 || cards == QLatin1String(key)) {
                list.append({QString::fromLatin1(key), QString::fromLatin1(name), count});
            }
        }
        if (list.isEmpty()) {
            cards_menu.Leave();
        } else {
            cards_menu.Set(QStringLiteral("ANY LANGUAGE"), others, list, cards);
            cards_menu.PaintButton(p, QPointF(after + 8, ChipsTop() - U(4)), ButtonTall(), right / 3, style.mono_small, style);
        }
    }
    {
        const QFontMetricsF metrics(style.mono_small);
        double sx = right - metrics.horizontalAdvance(QStringLiteral("ANYONOFF")) - 2 * U(18) - 2;
        const auto set_state = [this](State to) {
            return [this, to] {
                state = to;
                first = 0;
                Filter();
                Play(0);
                update();
            };
        };
        sx += chip(sx, chips_right, QStringLiteral("ANY"), -1, state == AnyState, set_state(AnyState));
        sx += chip(sx, chips_right, QStringLiteral("ON"), -1, state == OnOnly, set_state(OnOnly));
        chip(sx, chips_right, QStringLiteral("OFF"), -1, state == OffOnly, set_state(OffOnly));
    }

    // The import box: how far it is and the dictionary coming in, with a bar that fills. What came
    // in is said in the page's line; only what could not be taken stays here until it is put away.
    if (Banner() > 0) {
        const QRectF box(0, HeadTop() - Banner() - 4, right, Banner() - 10);
        const QStringList problems = shelf->Problems();
        const bool trouble = !work.busy && !problems.isEmpty();
        p.fillRect(box, Faded(trouble ? style.accent : style.ink, trouble ? 0.10 : 0.06));
        p.fillRect(QRectF(box.left(), box.top(), 3, box.height()), style.accent);
        double bx = right - 8;
        QString head, line;
        if (work.busy) {
            const bool deleting = work.doing.startsWith(QStringLiteral("Deleting"));
            const bool indexing = work.doing.startsWith(QStringLiteral("Indexing"));
            const bool reading = work.doing.startsWith(QStringLiteral("Reading"));
            const bool downloading = work.doing.startsWith(QStringLiteral("Downloading"));
            const bool can_cancel = !deleting && !indexing;
            if (can_cancel) {
                bx = button(bx, box.top() + U(8), QStringLiteral("CANCEL"), false, true, [this] {
                         Play(2);
                         shelf->Cancel();
                     }) - 12;
            }
            if (work.checking) {
                head = QStringLiteral("CHECKING FOR UPDATES");
            } else if (work.updating && !indexing) {
                head = work.files > 1 ? QStringLiteral("UPDATING · %1 OF %2").arg(work.file).arg(work.files) : QStringLiteral("UPDATING");
                if (work.total == 0 && work.done > 0 && !work.unit.isEmpty()) {
                    head += QStringLiteral(" · %1 %2").arg(work.done).arg(work.unit);
                }
            } else if (deleting) {
                head = QStringLiteral("DELETING");
            } else if (indexing) {
                head = QStringLiteral("INDEXING");
            } else if (reading) {
                head = QStringLiteral("READING FILES");
            } else if (downloading) {
                head = QStringLiteral("DOWNLOADING");
            } else {
                head = work.files > 1 ? QStringLiteral("IMPORTING · %1 OF %2").arg(work.file).arg(work.files) : QStringLiteral("IMPORTING");
                if (!arrived.isEmpty()) {
                    head += QStringLiteral(" · %1 IMPORTED").arg(arrived.size());
                }
            }
            if (work.total > 0) {
                head += work.unit.isEmpty() ? QStringLiteral(" · %1 / %2").arg(work.done).arg(work.total)
                                            : QStringLiteral(" · %1 / %2 %3").arg(work.done).arg(work.total).arg(work.unit);
            }
            line = work.doing;
            // The box's own word says what is done to it.
            for (const char* const word : {"Importing ", "Downloading ", "Deleting "}) {
                if (line.startsWith(QLatin1String(word))) {
                    line = line.mid(static_cast<int>(qstrlen(word)));
                    break;
                }
            }
            if (work.checking || indexing || reading) {
                line.clear();
            }
            // The whole import's share done: the files before this one, and this one's part.
            const double part = work.total > 0 ? std::clamp(static_cast<double>(work.done) / work.total, 0.0, 1.0) : 0.0;
            const double share = std::clamp((std::max(0, work.file - 1) + part) / std::max(1, work.files), 0.0, 1.0);
            const QRectF track(box.left() + 14, box.bottom() - 9, box.width() - 28, 4);
            p.fillRect(track, Faded(style.rule, 0.7));
            p.fillRect(QRectF(track.left(), track.top(), track.width() * share, track.height()), style.accent);
        } else {
            const double by = box.center().y() - ButtonTall() / 2;
            bx = button(bx, by, QStringLiteral("CLOSE"), false, true, [this] {
                     problems_open = false;
                     shelf->ClearProblems();
                     Play(2);
                 }) - 8;
            if (!problems.isEmpty()) {
                bx = button(bx, by, problems_open ? QStringLiteral("HIDE DETAILS") : QStringLiteral("DETAILS"), false, true, [this] {
                         Play(1);
                         problems_open = !problems_open;
                         update();
                     }) - 12;
            }
            const QString last = shelf->LastImport();
            const bool updated = last.startsWith(QStringLiteral("Updated")) || last.startsWith(QStringLiteral("No dictionaries updated"));
            head = updated ? QStringLiteral("UPDATE FINISHED WITH ERRORS") : QStringLiteral("IMPORT FINISHED WITH ERRORS");
            line = shelf->LastImport();
        }
        Put(p, style.mono_small, box.left() + 14, box.top() + U(16), Fit(head, style.mono_small, bx - 28), trouble ? SmallAccent(style) : style.muted);
        Put(p, style.row, box.left() + 14, box.top() + U(36), Fit(line, style.row, bx - 28), style.ink);
    }

    // The columns' heads.
    // LANGUAGE and COLLAPSIBLE are columns only with ADVANCED on (CardsUsed).
    const bool cards_column = CardsUsed();
    const QFontMetricsF small_metrics(style.mono_small), head_metrics(style.head);
    const double switch_left = right - U(34), pictures_right = right - U(52);
    const auto column = [&](double least, const char* head_word, const QString& widest) {
        return std::max({least, head_metrics.horizontalAdvance(QLatin1String(head_word) + QStringLiteral(" ↓")) + 14, small_metrics.horizontalAdvance(widest) + 14});
    };
    const double entries_wide = column(68, "ENTRIES", QStringLiteral("9,999,999"));
    const double kind_wide = column(78, "POPUP", QStringLiteral("FREQUENCY"));
    const double language_wide = column(112, "LANGUAGE", QStringLiteral("MONOLINGUAL")), fold_wide = column(92, "COLLAPSIBLE", QStringLiteral("COLLAPSED"));
    const double settings_wide = std::max(cards_column ? 350.0 : 180.0, entries_wide + kind_wide + (cards_column ? language_wide + fold_wide : 0));
    // Large text with the advanced columns: the titles before the count of pictures.
    const bool pictures_column = pictures_right - column(68, "PICTURES", QString()) - settings_wide - TitleLeft() >= 230;
    const double entries_right = pictures_column ? pictures_right - column(68, "PICTURES", QString()) : pictures_right;
    const double kind_left = entries_right - settings_wide, language_left = kind_left + kind_wide, fold_left = language_left + language_wide;
    const bool every = !shown.isEmpty() && std::all_of(shown.begin(), shown.end(), [this](int i) { return marked.contains(all[i].id); });
    {
        const QRectF box(7, HeadTop() + U(9) - U(5.5), U(11), U(11));
        PaintMark(p, box, every, style.muted, style);
        hits.append({box.adjusted(-6, -6, 6, 6), [this, every] { MarkAll(!every); Play(1); }});
        // Each head sorts the list by its column (# is the order a lookup goes in); the one it is
        // sorted by is in ink, an arrow beside it saying which way.
        const double head_base = Middle(style.head, HeadTop() + U(9));
        const auto head_cell = [&](double x, const QString& text, SortColumn column, int align) {
            const bool over = hover_hit == hits.size(), on = sort_by == column;
            const QString said = on && column != ByPlace ? text + (sort_down ? QStringLiteral(" ↓") : QStringLiteral(" ↑")) : text;
            const double wide = QFontMetricsF(style.head).horizontalAdvance(said);
            const double from = align == 1 ? x - wide : x;
            Put(p, style.head, x, head_base, said, on || over ? style.ink : style.muted, align);
            hits.append({QRectF(from - 4, HeadTop(), wide + 8, U(18)), [this, column] { SortBy(column); }});
        };
        head_cell(PlaceRight(), QStringLiteral("#"), ByPlace, 1);
        head_cell(TitleLeft(), QStringLiteral("TITLE"), ByTitle, 0);
        head_cell(kind_left, QStringLiteral("POPUP"), ByKind, 0);
        if (cards_column) {
            head_cell(language_left, QStringLiteral("LANGUAGE"), ByCards, 0);
            head_cell(fold_left, QStringLiteral("COLLAPSIBLE"), ByFold, 0);
        }
        head_cell(entries_right, QStringLiteral("ENTRIES"), ByEntries, 1);
        if (pictures_column) {
            head_cell(pictures_right, QStringLiteral("PICTURES"), ByPictures, 1);
        }
        head_cell(right, QStringLiteral("ON"), ByOn, 1);
    }
    p.fillRect(QRectF(0, ListTop() - 1, right, 1), style.rule);

    // The rows.
    const int rows = Rows();
    p.save();
    p.setClipRect(QRectF(0, ListTop(), W, rows * RowTall()));
    // One row at `top`: `lifted`, the one carried by a drag, over the others with its grip.
    const auto draw_row = [&](const DictionaryEntry& entry, double top, bool hovered, bool lifted) {
        const double centre = top + RowTall() / 2 - 0.5, base = Middle(style.row, centre), small_base = Middle(style.mono_small, centre);
        const bool is_marked = marked.contains(entry.id), here = entry.id == current;
        if (lifted) {
            // Lifted: the page's ground under it, a shadow below and the accent round it.
            p.fillRect(QRectF(3, top + 4, right - 2, RowTall()), Faded(QColor(0, 0, 0), 0.28));
            p.fillRect(QRectF(0, top, right, RowTall() - 1), style.raised.alpha() > 0 ? style.raised : style.ground);
            p.fillRect(QRectF(0, top, right, RowTall() - 1), Faded(style.accent, 0.14));
            p.setPen(QPen(style.accent, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(0.75, top + 0.75, right - 1.5, RowTall() - 2.5));
        } else if (is_marked) {
            p.fillRect(QRectF(0, top, right, RowTall() - 1), Faded(style.accent, 0.16));
        } else if (hovered) {
            p.fillRect(QRectF(0, top, right, RowTall() - 1), Faded(style.ink, 0.05));
        }
        if ((hovered || lifted) && !entry.names && !moving && sort_by == ByPlace) {
            // The grip: two columns of three dots, where a drag takes the row.
            p.setPen(Qt::NoPen);
            p.setBrush(lifted ? style.accent : Faded(style.muted, 0.9));
            for (int gx = 0; gx < 2; ++gx) {
                for (int gy = 0; gy < 3; ++gy) {
                    p.drawEllipse(QPointF(U(31) + gx * 4.5, centre - 4.5 + gy * 4.5), 1.2, 1.2);
                }
            }
        }
        if (moving && moving_ids.contains(entry.id)) {
            // Being moved: lifted out of the list, an outline in the accent.
            p.setPen(QPen(style.accent, 1.5));
            p.setBrush(QBrush(Faded(style.accent, 0.12)));
            p.drawRect(QRectF(1, top + 1, right - 2, RowTall() - 3));
        }
        if (here) {
            PaintRowBar(p, top, RowTall() - 1, active, style);
        }
        PaintMark(p, QRectF(7, centre - U(5.5), U(11), U(11)), is_marked, Faded(style.muted, 0.8), style);
        const QColor ink = entry.enabled ? (here || is_marked ? style.ink : Faded(style.ink, 0.86)) : Faded(style.muted, 0.75);
        if (places.contains(entry.id)) {
            Put(p, style.mono_small, PlaceRight(), small_base, QString::number(places.value(entry.id)), style.muted, 1);
        }
        const bool fresh = arrived.contains(entry.id);
        Put(p, style.row, TitleLeft(), base, Fit(entry.title, style.row, kind_left - TitleLeft() - (fresh ? 28 + small_metrics.horizontalAdvance(QStringLiteral("NEW")) : 14)), ink);
        if (fresh) {
            Put(p, style.mono_small, kind_left - 12, small_base, QStringLiteral("NEW"), SmallAccent(style), 1);
        }
        // A click on a row's type or card category sets it: for that row, or for every marked
        // row when it is one of them (many dictionaries at once: mark them, click one's cell).
        const qint64 id = entry.id;
        const auto cell_target = [this, id] {
            current = id;
            return marked.contains(id) ? Target() : QList<qint64>{id};
        };
        const bool in_sight = !dragging && top >= ListTop() - 1 && top + RowTall() <= ListTop() + Rows() * RowTall() + 1;
        // When multiple rows are marked, hovering a cell in one marked row highlights the same
        // column across all marked rows to show that clicking edits them together.
        const bool many = is_marked && marked.size() > 1;
        const QFontMetricsF cell_metrics(style.mono_small);
        const auto cell = [&](double left, double least, const QString& text, const QColor& colour, Column column, bool can,
                              std::function<void()> act) {
            const bool over = can && hover_hit == hits.size();
            const bool lit = can && (over || (many && hover_column == column));
            const QRectF area(left - 4, top + 2, std::max(cell_metrics.horizontalAdvance(text), least) + 8, RowTall() - 4);
            if (lit && many && hover_column == column) {
                p.setPen(QPen(Faded(style.accent, 0.75), 1));
                p.setBrush(QBrush(Faded(style.accent, 0.14)));
                p.drawRoundedRect(area.adjusted(0.5, 1.5, -0.5, -1.5), 3, 3);
            }
            Put(p, style.mono_small, left, small_base, text, lit ? style.ink : colour);
            if (can) {
                hits.append({area, std::move(act), column, id});
            }
        };
        const auto chosen_colour = [&](bool chosen, const QColor& colour) {
            return !chosen ? Faded(style.muted, entry.enabled ? 1.0 : 0.6) : entry.enabled ? colour : Faded(colour, 0.6);
        };
        const bool covered = (problems_open && !shelf->Problems().isEmpty()) ||
                             (updates_open && !shelf->PendingUpdates().isEmpty());
        cell(kind_left, 40, KindName(kinds.value(entry.id)).toUpper(), entry.enabled ? style.muted : Faded(style.muted, 0.6), PopupColumn,
             editable && in_sight && !covered && !TypeTarget({id}).isEmpty(), [this, cell_target] {
                 const QList<qint64> target = cell_target();
                 QTimer::singleShot(0, this, [this, target] { AskType(target); });
             });
        if (cards_column && entry.terms > 0) {
            // Anki card category cell: ink for a choice made here, muted for automatic
            // title-based detection, and an en-dash when unassigned.
            const QString on_cards = entry.category.isEmpty() ? QStringLiteral("–")
                                     : entry.category == QStringLiteral("exclude") ? QStringLiteral("NO CARDS") : entry.category.toUpper();
            cell(language_left, 60, on_cards,
                 chosen_colour(entry.category_chosen && !entry.category.isEmpty(),
                               style.ink),
                 LanguageColumn, editable && in_sight && !covered && !CardsTarget({id}).isEmpty(), [this, cell_target] {
                     const QList<qint64> target = cell_target();
                     QTimer::singleShot(0, this, [this, target] { AskCards(target); });
                 });
        }
        if (cards_column && !TypeTarget({id}).isEmpty()) {
            // Whether its entries stand collapsed in the popup: AUTO muted, a choice in ink.
            const QString fold = entry.fold == QStringLiteral("open")     ? QStringLiteral("EXPANDED")
                                 : entry.fold == QStringLiteral("folded") ? QStringLiteral("COLLAPSED")
                                                                          : QStringLiteral("AUTO");
            cell(fold_left, 60, fold, chosen_colour(!entry.fold.isEmpty(), style.ink), CollapsibleColumn, editable && in_sight && !covered,
                 [this, cell_target] {
                     const QList<qint64> target = cell_target();
                     QTimer::singleShot(0, this, [this, target] { AskFold(target); });
                 });
        }
        Put(p, style.mono_small, entries_right, small_base, Count(entry.terms + entry.metas + entry.kanji), entry.enabled ? style.ink : Faded(style.muted, 0.7), 1);
        if (pictures_column) {
            Put(p, style.mono_small, pictures_right, small_base, Count(entry.media), entry.enabled ? style.ink : Faded(style.muted, 0.7), 1);
        }
        // On or off: a small switch, which a click flips.
        const QRectF pill(switch_left, centre - U(SwitchTall) / 2, U(SwitchWide), U(SwitchTall));
        if (many && hover_column == SwitchColumn) {
            p.setPen(QPen(Faded(style.accent, 0.75), 1));
            p.setBrush(QBrush(Faded(style.accent, 0.14)));
            p.drawRoundedRect(pill.adjusted(-3, -3, 3, 3), pill.height() / 2 + 3, pill.height() / 2 + 3);
        }
        PaintSwitch(p, pill, entry.enabled, style);
        if (!lifted) {
            p.fillRect(QRectF(0, top + RowTall() - 1, right, 1), Faded(style.rule, 0.45));
        }
    };
    if (!dragging) {
        for (int i = first; i < std::min<int>(shown.size(), first + rows); ++i) {
            draw_row(all[shown[i]], ListTop() + (i - first) * RowTall(), i == hover_row, false);
        }
    } else {
        // Dragging: the others at their sliding places, the gap where the rows will land, and
        // the rows carried under the pointer.
        const double gap_top = ListTop() + (rest_gap - first) * RowTall();
        p.setPen(QPen(Faded(style.accent, 0.7), 1, Qt::DashLine));
        p.setBrush(QBrush(Faded(style.accent, 0.07)));
        p.drawRect(QRectF(0.5, gap_top + 0.5, right - 1, RowTall() - 2));
        for (qint64 id : drag_rest) {
            const double at = slide.value(id);
            if (at < first - 1 || at > first + rows + 1) {
                continue;
            }
            if (const DictionaryEntry* entry = EntryOf(id)) {
                draw_row(*entry, ListTop() + (at - first) * RowTall(), false, false);
            }
        }
        const DictionaryEntry* carried = EntryOf(press_id);
        if (carried != nullptr) {
            const double top = std::clamp(drag_y - drag_grab, ListTop() - RowTall() / 2, ListTop() + rows * RowTall() - RowTall() / 2);
            if (drag_ids.size() > 1) {
                // More than one: a second card behind the first, and how many.
                p.fillRect(QRectF(6, top + 5, right - 6, RowTall() - 1), Faded(style.accent, 0.25));
            }
            p.save();
            p.setClipping(false);
            draw_row(*carried, top, false, true);
            if (drag_ids.size() > 1) {
                Put(p, style.mono_small, kind_left - 12, Middle(style.mono_small, top + RowTall() / 2), QStringLiteral("+%1").arg(drag_ids.size() - 1), SmallAccent(style), 1);
            }
            p.restore();
        }
    }
    p.restore();
    if (shown.isEmpty()) {
        const bool none_installed = others == 0 && kind < 0 && state == AnyState && search->text().trimmed().isEmpty();
        const QString said = !none_installed ? QStringLiteral("No matching dictionaries")
                             : work.busy     ? QStringLiteral("Dictionaries will appear here as they are imported.")
                                             : QStringLiteral("No dictionaries yet");
        p.setFont(style.row);
        p.setPen(style.muted);
        p.drawText(QRectF(TitleLeft(), ListTop() + 14, std::max(120.0, right - TitleLeft()), 80),
                   Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, said);
    }
    // Where the list stands in its rows.
    if (shown.size() > rows) {
        const QRectF track(W - 3, ListTop(), 2, rows * RowTall());
        p.fillRect(track, Faded(style.rule, 0.6));
        p.fillRect(QRectF(track.left() - 0.5, track.top() + track.height() * first / shown.size(), 3,
                          track.height() * rows / shown.size()),
                   style.muted);
    }

    // The foot: what is marked and what can be done to it, or the work in progress; the counts.
    const double foot = H - FootTall() + 10;
    const double foot_1 = foot + ButtonTall() / 2 + QFontMetricsF(style.mono_small).capHeight() / 2, foot_2 = foot + U(36);
    p.fillRect(QRectF(0, foot - 6, right, 1), style.rule);
    double counts_wide = 0;
    {
        const QString counts = QStringLiteral("%1 · %2 ON · %3 SHOWN")
                                   .arg(others == 1 ? QStringLiteral("1 DICTIONARY") : QStringLiteral("%1 DICTIONARIES").arg(others))
                                   .arg(on_count)
                                   .arg(shown.size());
        counts_wide = Put(p, style.mono_small, right, foot_2, counts, style.muted, 1);
    }
    if (work.busy) {
        // The banner above the list says it all; the foot waits.
        Put(p, style.mono_small, 0, foot_1, QStringLiteral("PLEASE WAIT WHILE THIS FINISHES"), style.muted);
    } else {
        const QList<qint64> target = Target();
        const int n = static_cast<int>(target.size());
        const bool have = n > 0;
        double bx = right;
        if (moving) {
            // Moving: what the keys do, and the two ways out.
            double mx = button(right, foot, QStringLiteral("CANCEL"), false, true, [this] { EndMove(false); }) - 4;
            mx = button(mx, foot, QStringLiteral("DONE"), true, true, [this] { EndMove(true); }) - 12;
            Put(p, style.mono_small, 0, foot_1,
                Fit(QStringLiteral("MOVING %1 · ↑ ↓ MOVE · PGUP/PGDN JUMP 10 · HOME/END TOP/BOTTOM").arg(moving_ids.size()),
                    style.mono_small, mx),
                style.ink);
            return;
        }
        // Show footer batch-action buttons only while rows are marked, keeping only actions not
        // already directly clickable on rows (single-row edits use inline controls, drag-drop, or
        // the context menu; Home/End jump to top/bottom in move mode).
        if (!marked.isEmpty()) {
            bx = button(bx, foot, QStringLiteral("DELETE…"), false, have, [this] { AskDelete(Target()); }) - 6;
            bx = button(bx, foot, QStringLiteral("MOVE…"), false, have, [this] { BeginMove(); }) - 6;
            bx = button(bx, foot, QStringLiteral("OFF"), false, have, [this] { Switch(Target(), false); }) - 4;
            bx = button(bx, foot, QStringLiteral("ON"), false, have, [this] { Switch(Target(), true); }) - 12;
        } else if (const bool back = history.CanUndo(Order()), forward = history.CanRedo(Order()); back || forward) {
            // Each change of the order since the page was opened, back and forward again.
            bx = button(bx, foot, QStringLiteral("REDO"), false, forward, [this] { Redo(); }) - 6;
            bx = button(bx, foot, QStringLiteral("UNDO"), false, back, [this] { Undo(); }) - 12;
        }
        QString said;
        if (!marked.isEmpty()) {
            // Marks a filter hides still count: said, so that nothing is changed unseen.
            int hidden = static_cast<int>(marked.size());
            for (int i : shown) {
                hidden -= marked.contains(all[i].id) ? 1 : 0;
            }
            said = hidden > 0 ? QStringLiteral("%1 SELECTED · %2 HIDDEN").arg(marked.size()).arg(hidden)
                              : QStringLiteral("%1 SELECTED").arg(marked.size());
        } else if (const DictionaryEntry* here = EntryOf(current)) {
            said = here->title;
        }
        const QFont& said_font = marked.isEmpty() ? style.row : style.mono_small;
        Put(p, said_font, 0, Middle(said_font, foot + ButtonTall() / 2), Fit(said, said_font, bx), marked.isEmpty() ? style.muted : style.ink);
        // Summary of the focused dictionary: author, revision, card category, and click-to-copy marker.
        if (const DictionaryEntry* here = EntryOf(current); here != nullptr && marked.isEmpty()) {
            QStringList parts;
            if (CardsUsed() && !here->category.isEmpty()) {
                parts.append((here->category == QStringLiteral("exclude") ? QStringLiteral("NEVER ON CARDS")
                                                                           : QStringLiteral("LANGUAGE: %1").arg(here->category.toUpper())) +
                             (here->category_chosen ? QString() : QStringLiteral(" (AUTOMATIC)")));
            }
            if (!here->author.isEmpty()) {
                parts.append(here->author.toUpper());
            }
            if (!here->revision.isEmpty()) {
                parts.append(here->revision.toUpper());
            }
            const QString& marker = here->marker;
            const double room = right - counts_wide - 20;
            const QString marker_said = marker.isEmpty() ? QString() : QStringLiteral("{%1}").arg(marker);
            const double marker_wide = marker.isEmpty() ? 0 : std::min(room * 0.6, QFontMetricsF(style.mono_small).horizontalAdvance(marker_said));
            double lx = 0;
            if (!parts.isEmpty()) {
                const QString said_parts = parts.join(QStringLiteral(" · ")) + (marker.isEmpty() ? QString() : QStringLiteral(" · "));
                lx = Put(p, style.mono_small, 0, foot_2, Fit(said_parts, style.mono_small, room - marker_wide), style.muted);
            }
            if (!marker.isEmpty()) {
                const bool over = hover_hit == hits.size();
                const double wide = Put(p, style.mono_small, lx, foot_2, Fit(marker_said, style.mono_small, marker_wide + 1), over ? style.ink : style.muted);
                p.fillRect(QRectF(lx, foot_2 + 3, wide, 1), over ? style.ink : Faded(style.muted, 0.5));
                hits.append({QRectF(lx - 4, foot_2 - U(12), wide + 8, U(16)), [this, marker_said] {
                                 QGuiApplication::clipboard()->setText(marker_said);
                                 Play(1);
                                 if (say) {
                                     say(QStringLiteral("Copied %1").arg(marker_said));
                                 }
                             }});
            }
        }
    }
    if (problems_open && !shelf->Problems().isEmpty()) {
        // What could not be imported, each in full: over the list, until put away.
        const QStringList problems = shelf->Problems();
        const QRectF box(0, ListTop() - 2, right, Rows() * RowTall() + 2);
        p.fillRect(box, style.raised.alpha() > 0 ? style.raised : style.ground);
        p.setPen(QPen(style.rule, 1));
        p.setBrush(QBrush(Qt::NoBrush));
        p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        Put(p, style.head, 16, box.top() + U(22), problems.size() == 1 ? QStringLiteral("1 DICTIONARY COULDN'T BE IMPORTED")
                                                                    : QStringLiteral("%1 DICTIONARIES COULDN'T BE IMPORTED").arg(problems.size()),
            style.muted);
        button(box.right() - 12, box.top() + 8, QStringLiteral("CLOSE"), false, true, [this] { Play(2); problems_open = false; update(); });
        p.setFont(style.mono_small);
        p.setPen(style.ink);
        double y = box.top() + U(44);
        for (int idx = 0; idx < problems.size(); ++idx) {
            const double reserve = idx + 1 < problems.size() ? 24 : 8;
            const QRectF room(16, y, box.width() - 32, box.bottom() - y - reserve);
            if (room.height() < 14) {
                Put(p, style.mono_small, 16, box.bottom() - 10, QStringLiteral("+ %1 more").arg(problems.size() - idx), style.muted);
                break;
            }
            QRectF used;
            p.drawText(room, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, problems[idx], &used);
            y = used.bottom() + 10;
        }
    } else if (updates_open && !shelf->PendingUpdates().isEmpty()) {
        // Preview what will be updated and its revisions before downloading or replacing anything.
        const QList<DictionaryUpdate> pending = shelf->PendingUpdates();
        const QStringList lines = DictionarySetup::UpdatePreviewLines(pending);
        const QRectF box(0, ListTop() - 2, right, Rows() * RowTall() + 2);
        p.fillRect(box, style.raised.alpha() > 0 ? style.raised : style.ground);
        p.setPen(QPen(style.rule, 1));
        p.setBrush(QBrush(Qt::NoBrush));
        p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        Put(p, style.head, 16, box.top() + U(22),
            pending.size() == 1 ? QStringLiteral("1 DICTIONARY UPDATE")
                                : QStringLiteral("%1 DICTIONARY UPDATES").arg(pending.size()),
            style.muted);
        double bx = button(box.right() - 12, box.top() + 8, QStringLiteral("UPDATE"), true, editable, [this] {
            Play(1);
            updates_open = false;
            shelf->ApplyUpdates();
        }) - 8;
        button(bx, box.top() + 8, QStringLiteral("NOT NOW"), false, true, [this] {
            Play(2);
            updates_open = false;
            update();
        });
        p.setFont(style.mono_small);
        p.setPen(style.ink);
        double y = box.top() + U(44);
        for (int idx = 0; idx < lines.size(); ++idx) {
            const double reserve = idx + 1 < lines.size() ? 24 : 8;
            const QRectF room(16, y, box.width() - 32, box.bottom() - y - reserve);
            if (room.height() < 14) {
                Put(p, style.mono_small, 16, box.bottom() - 10, QStringLiteral("+ %1 more").arg(lines.size() - idx), style.muted);
                break;
            }
            QRectF used;
            p.drawText(room, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, lines[idx], &used);
            y = used.bottom() + 10;
        }
    }
    kind_menu.PaintList(p, H, style.mono_small, style.head, style);
    cards_menu.PaintList(p, H, style.mono_small, style.head, style);
}

void DictionaryPanel::PaintEmpty(QPainter& p, int names) {
    // Nothing to look words up in: what would do it, and the two ways to get it.
    const double left = 0, wide = std::min(560.0 * Grown(), Width() - Bar);
    double y = ToolbarTall() + 54;
    QFont title = style.row, text = style.row;
    title.setPixelSize(static_cast<int>(std::lround(MenuText::Px(19))));
    text.setPixelSize(static_cast<int>(std::lround(MenuText::Px(14))));
    y += QFontMetricsF(title).ascent();
    Put(p, title, left, y, QStringLiteral("No dictionaries yet"), style.ink);
    y += QFontMetricsF(title).descent() + 8;
    const QList<RecommendedEntry> offered = shelf->Recommended();
    QStringList said;
    int megabytes = 0;
    for (const RecommendedEntry& one : offered) {
        said.append(QStringLiteral("%1 (%2)").arg(one.name, one.gives.toLower()));
        megabytes += one.chosen ? one.megabytes : 0;
    }
    QString body = QStringLiteral("Add a dictionary to look up words.");
    if (said.size() > 1) {
        const QString last = said.takeLast();
        body += QStringLiteral(" %1 and %2 are free.").arg(said.join(QStringLiteral(", ")), last);
    }
    // An earlier version's dictionary file is no longer read: with it still there, the page says
    // why it is empty.
    if (QFileInfo::exists(SharedFolder() + QStringLiteral("/reader_dict.db"))) {
        body += QStringLiteral(" Dictionaries from an older version must be imported again.");
    }
    p.setFont(text);
    p.setPen(style.muted);
    QRectF used;
    p.drawText(QRectF(left, y, wide, 200), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, body, &used);
    y = used.bottom() + 16;
    const double tall = std::round(U(34));
    double x = left;
    const auto button = [&](int which, const QString& text, bool strong) {
        const QRectF box(x, y, QFontMetricsF(style.mono).horizontalAdvance(text) + U(32), tall);
        const bool over = hover_hit == hits.size(), here = active && empty_at == which;
        if (strong) {
            p.fillRect(box, over ? style.ink : style.accent);
        } else {
            p.setPen(QPen(over ? style.ink : style.rule, 1));
            p.setBrush(over ? QBrush(Faded(style.ink, 0.08)) : QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        if (here) {
            p.setPen(QPen(style.ink, 1.25));
            p.setBrush(Qt::NoBrush);
            p.drawRect(strong ? box.adjusted(3, 3, -3, -3) : box.adjusted(0.6, 0.6, -0.6, -0.6)); // inside: the panel ends at its left
        }
        Put(p, style.mono, box.center().x(), Middle(style.mono, box.center().y()), text, !strong ? style.ink : over ? style.ground : OnAccent(style), 2);
        hits.append({box, [this, which] { PressEmpty(which); }});
        x = box.right() + 12;
    };
    if (megabytes > 0) {
        button(0, QStringLiteral("DOWNLOAD ALL (%1 MB)").arg(megabytes), true);
    }
    button(1, ImportWord, megabytes == 0);
    if (names > 0) {
        // The names dictionaries that games installed are kept by the program; they stay in reach.
        const QString said_names = QStringLiteral("NAMES %1").arg(names);
        const double base = ChipsTop() + U(12);
        const bool over = hover_hit == hits.size();
        const double wide_names = Put(p, style.mono_small, 0, base, said_names, over ? style.ink : style.muted);
        hits.append({QRectF(-6, base - U(14), wide_names + 12, U(24)), [this] { ChooseKind(KindName(Names)); Play(0); }});
    }
}

void DictionaryPanel::mousePressEvent(QMouseEvent* event) {
    if (search->hasFocus() && parentWidget() != nullptr) {
        parentWidget()->setFocus();
    }
    if (entered) {
        entered();
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF at = Sheet(event->position());
    if (moving) {
        // Moving: the foot's two buttons, or a click anywhere else sets the rows down.
        for (const Hit& hit : hits) {
            if (hit.area.contains(at) && hit.act) {
                hit.act();
                return;
            }
        }
        EndMove(true);
        return;
    }
    if (cards_menu.Open() ? cards_menu.Press(at) : kind_menu.Press(at) || cards_menu.Press(at)) {
        update();
        return;
    }
    for (int i = hits.size() - 1; i >= 0; --i) {
        if (hits[i].area.contains(at) && hits[i].act) {
            hits[i].act();
            update();
            return;
        }
    }
    if ((problems_open || updates_open) && at.y() >= ListTop() - 2 && at.y() < ListTop() + Rows() * RowTall()) {
        return; // the details' box is over the rows
    }
    const int row = RowAt(at.y());
    if (row < 0 || Empty()) {
        return;
    }
    const DictionaryEntry& entry = all[shown[row]];
    const double right = Width() - Bar;
    if (at.x() >= right - SwitchEdge()) {
        // The switch: this one, or every marked one with it.
        const QList<qint64> ids = marked.contains(entry.id) ? Target() : QList<qint64>{entry.id};
        current = entry.id;
        Switch(ids, !entry.enabled);
        return;
    }
    const Qt::KeyboardModifiers held = event->modifiers();
    if (at.x() < CheckWide() || (held & Qt::ControlModifier)) {
        ToggleMark(entry.id);
        current = entry.id;
        Play(1);
    } else if (held & Qt::ShiftModifier) {
        SetCurrent(row, true);
    } else {
        // Plain click: focus this row and prepare to drag it (or all marked rows if it is marked).
        press_at = at;
        press_id = entry.id;
        if (!marked.contains(entry.id)) {
            marked.clear();
        }
        current = entry.id;
        anchor = entry.id;
        Play(0);
    }
    update();
}

void DictionaryPanel::mouseMoveEvent(QMouseEvent* event) {
    const QPointF at = Sheet(event->position());
    if (press_id >= 0 && (event->buttons() & Qt::LeftButton) && !shelf->Work().busy) {
        if (!dragging && std::abs(at.y() - press_at.y()) > 4) {
            // With a search or a filter too: the rows go before the row they are dropped on.
            if (EntryOf(press_id) == nullptr || EntryOf(press_id)->names) {
                if (!drag_said && say) {
                    say(QStringLiteral("Names dictionaries are managed automatically and can't be reordered"));
                    drag_said = true;
                }
            } else if (sort_by != ByPlace) {
                if (!drag_said && say) {
                    say(QStringLiteral("Sort by # to change the order"));
                    drag_said = true;
                }
            } else {
                BeginDrag();
            }
        }
        if (dragging) {
            drag_y = at.y();
            DragStep();
            return;
        }
    }
    bool changed = false;
    const bool on_kinds = kind_menu.Hover(at, changed), on_cards = cards_menu.Hover(at, changed);
    int over = -1;
    for (int i = 0; i < hits.size() && !MenuOpen(); ++i) {
        over = hits[i].act && hits[i].area.contains(at) ? i : over;
    }
    const int row = MenuOpen() ? -1 : RowAt(at.y());
    // A row can be taken and dragged: an open hand over it (a pointing one over its check box, its
    // switch and the cells a click sets), and none over a names dictionary.
    const double right = Width() - Bar;
    const bool grabbable = row >= 0 && over < 0 && at.x() >= CheckWide() && at.x() < right - SwitchEdge() && !moving &&
                           !all[shown[row]].names && !shelf->Work().busy;
    const Qt::CursorShape shape = grabbable ? Qt::OpenHandCursor : on_kinds || on_cards || over >= 0 || row >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor;
    if (cursor().shape() != shape) {
        setCursor(shape);
    }
    // A cell of a marked row, with others marked: that column of every marked row is lit.
    int column = -1;
    if (marked.size() > 1 && !moving) {
        if (over >= 0 && hits[over].column >= 0 && marked.contains(hits[over].id)) {
            column = hits[over].column;
        } else if (over < 0 && row >= 0 && at.x() >= right - SwitchEdge() && marked.contains(all[shown[row]].id)) {
            column = SwitchColumn;
        }
    }
    if (changed || over != hover_hit || row != hover_row || column != hover_column) {
        hover_hit = over;
        hover_row = row;
        hover_column = column;
        update();
    }
}

void DictionaryPanel::mouseReleaseEvent(QMouseEvent*) {
    if (dragging) {
        EndDrag(true);
        return;
    }
    if (press_id >= 0 && marked.contains(press_id) && marked.size() > 1) {
        // A plain click on one of several marked rows, not dragged: that row alone, as in a list.
        marked = {press_id};
    }
    press_id = -1;
    drop_gap = -1;
    drag_said = false;
    update();
}

void DictionaryPanel::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || problems_open || updates_open || moving || MenuOpen()) {
        return;
    }
    const QPointF at = Sheet(event->position());
    const double right = Width() - Bar;
    if (at.x() >= CheckWide() && at.x() < right - SwitchEdge() && RowAt(at.y()) >= 0) {
        Actions();
    }
}

void DictionaryPanel::leaveEvent(QEvent*) {
    hover_hit = -1;
    hover_row = -1;
    hover_column = -1;
    update();
}

void DictionaryPanel::wheelEvent(QWheelEvent* event) {
    if (MenuOpen()) {
        return;
    }
    const int steps = -event->angleDelta().y() / 40;
    first = std::clamp(first + (steps == 0 ? (event->angleDelta().y() < 0 ? 1 : -1) : steps), 0,
                       std::max(0, (dragging ? DragSlots() : static_cast<int>(shown.size())) - Rows()));
    if (dragging) {
        DragStep();
        return;
    }
    hover_row = RowAt(Sheet(event->position()).y());
    update();
}

void DictionaryPanel::ExportSetup(const QString& path) {
    const QList<DictionaryEntry> list = shelf->List();
    const int count = static_cast<int>(std::count_if(list.begin(), list.end(), [](const DictionaryEntry& e) { return !e.names; }));
    QSaveFile file(path);
    if (count == 0 || !file.open(QIODevice::WriteOnly) ||
        file.write(DictionarySetup::Write(list, QDateTime::currentDateTimeUtc().toString(Qt::ISODate))) < 0 || !file.commit()) {
        Play(3);
        if (say) {
            say(count == 0 ? QStringLiteral("No dictionaries to export") : QStringLiteral("Couldn't write %1").arg(path));
        }
        return;
    }
    Play(1);
    if (say) {
        say(count == 1 ? QStringLiteral("Exported the setup of 1 dictionary")
                       : QStringLiteral("Exported the setup of %1 dictionaries").arg(count));
    }
}

void DictionaryPanel::ImportSetup(const QString& path) {
    if (shelf->Work().busy) {
        Play(3);
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        Play(3);
        if (say) {
            say(QStringLiteral("Couldn't read %1").arg(path));
        }
        return;
    }
    const DictionarySetup::Plan plan = DictionarySetup::Read(file.readAll(), shelf->List());
    if (!plan.error.isEmpty()) {
        Play(3);
        if (say) {
            say(plan.error);
        }
        return;
    }
    // The order first (kept for undo), then each setting, grouped by value as the page sets them.
    if (plan.order != Order()) {
        Reordered(plan.order);
    }
    QHash<QString, QList<qint64>> kinds_to, folds_to, categories_to;
    QList<qint64> on, off;
    for (const DictionarySetup::Setting& one : plan.settings) {
        (one.enabled ? on : off).append(one.id);
        kinds_to[one.kind].append(one.id);
        folds_to[one.fold].append(one.id);
        categories_to[one.category].append(one.id);
        const DictionaryEntry* entry = EntryOf(one.id);
        if (entry == nullptr || entry->own_name != one.name) {
            shelf->SetOwnName(one.id, one.name);
        }
        if (entry == nullptr || entry->own_css != one.css) {
            shelf->SetOwnCss(one.id, one.css);
        }
    }
    if (!on.isEmpty()) {
        shelf->SetEnabled(on, true);
    }
    if (!off.isEmpty()) {
        shelf->SetEnabled(off, false);
    }
    for (auto it = kinds_to.cbegin(); it != kinds_to.cend(); ++it) {
        if (const QList<qint64> to = TypeTarget(it.value()); !to.isEmpty()) {
            shelf->SetKind(to, it.key());
        }
    }
    for (auto it = folds_to.cbegin(); it != folds_to.cend(); ++it) {
        if (const QList<qint64> to = TypeTarget(it.value()); !to.isEmpty()) {
            shelf->SetFold(to, it.key());
        }
    }
    for (auto it = categories_to.cbegin(); it != categories_to.cend(); ++it) {
        if (const QList<qint64> to = CardsTarget(it.value()); !to.isEmpty()) {
            shelf->SetCategory(to, it.key());
        }
    }
    Play(1);
    if (say) {
        QStringList parts{plan.settings.size() == 1 ? QStringLiteral("Setup imported for 1 dictionary")
                                                    : QStringLiteral("Setup imported for %1 dictionaries").arg(plan.settings.size())};
        if (!plan.missing.isEmpty()) {
            parts.append(QStringLiteral("%1 not installed").arg(plan.missing.size()));
        }
        if (plan.left > 0) {
            parts.append(QStringLiteral("%1 not in the file").arg(plan.left));
        }
        say(parts.join(QStringLiteral(" · ")));
    }
    Reload();
}

} // namespace Home

