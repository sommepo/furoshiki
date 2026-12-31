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
#include <QPointer>
#include <QThreadPool>
#include <QWheelEvent>
#include "ask_card.h"
#include "saves_index.h"
#include "paint_util.h"
#include "panel_paint.h"
#include "play_settings.h"
#include "state_trash.h"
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
    menu.take = [this](const QString& key) {
        console = key;
        first = 0;
        Filter();
        update();
    };
    menu.sound = [this](int which) { Play(which); };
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
    menu.Close();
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

SavesPanel::GameIndex SavesPanel::Index() const {
    GameIndex index;
    index.title_of = title_of;
    for (const LibraryGame& game : games ? games() : QList<LibraryGame>{}) {
        if (!game.id.isEmpty()) {
            index.by_id[game.console + QLatin1Char('|') + game.id.toUpper()].append(game);
            // As a state's file name spells the ID (Saves::StateName), where that differs.
            const QString spelt = QString::fromStdString(Saves::StateName({}, game.id.toStdString(), 0)).section(QLatin1Char('.'), 1, 1).mid(3).toUpper();
            if (!spelt.isEmpty() && spelt != game.id.toUpper()) {
                index.by_id[game.console + QLatin1Char('|') + spelt].append(game);
            }
        }
        if (!game.path.isEmpty()) {
            index.by_file[game.console + QLatin1Char('|') + QFileInfo(game.path).fileName()].append(game);
        }
    }
    return index;
}

SavesPanel::GameRef SavesPanel::GameIndex::Of(const QString& console, const QString& name, const QString& id) const {
    const auto ref = [](const LibraryGame& game) { return GameRef{game.title, game.id, game.path, game.app, 0}; };
    // A state that names its game's ID: that game, and of several with the ID (a game's discs)
    // the one whose file the state is named after.
    if (!id.isEmpty()) {
        const QList<LibraryGame> with_id = by_id.value(console + QLatin1Char('|') + id.toUpper());
        for (const LibraryGame& game : with_id) {
            if (QFileInfo(game.path).fileName() == name) {
                return ref(game);
            }
        }
        if (!with_id.isEmpty()) {
            return ref(with_id.first());
        }
    }
    // A serial, a product number or a title ID.
    if (const QList<LibraryGame> named = by_id.value(console + QLatin1Char('|') + name.toUpper()); !named.isEmpty()) {
        return ref(named.first());
    }
    // A file's name alone says which game only when one game of the console has it.
    QList<LibraryGame> files = by_file.value(console + QLatin1Char('|') + name);
    QSet<QString> paths;
    for (const LibraryGame& game : std::as_const(files)) {
        paths.insert(QDir::cleanPath(game.path));
    }
    if (paths.size() == 1 && id.isEmpty()) {
        return ref(files.first());
    }
    GameRef out;
    out.same_name = static_cast<int>(paths.size());
    if (paths.isEmpty() && title_of) {
        // Not in the library: the title record of that ID, where there is one.
        out.title = title_of(id.isEmpty() ? name : id);
    }
    return out;
}

QSet<QString> SavesPanel::ResumeStates() const {
    QSet<QString> out;
    if (!consoles || !games) {
        return out;
    }
    const GameIndex index = Index();
    for (const Console& c : consoles()) {
        for (const Saves::State& state : Saves::ListStates(ToPath(c.states))) {
            if (state.slot != Saves::ResumeSlot) {
                continue;
            }
            const GameRef ref = index.Of(c.key, QString::fromStdString(state.game), QString::fromStdString(state.id));
            if (!ref.path.isEmpty()) {
                out.insert(ref.path);
            }
            // A later disc's ID is no game of the library's.
            for (const std::string& name : {state.id, state.game}) {
                if (!name.empty()) {
                    out.insert(QString::fromStdString(name));
                }
            }
        }
    }
    return out;
}

