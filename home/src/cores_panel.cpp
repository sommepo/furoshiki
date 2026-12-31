// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QUrl>
#include <QWheelEvent>
#include "cores_panel.h"
#include "paint_util.h"
#include "panel_paint.h"

namespace Home {
namespace {

// In the sheet's units, grown with the menus' text.
double ToolbarTall() { return U(30); }
double ButtonTall() { return std::round(U(24)); }
double ChipsTop() { return U(30) + 10; }
double FiltersTop() { return ChipsTop() + U(30); }
double WorkTall() { return U(34); }
double RowTall() { return std::round(U(25)); }
double FootTall() { return U(40); }
double CheckLeft() { return U(28); }
constexpr double Bar = 10;

/// The installed revision as the rows say it: "2.3 · r21", or what the index offers.
QString VersionOf(const CoreRow& row) {
    const QString version = PlainVersion(row.installed ? row.version : row.latest_version, row.name.isEmpty() ? row.id : row.name);
    const int revision = row.installed ? row.revision : row.latest;
    if (revision <= 0) {
        return version;
    }
    return version.isEmpty() ? QStringLiteral("r%1").arg(revision) : QStringLiteral("%1 · r%2").arg(version).arg(revision);
}

bool Accented(const CoreRow& row) {
    return row.Update() || !row.pending.isEmpty() || row.crashed;
}

} // namespace

CoresPanel::CoresPanel(QWidget* parent, CoreShelf* shelf_) : QWidget(parent), shelf(shelf_) {
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    search = new QLineEdit(this);
    search->setPlaceholderText(QStringLiteral("Search cores"));
    search->setClearButtonEnabled(true);
    search->setFrame(false);
    search->installEventFilter(this);
    connect(search, &QLineEdit::textChanged, this, [this] {
        first = 0;
        Filter();
        update();
    });
}

void CoresPanel::SetStyle(const DictionaryPanel::Style& style_) {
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

void CoresPanel::SetActive(bool on) {
    if (active != on) {
        active = on;
        update();
    }
}

double CoresPanel::Width() const {
    return width() / std::max(0.01, style.scale);
}

double CoresPanel::Height() const {
    return height() / std::max(0.01, style.scale);
}

void CoresPanel::resizeEvent(QResizeEvent*) {
    PlaceSearch();
}

QString CoresPanel::CheckWord(bool short_words) {
    return short_words ? QStringLiteral("UPDATES") : QStringLiteral("CHECK FOR UPDATES");
}

void CoresPanel::PlaceSearch() {
    const double s = style.scale;
    double wide = 300.0;
    if (width() > 0) {
        const QFontMetricsF fm(style.mono);
        int updates = 0;
        for (const CoreRow& row : all) {
            updates += row.Update() ? 1 : 0;
        }
        double buttons = 0;
        if (options) {
            buttons += fm.horizontalAdvance(QStringLiteral("DEFAULT SETTINGS")) + U(20) + 18;
        }
        if (updates > 0) {
            buttons += fm.horizontalAdvance(QStringLiteral("UPDATE ALL %1").arg(updates)) + U(20) + 6;
        }
        buttons += fm.horizontalAdvance(QStringLiteral("FROM FILE…")) + U(20) + 6;
        const auto total = [&](bool short_words) { return buttons + fm.horizontalAdvance(CheckWord(short_words)) + U(20); };
        tight = Width() - Bar - total(false) - 16.0 < 170.0;
        wide = std::clamp(Width() - Bar - total(tight) - 16.0, 0.0, 300.0);
    }
    search->setGeometry(QRectF(0, 0, wide * s, ToolbarTall() * s).toRect());
    search->setVisible(open.isEmpty() && wide >= 60.0);
}

QPointF CoresPanel::Sheet(const QPointF& at) const {
    return at / std::max(0.01, style.scale);
}

void CoresPanel::Play(int which) const {
    if (sound) {
        sound(which);
    }
}

void CoresPanel::Reload() {
    if (!asked) {
        asked = true; // the index fetched once when the page is first shown
        shelf->Refresh();
    }
    all = shelf->Cores();
    QSet<QString> present;
    for (const CoreRow& row : all) {
        present.insert(row.id);
    }
    marked.intersect(present);
    missing = MissingFor(all, needed ? needed() : QSet<QString>()).ids;
    MarksChanged();
    CountGames();
    Filter();
    PlaceSearch();
    update();
}

void CoresPanel::CountGames() {
    counts.clear();
    game_lines.clear();
    any_supported = false;
    if (!games) {
        return;
    }
    // A game of several discs is one line, as on the Game scripts page (DiscRowTitle).
    QHash<QString, int> line_of;
    for (const ScriptGame& game : games()) {
        if (game.console.isEmpty()) {
            continue;
        }
        const bool supported = game.in_list || game.script != ScriptGame::Script::None;
        any_supported = any_supported || supported;
        const QString title = DiscRowTitle(game.title);
        const QString key = game.console + QLatin1Char('|') + title.toCaseFolded();
        QList<GameLine>& lines = game_lines[game.console];
        const auto found = line_of.constFind(key);
        if (title.isEmpty() || found == line_of.constEnd()) {
            line_of.insert(key, static_cast<int>(lines.size()));
            lines.append({title.isEmpty() ? game.title : title, game.id, game.in_library, supported});
            continue;
        }
        GameLine& line = lines[found.value()];
        line.supported = line.supported || supported;
        if (game.in_library && !line.in_library) {
            line.in_library = true;
            line.id = game.id;
        }
    }
    for (auto at = game_lines.begin(); at != game_lines.end(); ++at) {
        std::stable_sort(at->begin(), at->end(), [](const GameLine& a, const GameLine& b) {
            if (a.in_library != b.in_library) {
                return a.in_library;
            }
            return a.title.localeAwareCompare(b.title) < 0;
        });
        Counts& c = counts[at.key()];
        for (const GameLine& line : *at) {
            c.in_library += line.in_library ? 1 : 0;
            c.supported += line.supported ? 1 : 0;
        }
    }
}

void CoresPanel::Filter() {
    shown.clear();
    const QString text = search->text().trimmed();
    for (int i = 0; i < all.size(); ++i) {
        const CoreRow& row = all[i];
        if ((kind == Consoles && row.pc_engine) || (kind == PcEngines && !row.pc_engine)) {
            continue;
        }
        if ((state == Installed && !row.installed) || (state == NotInstalled && row.installed) || (state == Updates && !row.Update())) {
            continue;
        }
        if (!text.isEmpty() && !row.system.contains(text, Qt::CaseInsensitive) && !row.name.contains(text, Qt::CaseInsensitive) &&
            !row.id.contains(text, Qt::CaseInsensitive)) {
            continue;
        }
        shown.append(i);
    }
    if (sort_by != ByDefault) {
        std::stable_sort(shown.begin(), shown.end(), [this](int a, int b) {
            const CoreRow& x = all[a];
            const CoreRow& y = all[b];
            int cmp = 0;
            switch (sort_by) {
            case BySystem: cmp = x.system.localeAwareCompare(y.system); break;
            case ByCore: cmp = x.name.localeAwareCompare(y.name); break;
            case ByVersion: cmp = VersionOf(x).localeAwareCompare(VersionOf(y)); break;
            case BySize: {
                const qint64 sx = x.installed ? x.installed_size : x.download_size;
                const qint64 sy = y.installed ? y.installed_size : y.download_size;
                cmp = sx < sy ? -1 : sx > sy ? 1 : 0;
                break;
            }
            case ByLibrary: {
                const int lx = counts.value(x.console).in_library;
                const int ly = counts.value(y.console).in_library;
                cmp = lx < ly ? -1 : lx > ly ? 1 : 0;
                break;
            }
            case BySupported: {
                const int sx = counts.value(x.console).supported;
                const int sy = counts.value(y.console).supported;
                cmp = sx < sy ? -1 : sx > sy ? 1 : 0;
                break;
            }
            case ByState: cmp = StateSaid(x).localeAwareCompare(StateSaid(y)); break;
            default: break;
            }
            return sort_down ? cmp > 0 : cmp < 0;
        });
    }
    const bool still = std::any_of(shown.begin(), shown.end(), [this](int i) { return all[i].id == current; });
    if (!still) {
        current = shown.isEmpty() ? QString() : all[shown.first()].id;
    }
    first = std::clamp(first, 0, std::max(0, static_cast<int>(shown.size()) - Rows()));
}

void CoresPanel::SortBy(SortColumn column) {
    if (sort_by == column) {
        sort_down = !sort_down;
    } else {
        sort_by = column;
        sort_down = column == BySize || column == ByLibrary || column == BySupported;
    }
    first = 0;
    Filter();
    Play(0);
    update();
}

const CoreRow* CoresPanel::RowOf(const QString& id) const {
    for (const CoreRow& row : all) {
        if (row.id == id) {
            return &row;
        }
    }
    return nullptr;
}

const CoreRow* CoresPanel::RowForConsole(const QString& console) const {
    for (const CoreRow& row : all) {
        if (row.console == console) {
            return &row;
        }
    }
    return nullptr;
}

int CoresPanel::LibraryCount(const QString& console) const {
    return counts.value(console).in_library;
}

QString CoresPanel::StateSaid(const CoreRow& row) const {
    const CoreWork work = shelf->Work();
    if (work.busy && work.id == row.id) {
        return QStringLiteral("INSTALLING");
    }
    if (!row.pending.isEmpty()) {
        return QStringLiteral("RESTART TO APPLY");
    }
    if (row.crashed) {
        return QStringLiteral("FAILED TO START");
    }
    if (!row.installed) {
        return !row.needs_program.isEmpty() ? QStringLiteral("UPDATE FUROSHIKI") : QStringLiteral("NOT INSTALLED");
    }
    if (row.Update()) {
        return QStringLiteral("UPDATE · R%1").arg(row.latest);
    }
    if (row.local) {
        return QStringLiteral("FROM FILE");
    }
    return row.built_in ? QStringLiteral("BUILT-IN") : QStringLiteral("INSTALLED");
}

int CoresPanel::Rows() const {
    return std::max(1, static_cast<int>((Height() - FootTall() - ListTop()) / RowTall()));
}

double CoresPanel::ListTop() const {
    return FiltersTop() + U(28) + (shelf->Work().busy ? WorkTall() : 0) + U(18);
}

int CoresPanel::RowAt(double y) const {
    if (!open.isEmpty() || y < ListTop()) {
        return -1;
    }
    const int row = first + static_cast<int>((y - ListTop()) / RowTall());
    return row < shown.size() && row < first + Rows() ? row : -1;
}

void CoresPanel::Search(const QString& text) {
    search->setText(text);
}

void CoresPanel::OpenDetails(const QString& id) {
    from_options = true;
    open = id;
    current = id;
    game_first = 0;
    hover_hit = -1;
    hover_row = -1;
    PlaceSearch();
    update();
}

void CoresPanel::Back() {
    const CoreRow* row = RowOf(open);
    const QString console = row != nullptr ? row->console : QString();
    const bool to_options = from_options;
    from_options = false;
    Open({});
    if (to_options && options) {
        options(console);
    }
}

void CoresPanel::Open(const QString& id) {
    from_options = false;
    if (!id.isEmpty() && options) {
        if (const CoreRow* row = RowOf(id); row != nullptr && options(row->console)) {
            current = id;
            open.clear();
            PlaceSearch();
            update();
            return;
        }
    }
    open = id;
    if (!id.isEmpty()) {
        current = id;
    }
    game_first = 0;
    hover_hit = -1;
    hover_row = -1;
    if (search->hasFocus() && parentWidget() != nullptr) {
        parentWidget()->setFocus();
    }
    PlaceSearch();
    update();
}

void CoresPanel::Primary(const CoreRow& row) {
    if (!row.pending.isEmpty()) {
        Play(1);
        shelf->Restart();
    } else if (row.crashed && row.has_previous) {
        AskRollBack(row);
    } else if (row.Update() || (!row.installed && (row.latest > 0 || row.built_in_available))) {
        Play(1);
        shelf->Install({row.id});
    } else {
        Play(3);
    }
}

void CoresPanel::ToggleMark(const QString& id) {
    if (id.isEmpty()) {
        return;
    }
    if (!marked.remove(id)) {
        marked.insert(id);
    }
    MarksChanged();
    update();
}

void CoresPanel::MarksChanged() {
    marked_space = marked.isEmpty() ? CoreSpace() : shelf->SpaceFor(InstallableOf(Target()));
}

void CoresPanel::SelectMissing() {
    if (missing.isEmpty()) {
        Play(3);
        return;
    }
    // Every row in view, so that what is selected can be seen.
    kind = AnyKind;
    state = AnyState;
    search->clear();
    marked = QSet<QString>(missing.cbegin(), missing.cend());
    current = missing.first();
    MarksChanged();
    Filter();
    for (int i = 0; i < shown.size(); ++i) {
        if (all[shown[i]].id == current) {
            first = std::clamp(first, std::max(0, i - Rows() + 1), i);
        }
    }
    Play(1);
    update();
}

void CoresPanel::MarkAll(bool on) {
    if (!on) {
        marked.clear();
    } else {
        for (int i : shown) {
            marked.insert(all[i].id);
        }
    }
    MarksChanged();
    update();
}

QStringList CoresPanel::Target() const {
    if (!marked.isEmpty()) {
        QStringList out;
        for (const CoreRow& row : all) {
            if (marked.contains(row.id)) {
                out.append(row.id);
            }
        }
        return out;
    }
    return current.isEmpty() ? QStringList{} : QStringList{current};
}

QStringList CoresPanel::RemovableOf(const QStringList& ids) const {
    QStringList out;
    for (const QString& id : ids) {
        if (const CoreRow* row = RowOf(id); row != nullptr && row->installed && row->pending != QStringLiteral("remove")) {
            out.append(id);
        }
    }
    return out;
}

QStringList CoresPanel::InstallableOf(const QStringList& ids) const {
    QStringList out;
    for (const QString& id : ids) {
        if (const CoreRow* row = RowOf(id); row != nullptr && (row->Update() || (!row->installed && (row->latest > 0 || row->built_in_available)))) {
            out.append(id);
        }
    }
    return out;
}

void CoresPanel::InstallMany(const QStringList& ids) {
    const QStringList todo = InstallableOf(ids);
    if (todo.isEmpty() || shelf->Work().busy) {
        Play(3);
        return;
    }
    if (!shelf->SpaceFor(todo).Enough()) {
        Play(3);
        shelf->Install(todo); // starts none of them and says why; the selection stays to be changed
        MarksChanged();
        update();
        return;
    }
    Play(1);
    marked.clear();
    shelf->Install(todo);
}

void CoresPanel::AskRemoveMany(const QStringList& ids) {
    const QStringList todo = RemovableOf(ids);
    if (todo.isEmpty() || !ask || shelf->Work().busy) {
        Play(3);
        return;
    }
    if (todo.size() == 1) {
        if (const CoreRow* row = RowOf(todo.first())) {
            AskRemove(*row);
        }
        return;
    }
    QStringList names;
    for (const QString& id : todo) {
        if (const CoreRow* row = RowOf(id)) {
            names.append(row->system);
        }
    }
    AskCard::Question question;
    question.careful = true;
    question.title = QStringLiteral("Remove %1 cores?").arg(todo.size());
    question.body = QStringLiteral("%1 will be removed. Your games, saves and settings will be kept.").arg(QuotedNames(names));
    question.accept = QStringLiteral("Remove");
    Play(1);
    Card(question, [this, todo] {
        marked.clear();
        shelf->RemoveMany(todo);
    });
}

void CoresPanel::Card(AskCard::Question question, std::function<void()> yes) {
    if (entered) {
        entered();
    }
    question.page = this;
    AskCard::Open(parentWidget(), question, [yes = std::move(yes)](const QString&) { yes(); });
}

void CoresPanel::AskRemove(const CoreRow& row) {
    if (!row.installed) {
        Play(3);
        return;
    }
    Play(1);
    AskCard::Question question;
    question.careful = true;
    question.title = QStringLiteral("Remove the %1 core?").arg(row.system);
    question.body = QStringLiteral("Your games, saves and settings will be kept.");
    question.accept = QStringLiteral("Remove");
    Card(question, [this, id = row.id] {
        marked.remove(id);
        shelf->Remove(id);
    });
}

void CoresPanel::AskRollBack(const CoreRow& row) {
    if (!row.has_previous) {
        Play(3);
        return;
    }
    Play(1);
    const QString to = row.previous > 0 ? QStringLiteral("r%1").arg(row.previous) : QStringLiteral("the previous version");
    AskCard::Question question;
    question.title = QStringLiteral("Roll back the %1 core to %2?").arg(row.system, to);
    question.body = QStringLiteral("Your games, saves and settings will be kept.");
    question.accept = QStringLiteral("Roll back");
    Card(question, [this, id = row.id] { shelf->RollBack(id); });
}

void CoresPanel::AskFile(const QString& zip) {
    QString system, name, error;
    int revision = 0;
    if (!shelf->LookAtFile(zip, system, name, revision, error)) {
        Play(3);
        if (ask) {
            ask(QStringLiteral("Couldn't install from %1").arg(QFileInfo(zip).fileName()), {QStringLiteral("OK")}, 0, [](int) {},
                error.left(1).toUpper() + error.mid(1) + QLatin1Char('.'));
        }
        return;
    }
    const QString what = revision > 0 ? QStringLiteral("%1 r%2").arg(name.isEmpty() ? system : name).arg(revision)
                                      : (name.isEmpty() ? system : name);
    AskCard::Question question;
    question.careful = true;
    question.title = QStringLiteral("Install the %1 core from a file?").arg(system);
    question.body = QStringLiteral("%1 contains %2. This file didn't come from Furoshiki. Only install cores from sources you trust.")
                        .arg(QFileInfo(zip).fileName(), what);
    question.accept = QStringLiteral("Install");
    Card(question, [this, zip] { shelf->InstallFile(zip); });
}

void CoresPanel::OpenLicences(const CoreRow& row) {
    Play(1);
    if (!row.folder.isEmpty()) {
        const QString licences = row.folder + QStringLiteral("/licenses");
        const QString path = QFileInfo(licences).isDir() ? licences : row.folder + QStringLiteral("/COPYING.txt");
        if (QFileInfo::exists(path)) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
            return;
        }
    }
    if (program_licences) {
        program_licences(); // a core packaged with the program: the program's licences cover it
    }
}

void CoresPanel::OpenSource(const CoreRow& row) {
    Play(1);
    QString url = row.source_url;
    if (url.startsWith(QStringLiteral("https://github.com/")) && !row.source_commit.isEmpty()) {
        url += QStringLiteral("/tree/") + row.source_commit;
    }
    if (!url.isEmpty()) {
        QDesktopServices::openUrl(QUrl(url));
    }
}

bool CoresPanel::Key(int key) {
    if (!open.isEmpty()) {
        const CoreRow* row = RowOf(open);
        switch (key) {
        case Qt::Key_Escape:
            // While this core is being installed Esc cancels it, as the hint says (ESC CANCEL).
            if (const CoreWork work = shelf != nullptr ? shelf->Work() : CoreWork{}; work.busy && work.id == open) {
                Play(2);
                shelf->Cancel();
                return true;
            }
            [[fallthrough]];
        case Qt::Key_Backspace:
        case Qt::Key_Left:
            Play(2);
            Back();
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (row != nullptr) {
                Primary(*row);
            }
            return true;
        case Qt::Key_Delete:
            if (row != nullptr) {
                AskRemove(*row);
            }
            return true;
        case Qt::Key_Up:
        case Qt::Key_Down:
            game_first = std::max(0, game_first + (key == Qt::Key_Up ? -1 : 1));
            update();
            return true;
        case Qt::Key_F5:
            shelf->Refresh();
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
    case Qt::Key_Up:
    case Qt::Key_Down: {
        if (shown.isEmpty() || (key == Qt::Key_Up && at <= 0) || (key == Qt::Key_Down && at >= shown.size() - 1)) {
            return true;
        }
        const int to = at + (key == Qt::Key_Up ? -1 : 1);
        current = all[shown[to]].id;
        first = std::clamp(first, to - Rows() + 1, to);
        Play(0);
        update();
        return true;
    }
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Right:
        if (!current.isEmpty()) {
            Play(1);
            Open(current);
        }
        return true;
    case Qt::Key_Space:
        if (!current.isEmpty()) {
            ToggleMark(current);
            Play(1);
        }
        return true;
    case Qt::Key_A:
        if (QGuiApplication::keyboardModifiers() & Qt::ControlModifier) {
            MarkAll(true);
            Play(1);
            return true;
        }
        return false;
    case Qt::Key_M:
        SelectMissing();
        return true;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        AskRemoveMany(Target());
        return true;
    case Qt::Key_Q:
    case Qt::Key_E:
        kind = static_cast<Kind>((kind + (key == Qt::Key_Q ? 2 : 1)) % 3);
        first = 0;
        Filter();
        Play(0);
        update();
        return true;
    case Qt::Key_F5:
        Play(1);
        shelf->Refresh();
        return true;
    case Qt::Key_Slash:
    case Qt::Key_F:
        search->setFocus();
        search->selectAll();
        Play(1);
        return true;
    case Qt::Key_Escape:
        if (from_setup && from_setup()) {
            return false;
        }
        if (shelf->Work().busy) {
            shelf->Cancel();
            Play(2);
            return true;
        }
        if (!marked.isEmpty()) {
            MarkAll(false);
            Play(2);
            return true;
        }
        return false;
    default:
        return false;
    }
}

QList<QPair<QString, int>> CoresPanel::KeyHints() const {
    if (!open.isEmpty()) {
        QList<QPair<QString, int>> hints;
        const CoreRow* row = RowOf(open);
        const CoreWork work = shelf->Work();
        const bool busy_here = work.busy && work.id == open;
        if (row != nullptr && !busy_here) {
            if (!row->pending.isEmpty()) {
                hints.append({QStringLiteral("ENTER RESTART"), Qt::Key_Return});
            } else if (row->Update()) {
                hints.append({QStringLiteral("ENTER UPDATE"), Qt::Key_Return});
            } else if (!row->installed && (row->latest > 0 || row->built_in_available)) {
                hints.append({QStringLiteral("ENTER INSTALL"), Qt::Key_Return});
            }
            if (row->installed && row->pending != QStringLiteral("remove")) {
                hints.append({QStringLiteral("DEL REMOVE"), Qt::Key_Delete});
            }
        }
        hints.append({busy_here ? QStringLiteral("ESC CANCEL") : QStringLiteral("ESC CORES"), Qt::Key_Escape});
        return hints;
    }
    QList<QPair<QString, int>> hints = {{QStringLiteral("↑"), Qt::Key_Up},
                                        {QStringLiteral("↓ ROW"), Qt::Key_Down},
                                        {QStringLiteral("SPACE MARK"), Qt::Key_Space},
                                        {QStringLiteral("ENTER OPEN"), Qt::Key_Return}};
    if (!RemovableOf(Target()).isEmpty() && !shelf->Work().busy) {
        hints.append({QStringLiteral("DEL REMOVE"), Qt::Key_Delete});
    }
    if (!missing.isEmpty() && !shelf->Work().busy) {
        hints.append({QStringLiteral("M SELECT MISSING"), Qt::Key_M});
    }
    hints.append({QStringLiteral("Q E KIND"), Qt::Key_E});
    hints.append({QStringLiteral("F5 CHECK"), Qt::Key_F5});
    hints.append({QStringLiteral("/ SEARCH"), Qt::Key_Slash});
    hints.append({from_setup && from_setup() ? QStringLiteral("ESC SETUP")
                  : shelf->Work().busy ? QStringLiteral("ESC CANCEL")
                  : !marked.isEmpty() ? QStringLiteral("ESC UNMARK")
                                      : QStringLiteral("ESC SECTIONS"),
                  Qt::Key_Escape});
    return hints;
}

bool CoresPanel::eventFilter(QObject* watched, QEvent* event) {
    if (watched == search && event->type() == QEvent::KeyPress) {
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

void CoresPanel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.scale(style.scale, style.scale);
    hits.clear();
    if (const CoreRow* row = open.isEmpty() ? nullptr : RowOf(open); row != nullptr) {
        PaintCore(p, *row);
    } else {
        if (!open.isEmpty()) {
            open.clear(); // the core is gone (removed): back to the list
            PlaceSearch();
        }
        PaintList(p);
    }
}

CoresPanel::Columns CoresPanel::LayColumns(double right) const {
    Columns out{right * 0.27, right * 0.40, right * 0.60, right * 0.70, right * 0.80, right * 0.83};
    if (Grown() <= 1) {
        return out;
    }
    // Large text: each column as wide as what is in it, from the right, and the systems' names whole.
    // The versions go first where that leaves too little; a core's own page has them.
    const QFontMetricsF names(style.row), small(style.mono_small), heads(style.head);
    double system = 0, core = heads.horizontalAdvance(QStringLiteral("CORE ↓")), version = heads.horizontalAdvance(QStringLiteral("VERSION ↓")),
           size = heads.horizontalAdvance(QStringLiteral("SIZE ↓")), state_wide = heads.horizontalAdvance(QStringLiteral("STATE ↓"));
    for (const CoreRow& row : all) {
        system = std::max(system, names.horizontalAdvance(row.system));
        core = std::max(core, small.horizontalAdvance(row.name.toUpper()));
        version = std::max(version, small.horizontalAdvance(VersionOf(row).toUpper()));
        size = std::max(size, small.horizontalAdvance(SizeSaid(row.installed ? row.installed_size : row.download_size)));
        state_wide = std::max(state_wide, small.horizontalAdvance(StateSaid(row)));
    }
    constexpr double Gap = 14;
    out.state = right - state_wide - 20;
    out.supported = out.state - Gap - 4;
    out.library = out.supported - heads.horizontalAdvance(QStringLiteral("SUPPORTED ↓")) - Gap;
    out.size = out.library - heads.horizontalAdvance(QStringLiteral("IN LIBRARY ↓")) - Gap;
    out.version = out.size - size - Gap - version;
    out.core = out.version - Gap - core;
    if (out.core - Gap - CheckLeft() < system) {
        out.versions = false;
        out.version = out.size - size;
        out.core = out.version - Gap - core;
    }
    // Room to spare goes between the names and the cores.
    out.core = std::max(out.core, CheckLeft() + std::min(system, right * 0.3));
    return out;
}

void CoresPanel::PaintList(QPainter& p) {
    const double W = Width(), H = Height();
    const double right = W - Bar;
    const auto button = [&](double x_right, double y, const QString& text, bool strong, bool enabled, std::function<void()> act) {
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
        Put(p, style.mono, box.center().x(), Middle(style.mono, box.center().y()), text, strong && enabled ? (over ? style.ground : OnAccent(style)) : enabled ? style.ink : Faded(style.muted, 0.6), 2);
        hits.append({box, enabled ? std::move(act) : std::function<void()>()});
        return box.left();
    };
    const CoreWork work = shelf->Work();
    int updates = 0, installed = 0, consoles = 0, engines = 0;
    for (const CoreRow& row : all) {
        updates += row.Update() ? 1 : 0;
        installed += row.installed ? 1 : 0;
        consoles += row.pc_engine ? 0 : 1;
        engines += row.pc_engine ? 1 : 0;
    }
    double x = right;
    const double bar_y = (ToolbarTall() - ButtonTall()) / 2;
    // The options under every core's own (the home page's Default settings).
    if (options) {
        x = button(x, bar_y, QStringLiteral("DEFAULT SETTINGS"), false, true, [this] {
                Play(1);
                options(QString());
            }) - 18;
    }
    if (updates > 0) {
        x = button(x, bar_y, QStringLiteral("UPDATE ALL %1").arg(updates), true, !work.busy, [this] {
                QStringList ids;
                for (const CoreRow& row : all) {
                    if (row.Update()) {
                        ids.append(row.id);
                    }
                }
                Play(1);
                shelf->Install(ids);
            }) - 6;
    }
    x = button(x, bar_y, QStringLiteral("FROM FILE…"), false, !work.busy, [this] {
            Play(1);
            if (files_ask) {
                files_ask();
            }
        }) - 6;
    button(x, bar_y, CheckWord(tight), false, !work.busy, [this] {
        Play(1);
        shelf->Refresh();
    });

    // The kinds, a segmented bar; the states, chips under it.
    {
        double cx = 0;
        const auto segment = [&](const QString& text, int n, bool on, Kind to) {
            const QString said = QStringLiteral("%1 %2").arg(text).arg(n);
            const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(said) + U(16);
            const QRectF box(cx, ChipsTop(), wide, U(22));
            const bool over = hover_hit == hits.size();
            if (on) {
                p.fillRect(box, style.ink);
            } else if (over) {
                p.fillRect(box, Faded(style.ink, 0.08));
            }
            p.setPen(QPen(style.rule, 1));
            p.setBrush(QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
            Put(p, style.mono_small, box.center().x(), Middle(style.mono_small, box.center().y()), said, on ? style.ground : over ? style.ink : style.muted, 2);
            hits.append({box, [this, to] {
                             kind = to;
                             first = 0;
                             Filter();
                             Play(0);
                         }});
            cx += wide - 1;
        };
        segment(QStringLiteral("ALL"), static_cast<int>(all.size()), kind == AnyKind, AnyKind);
        segment(QStringLiteral("CONSOLES"), consoles, kind == Consoles, Consoles);
        if (engines > 0 || kind == PcEngines) {
            segment(QStringLiteral("PC"), engines, kind == PcEngines, PcEngines);
        }
        double sx = 0;
        const std::pair<State, const char*> filters[] = {
            {AnyState, "ALL"}, {Installed, "INSTALLED"}, {NotInstalled, "NOT INSTALLED"}, {Updates, "UPDATES"}};
        for (const auto& [which, name] : filters) {
            const QString said = QString::fromLatin1(name);
            const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(said);
            const bool on = state == which, over = hover_hit == hits.size();
            Put(p, style.mono_small, sx, FiltersTop() + U(12), said, on || over ? style.ink : style.muted);
            if (on) {
                p.fillRect(QRectF(sx, FiltersTop() + U(17), wide, 2), style.accent);
            }
            hits.append({QRectF(sx - 6, FiltersTop() - 2, wide + 12, U(24)), [this, to = which] {
                             state = to;
                             first = 0;
                             Filter();
                             Play(0);
                         }});
            sx += wide + 22;
        }
    }
    if (!missing.isEmpty() && !work.busy) {
        button(right, ChipsTop() - 1, QStringLiteral("SELECT MISSING %1").arg(missing.size()), false, true, [this] { SelectMissing(); });
    }

    // A download running: what, how far, and Cancel.
    double head = FiltersTop() + U(28);
    if (work.busy) {
        const QRectF band(0, head, right, WorkTall() - 6);
        p.fillRect(band, style.raised.alpha() > 0 ? style.raised : Faded(style.ink, 0.06));
        QString said = work.doing.toUpper();
        if (work.total > 0 && work.done > 0 && work.done < work.total) {
            const QString done = SizeSaid(work.done), total = SizeSaid(work.total);
            said += QStringLiteral(" · %1 OF %2").arg(done.right(2) == total.right(2) ? done.chopped(3) : done, total);
        }
        if (work.queued > 0) {
            said += QStringLiteral(" · %1 MORE").arg(work.queued);
        }
        Put(p, style.mono_small, 10, head + U(12), said, style.ink);
        const double bar_right = right - U(90);
        p.fillRect(QRectF(10, head + U(19), bar_right - 10, 3), Faded(style.ink, 0.16));
        if (work.total > 0) {
            const double part = std::clamp(static_cast<double>(work.done) / static_cast<double>(work.total), 0.0, 1.0);
            p.fillRect(QRectF(10, head + U(19), (bar_right - 10) * part, 3), style.accent);
        }
        button(right - 8, head + 2, QStringLiteral("CANCEL"), false, true, [this] {
            Play(2);
            shelf->Cancel();
        });
        head += WorkTall();
    }

    const Columns columns = LayColumns(right);
    const double system_left = CheckLeft(), core_left = columns.core, version_left = columns.version, size_right = columns.size,
                 library_right = columns.library, supported_right = columns.supported, state_left = columns.state;
    const bool every = !shown.isEmpty() && std::all_of(shown.begin(), shown.end(), [this](int i) { return marked.contains(all[i].id); });
    {
        const QRectF box(7, head + U(9) - U(5.5), U(11), U(11));
        PaintMark(p, box, every, style.muted, style);
        hits.append({box.adjusted(-6, -6, 6, 6), [this, every] {
                         MarkAll(!every);
                         Play(1);
                     }});
    }
    const auto head_cell = [&](double x, const QString& text, SortColumn column, int align) {
        const bool over = hover_hit == hits.size(), on = sort_by == column;
        const QString said = on ? text + (sort_down ? QStringLiteral(" ↓") : QStringLiteral(" ↑")) : text;
        const double wide = QFontMetricsF(style.head).horizontalAdvance(said);
        const double from = align == 1 ? x - wide : x;
        Put(p, style.head, x, Middle(style.head, head + U(9)), said, on || over ? style.ink : style.muted, align);
        hits.append({QRectF(from - 4, head, wide + 8, U(18)), [this, column] { SortBy(column); }});
    };
    head_cell(system_left, QStringLiteral("SYSTEM"), BySystem, 0);
    head_cell(core_left, QStringLiteral("CORE"), ByCore, 0);
    if (columns.versions) {
        head_cell(version_left, QStringLiteral("VERSION"), ByVersion, 0);
    }
    head_cell(size_right, QStringLiteral("SIZE"), BySize, 1);
    head_cell(library_right, QStringLiteral("IN LIBRARY"), ByLibrary, 1);
    head_cell(supported_right, QStringLiteral("SUPPORTED"), BySupported, 1);
    head_cell(state_left, QStringLiteral("STATE"), ByState, 0);
    const double list_top = ListTop();
    p.fillRect(QRectF(0, list_top - 1, right, 1), style.rule);

    const int rows = Rows();
    p.save();
    p.setClipRect(QRectF(0, list_top, W, rows * RowTall()));
    for (int i = first; i < std::min<int>(shown.size(), first + rows); ++i) {
        const CoreRow& row = all[shown[i]];
        const double top = list_top + (i - first) * RowTall();
        const double centre = top + RowTall() / 2 - 0.5, base = Middle(style.row, centre), small_base = Middle(style.mono_small, centre);
        const bool is_marked = marked.contains(row.id), here = row.id == current;
        if (is_marked) {
            p.fillRect(QRectF(0, top, right, RowTall() - 1), Faded(style.accent, 0.16));
        } else if (i == hover_row) {
            p.fillRect(QRectF(0, top, right, RowTall() - 1), Faded(style.ink, 0.05));
        }
        if (here) {
            PaintRowBar(p, top, RowTall() - 1, active, style);
        }
        PaintMark(p, QRectF(7, centre - U(5.5), U(11), U(11)), is_marked, Faded(style.muted, 0.8), style);
        Put(p, style.row, system_left, base, Fit(row.system, style.row, core_left - system_left - 10), row.installed ? style.ink : SoftInk(style));
        Put(p, style.mono_small, core_left, small_base, Fit(row.name.toUpper(), style.mono_small, version_left - core_left - 8), style.muted);
        if (columns.versions) {
            Put(p, style.mono_small, version_left, small_base, Fit(VersionOf(row).toUpper(), style.mono_small, size_right - version_left - U(60)), style.muted);
        }
        Put(p, style.mono_small, size_right, small_base, SizeSaid(row.installed ? row.installed_size : row.download_size), style.muted, 1);
        const Counts c = counts.value(row.console);
        const QFontMetricsF cell_metrics(style.mono_small);
        const auto count_cell = [&](double x_right, const QString& text, bool can, const QColor& rest_colour, std::function<void()> act) {
            const double text_w = cell_metrics.horizontalAdvance(text);
            const double hit_w = std::max(text_w + 12.0, 28.0);
            const QRectF area(x_right - hit_w + 4.0, top + 2, hit_w, RowTall() - 4);
            const int idx = static_cast<int>(hits.size());
            const bool over = can && hover_hit == idx;
            const bool pressed = can && press_hit == idx;
            if (pressed) {
                p.setPen(QPen(style.accent, 1));
                p.setBrush(QBrush(Faded(style.accent, 0.28)));
                p.drawRoundedRect(area.adjusted(0.5, 1.5, -0.5, -1.5), 3, 3);
            } else if (over) {
                p.setPen(QPen(Faded(style.accent, 0.75), 1));
                p.setBrush(QBrush(Faded(style.accent, 0.14)));
                p.drawRoundedRect(area.adjusted(0.5, 1.5, -0.5, -1.5), 3, 3);
            }
            const QColor colour = pressed ? style.ink : over ? style.ink : rest_colour;
            Put(p, style.mono_small, x_right, small_base, text, colour, 1);
            if (can && !over && !pressed) {
                p.fillRect(QRectF(x_right - text_w, small_base + 2.5, text_w, 1), Faded(rest_colour, 0.45));
            }
            if (can) {
                hits.append({area, std::move(act)});
            }
        };
        count_cell(library_right, QString::number(c.in_library), c.in_library > 0 && static_cast<bool>(open_library),
                   c.in_library > 0 ? style.ink : style.muted,
                   [this, console = row.console, system = row.system] {
                       Play(1);
                       if (open_library) {
                           open_library(console, system);
                       }
                   });
        count_cell(supported_right, any_supported ? QString::number(c.supported) : QStringLiteral("-"),
                   any_supported && c.supported > 0 && static_cast<bool>(open_scripts),
                   any_supported && c.supported > 0 ? style.ink : style.muted,
                   [this, console = row.console] {
                       Play(1);
                       if (open_scripts) {
                           open_scripts(console);
                       }
                   });
        Put(p, style.mono_small, state_left, small_base, Fit(StateSaid(row), style.mono_small, right - state_left - 20),
            Accented(row) ? SmallAccent(style) : style.muted);
        // An arrow: the row opens the core's page.
        p.setPen(QPen(style.muted, 1.3));
        p.drawLine(QPointF(right - 12, centre - 4.5), QPointF(right - 8, centre));
        p.drawLine(QPointF(right - 8, centre), QPointF(right - 12, centre + 4.5));
        p.fillRect(QRectF(0, top + RowTall() - 1, right, 1), Faded(style.rule, 0.5));
    }
    if (shown.isEmpty()) {
        const QString said = all.isEmpty() ? (shelf->Fetched() ? QStringLiteral("No cores available for this platform")
                                                                : QStringLiteral("Loading cores…"))
                                            : QStringLiteral("No matching cores");
        Put(p, style.row, right / 2, list_top + 40, said, style.muted, 2);
    }
    p.restore();

    // The foot: bulk install/remove actions on the right, counts and selection on the left.
    const double foot_top = H - FootTall();
    const double foot_y = foot_top + U(8);
    const double foot_text = Middle(style.mono_small, foot_y + ButtonTall() / 2);
    p.fillRect(QRectF(0, foot_top, right, 1), style.rule);
    double bx = right;
    if (!work.busy) {
        const QStringList target = Target();
        const QStringList removable = RemovableOf(target);
        const QStringList installable = InstallableOf(target);
        const QString remove_label = removable.size() > 1 ? QStringLiteral("REMOVE %1…").arg(removable.size()) : QStringLiteral("REMOVE…");
        bx = button(bx, foot_y, remove_label, false, !removable.isEmpty(), [this] { AskRemoveMany(Target()); }) - 6;
        bool all_updates = !installable.isEmpty();
        for (const QString& id : installable) {
            const CoreRow* r = RowOf(id);
            all_updates = all_updates && r != nullptr && r->Update();
        }
        QString single_name;
        if (marked.isEmpty() && installable.size() == 1) {
            if (const CoreRow* r = RowOf(installable.first())) {
                single_name = r->name.toUpper();
            }
        }
        const QString install_label =
            all_updates ? (installable.size() > 1 ? QStringLiteral("UPDATE %1").arg(installable.size())
                                                  : single_name.isEmpty() ? QStringLiteral("UPDATE") : QStringLiteral("UPDATE %1").arg(single_name))
                        : (installable.size() > 1 ? QStringLiteral("INSTALL %1").arg(installable.size())
                                                  : single_name.isEmpty() ? QStringLiteral("INSTALL") : QStringLiteral("INSTALL %1").arg(single_name));
        bx = button(bx, foot_y, install_label, !installable.isEmpty(), !installable.isEmpty(), [this] { InstallMany(Target()); }) - 14;
    }
    double lx = 0;
    if (!marked.isEmpty()) {
        int hidden = static_cast<int>(marked.size());
        for (int i : shown) {
            hidden -= marked.contains(all[i].id) ? 1 : 0;
        }
        QString sel =
            hidden > 0 ? QStringLiteral("%1 SELECTED · %2 HIDDEN").arg(marked.size()).arg(hidden) : QStringLiteral("%1 SELECTED").arg(marked.size());
        qint64 download = 0;
        for (const QString& id : InstallableOf(Target())) {
            const CoreRow* row = RowOf(id);
            download += row != nullptr && row->latest > 0 ? row->download_size : 0;
        }
        const bool fits = marked_space.Enough();
        if (!fits) {
            sel += QStringLiteral(" · %1 NEEDED, %2 FREE").arg(SizeSaid(marked_space.needed), marked_space.free > 0 ? SizeSaid(marked_space.free) : QStringLiteral("0 MB"));
        } else if (download > 0) {
            sel += QStringLiteral(" · %1 TO DOWNLOAD").arg(SizeSaid(download));
        }
        lx += Put(p, style.mono_small, lx, foot_text, Fit(sel, style.mono_small, std::max(40.0, bx - lx)), fits ? style.ink : SmallAccent(style)) + 12;
        if (lx + 50 < bx) {
            const bool over = hover_hit == hits.size();
            const double cw = Put(p, style.mono_small, lx, foot_text, QStringLiteral("CLEAR"), over ? style.ink : style.muted);
            p.fillRect(QRectF(lx, foot_text + 3, cw, 1), over ? style.ink : style.muted);
            hits.append({QRectF(lx - 4, foot_text - 12, cw + 8, 18), [this] {
                             MarkAll(false);
                             Play(2);
                         }});
            lx += cw + 14;
        }
    }
    QString summary = QStringLiteral("%1 · %2 INSTALLED")
                          .arg(all.size() == 1 ? QStringLiteral("1 CORE") : QStringLiteral("%1 CORES").arg(all.size()))
                          .arg(installed);
    if (updates > 0) {
        summary += QStringLiteral(" · %1 %2").arg(updates).arg(updates == 1 ? QStringLiteral("UPDATE") : QStringLiteral("UPDATES"));
    }
    if (!shelf->IndexProblem().isEmpty()) {
        summary += QStringLiteral(" · ") + shelf->IndexProblem().toUpper();
    } else if (shelf->Offline()) {
        summary += QStringLiteral(" · OFFLINE");
    }
    if (lx + 40 < bx) {
        Put(p, style.mono_small, lx, foot_text, Fit(summary, style.mono_small, bx - lx),
            !shelf->IndexProblem().isEmpty() ? SmallAccent(style) : style.muted);
    }
}

void CoresPanel::PaintCore(QPainter& p, const CoreRow& row) {
    const double W = Width(), H = Height();
    const double right = W - Bar;
    const CoreWork work = shelf->Work();
    const auto button = [&](double x_right, double y, const QString& text, bool strong, std::function<void()> act) {
        const double wide = QFontMetricsF(style.mono).horizontalAdvance(text) + U(24);
        const QRectF box(x_right - wide, y, wide, std::round(U(26)));
        const bool over = hover_hit == hits.size();
        if (strong) {
            p.fillRect(box, over ? style.ink : style.accent);
        } else {
            p.setPen(QPen(over ? style.ink : style.rule, 1));
            p.setBrush(over ? QBrush(Faded(style.ink, 0.08)) : QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        Put(p, style.mono, box.center().x(), Middle(style.mono, box.center().y()), text, !strong ? style.ink : over ? style.ground : OnAccent(style), 2);
        hits.append({box, std::move(act)});
        return box.left();
    };
    const auto link = [&](double x, double y, const QString& text, std::function<void()> act) {
        const bool over = hover_hit == hits.size();
        const double wide = Put(p, style.row, x, y, text, style.ink);
        p.fillRect(QRectF(x, y + 3, wide, 1), over ? style.accent : Faded(style.ink, 0.5));
        hits.append({QRectF(x - 2, y - 14, wide + 4, 20), std::move(act)});
        return wide;
    };

    // Back to the list.
    {
        const bool over = hover_hit == hits.size();
        p.setPen(QPen(over ? style.ink : style.muted, 1.3));
        p.drawLine(QPointF(6, 6), QPointF(2, 10.5));
        p.drawLine(QPointF(2, 10.5), QPointF(6, 15));
        const double wide = Put(p, style.mono_small, 12, 15, from_options ? QStringLiteral("OPTIONS") : QStringLiteral("CORES"), over ? style.ink : style.muted);
        hits.append({QRectF(-4, 0, wide + 22, 22), [this] {
                         Play(2);
                         Back();
                     }});
    }

    // The system's name, and what is installed or offered.
    QFont big = style.row;
    big.setPixelSize(30);
    big.setBold(true);
    double x = right;
    if (work.busy && work.id == row.id) {
        x = button(x, 34, QStringLiteral("CANCEL"), false, [this] {
                Play(2);
                shelf->Cancel();
            }) - 8;
    } else if (!row.pending.isEmpty()) {
        x = button(x, 34, QStringLiteral("RESTART TO APPLY"), true, [this, id = row.id] {
                if (const CoreRow* now = RowOf(id)) {
                    Primary(*now);
                }
            }) - 8;
    } else if (row.Update()) {
        const QString size = SizeSaid(row.download_size);
        const QString label = size.isEmpty() ? QStringLiteral("UPDATE TO R%1").arg(row.latest)
                                             : QStringLiteral("UPDATE TO R%1 · %2").arg(row.latest).arg(size);
        x = button(x, 34, label, true,
                   [this, id = row.id] {
                       if (const CoreRow* now = RowOf(id)) {
                           Primary(*now);
                       }
                   }) - 8;
    } else if (!row.installed && (row.latest > 0 || row.built_in_available)) {
        const QString size = row.latest > 0 ? SizeSaid(row.download_size) : QString();
        const QString label = size.isEmpty() ? QStringLiteral("INSTALL") : QStringLiteral("INSTALL · %1").arg(size);
        x = button(x, 34, label, true, [this, id = row.id] {
                if (const CoreRow* now = RowOf(id)) {
                    Primary(*now);
                }
            }) - 8;
    } else if (row.built_in && row.latest > 0) {
        const QString size = SizeSaid(row.download_size);
        const QString label = size.isEmpty() ? QStringLiteral("INSTALL R%1").arg(row.latest)
                                             : QStringLiteral("INSTALL R%1 · %2").arg(row.latest).arg(size);
        x = button(x, 34, label, false, [this, id = row.id] {
                Play(1);
                shelf->Install({id});
            }) - 8;
    }
    if (row.has_previous && row.pending.isEmpty() && !(work.busy && work.id == row.id)) {
        const QString to = row.previous > 0 ? QStringLiteral("ROLL BACK TO R%1").arg(row.previous) : QStringLiteral("ROLL BACK");
        x = button(x, 34, to, false, [this, id = row.id] {
                if (const CoreRow* now = RowOf(id)) {
                    AskRollBack(*now);
                }
            }) - 8;
    }
    if (row.installed && row.pending != QStringLiteral("remove") && !(work.busy && work.id == row.id)) {
        x = button(x, 34, QStringLiteral("REMOVE…"), false, [this, id = row.id] {
                if (const CoreRow* now = RowOf(id)) {
                    AskRemove(*now);
                }
            }) - 8;
    }
    Put(p, big, 0, 62, Fit(row.system, big, x - 16), style.ink);
    {
        QStringList parts;
        const QString version = VersionOf(row);
        parts.append(row.name.isEmpty() ? row.id : row.name + (version.isEmpty() ? QString() : QLatin1Char(' ') + version));
        if (const QString size = SizeSaid(row.installed ? row.installed_size : row.download_size); !size.isEmpty()) {
            parts.append(size);
        }
        if (!row.licence.isEmpty()) {
            parts.append(row.licence);
        }
        double lx = Put(p, style.row, 0, 88, parts.join(QStringLiteral(" · ")), style.muted);
        if (row.installed) {
            lx += Put(p, style.row, lx, 88, QStringLiteral(" · "), style.muted);
            lx += link(lx, 88, QStringLiteral("licences"), [this, id = row.id] {
                if (const CoreRow* now = RowOf(id)) {
                    OpenLicences(*now);
                }
            });
        }
        if (!row.source_url.isEmpty()) {
            lx += Put(p, style.row, lx, 88, QStringLiteral(" · "), style.muted);
            link(lx, 88, QStringLiteral("source code"), [this, id = row.id] {
                if (const CoreRow* now = RowOf(id)) {
                    OpenSource(*now);
                }
            });
        }
    }

    // What the user needs to know before anything else: a start that failed, a newer program
    // needed, a core from a file, a restart waiting.
    double y = 104;
    QString notice;
    if (row.crashed) {
        notice = row.has_previous ? QStringLiteral("This core failed to start last time. Roll it back or launch a game to try again.")
                                  : QStringLiteral("This core failed to start last time. Launch a game to try again.");
    } else if (!row.pending.isEmpty()) {
        notice = row.pending == QStringLiteral("remove")     ? QStringLiteral("Will be removed on next restart.")
                 : row.pending == QStringLiteral("rollback") ? QStringLiteral("Will roll back on next restart.")
                                                              : QStringLiteral("Will update on next restart.");
    } else if (!row.needs_program.isEmpty() && (row.latest == 0 || !row.installed)) {
        notice = QStringLiteral("Requires Furoshiki %1 or newer.").arg(row.needs_program);
    } else if (row.local) {
        notice = QStringLiteral("Installed from file.");
    } else if (row.built_in) {
        notice = QStringLiteral("Bundled with Furoshiki.");
    }
    if (!notice.isEmpty()) {
        Put(p, style.row, 0, y + 14, notice, row.crashed || !row.needs_program.isEmpty() ? SmallAccent(style) : style.muted);
        y += 26;
    }

    // Plain facts: where it runs, what becomes of its saves.
    y += 8;
    double mx = 0;
    double row_tall = 0;
    const QFontMetricsF row_fm(style.row);
    const auto fact = [&](const QString& label, const QString& value) {
        if (value.isEmpty()) {
            return;
        }
        const double text_wide = row_fm.horizontalAdvance(value);
        if (mx > 0 && mx + text_wide > right) {
            y += std::max(row_tall, 44.0);
            mx = 0;
            row_tall = 0;
        }
        const double room = std::max(120.0, right - mx);
        Put(p, style.head, mx, y + 10, label, style.muted);
        if (text_wide <= room) {
            Put(p, style.row, mx, y + 30, value, style.ink);
            row_tall = std::max(row_tall, 44.0);
            mx += std::max(text_wide, 120.0) + 40;
        } else {
            p.setFont(style.row);
            p.setPen(style.ink);
            QRectF used;
            p.drawText(QRectF(mx, y + 16, room, 200), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, value, &used);
            row_tall = std::max(row_tall, 16.0 + used.height() + 14.0);
            mx = right + 1;
        }
    };
    fact(QStringLiteral("RUNS ON"), row.runs_on);
    fact(QStringLiteral("SAVES"), row.saves_note);
    if (row_tall > 0) {
        y += row_tall;
    }

    // What the update brings.
    if (row.Update() && !row.notes.isEmpty()) {
        y += 6;
        const QRectF callout(0, y, right, 52);
        p.fillRect(callout, style.raised.alpha() > 0 ? style.raised : Faded(style.ink, 0.06));
        Put(p, style.mono_small, 14, y + 18, QStringLiteral("NEW IN R%1").arg(row.latest), style.ink);
        Put(p, style.row, 14, y + 40, Fit(row.notes, style.row, right - 28), style.muted);
        y += 60;
    }

    // Its games: those in the library first, then those a script reads.
    y += 10;
    const QList<GameLine> lines = game_lines.value(row.console);
    const double library_left = right * (Grown() > 1.1 ? 0.52 : 0.62), supported_left = right * (Grown() > 1.1 ? 0.69 : 0.76);
    Put(p, style.head, 0, y + 13, QStringLiteral("GAME"), style.muted);
    Put(p, style.head, library_left, y + 13, QStringLiteral("IN LIBRARY"), style.muted);
    Put(p, style.head, supported_left, y + 13, QStringLiteral("SUPPORTED"), style.muted);
    y += 18;
    p.fillRect(QRectF(0, y - 1, right, 1), style.rule);
    const double table_tall = std::max(0.0, H - FootTall() - y);
    const int room = std::max(1, static_cast<int>(table_tall / RowTall()));
    game_first = std::clamp(game_first, 0, std::max(0, static_cast<int>(lines.size()) - room));
    p.save();
    p.setClipRect(QRectF(0, y, right, table_tall));
    for (int i = game_first; i < std::min<int>(lines.size(), game_first + room); ++i) {
        const GameLine& line = lines[i];
        const double top = y + (i - game_first) * RowTall();
        const double base = Middle(style.row, top + RowTall() / 2 - 0.5), small_base = Middle(style.mono_small, top + RowTall() / 2 - 0.5);
        Put(p, style.row, 0, base, Fit(line.title, style.row, library_left - 16), style.ink);
        Put(p, style.mono_small, library_left, small_base, line.in_library ? QStringLiteral("YES") : QStringLiteral("NO"),
            line.in_library ? style.ink : style.muted);
        const QString supported = !any_supported ? QStringLiteral("-")
                                                 : QStringLiteral("%1 · %2").arg(line.supported ? QStringLiteral("YES") : QStringLiteral("NO"), line.id);
        Put(p, style.mono_small, supported_left, small_base, Fit(supported, style.mono_small, right - supported_left), line.supported ? style.ink : style.muted);
        p.fillRect(QRectF(0, top + RowTall() - 1, right, 1), Faded(style.rule, 0.5));
    }
    if (lines.isEmpty()) {
        Put(p, style.row, 0, y + 22, QStringLiteral("No games for this system in your library or script list yet."), style.muted);
    }
    p.restore();

    const double foot = H - FootTall() + U(20);
    p.fillRect(QRectF(0, H - FootTall(), right, 1), style.rule);
    const Counts c = counts.value(row.console);
    QString summary = QStringLiteral("%1 GAMES · %2 IN YOUR LIBRARY").arg(lines.size()).arg(c.in_library);
    if (any_supported) {
        summary += QStringLiteral(" · %1 SUPPORTED").arg(c.supported);
    }
    Put(p, style.mono_small, 0, foot, summary, style.muted);
}

void CoresPanel::mousePressEvent(QMouseEvent* event) {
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
    for (int i = 0; i < hits.size(); ++i) {
        if (hits[i].area.contains(at) && hits[i].act) {
            press_hit = i;
            update();
            auto act = hits[i].act;
            act();
            press_hit = -1;
            update();
            return;
        }
    }
    const int row = RowAt(at.y());
    if (row >= 0) {
        current = all[shown[row]].id;
        if (at.x() < CheckLeft() || (event->modifiers() & Qt::ControlModifier)) {
            ToggleMark(current);
            Play(1);
            return;
        }
        Play(1);
        Open(current);
    }
}

void CoresPanel::mouseReleaseEvent(QMouseEvent*) {
    if (press_hit >= 0) {
        press_hit = -1;
        update();
    }
}

void CoresPanel::mouseMoveEvent(QMouseEvent* event) {
    const QPointF at = Sheet(event->position());
    int over = -1;
    for (int i = 0; i < hits.size(); ++i) {
        over = hits[i].act && hits[i].area.contains(at) ? i : over;
    }
    const int row = RowAt(at.y());
    if (over != hover_hit || row != hover_row) {
        hover_hit = over;
        hover_row = row;
        setCursor(over >= 0 || row >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

void CoresPanel::leaveEvent(QEvent*) {
    hover_hit = -1;
    press_hit = -1;
    hover_row = -1;
    update();
}

void CoresPanel::wheelEvent(QWheelEvent* event) {
    const int steps = -event->angleDelta().y() / 40;
    const int by = steps == 0 ? (event->angleDelta().y() < 0 ? 1 : -1) : steps;
    if (!open.isEmpty()) {
        game_first = std::max(0, game_first + by);
    } else {
        first = std::clamp(first + by, 0, std::max(0, static_cast<int>(shown.size()) - Rows()));
        hover_row = RowAt(Sheet(event->position()).y());
    }
    update();
}

void CoresPanel::ClickAt(const QPointF& sheet) {
    const QPointF at = sheet * style.scale;
    QMouseEvent press(QEvent::MouseButtonPress, at, mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    mousePressEvent(&press);
}

} // namespace Home
