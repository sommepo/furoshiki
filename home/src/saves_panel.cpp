// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include "saves_index.h"
#include "saves_panel.h"

namespace Home {
namespace {

// In the sheet's units, as the Game scripts page's (scripts_panel.cpp).
constexpr double ToolbarTall = 30;
constexpr double ChipsTop = 40;   ///< The tabs
constexpr double FiltersTop = 70; ///< The consoles, or the sync states
constexpr double HeadTop = 98;
constexpr double ListTop = 116;
constexpr double RowTall = 25;
constexpr double Bar = 10;
constexpr double CheckWide = 26;
constexpr double TitleLeft = 34;
constexpr double PictureTall = 54; ///< A state's picture under the list

QColor Faded(QColor colour, double alpha) {
    colour.setAlphaF(colour.alphaF() * alpha);
    return colour;
}

double Put(QPainter& p, const QFont& font, double x, double y, const QString& text, const QColor& colour, int align = 0) {
    p.setFont(font);
    p.setPen(colour);
    const double wide = QFontMetricsF(font).horizontalAdvance(text);
    p.drawText(QPointF(align == 1 ? x - wide : align == 2 ? x - wide / 2 : x, y), text);
    return wide;
}

QString Fit(const QString& text, const QFont& font, double room) {
    return QFontMetricsF(font).elidedText(text, Qt::ElideRight, room);
}

QString FromPath(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return QDir::toNativeSeparators(QString::fromUtf8(reinterpret_cast<const char*>(text.data()), static_cast<qsizetype>(text.size())));
}

std::filesystem::path ToPath(const QString& text) {
    const QByteArray utf8 = text.toUtf8();
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.constData()), static_cast<size_t>(utf8.size())));
}

/// "TODAY 13:52", "YESTERDAY 23:40", "9 DEC", "9 DEC 2025".
QString When(qint64 ms) {
    if (ms <= 0) {
        return QStringLiteral("-");
    }
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(ms);
    const QDate today = QDate::currentDate();
    const QLocale english(QLocale::English);
    if (at.date() == today) {
        return QStringLiteral("TODAY ") + at.toString(QStringLiteral("HH:mm"));
    }
    if (at.date() == today.addDays(-1)) {
        return QStringLiteral("YESTERDAY ") + at.toString(QStringLiteral("HH:mm"));
    }
    const QString day = english.toString(at.date(), at.date().year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
    return day.toUpper();
}

/// "1.2 MB".
QString Size(qint64 bytes) {
    if (bytes < 1024) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    const char* units[] = {"KB", "MB", "GB", "TB"};
    double value = bytes / 1024.0;
    int unit = 0;
    while (value >= 1024 && unit < 3) {
        value /= 1024;
        ++unit;
    }
    return QStringLiteral("%1 %2").arg(QString::number(value, 'f', value < 10 ? 1 : 0), QLatin1String(units[unit]));
}

/// A backup's folder name ("20261208-101942") as a day and time.
QString BackupSaid(const QString& name) {
    const QDateTime at = QDateTime::fromString(name.left(15), QStringLiteral("yyyyMMdd-HHmmss"));
    return at.isValid() ? QLocale(QLocale::English).toString(at, QStringLiteral("d MMM yyyy, HH:mm")) : name;
}

QString SlotSaid(int slot) {
    return slot == Saves::ResumeSlot ? QStringLiteral("RESUME") : QString::number(slot);
}

} // namespace

SavesPanel::SavesPanel(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    search = new QLineEdit(this);
    search->setPlaceholderText(QStringLiteral("Search games"));
    search->setClearButtonEnabled(true);
    search->setFrame(false);
    search->installEventFilter(this);
    connect(search, &QLineEdit::textChanged, this, [this] {
        first = 0;
        Filter();
        update();
    });
    // Save sync answers in the background: its changes are looked for while the page is up.
    watch.setInterval(700);
    connect(&watch, &QTimer::timeout, this, [this] {
        if (!HasSync() || !generation) {
            return;
        }
        const quint64 now = generation();
        if (now != seen_generation) {
            seen_generation = now;
            ReadSync();
            Filter();
            update();
        }
    });
}

bool SavesPanel::HasSync() const {
    return static_cast<bool>(notes) && static_cast<bool>(conflicts);
}