bool SavesPanel::PlayResume(const QString& path) {
    if (!consoles || !games || !play || path.isEmpty()) {
        return false;
    }
    const GameIndex index = Index();
    for (const Console& c : consoles()) {
        for (const Saves::State& state : Saves::ListStates(ToPath(c.states))) {
            if (state.slot != Saves::ResumeSlot) {
                continue;
            }
            const GameRef ref = index.Of(c.key, QString::fromStdString(state.game), QString::fromStdString(state.id));
            if (ref.path == path) {
                return play(ref, c.key, Saves::ResumeSlot, state.saved_ms);
            }
        }
    }
    return false;
}

SavesPanel::Read SavesPanel::ReadFolders(const QList<Console>& known, const GameIndex& index) {
    Read out;
    for (const Console& c : known) {
        // The states, a row a game: a game's file name with its ID where the state names one,
        // and a PS2 disc's checksum, so that two games or two revisions are never one row.
        QHash<QString, int> row_of;
        for (const Saves::State& state : Saves::ListStates(ToPath(c.states))) {
            const QString name = QString::fromStdString(state.game);
            const QString id = QString::fromStdString(state.id);
            const QString edition = QString::fromStdString(state.edition);
            const QString key = c.key + QLatin1Char('|') + name + (id.isEmpty() ? QString() : QLatin1Char('|') + id) +
                                (edition.isEmpty() ? QString() : QLatin1Char('|') + edition);
            auto found = row_of.constFind(key);
            if (found == row_of.constEnd()) {
                Row row;
                row.console = c.key;
                row.game = name;
                row.key = key;
                row.edition = edition;
                row.named_id = id;
                const GameRef ref = index.Of(c.key, name, id);
                row.title = ref.title.isEmpty() ? name : ref.title;
                row.app_id = ref.id;
                row.path = ref.path;
                row.app = ref.app;
                row.same_name = ref.same_name;
                found = row_of.insert(key, static_cast<int>(out.states.size()));
                out.states.append(row);
            }
            Row& row = out.states[*found];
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
        // Two revisions of one PS2 game have the same title: each says its disc's checksum, as
        // its files do.
        QHash<QString, int> titled;
        for (const Row& row : std::as_const(out.states)) {
            if (row.console == c.key && !row.edition.isEmpty()) {
                titled[row.game]++;
            }
        }
        for (Row& row : out.states) {
            if (row.console == c.key && !row.edition.isEmpty() && titled.value(row.game) > 1) {
                row.title += QStringLiteral(" (%1)").arg(row.edition);
            }
        }
        // The games' own saves.
        for (const Saves::GameSave& save : Saves::ListSaves(c.key.toStdString(), ToPath(c.saves))) {
            Row row;
            row.console = c.key;
            row.game = QString::fromStdString(save.game);
            row.key = c.key + QLatin1Char('|') + row.game;
            const GameRef ref = index.Of(c.key, row.game);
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
            out.saves.append(row);
        }
    }
    const auto newest = [](const Row& a, const Row& b) { return a.saved != b.saved ? a.saved > b.saved : a.title < b.title; };
    std::sort(out.states.begin(), out.states.end(), newest);
    std::sort(out.saves.begin(), out.saves.end(), newest);
    return out;
}

void SavesPanel::Reload() {
    // The folders are walked and matched to the library on a worker thread: with many saves or
    // a slow disk the page stays usable meanwhile. The rows shown stay until the new ones come,
    // and of several readings asked for only the last is shown.
    known = consoles ? consoles() : QList<Console>{};
    const quint64 asked = ++reading;
    const QList<Console> folders = known;
    GameIndex index = Index();
    // The title records are the page's: asked here, on this thread, never on the worker.
    index.title_of = nullptr;
    QPointer<SavesPanel> self(this);
    QThreadPool::globalInstance()->start([self, asked, folders, index, scenes = scene_bytes, choices = choice_bytes] {
        Read read = ReadFolders(folders, index);
        read.scenes = scenes ? scenes() : 0;
        read.choices = choices ? choices() : 0;
        QMetaObject::invokeMethod(qApp, [self, asked, read = std::move(read)]() mutable {
            if (self && self->reading == asked) {
                self->Apply(std::move(read));
            }
        });
    });
}

void SavesPanel::Apply(Read read) {
    pictures.clear();
    states = std::move(read.states);
    saves = std::move(read.saves);
    scenes = read.scenes;
    choices = read.choices;
    // A game that is not in the library takes its title record's name.
    if (title_of) {
        for (QList<Row>* rows : {&states, &saves}) {
            for (Row& row : *rows) {
                if (row.path.isEmpty() && row.same_name == 0 && row.title == row.game) {
                    if (const QString title = title_of(row.named_id.isEmpty() ? row.game : row.named_id); !title.isEmpty()) {
                        row.title = title;
                    }
                }
            }
        }
    }
    ReadSync();
    Filter();
    update();
}

void SavesPanel::ReadSync() {
    synced.clear();
    if (!HasSync()) {
        return;
    }
    const GameIndex index = Index();
    QHash<QString, Conflict> open;
    for (const Conflict& c : conflicts()) {
        open.insert(c.title, c);
    }
    // With save sync not set up no game is "not synced".
    const Row::SyncState unsynced = sync_on && sync_on() ? Row::NotSynced : Row::None;
    QHash<QString, int> save_of; // console|DISC → saves row
    for (int i = 0; i < saves.size(); ++i) {
        save_of.insert(saves[i].console + QLatin1Char('|') + saves[i].game.toUpper(), i);
        saves[i].sync = unsynced;
        saves[i].sync_title.clear();
        saves[i].backups.clear();
    }
    for (const Note& note : notes()) {
        Row row;
        row.console = note.console;
        row.game = note.disc;
        row.key = row.console + QLatin1Char('|') + note.title;
        row.sync_title = note.title;
        row.backups = note.backups;
        const GameRef ref = index.Of(row.console, note.disc);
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
            row.sync = note.base > 0 ? Row::Synced : unsynced;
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
            // States named after a file that several games of the console have: they are kept
            // and shown, and none is loaded into a game it may not be of.
            say(row->same_name > 1 ? QStringLiteral("Couldn't start %1: %2 games in the library have a file of that name")
                                         .arg(row->title)
                                         .arg(row->same_name)
                                   : QStringLiteral("Couldn't start %1: it is not in the library").arg(row->title));
        }
        return;
    }
    Play(1);
    if (!play({row->title, row->app_id, row->path, row->app, 0}, row->console, slot.slot, slot.saved) && say) {
        say(QStringLiteral("Couldn't start %1").arg(row->title));
    }
}

void SavesPanel::AskDelete() {
    const QList<const Row*> target = Target();
    if (tab != States || target.isEmpty()) {
        Play(3);
        return;
    }
    // One row: the slot in hand. Several, or one that is marked: all of each.
    QList<StateFiles> states_of;
    const auto add = [&states_of](const Slot& slot) {
        StateFiles one{slot.file, slot.picture, {}};
        // The resume state's note goes with it (states/resume/<ID>.json beside
        // states/pictures/<ID>/): the shelf would still mark the game as resuming.
        const QFileInfo picture(slot.picture);
        if (!slot.picture.isEmpty() && picture.completeBaseName() == QString::number(Saves::ResumeSlot)) {
            const QDir game = picture.dir();
            one.note = QDir::cleanPath(game.path() + QStringLiteral("/../../resume/%1.json").arg(game.dirName()));
        }
        states_of.append(one);
    };
    AskCard::Question question;
    question.careful = true;
    if (target.size() == 1 && marked.isEmpty()) {
        const Row& row = *target.first();
        const Slot& slot = row.kept[std::clamp(slot_at, 0, static_cast<int>(row.kept.size()) - 1)];
        add(slot);
        question.title = slot.slot == Saves::ResumeSlot ? QStringLiteral("Delete the resume state for %1?").arg(QuotedName(row.title))
                                                        : QStringLiteral("Delete the state in slot %1 for %2?").arg(slot.slot).arg(QuotedName(row.title));
    } else {
        QStringList names;
        for (const Row* row : target) {
            names.append(row->title);
            for (const Slot& slot : row->kept) {
                add(slot);
            }
        }
        const int count = static_cast<int>(states_of.size());
        question.title = target.size() > 1 ? QStringLiteral("Delete %1 states from %2 games?").arg(count).arg(target.size())
                         : count == 1      ? QStringLiteral("Delete the state for %1?").arg(QuotedName(names.first()))
                                           : QStringLiteral("Delete all %1 states for %2?").arg(count).arg(QuotedName(names.first()));
        if (target.size() > 1) {
            question.body = QuotedNames(names) + QStringLiteral(". ");
        }
    }
    question.body += (states_of.size() == 1 ? QStringLiteral("It will be moved to the %1.") : QStringLiteral("They will be moved to the %1.")).arg(TrashName()) +
                     QStringLiteral(" The game's own saves won't be affected.");
    if (target.size() > 1) {
        question.body.replace(QStringLiteral("The game's own saves"), QStringLiteral("The games' own saves"));
    }
    question.accept = QStringLiteral("Delete");
    question.page = this;
    AskCard::Open(parentWidget(), question, [this, states_of](const QString&) { Delete(states_of); });
}