void SavesPanel::SetStyle(const DictionaryPanel::Style& style_) {
    style = style_;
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

void SavesPanel::SetActive(bool on) {
    if (active != on) {
        active = on;
        update();
    }
}

double SavesPanel::Width() const {
    return width() / std::max(0.01, style.scale);
}

double SavesPanel::Height() const {
    return height() / std::max(0.01, style.scale);
}

void SavesPanel::resizeEvent(QResizeEvent*) {
    PlaceSearch();
}

void SavesPanel::showEvent(QShowEvent*) {
    if (HasSync()) {
        watch.start();
    }
}

void SavesPanel::hideEvent(QHideEvent*) {
    watch.stop();
}

void SavesPanel::PlaceSearch() {
    search->setGeometry(QRectF(0, 0, 300 * style.scale, ToolbarTall * style.scale).toRect());
}

QList<SavesPanel::Row>& SavesPanel::Rows(int which) {
    return which == States ? states : which == GameSaves ? saves : synced;
}

const QList<SavesPanel::Row>& SavesPanel::Rows(int which) const {
    return which == States ? states : which == GameSaves ? saves : synced;
}

QSet<QString> SavesPanel::ResumeStates() const {
    QSet<QString> out;
    if (!consoles || !game_of) {
        return out;
    }
    for (const Console& c : consoles()) {
        for (const Saves::State& state : Saves::ListStates(ToPath(c.states))) {
            if (state.slot != Saves::ResumeSlot) {
                continue;
            }
            const GameRef ref = game_of(c.key, QString::fromStdString(state.game));
            if (!ref.path.isEmpty()) {
                out.insert(ref.path);
            }
        }
    }
    return out;
}

bool SavesPanel::PlayResume(const QString& path) {
    if (!consoles || !game_of || !play || path.isEmpty()) {
        return false;
    }
    for (const Console& c : consoles()) {
        for (const Saves::State& state : Saves::ListStates(ToPath(c.states))) {
            if (state.slot != Saves::ResumeSlot) {
                continue;
            }
            const GameRef ref = game_of(c.key, QString::fromStdString(state.game));
            if (ref.path == path) {
                return play(ref, c.key, Saves::ResumeSlot);
            }
        }
    }
    return false;
}

void SavesPanel::Reload() {
    known = consoles ? consoles() : QList<Console>{};
    pictures.clear();
    states.clear();
    saves.clear();
    for (const Console& c : known) {
        // The states, a row a game.
        QHash<QString, int> row_of;
        for (const Saves::State& state : Saves::ListStates(ToPath(c.states))) {
            const QString name = QString::fromStdString(state.game);
            auto found = row_of.constFind(name);
            if (found == row_of.constEnd()) {
                Row row;
                row.console = c.key;
                row.game = name;
                row.key = c.key + QLatin1Char('|') + name;
                const GameRef ref = game_of ? game_of(c.key, name) : GameRef{};
                row.title = ref.title.isEmpty() ? name : ref.title;
                row.app_id = ref.id;
                row.path = ref.path;
                row.app = ref.app;
                found = row_of.insert(name, static_cast<int>(states.size()));
                states.append(row);
            }
            Row& row = states[*found];
            Slot slot;
            slot.file = FromPath(state.file);
            slot.slot = state.slot;
            slot.saved = state.saved_ms;
            slot.bytes = state.bytes;
            // The picture the program took as it saved: named by the game's ID, else by its file's
            // name without the extension (MainWindow::StatePicture).
            const QString picture_game = !row.app_id.isEmpty() ? row.app_id : QFileInfo(name).completeBaseName();
            slot.picture = c.states + QStringLiteral("/pictures/%1/%2.png").arg(picture_game).arg(state.slot);
            row.kept.append(slot);
            row.bytes += state.bytes;
            row.saved = std::max<qint64>(row.saved, state.saved_ms);
        }
        // The games' own saves.
        for (const Saves::GameSave& save : Saves::ListSaves(c.key.toStdString(), ToPath(c.saves))) {
            Row row;
            row.console = c.key;
            row.game = QString::fromStdString(save.game);
            row.key = c.key + QLatin1Char('|') + row.game;
            const GameRef ref = game_of ? game_of(c.key, row.game) : GameRef{};
            row.title = ref.title.isEmpty() ? row.game : ref.title;
            row.app_id = ref.id;
            row.path = ref.path;
            row.app = ref.app;
            row.kind = QString::fromStdString(save.kind);
            for (const auto& path : save.paths) {
                row.paths.append(FromPath(path));
            }
            row.files = save.files;
            row.bytes = save.bytes;
            row.saved = save.saved_ms;
            saves.append(row);
        }
    }
    const auto newest = [](const Row& a, const Row& b) { return a.saved != b.saved ? a.saved > b.saved : a.title < b.title; };
    std::sort(states.begin(), states.end(), newest);
    std::sort(saves.begin(), saves.end(), newest);
    ReadSync();
    Filter();
    update();
}

void SavesPanel::ReadSync() {
    synced.clear();
    if (!HasSync()) {
        return;
    }
    // Save sync names PC games' saves as "pc"; the core here is System 4's.
    const auto console_of = [](const QString& key) { return key == QStringLiteral("pc") ? QStringLiteral("system4") : key; };
    QHash<QString, Conflict> open;
    for (const Conflict& c : conflicts()) {
        open.insert(c.title, c);
    }
    QHash<QString, int> save_of; // console|DISC → saves row
    for (int i = 0; i < saves.size(); ++i) {
        save_of.insert(saves[i].console + QLatin1Char('|') + saves[i].game.toUpper(), i);
        saves[i].sync = Row::NotSynced;
        saves[i].sync_title.clear();
        saves[i].backups.clear();
    }
    for (const Note& note : notes()) {
        Row row;
        row.console = console_of(note.console);
        row.game = note.disc;
        row.key = row.console + QLatin1Char('|') + note.title;
        row.sync_title = note.title;
        row.backups = note.backups;
        const GameRef ref = game_of ? game_of(row.console, note.disc) : GameRef{};
        row.title = !ref.title.isEmpty() ? ref.title : !note.name.isEmpty() ? note.name : note.disc;
        row.app_id = ref.id;
        if (const auto found = save_of.constFind(row.console + QLatin1Char('|') + note.disc.toUpper()); found != save_of.constEnd()) {
            const Row& save = saves[*found];
            row.saved = save.saved;
            row.bytes = save.bytes;
            row.paths = save.paths;
            row.kind = save.kind;
            if (save.title != save.game || ref.title.isEmpty()) {
                row.title = save.title != save.game ? save.title : row.title;
            }
        }
        if (open.contains(note.title)) {
            row.sync = Row::TwoSaves;
            row.message = open.value(note.title).message;
        } else if (!note.here) {
            row.sync = Row::Elsewhere;
        } else {
            row.sync = note.base > 0 ? Row::Synced : Row::NotSynced;
        }
        if (const auto found = save_of.constFind(row.console + QLatin1Char('|') + note.disc.toUpper()); found != save_of.constEnd()) {
            saves[*found].sync = row.sync;
            saves[*found].sync_title = note.title;
            saves[*found].backups = note.backups;
            saves[*found].message = row.message;
        }
        synced.append(row);
    }
    // A conflict save sync holds for a game it no longer lists (its save moved): still shown.
    for (const Conflict& c : open) {
        if (std::none_of(synced.begin(), synced.end(), [&](const Row& r) { return r.sync_title == c.title; })) {
            Row row;
            row.game = c.disc;
            row.key = QStringLiteral("|") + c.title;
            row.sync_title = c.title;
            row.title = c.name.isEmpty() ? c.disc : c.name;
            row.sync = Row::TwoSaves;
            row.message = c.message;
            synced.append(row);
        }
    }
    std::sort(synced.begin(), synced.end(), [](const Row& a, const Row& b) {
        const int ra = a.sync == Row::TwoSaves ? 0 : a.sync == Row::NotSynced ? 1 : 2, rb = b.sync == Row::TwoSaves ? 0 : b.sync == Row::NotSynced ? 1 : 2;
        return ra != rb ? ra < rb : a.saved != b.saved ? a.saved > b.saved : a.title < b.title;
    });
    if (!sync_filter_chosen) {
        // Opens on what needs choosing, while there is some.
        sync_filter = std::any_of(synced.begin(), synced.end(), [](const Row& r) { return r.sync == Row::TwoSaves; }) ? TwoSavesOnly : AnySync;
    }
    if (generation) {
        seen_generation = generation();
    }
}

void SavesPanel::Filter() {
    shown.clear();
    const QList<Row>& rows = Rows(tab);
    const QString wanted = search->text().trimmed();
    for (int i = 0; i < rows.size(); ++i) {
        const Row& row = rows[i];
        if (tab != Sync && !console.isEmpty() && row.console != console) {
            continue;
        }
        if (tab == Sync && ((sync_filter == TwoSavesOnly && row.sync != Row::TwoSaves) || (sync_filter == NotSyncedOnly && row.sync != Row::NotSynced) ||
                            (sync_filter == SyncedOnly && row.sync != Row::Synced))) {
            continue;
        }
        if (!wanted.isEmpty()) {
            const QString said = row.title + QLatin1Char(' ') + row.game + QLatin1Char(' ') + row.app_id + QLatin1Char(' ') + row.kind;
            bool every = true;
            for (const QString& word : wanted.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                every = every && said.contains(word, Qt::CaseInsensitive);
            }
            if (!every) {
                continue;
            }
        }
        shown.append(i);
    }
    bool still = false;
    for (int i : shown) {
        still = still || rows[i].key == current;
    }
    if (!still) {
        current = shown.isEmpty() ? QString() : rows[shown.first()].key;
        slot_at = 0;
    }
    first = std::clamp(first, 0, std::max(0, static_cast<int>(shown.size()) - ListRows()));
}

const SavesPanel::Row* SavesPanel::Current() const {
    for (const Row& row : Rows(tab)) {
        if (row.key == current) {
            return &row;
        }
    }
    return nullptr;
}

QList<const SavesPanel::Row*> SavesPanel::Target() const {
    QList<const Row*> out;
    for (const Row& row : Rows(tab)) {
        if (marked.contains(row.key)) {
            out.append(&row);
        }
    }
    if (out.isEmpty()) {
        if (const Row* row = Current()) {
            out.append(row);
        }
    }
    return out;
}

double SavesPanel::DetailTall() const {
    return tab == States ? 26 + PictureTall + 16 : 44;
}

double SavesPanel::FootTall() const {
    return 54 + DetailTall();
}

int SavesPanel::ListRows() const {
    return std::max(1, static_cast<int>((Height() - FootTall() - ListTop) / RowTall));
}

int SavesPanel::RowAt(double y) const {
    if (y < ListTop) {
        return -1;
    }
    const int row = first + static_cast<int>((y - ListTop) / RowTall);
    return row < shown.size() && row < first + ListRows() ? row : -1;
}

QPointF SavesPanel::Sheet(const QPointF& at) const {
    return at / std::max(0.01, style.scale);
}

void SavesPanel::Play(int which) const {
    if (sound) {
        sound(which);
    }
}

void SavesPanel::Keep() {
    const QList<Row>& rows = Rows(tab);
    int at = -1;
    for (int i = 0; i < shown.size(); ++i) {
        at = rows[shown[i]].key == current ? i : at;
    }
    if (at >= 0) {
        first = std::clamp(first, at - ListRows() + 1, at);
    }
    first = std::clamp(first, 0, std::max(0, static_cast<int>(shown.size()) - ListRows()));
}

void SavesPanel::SetCurrent(int index, bool extend) {
    const QList<Row>& rows = Rows(tab);
    if (shown.isEmpty()) {
        return;
    }
    index = std::clamp(index, 0, static_cast<int>(shown.size()) - 1);
    const QString key = rows[shown[index]].key;
    if (extend) {
        int from = index;
        for (int i = 0; i < shown.size(); ++i) {
            from = rows[shown[i]].key == (anchor.isEmpty() ? current : anchor) ? i : from;
        }
        for (int i = std::min(from, index); i <= std::max(from, index); ++i) {
            marked.insert(rows[shown[i]].key);
        }
    } else {
        anchor = key;
    }
    if (key != current) {
        slot_at = 0;
    }
    current = key;
    Keep();
    update();
}

void SavesPanel::ToggleMark(const QString& key) {
    if (!marked.remove(key)) {
        marked.insert(key);
    }
    anchor = key;
    update();
}

void SavesPanel::MarkAll(bool on) {
    if (on) {
        for (int i : shown) {
            marked.insert(Rows(tab)[i].key);
        }
    } else {
        marked.clear();
    }
    update();
}

void SavesPanel::ChooseTab(int which) {
    if (which == Sync && !HasSync()) {
        which = GameSaves;
    }
    which = std::clamp(which, 0, 2);
    if (which != tab) {
        tab = which;
        marked.clear();
        current.clear();
        first = 0;
        slot_at = 0;
    }
    Filter();
    update();
}

void SavesPanel::Search(const QString& text) {
    search->setText(text);
}

void SavesPanel::PlayCurrent() {
    const Row* row = Current();
    if (tab != States || row == nullptr || row->kept.isEmpty()) {
        Play(3);
        return;
    }
    const Slot& slot = row->kept[std::clamp(slot_at, 0, static_cast<int>(row->kept.size()) - 1)];
    if (row->path.isEmpty() || !play) {
        Play(3);
        if (say) {
            say(QStringLiteral("Couldn't start %1: it is not in the library").arg(row->title));
        }
        return;
    }
    Play(1);
    if (!play({row->title, row->app_id, row->path, row->app}, row->console, slot.slot) && say) {
        say(QStringLiteral("Couldn't start %1").arg(row->title));
    }
}

void SavesPanel::AskDelete() {
    const QList<const Row*> target = Target();
    if (tab != States || target.isEmpty() || !ask) {
        Play(3);
        return;
    }
    // One row: the slot in hand, or all of the game's. Several: all of each.
    QStringList files, pictures_of;
    QString title;
    if (target.size() == 1 && marked.isEmpty()) {
        const Row& row = *target.first();
        const Slot& slot = row.kept[std::clamp(slot_at, 0, static_cast<int>(row.kept.size()) - 1)];
        files.append(slot.file);
        pictures_of.append(slot.picture);
        title = slot.slot == Saves::ResumeSlot ? QStringLiteral("DELETE %1'S RESUME STATE?").arg(row.title.toUpper())
                                               : QStringLiteral("DELETE %1'S STATE IN SLOT %2?").arg(row.title.toUpper()).arg(slot.slot);
    } else {
        int count = 0;
        for (const Row* row : target) {
            for (const Slot& slot : row->kept) {
                files.append(slot.file);
                pictures_of.append(slot.picture);
                ++count;
            }
        }
        title = target.size() == 1 ? QStringLiteral("DELETE ALL %1 STATES OF %2?").arg(count).arg(target.first()->title.toUpper())
                                   : QStringLiteral("DELETE %1 STATES OF %2 GAMES?").arg(count).arg(target.size());
    }
    ask(title, {QStringLiteral("Delete"), QStringLiteral("Cancel")}, 1, [this, files, pictures_of](int index) {
        if (index != 0) {
            return;
        }
        int gone = 0;
        for (int i = 0; i < files.size(); ++i) {
            gone += QFile::remove(files[i]) ? 1 : 0;
            QFile::remove(pictures_of[i]);
            // The resume state's note goes with it (states/resume/<ID>.json beside
            // states/pictures/<ID>/): the shelf would still mark the game as resuming.
            const QFileInfo picture(pictures_of[i]);
            if (picture.completeBaseName() == QString::number(Saves::ResumeSlot)) {
                const QDir game = picture.dir();
                QFile::remove(QDir::cleanPath(game.path() + QStringLiteral("/../../resume/%1.json").arg(game.dirName())));
            }
        }
        marked.clear();
        Reload();
        if (say) {
            say(gone == 1 ? QStringLiteral("Deleted 1 state") : QStringLiteral("Deleted %1 states").arg(gone));
        }
    });
}

void SavesPanel::Resolve(bool keep_mine) {
    const Row* row = Current();
    if (row == nullptr || row->sync != Row::TwoSaves || !resolve) {
        Play(3);
        return;
    }
    Play(1);
    resolve(row->sync_title, keep_mine);
}

void SavesPanel::AskRestore() {
    const Row* row = Current();
    if (row == nullptr || row->backups.isEmpty() || !restore || !ask) {
        Play(3);
        if (row != nullptr && say && HasSync()) {
            say(QStringLiteral("%1 has no backups on this device").arg(row->title));
        }
        return;
    }
    QStringList said;
    for (const QString& backup : row->backups) {
        said.append(BackupSaid(backup));
    }
    said.append(QStringLiteral("Cancel"));
    const QString console_key = row->console == QStringLiteral("system4") ? QStringLiteral("pc") : row->console;
    ask(QStringLiteral("RESTORE A BACKUP OF %1").arg(row->title.toUpper()), said, -1,
        [this, console_key, title = row->sync_title, backups = row->backups](int index) {
            if (index >= 0 && index < backups.size()) {
                restore(console_key, title, backups[index]);
                if (say) {
                    say(QStringLiteral("Restoring the backup of %1").arg(BackupSaid(backups[index])));
                }
            }
        });
}

void SavesPanel::Reveal() {
    const Row* row = Current();
    QString path;
    if (row != nullptr && tab == States && !row->kept.isEmpty()) {
        path = row->kept[std::clamp(slot_at, 0, static_cast<int>(row->kept.size()) - 1)].file;
    } else if (row != nullptr && !row->paths.isEmpty()) {
        path = row->paths.first();
    }
    if (path.isEmpty() || !reveal) {
        Play(3);
        return;
    }
    Play(1);
    reveal(path);
}

void SavesPanel::Actions() {
    const Row* row = Current();
    if ((row == nullptr && marked.isEmpty()) || !ask) {
        Play(3);
        return;
    }
    QStringList said;
    QList<std::function<void()>> does;
    const auto add = [&](const QString& name, std::function<void()> act) {
        said.append(name);
        does.append(std::move(act));
    };
    if (row != nullptr) {
        add(marked.contains(row->key) ? QStringLiteral("Unmark") : QStringLiteral("Mark"), [this] { ToggleMark(current); });
    }
    if (tab == States) {
        add(QStringLiteral("Play from this state"), [this] { PlayCurrent(); });
        add(QStringLiteral("Delete…"), [this] { QTimer::singleShot(0, this, [this] { AskDelete(); }); });
    }
    if (row != nullptr && row->sync == Row::TwoSaves) {
        add(QStringLiteral("Keep this device's save"), [this] { Resolve(true); });
        add(QStringLiteral("Use the other device's save"), [this] { Resolve(false); });
    }
    if (row != nullptr && !row->backups.isEmpty()) {
        add(QStringLiteral("Restore a backup…"), [this] { QTimer::singleShot(0, this, [this] { AskRestore(); }); });
    }
    if (reveal && row != nullptr && (!row->paths.isEmpty() || !row->kept.isEmpty())) {
        add(QStringLiteral("Show in folder"), [this] { Reveal(); });
    }
    if (tab == States) {
        add(QStringLiteral("Mark all shown"), [this] { MarkAll(true); });
        if (!marked.isEmpty()) {
            add(QStringLiteral("Unmark all"), [this] { MarkAll(false); });
        }
    }
    ask(!marked.isEmpty() ? QStringLiteral("%1 MARKED").arg(marked.size()) : row != nullptr ? row->title.toUpper() : QString(), said, -1,
        [does](int index) {
            if (index >= 0 && index < does.size()) {
                does[index]();
            }
        });
}

void SavesPanel::ChooseFolder() {
    if (!console.isEmpty()) {
        QTimer::singleShot(0, this, [this, key = console] { choose_folder(key); });
        return;
    }
    if (!ask) {
        return;
    }
    QStringList said;
    QStringList keys;
    for (const Console& c : known) {
        if (c.key != QStringLiteral("psvita")) {
            said.append(QStringLiteral("%1 · %2").arg(c.name, QDir::toNativeSeparators(c.saves)));
            keys.append(c.key);
        }
    }
    ask(QStringLiteral("SAVE FOLDERS"), said, -1, [this, keys](int index) {
        if (index >= 0 && index < keys.size()) {
            QTimer::singleShot(0, this, [this, key = keys[index]] { choose_folder(key); });
        }
    });
}

bool SavesPanel::Key(int key) {
    const Qt::KeyboardModifiers held = QGuiApplication::keyboardModifiers();
    const bool shift = held & Qt::ShiftModifier, ctrl = held & Qt::ControlModifier;
    const QList<Row>& rows = Rows(tab);
    int at = -1;
    for (int i = 0; i < shown.size(); ++i) {
        at = rows[shown[i]].key == current ? i : at;
    }
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
        if ((key == Qt::Key_Up && at <= 0) || (key == Qt::Key_Down && at >= shown.size() - 1)) {
            return true;
        }
        SetCurrent(at + (key == Qt::Key_Up ? -1 : 1), shift && tab == States);
        Play(0);
        return true;
    case Qt::Key_Home:
    case Qt::Key_End:
        if (!shown.isEmpty()) {
            SetCurrent(key == Qt::Key_Home ? 0 : static_cast<int>(shown.size()) - 1, shift && tab == States);
            Play(0);
        }
        return true;
    case Qt::Key_Left:
    case Qt::Key_Right:
        // Along the slots of the game in hand.
        if (const Row* row = Current(); tab == States && row != nullptr && row->kept.size() > 1) {
            const int next = std::clamp(slot_at + (key == Qt::Key_Left ? -1 : 1), 0, static_cast<int>(row->kept.size()) - 1);
            if (next != slot_at) {
                slot_at = next;
                Play(0);
                update();
            }
        }
        return true;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: {
        const int count = HasSync() ? 3 : 2;
        ChooseTab((tab + (key == Qt::Key_Backtab || shift ? count - 1 : 1)) % count);
        Play(0);
        return true;
    }
    case Qt::Key_1:
    case Qt::Key_2:
    case Qt::Key_3:
        ChooseTab(key - Qt::Key_1);
        Play(0);
        return true;
    case Qt::Key_Space:
        if (tab == States && !current.isEmpty()) {
            ToggleMark(current);
            Play(1);
        }
        return true;
    case Qt::Key_A:
        if (ctrl && tab == States) {
            MarkAll(true);
            Play(1);
        }
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        Actions();
        return true;
    case Qt::Key_P:
        PlayCurrent();
        return true;
    case Qt::Key_Backspace:
    case Qt::Key_Delete:
        AskDelete();
        return true;
    case Qt::Key_Slash:
    case Qt::Key_F:
        search->setFocus();
        search->selectAll();
        Play(1);
        return true;
    case Qt::Key_Escape:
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

QList<QPair<QString, int>> SavesPanel::KeyHints() const {
    QList<QPair<QString, int>> out{{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ ROW"), Qt::Key_Down}, {QStringLiteral("TAB TAB"), Qt::Key_Tab}};
    if (tab == States) {
        out += {{QStringLiteral("← → SLOT"), Qt::Key_Right}, {QStringLiteral("P PLAY"), Qt::Key_P}, {QStringLiteral("DEL DELETE"), Qt::Key_Delete}};
    }
    out += {{QStringLiteral("ENTER ACTIONS"), Qt::Key_Return},
            {QStringLiteral("/ SEARCH"), Qt::Key_Slash},
            {marked.isEmpty() ? QStringLiteral("ESC SECTIONS") : QStringLiteral("ESC UNMARK"), Qt::Key_Escape}};
    return out;
}

void SavesPanel::ClickAt(const QPointF& sheet, const QString& modifiers) {
    const Qt::KeyboardModifiers held = modifiers == QStringLiteral("ctrl")    ? Qt::ControlModifier
                                       : modifiers == QStringLiteral("shift") ? Qt::ShiftModifier
                                                                               : Qt::NoModifier;
    const QPointF at = sheet * style.scale;
    QMouseEvent press(QEvent::MouseButtonPress, at, mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, held);
    mousePressEvent(&press);
}

bool SavesPanel::eventFilter(QObject* watched, QEvent* event) {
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

QPixmap SavesPanel::Picture(const QString& file) const {
    auto found = pictures.constFind(file);
    if (found == pictures.constEnd()) {
        QPixmap picture;
        if (QFileInfo::exists(file)) {
            picture.load(file);
        }
        found = pictures.insert(file, picture);
    }
    return *found;
}

void SavesPanel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.scale(style.scale, style.scale);
    const double W = Width(), H = Height();
    const double right = W - Bar;
    hits.clear();
    const auto button = [&](double x_right, double y, const QString& text, bool strong, bool enabled, std::function<void()> act) {
        const double wide = QFontMetricsF(style.mono).horizontalAdvance(text) + 20;
        const QRectF box(x_right - wide, y, wide, 24);
        const bool over = enabled && hover_hit == hits.size();
        if (strong && enabled) {
            p.fillRect(box, over ? style.ink : style.accent);
        } else {
            p.setPen(QPen(enabled ? (over ? style.ink : style.rule) : Faded(style.rule, 0.5), 1));
            p.setBrush(over ? QBrush(Faded(style.ink, 0.08)) : QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        Put(p, style.mono, box.center().x(), y + 16, text, strong && enabled ? style.ground : enabled ? style.ink : Faded(style.muted, 0.6), 2);
        hits.append({box, enabled ? std::move(act) : std::function<void()>()});
        return box.left();
    };
    const auto chip = [&](double x, double y, const QString& text, bool on, bool hot, std::function<void()> act) {
        const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(text);
        const bool over = hover_hit == hits.size();
        Put(p, style.mono_small, x, y, text, hot && !on ? style.accent : on || over ? style.ink : style.muted);
        if (on) {
            p.fillRect(QRectF(x, y + 5, wide, 2), style.accent);
        }
        hits.append({QRectF(x - 6, y - 14, wide + 12, 24), std::move(act)});
        return wide + 16;
    };

    const QList<Row>& rows = Rows(tab);
    int two = 0, not_synced = 0, synced_count = 0;
    for (const Row& row : synced) {
        two += row.sync == Row::TwoSaves ? 1 : 0;
        not_synced += row.sync == Row::NotSynced ? 1 : 0;
        synced_count += row.sync == Row::Synced ? 1 : 0;
    }
    const bool sync_shown = HasSync();
    const bool sync_running = sync_shown && sync_on && sync_on();

    // The toolbar: what is done to everything at once.
    if (tab == Sync) {
        double x = right;
        x = button(x, 3, QStringLiteral("SERVICE…"), false, static_cast<bool>(service), [this] {
                Play(1);
                service();
            }) - 6;
        button(x, 3, QStringLiteral("SYNC NOW"), false, sync_running, [this] {
            Play(1);
            sync_now();
            if (say) {
                say(QStringLiteral("Syncing every game's save"));
            }
        });
    } else {
        button(right, 3, QStringLiteral("REFRESH"), false, true, [this] {
            Play(1);
            Reload();
        });
    }

    // The tabs, a strip of boxes as the Game scripts page's consoles.
    {
        double cx = 0;
        const auto segment = [&](const QString& text, bool on, bool hot, std::function<void()> act) {
            const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(text) + 16;
            const QRectF box(cx, ChipsTop, wide, 22);
            const bool over = hover_hit == hits.size();
            if (on) {
                p.fillRect(box, style.ink);
            } else if (over) {
                p.fillRect(box, Faded(style.ink, 0.08));
            }
            p.setPen(QPen(style.rule, 1));
            p.setBrush(QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
            Put(p, style.mono_small, box.center().x(), ChipsTop + 15, text, on ? style.ground : hot ? style.accent : over ? style.ink : style.muted, 2);
            hits.append({box, std::move(act)});
            cx += wide - 1;
        };
        segment(QStringLiteral("SAVE STATES %1").arg(states.size()), tab == States, false, [this] { ChooseTab(States); Play(0); });
        segment(QStringLiteral("GAME SAVES %1").arg(saves.size()), tab == GameSaves, false, [this] { ChooseTab(GameSaves); Play(0); });
        if (sync_shown) {
            segment(two > 0 ? QStringLiteral("SYNC · %1 CONFLICT").arg(two) : QStringLiteral("SYNC %1").arg(synced.size()), tab == Sync, two > 0,
                    [this] { ChooseTab(Sync); Play(0); });
        }
    }

    // The filters: the consoles, or the sync states.
    {
        double sx = 0;
        if (tab == Sync) {
            const auto set = [this](SyncFilter to) {
                return [this, to] {
                    sync_filter = to;
                    sync_filter_chosen = true;
                    first = 0;
                    Filter();
                    Play(0);
                    update();
                };
            };
            sx += chip(sx, FiltersTop + 12, QStringLiteral("ALL"), sync_filter == AnySync, false, set(AnySync));
            sx += chip(sx, FiltersTop + 12, QStringLiteral("SAVE CONFLICT %1").arg(two), sync_filter == TwoSavesOnly, two > 0, set(TwoSavesOnly));
            sx += chip(sx, FiltersTop + 12, QStringLiteral("NOT SYNCED %1").arg(not_synced), sync_filter == NotSyncedOnly, false, set(NotSyncedOnly));
            chip(sx, FiltersTop + 12, QStringLiteral("SYNCED %1").arg(synced_count), sync_filter == SyncedOnly, false, set(SyncedOnly));
        } else {
            QHash<QString, int> per_console;
            for (const Row& row : rows) {
                ++per_console[row.console];
            }
            const auto set = [this](const QString& key) {
                return [this, key] {
                    console = key;
                    first = 0;
                    Filter();
                    Play(0);
                    update();
                };
            };
            sx += chip(sx, FiltersTop + 12, QStringLiteral("ALL %1").arg(rows.size()), console.isEmpty(), false, set({}));
            for (const Console& c : known) {
                if (per_console.value(c.key) > 0 || console == c.key) {
                    sx += chip(sx, FiltersTop + 12, QStringLiteral("%1 %2").arg(c.name.toUpper()).arg(per_console.value(c.key)), console == c.key, false, set(c.key));
                }
            }
        }
    }

    // The heads of the columns, each tab its own.
    QHash<QString, QString> console_names;
    for (const Console& c : known) {
        console_names.insert(c.key, c.name.toUpper());
    }
    const bool with_sync_column = tab == GameSaves && sync_shown;
    double id_right = 0, console_left = 0, a_left = 0, b_left = 0, c_right = 0, d_left = 0;
    if (tab == States) {
        c_right = right;                 // SIZE
        b_left = right - 170;            // NEWEST
        a_left = right - 300;            // STATES
        console_left = right - 360;
        id_right = console_left - 12;
    } else if (tab == GameSaves) {
        d_left = right - 110;                                  // SYNC
        c_right = with_sync_column ? d_left - 16 : right;      // SIZE
        b_left = c_right - 200;                                // SAVED
        a_left = b_left - 110;                                 // KIND
        console_left = a_left - 62;
        id_right = console_left - 12;
    } else {
        c_right = right;                 // BACKUPS
        b_left = right - 240;            // STATE
        a_left = right - 400;            // SAVED HERE
        console_left = a_left - 62;
        id_right = console_left - 12;
    }
    const bool can_mark = tab == States;
    const bool every = can_mark && !shown.isEmpty() && std::all_of(shown.begin(), shown.end(), [&](int i) { return marked.contains(rows[i].key); });
    if (can_mark) {
        const QRectF box(7, HeadTop + 3, 11, 11);
        p.setPen(QPen(every ? style.accent : style.muted, 1.2));
        p.setBrush(every ? QBrush(style.accent) : QBrush(Qt::NoBrush));
        p.drawRect(box);
        hits.append({box.adjusted(-6, -6, 6, 6), [this, every] { MarkAll(!every); Play(1); }});
    }
    Put(p, style.head, TitleLeft, HeadTop + 13, QStringLiteral("GAME"), style.muted);
    Put(p, style.head, id_right, HeadTop + 13, QStringLiteral("ID"), style.muted, 1);
    Put(p, style.head, console_left, HeadTop + 13, QStringLiteral("CONSOLE"), style.muted);
    if (tab == States) {
        Put(p, style.head, a_left, HeadTop + 13, QStringLiteral("STATES"), style.muted);
        Put(p, style.head, b_left, HeadTop + 13, QStringLiteral("NEWEST"), style.muted);
        Put(p, style.head, c_right, HeadTop + 13, QStringLiteral("SIZE"), style.muted, 1);
    } else if (tab == GameSaves) {
        Put(p, style.head, a_left, HeadTop + 13, QStringLiteral("KIND"), style.muted);
        Put(p, style.head, b_left, HeadTop + 13, QStringLiteral("SAVED"), style.muted);
        Put(p, style.head, c_right, HeadTop + 13, QStringLiteral("SIZE"), style.muted, 1);
        if (with_sync_column) {
            Put(p, style.head, d_left, HeadTop + 13, QStringLiteral("SYNC"), style.muted);
        }
    } else {
        Put(p, style.head, a_left, HeadTop + 13, QStringLiteral("SAVED HERE"), style.muted);
        Put(p, style.head, b_left, HeadTop + 13, QStringLiteral("STATE"), style.muted);
        Put(p, style.head, c_right, HeadTop + 13, QStringLiteral("BACKUPS"), style.muted, 1);
    }
    p.fillRect(QRectF(0, ListTop - 1, right, 1), style.rule);

    const auto sync_said = [](Row::SyncState s) {
        switch (s) {
        case Row::NotSynced: return QStringLiteral("NOT SYNCED");
        case Row::Synced: return QStringLiteral("SYNCED");
        case Row::TwoSaves: return QStringLiteral("SAVE CONFLICT");
        case Row::Elsewhere: return QStringLiteral("NOT ON THIS DEVICE");
        case Row::None: break;
        }
        return QString();
    };

    const int list_rows = ListRows();
    p.save();
    p.setClipRect(QRectF(0, ListTop, W, list_rows * RowTall));
    for (int i = first; i < std::min<int>(shown.size(), first + list_rows); ++i) {
        const Row& row = rows[shown[i]];
        const double top = ListTop + (i - first) * RowTall, base = top + 17;
        const bool is_marked = marked.contains(row.key), here = row.key == current;
        if (is_marked) {
            p.fillRect(QRectF(0, top, right, RowTall - 1), Faded(style.accent, 0.16));
        } else if (i == hover_row) {
            p.fillRect(QRectF(0, top, right, RowTall - 1), Faded(style.ink, 0.05));
        }
        if (here) {
            p.fillRect(QRectF(0, top, 3, RowTall - 1), active ? style.accent : Faded(style.accent, 0.35));
        }
        if (can_mark) {
            const QRectF check(7, top + 7, 11, 11);
            p.setPen(QPen(is_marked ? style.accent : Faded(style.muted, 0.8), 1.2));
            p.setBrush(is_marked ? QBrush(style.accent) : QBrush(Qt::NoBrush));
            p.drawRect(check);
            if (is_marked) {
                QPainterPath tick;
                tick.moveTo(check.left() + 2.5, check.center().y());
                tick.lineTo(check.left() + 4.8, check.bottom() - 2.5);
                tick.lineTo(check.right() - 2, check.top() + 2.5);
                p.setPen(QPen(style.ground, 1.6));
                p.setBrush(QBrush(Qt::NoBrush));
                p.drawPath(tick);
            }
        }
        const QString id_said = !row.app_id.isEmpty() ? row.app_id : row.game;
        const double id_wide = Put(p, style.mono_small, id_right, base, Fit(id_said, style.mono_small, 150), style.muted, 1);
        Put(p, style.row, TitleLeft, base, Fit(row.title, style.row, id_right - id_wide - TitleLeft - 14), style.ink);
        Put(p, style.mono_small, console_left, base, console_names.value(row.console, row.console.toUpper()), style.ink);
        if (tab == States) {
            const bool resume = std::any_of(row.kept.begin(), row.kept.end(), [](const Slot& s) { return s.slot == Saves::ResumeSlot; });
            const int numbered = static_cast<int>(row.kept.size()) - (resume ? 1 : 0);
            QStringList what;
            if (resume) {
                what.append(QStringLiteral("RESUME"));
            }
            if (numbered > 0) {
                what.append(numbered == 1 ? QStringLiteral("1 SLOT") : QStringLiteral("%1 SLOTS").arg(numbered));
            }
            Put(p, style.mono_small, a_left, base, what.join(QStringLiteral(", ")), style.ink);
            Put(p, style.mono_small, b_left, base, When(row.saved), style.ink);
            Put(p, style.mono_small, c_right, base, Size(row.bytes), style.muted, 1);
        } else if (tab == GameSaves) {
            Put(p, style.mono_small, a_left, base, row.kind.toUpper(), style.ink);
            Put(p, style.mono_small, b_left, base, When(row.saved), style.ink);
            Put(p, style.mono_small, c_right, base, Size(row.bytes), style.muted, 1);
            if (with_sync_column) {
                // Only what wants the user: a save conflict, or one that was never synced.
                const bool hot = row.sync == Row::TwoSaves || row.sync == Row::NotSynced;
                Put(p, style.mono_small, d_left, base, sync_said(row.sync), hot ? style.accent : style.muted);
            }
        } else {
            Put(p, style.mono_small, a_left, base, row.saved > 0 ? When(row.saved) : QStringLiteral("-"), style.ink);
            const bool hot = row.sync == Row::TwoSaves || row.sync == Row::NotSynced;
            Put(p, style.mono_small, b_left, base, sync_said(row.sync), hot ? style.accent : style.ink);
            Put(p, style.mono_small, c_right, base, row.backups.isEmpty() ? QStringLiteral("-") : QString::number(row.backups.size()), style.muted, 1);
        }
        p.fillRect(QRectF(0, top + RowTall - 1, right, 1), Faded(style.rule, 0.45));
    }
    p.restore();
    if (shown.isEmpty()) {
        QString none;
        if (tab == States) {
            none = states.isEmpty() ? QStringLiteral("No save states yet") : QStringLiteral("No matching games");
        } else if (tab == GameSaves) {
            none = saves.isEmpty() ? QStringLiteral("No game saves yet") : QStringLiteral("No matching games");
        } else {
            none = !sync_running ? QStringLiteral("Save sync is off. Set it up with SERVICE…")
                   : synced.isEmpty() ? QStringLiteral("No games synced yet")
                   : sync_filter == TwoSavesOnly ? QStringLiteral("No game has a save conflict")
                                                 : QStringLiteral("No matching games");
        }
        Put(p, style.row, TitleLeft, ListTop + 30, none, style.muted);
    }
    if (shown.size() > list_rows) {
        const QRectF track(W - 3, ListTop, 2, list_rows * RowTall);
        p.fillRect(track, Faded(style.rule, 0.6));
        p.fillRect(QRectF(track.left() - 0.5, track.top() + track.height() * first / shown.size(), 3, track.height() * list_rows / shown.size()),
                   style.muted);
    }

    // The game in hand: its states' pictures, or what its save is and what save sync says of it.
    const double detail = H - FootTall() + 6;
    const double foot = H - 54 + 10;
    p.fillRect(QRectF(0, detail - 6, right, 1), style.rule);
    const Row* row = Current();
    if (row != nullptr && tab == States && !row->kept.isEmpty()) {
        // The game, then the slot in hand and when it was saved.
        const Slot& held = row->kept[std::clamp(slot_at, 0, static_cast<int>(row->kept.size()) - 1)];
        const QString when = (held.slot == Saves::ResumeSlot ? QStringLiteral("RESUME") : QStringLiteral("SLOT %1").arg(held.slot)) +
                             QStringLiteral(" · ") + When(held.saved) + QStringLiteral(" · ") + Size(held.bytes);
        const double when_wide = Put(p, style.mono_small, right, detail + 14, when, style.muted, 1);
        Put(p, style.row, 0, detail + 14, Fit(row->title, style.row, right - when_wide - 16), style.ink);
        double px = 0;
        const double wide = PictureTall * 4 / 3;
        for (int s = 0; s < row->kept.size(); ++s) {
            const Slot& slot = row->kept[s];
            const QRectF box(px, detail + 22, wide, PictureTall);
            if (box.right() > right) {
                break;
            }
            const QPixmap picture = Picture(slot.picture);
            p.fillRect(box, style.raised.alpha() > 0 ? style.raised : Faded(style.ink, 0.06));
            if (!picture.isNull()) {
                const QSizeF fitted = QSizeF(picture.size()).scaled(box.size(), Qt::KeepAspectRatio);
                p.drawPixmap(QRectF(box.center().x() - fitted.width() / 2, box.center().y() - fitted.height() / 2, fitted.width(), fitted.height()),
                             picture, QRectF(picture.rect()));
            }
            const bool on = s == slot_at;
            p.setPen(QPen(on ? style.accent : style.rule, on ? 2 : 1));
            p.setBrush(QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
            Put(p, style.mono_small, px, box.bottom() + 13, Fit(SlotSaid(slot.slot), style.mono_small, wide + 6), on ? style.ink : style.muted);
            hits.append({box, [this, s] { slot_at = s; Play(0); update(); }});
            px += wide + 12;
        }
    } else if (row != nullptr) {
        Put(p, style.row, 0, detail + 14, Fit(row->title, style.row, right), style.ink);
        QString line;
        if (!row->message.isEmpty()) {
            line = row->message + QStringLiteral(" The save not chosen is kept as a backup.");
        } else if (tab == GameSaves) {
            line = QStringLiteral("%1 %2, %3. Saved %4.")
                       .arg(row->files)
                       .arg(row->files == 1 ? QStringLiteral("file") : QStringLiteral("files"))
                       .arg(Size(row->bytes))
                       .arg(When(row->saved).toLower());
            if (!row->backups.isEmpty()) {
                line += row->backups.size() == 1 ? QStringLiteral(" 1 backup, of %1.").arg(BackupSaid(row->backups.first()))
                                                 : QStringLiteral(" %1 backups, the newest of %2.").arg(row->backups.size()).arg(BackupSaid(row->backups.first()));
            }
        } else if (row->sync == Row::Elsewhere) {
            line = QStringLiteral("Synced before, but this device has no save of it now.");
        } else if (row->sync == Row::NotSynced) {
            line = QStringLiteral("This device's save has not been sent yet. It is sent when the game is next played, or with SYNC NOW.");
        } else {
            line = row->backups.isEmpty() ? QStringLiteral("In line with the service.")
                                          : QStringLiteral("In line with the service. %1 %2 on this device.")
                                                .arg(row->backups.size())
                                                .arg(row->backups.size() == 1 ? QStringLiteral("backup") : QStringLiteral("backups"));
        }
        Put(p, style.row, 0, detail + 32, Fit(line, style.row, right), row->sync == Row::TwoSaves ? style.ink : style.muted);
    }

    // The foot: what is done to the game in hand, and the counts.
    p.fillRect(QRectF(0, foot - 6, right, 1), Faded(style.rule, 0.55));
    QString counts;
    if (tab == States) {
        qint64 bytes = 0;
        int count = 0;
        for (const Row& r : states) {
            bytes += r.bytes;
            count += static_cast<int>(r.kept.size());
        }
        counts = QStringLiteral("%1 GAMES · %2 STATES · %3 · %4 SHOWN").arg(states.size()).arg(count).arg(Size(bytes)).arg(shown.size());
    } else if (tab == GameSaves) {
        counts = sync_shown ? QStringLiteral("%1 GAMES · %2 CONFLICT · %3 NOT SYNCED · %4 SHOWN").arg(saves.size()).arg(two).arg(not_synced).arg(shown.size())
                            : QStringLiteral("%1 GAMES · %2 SHOWN").arg(saves.size()).arg(shown.size());
    } else {
        counts = QStringLiteral("%1 GAMES · %2 CONFLICT · %3 SHOWN").arg(synced.size()).arg(two).arg(shown.size());
    }
    const double counts_wide = Put(p, style.mono_small, right, foot + 36, counts, style.muted, 1);
    double bx = right;
    if (tab == States) {
        const bool have = row != nullptr && !row->kept.isEmpty();
        bx = button(bx, foot, QStringLiteral("DELETE…"), false, have || !marked.isEmpty(), [this] { AskDelete(); }) - 6;
        if (reveal) {
            bx = button(bx, foot, QStringLiteral("SHOW IN FOLDER"), false, have, [this] { Reveal(); }) - 4;
        }
        bx = button(bx, foot, QStringLiteral("PLAY FROM HERE"), false, have && !row->path.isEmpty() && play, [this] { PlayCurrent(); }) - 12;
    } else {
        const bool have = row != nullptr;
        if (reveal && tab == GameSaves) {
            bx = button(bx, foot, QStringLiteral("SHOW IN FOLDER"), false, have && !row->paths.isEmpty(), [this] { Reveal(); }) - 6;
        }
        if (sync_shown) {
            bx = button(bx, foot, QStringLiteral("RESTORE A BACKUP…"), false, have && !row->backups.isEmpty(), [this] { AskRestore(); }) - 6;
        }
        // The save folder is the console's: the console filter's, else one chosen from a list.
        if (tab == GameSaves && choose_folder) {
            QString name;
            for (const Console& c : known) {
                name = c.key == console ? c.name : name;
            }
            const QString label = console.isEmpty() ? QStringLiteral("SAVE FOLDERS…") : QStringLiteral("%1 SAVE FOLDER…").arg(name.toUpper());
            bx = button(bx, foot, label, false, console != QStringLiteral("psvita"), [this] { ChooseFolder(); }) - 6;
        }
        if (tab == Sync) {
            const bool conflict = have && row->sync == Row::TwoSaves;
            bx = button(bx, foot, QStringLiteral("USE THE OTHER SAVE"), false, conflict, [this] { Resolve(false); }) - 4;
            bx = button(bx, foot, QStringLiteral("KEEP THIS DEVICE'S SAVE"), false, conflict, [this] { Resolve(true); }) - 12;
        }
    }
    if (!marked.isEmpty()) {
        Put(p, style.mono_small, 0, foot + 16, Fit(QStringLiteral("%1 MARKED").arg(marked.size()), style.mono_small, bx), style.accent);
    } else if (tab == GameSaves && !console.isEmpty()) {
        // Where the console filter's saves are, beside the button that changes it.
        for (const Console& c : known) {
            if (c.key == console && !c.saves.isEmpty()) {
                Put(p, style.mono_small, 0, foot + 16, Fit(QStringLiteral("SAVES IN %1").arg(QDir::toNativeSeparators(c.saves)), style.mono_small, bx - 12), style.muted);
            }
        }
    }
    if (tab == Sync && status) {
        const QStringList lines = status().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        if (!lines.isEmpty()) {
            Put(p, style.mono_small, 0, foot + 36, Fit(lines.last().toUpper(), style.mono_small, std::max(40.0, right - counts_wide - 20)), style.muted);
        }
    }
}

void SavesPanel::mousePressEvent(QMouseEvent* event) {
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
    for (const Hit& hit : hits) {
        if (hit.area.contains(at) && hit.act) {
            hit.act();
            update();
            return;
        }
    }
    const int index = RowAt(at.y());
    if (index < 0) {
        return;
    }
    const Row& row = Rows(tab)[shown[index]];
    const Qt::KeyboardModifiers held = event->modifiers();
    if (tab == States && (at.x() < CheckWide || (held & Qt::ControlModifier))) {
        ToggleMark(row.key);
        current = row.key;
        Play(1);
    } else if (tab == States && (held & Qt::ShiftModifier)) {
        SetCurrent(index, true);
    } else {
        marked.clear();
        if (current != row.key) {
            slot_at = 0;
        }
        current = row.key;
        anchor = row.key;
        Play(0);
    }
    update();
}

void SavesPanel::mouseMoveEvent(QMouseEvent* event) {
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

void SavesPanel::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF at = Sheet(event->position());
    if (at.x() >= CheckWide && RowAt(at.y()) >= 0) {
        Actions();
    }
}

void SavesPanel::leaveEvent(QEvent*) {
    hover_hit = -1;
    hover_row = -1;
    update();
}

void SavesPanel::wheelEvent(QWheelEvent* event) {
    const int steps = -event->angleDelta().y() / 40;
    first = std::clamp(first + (steps == 0 ? (event->angleDelta().y() < 0 ? 1 : -1) : steps), 0,
                       std::max(0, static_cast<int>(shown.size()) - ListRows()));
    hover_row = RowAt(Sheet(event->position()).y());
    update();
}

} // namespace Home