void SavesPanel::Delete(const QList<StateFiles>& chosen) {
    const QList<StateFiles> kept = RemoveStates(chosen, to_trash ? to_trash : MoveToTrash);
    const int gone = static_cast<int>(chosen.size() - kept.size());
    marked.clear();
    Reload();
    if (gone > 0 && say) {
        say(gone == 1 ? QStringLiteral("Moved 1 state to the %1").arg(TrashName())
                      : QStringLiteral("Moved %1 states to the %2").arg(gone).arg(TrashName()));
    }
    if (kept.isEmpty()) {
        return;
    }
    // No trash there, or it refused: nothing is deleted for good unasked.
    AskCard::Question question;
    question.careful = true;
    const int count = static_cast<int>(kept.size());
    question.title = count == 1 ? QStringLiteral("Delete this state permanently?") : QStringLiteral("Delete %1 states permanently?").arg(count);
    question.body = (count == 1 ? QStringLiteral("It couldn't be moved to the %1. This can't be undone.")
                                : QStringLiteral("They couldn't be moved to the %1. This can't be undone.")).arg(TrashName());
    question.accept = QStringLiteral("Delete");
    question.page = this;
    AskCard::Open(parentWidget(), question, [this, kept](const QString&) {
        const int left = static_cast<int>(RemoveStates(kept, [](const QString& file) { return QFile::remove(file); }).size());
        const int deleted = static_cast<int>(kept.size()) - left;
        Reload();
        if (say) {
            const QString said = deleted == 1 ? QStringLiteral("Deleted 1 state") : QStringLiteral("Deleted %1 states").arg(deleted);
            say(left > 0 ? QStringLiteral("%1. Couldn't delete %2").arg(said).arg(left) : said);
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
    ask(QStringLiteral("RESTORE BACKUP FOR %1").arg(row->title.toUpper()), said, -1,
        [this, console_key = row->console, title = row->sync_title, backups = row->backups](int index) {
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
    const bool at_choices = tab == States && choices_on && set_choices_on;
    if ((row == nullptr && marked.isEmpty() && !at_choices) || !ask) {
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
        add(marked.contains(row->key) ? QStringLiteral("Deselect") : QStringLiteral("Select"), [this] { ToggleMark(current); });
    }
    if (tab == States && (row != nullptr || !marked.isEmpty())) {
        add(QStringLiteral("Load state"), [this] { PlayCurrent(); });
        add(QStringLiteral("Delete…"), [this] { QTimer::singleShot(0, this, [this] { AskDelete(); }); });
    }
    if (row != nullptr && row->sync == Row::TwoSaves) {
        add(QStringLiteral("Keep local save"), [this] { Resolve(true); });
        add(QStringLiteral("Use remote save"), [this] { Resolve(false); });
    }
    if (row != nullptr && !row->backups.isEmpty()) {
        add(QStringLiteral("Restore a backup…"), [this] { QTimer::singleShot(0, this, [this] { AskRestore(); }); });
    }
    if (reveal && row != nullptr && (!row->paths.isEmpty() || !row->kept.isEmpty())) {
        add(QStringLiteral("Show in folder"), [this] { Reveal(); });
    }
    if (tab != Sync) {
        add(QStringLiteral("Filter by console…"), [this] {
            menu.Show();
            update();
        });
    }
    if (tab == States) {
        if (row != nullptr) {
            add(QStringLiteral("Select all shown"), [this] { MarkAll(true); });
        }
        if (!marked.isEmpty()) {
            add(QStringLiteral("Deselect all"), [this] { MarkAll(false); });
        }
        if (at_choices) {
            add(choices_on() ? QStringLiteral("Stop saving at choices") : QStringLiteral("Save state at each choice"), [this] {
                set_choices_on(!choices_on());
                update();
            });
        }
    }
    ask(!marked.isEmpty() ? QStringLiteral("%1 SELECTED").arg(marked.size()) : row != nullptr ? row->title.toUpper() : QStringLiteral("STATES"), said, -1,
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
    if (menu.Key(key)) {
        update();
        return true;
    }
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
    case Qt::Key_C:
        if (tab == States && choices_on && set_choices_on) {
            set_choices_on(!choices_on());
            Play(1);
            update();
        }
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
    QList<QPair<QString, int>> out{{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ ROW"), Qt::Key_Down}, {QStringLiteral("TAB SWITCH TAB"), Qt::Key_Tab}};
    if (tab == States) {
        out += {{QStringLiteral("← → SLOT"), Qt::Key_Right}, {QStringLiteral("P PLAY"), Qt::Key_P}, {QStringLiteral("DEL DELETE"), Qt::Key_Delete}};
        if (choices_on && set_choices_on) {
            out.append({QStringLiteral("C SAVE AT CHOICES"), Qt::Key_C});
        }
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
    if (watched == search && event->type() == QEvent::FocusIn && menu.Open()) {
        menu.Close();
        update();
    }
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
        Put(p, style.mono, box.center().x(), y + 16, text, strong && enabled ? (over ? style.ground : OnAccent(style)) : enabled ? style.ink : Faded(style.muted, 0.6), 2);
        hits.append({box, enabled ? std::move(act) : std::function<void()>()});
        return box.left();
    };
    const auto chip = [&](double x, double y, const QString& text, bool on, bool hot, std::function<void()> act) {
        const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(text);
        const bool over = hover_hit == hits.size();
        Put(p, style.mono_small, x, y, text, hot && !on ? SmallAccent(style) : on || over ? style.ink : style.muted);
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
        x = button(x, 3, QStringLiteral("SYNC SETTINGS…"), false, static_cast<bool>(service), [this] {
                Play(1);
                service();
            }) - 6;
        button(x, 3, QStringLiteral("SYNC NOW"), false, sync_running, [this] {
            Play(1);
            sync_now();
            if (say) {
                say(QStringLiteral("Syncing saves…"));
            }
        });
    } else {
        const double x = button(right, 3, QStringLiteral("REFRESH"), false, true, [this] {
            Play(1);
            Reload();
        });
        if (tab == States && choices_on && set_choices_on) {
            const bool on = choices_on();
            const QRectF pill(x - 14 - SwitchWide, 3 + (24 - SwitchTall) / 2, SwitchWide, SwitchTall);
            PaintSwitch(p, pill, on, style);
            const QString label = QStringLiteral("SAVE STATE AT EACH CHOICE");
            const bool over = hover_hit == hits.size();
            const double wide = Put(p, style.mono_small, pill.left() - 8, 19, label, over ? style.ink : style.muted, 1);
            hits.append({QRectF(pill.left() - 14 - wide, 3, wide + 14 + SwitchWide + 6, 24), [this, on] {
                             set_choices_on(!on);
                             Play(1);
                         }});
        }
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
            Put(p, style.mono_small, box.center().x(), ChipsTop + 15, text, on ? style.ground : hot ? SmallAccent(style) : over ? style.ink : style.muted, 2);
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
            menu.Leave();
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
            QList<FilterMenu::Item> list;
            for (const Console& c : known) {
                if (per_console.value(c.key) > 0 || console == c.key) {
                    list.append({c.key, c.name.toUpper(), per_console.value(c.key), IsPcEngine(c.key)});
                }
            }
            menu.Set(QStringLiteral("ALL CONSOLES"), static_cast<int>(rows.size()), list, console, QStringLiteral("CONSOLES"), QStringLiteral("PC"));
            menu.PaintButton(p, QPointF(0, FiltersTop - 1), 24, right, style.mono_small, style);
        }
    }

    // The heads of the columns, each tab its own.
    QHash<QString, QString> console_names;
    for (const Console& c : known) {
        console_names.insert(c.key, c.name.toUpper());
    }
    const bool with_sync_column = tab == GameSaves && sync_shown;
    // As wide as the longest name in the list: the title has the rest.
    double console_wide = QFontMetricsF(style.head).horizontalAdvance(QStringLiteral("CONSOLE"));
    for (const Row& row : rows) {
        console_wide = std::max(console_wide, QFontMetricsF(style.mono_small).horizontalAdvance(console_names.value(row.console, row.console.toUpper())));
    }
    double id_right = 0, console_left = 0, a_left = 0, b_left = 0, c_right = 0, d_left = 0;
    if (tab == States) {
        c_right = right;                 // SIZE
        b_left = right - 170;            // NEWEST
        a_left = right - 300;            // STATES
        console_left = a_left - 14 - console_wide;
        id_right = console_left - 12;
    } else if (tab == GameSaves) {
        d_left = right - 110;                                  // SYNC
        c_right = with_sync_column ? d_left - 16 : right;      // SIZE
        b_left = c_right - 200;                                // SAVED
        a_left = b_left - 110;                                 // KIND
        console_left = a_left - 14 - console_wide;
        id_right = console_left - 12;
    } else {
        c_right = right;                 // BACKUPS
        b_left = right - 240;            // STATE
        a_left = right - 400;            // SAVED HERE
        console_left = a_left - 14 - console_wide;
        id_right = console_left - 12;
    }
    const bool can_mark = tab == States;
    const bool every = can_mark && !shown.isEmpty() && std::all_of(shown.begin(), shown.end(), [&](int i) { return marked.contains(rows[i].key); });
    if (can_mark) {
        const QRectF box(7, HeadTop + 3, 11, 11);
        PaintMark(p, box, every, style.muted, style);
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
        Put(p, style.head, b_left, HeadTop + 13, QStringLiteral("STATUS"), style.muted);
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
            PaintRowBar(p, top, RowTall - 1, active, style);
        }
        if (can_mark) {
            const QRectF check(7, top + 7, 11, 11);
            PaintMark(p, check, is_marked, Faded(style.muted, 0.8), style);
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
                Put(p, style.mono_small, d_left, base, sync_said(row.sync), hot ? SmallAccent(style) : style.muted);
            }
        } else {
            Put(p, style.mono_small, a_left, base, row.saved > 0 ? When(row.saved) : QStringLiteral("-"), style.ink);
            const bool hot = row.sync == Row::TwoSaves || row.sync == Row::NotSynced;
            Put(p, style.mono_small, b_left, base, sync_said(row.sync), hot ? SmallAccent(style) : style.ink);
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
            none = !sync_running ? QStringLiteral("Save sync is off. Set it up in Sync settings…")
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
                line += row->backups.size() == 1 ? QStringLiteral(" 1 backup (%1).").arg(BackupSaid(row->backups.first()))
                                                 : QStringLiteral(" %1 backups (latest %2).").arg(row->backups.size()).arg(BackupSaid(row->backups.first()));
            }
        } else if (row->sync == Row::Elsewhere) {
            line = QStringLiteral("Synced before, but no local save on this device.");
        } else if (row->sync == Row::NotSynced) {
            line = QStringLiteral("Local save not synced yet. Syncs on next launch or with Sync now.");
        } else if (row->sync == Row::None) {
            line = QStringLiteral("Save sync is off.");
        } else {
            line = row->backups.isEmpty() ? QStringLiteral("Up to date.")
                                          : QStringLiteral("Up to date. %1 %2 on this device.")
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
        bx = button(bx, foot, QStringLiteral("LOAD STATE"), false, have && !row->path.isEmpty() && play, [this] { PlayCurrent(); }) - 12;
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
            bx = button(bx, foot, QStringLiteral("USE REMOTE SAVE"), false, conflict, [this] { Resolve(false); }) - 4;
            bx = button(bx, foot, QStringLiteral("KEEP LOCAL SAVE"), false, conflict, [this] { Resolve(true); }) - 12;
        }
    }
    if (!marked.isEmpty()) {
        Put(p, style.mono_small, 0, foot + 16, Fit(QStringLiteral("%1 SELECTED").arg(marked.size()), style.mono_small, bx), style.ink);
    } else if (tab == GameSaves && !console.isEmpty()) {
        // Where the console filter's saves are, beside the button that changes it.
        for (const Console& c : known) {
            if (c.key == console && !c.saves.isEmpty()) {
                Put(p, style.mono_small, 0, foot + 16, Fit(QStringLiteral("SAVES IN %1").arg(QDir::toNativeSeparators(c.saves)), style.mono_small, bx - 12), style.muted);
            }
        }
    }
    if (tab == States && (scenes > 0 || choices > 0)) {
        QStringList kept;
        if (scenes > 0) {
            kept.append(QStringLiteral("ANKI SCENES · %1 OF %2").arg(Size(scenes), Size(scene_limit)));
        }
        if (choices > 0) {
            kept.append(QStringLiteral("CHOICES · %1 OF %2").arg(Size(choices), Size(choice_limit)));
        }
        Put(p, style.mono_small, 0, foot + 36, Fit(kept.join(QStringLiteral("   ")), style.mono_small, std::max(40.0, right - counts_wide - 20)), style.muted);
    }
    if (tab == Sync && status) {
        const QStringList lines = status().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        if (!lines.isEmpty()) {
            Put(p, style.mono_small, 0, foot + 36, Fit(lines.last().toUpper(), style.mono_small, std::max(40.0, right - counts_wide - 20)), style.muted);
        }
    }
    menu.PaintList(p, H, style.mono_small, style.head, style);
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
    if (menu.Press(at)) {
        update();
        return;
    }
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
    bool changed = false;
    const bool on_menu = menu.Hover(at, changed);
    int over = -1;
    for (int i = 0; i < hits.size() && !menu.Open(); ++i) {
        over = hits[i].act && hits[i].area.contains(at) ? i : over;
    }
    const int row = menu.Open() ? -1 : RowAt(at.y());
    if (changed || over != hover_hit || row != hover_row) {
        hover_hit = over;
        hover_row = row;
        setCursor(on_menu || over >= 0 || row >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

void SavesPanel::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || menu.Open()) {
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
    if (menu.Open()) {
        return;
    }
    const int steps = -event->angleDelta().y() / 40;
    first = std::clamp(first + (steps == 0 ? (event->angleDelta().y() < 0 ? 1 : -1) : steps), 0,
                       std::max(0, static_cast<int>(shown.size()) - ListRows()));
    hover_row = RowAt(Sheet(event->position()).y());
    update();
}

} // namespace Home
