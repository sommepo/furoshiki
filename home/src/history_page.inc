// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Recorded reading, listed to be looked through and deleted (part of home_window.cpp). As a sheet
// over the Statistics page: a period's games or days, a game's days and sessions, or one day's games.
// As a page of its own from Settings › Statistics: first a graph of the months, then of a month's
// days; its lists have the games or the days at the left, what is recorded of the chosen one at the right.
// How the records become rows is ../../shared/stats/reading_history.h, which Android has too.

namespace {

constexpr int HistoryGameRow = 3, HistoryDayRow = 4; ///< A game or a day with everything read of it, beside ReadingHistory::Row's kinds
constexpr int HistoryRowHit = 40, HistoryDeleteHit = 41, HistoryGameHit = 42, HistoryGameDeleteHit = 43, HistoryDoHit = 44, HistoryColumnHit = 45;
enum HistoryDo { HistoryNothing, HistoryBackKey, HistoryDeleteShown, HistoryUndoKey, HistoryCancelKey, HistoryDeleteKey, HistoryByGame, HistoryByDay, HistoryGraph, HistoryEarlier, HistoryLater };
constexpr int HistoryGraphMonths = 12; ///< Of the graph's months, so many are drawn at a time

QString HistoryDayText(const QString& iso) {
    const QDate day = QDate::fromString(iso, Qt::ISODate), today = QDate::currentDate();
    const QString said = day.toString(day.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy")).toUpper();
    return day == today ? QStringLiteral("TODAY · ") + said : said;
}

QString HistoryTimes(qint64 started, qint64 last) {
    const auto clock = [](qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("HH:mm")); };
    return clock(started) + QStringLiteral(" – ") + clock(last);
}

QString HistoryCount(qint64 count, const QString& one, const QString& more) {
    return count == 1 ? one : more.arg(count);
}

/// From the reader's worker to the window's thread. The worker can outlive the window at the end
/// of the program, so the window is looked at only there.
void PostTo(const QPointer<HomeWindow>& window, std::function<void(HomeWindow&)> then) {
    if (QCoreApplication* const app = QCoreApplication::instance()) {
        QMetaObject::invokeMethod(app, [window, then = std::move(then)] {
            if (window) {
                then(*window);
            }
        }, Qt::QueuedConnection);
    }
}

} // namespace

void HomeWindow::OpenHistory(History::View view, const QString& day) {
    const auto undo = history.undo;
    history = History{};
    history.undo = undo; // Undo lasts as long as the page under the sheet
    history.open = true;
    history.loading = true;
    history.view = view;
    history.day = day;
    history_by_day = QSettings().value(QStringLiteral("statistics/list_by_day"), false).toBool();
    if (view == History::Games) {
        history.range = stats_range;
        const QDate today = QDate::currentDate();
        history.from = stats_range == 0   ? today.addDays(-6).toString(Qt::ISODate)
                       : stats_range == 1 ? today.addDays(-29).toString(Qt::ISODate)
                       : stats_range == 2 ? QDate(today.year(), 1, 1).toString(Qt::ISODate)
                                          : QString();
    }
    LoadHistory();
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::OpenHistoryPage() {
    history = History{};
    history.open = history.wide = history.loading = history.in_games = history.graph = true;
    history_by_day = QSettings().value(QStringLiteral("statistics/list_by_day"), false).toBool();
    LoadHistory();
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::LoadHistory() {
    auto& session = ReaderUi::ReaderSession::Instance();
    struct Loaded {
        QList<History::Record> records;
        QHash<QString, QString> titles;
    };
    session.AfterWrites([self = QPointer<HomeWindow>(this), database = &session.Database()] {
        auto loaded = std::make_shared<Loaded>();
        try {
            for (const auto& one : database->ReadingRecords()) {
                loaded->records.append({one.day, one.game, one.session, one.started, one.last_activity, one.characters, one.active_ms, false});
                if (!loaded->titles.contains(one.game)) {
                    loaded->titles.insert(one.game, database->GameTitle(one.game));
                }
            }
        } catch (const std::exception& error) {
            qWarning("statistics: %s", error.what());
        }
        PostTo(self, [loaded](HomeWindow& window) { window.HistoryLoaded(loaded->records, loaded->titles); });
    });
}

void HomeWindow::HistoryLoaded(QList<History::Record> records, const QHash<QString, QString>& titles) {
    if (!history.open) {
        return;
    }
    history.busy = false;
    history.ask.reset(); // its records are places in the list that is replaced here
    QHash<QString, std::pair<qint64, qint64>> own; // by day and game
    for (const History::Record& one : std::as_const(records)) {
        const QString place = one.day + QLatin1Char('\n') + one.game;
        own[place].first += one.chars;
        own[place].second += one.ms;
    }
    for (auto title = titles.cbegin(); title != titles.cend(); ++title) {
        if (!history.names.contains(title.key())) {
            history.names.insert(title.key(), {ShelfTitleOf(title.key(), title.value()), QString()});
        }
    }
    if (history.first_load) {
        // What the page adds up beyond this device's own record was read on another one.
        history.first_load = false;
        QHash<QString, std::pair<qint64, qint64>> all;
        for (const GameDay& one : std::as_const(library.game_days)) {
            const QString place = one.day + QLatin1Char('\n') + one.game;
            all[place].first += one.chars;
            all[place].second += one.active_ms;
            history.names.insert(one.game, {ShelfTitleOf(one.game, one.title),
                                            one.system.isEmpty() ? QString() : SystemLabel(library, one.system).toUpper()});
        }
        for (auto one = all.cbegin(); one != all.cend(); ++one) {
            history.counted.insert(one.key());
            const auto here = own.value(one.key());
            if (one->first > here.first) {
                history.others.append({one.key().section(QLatin1Char('\n'), 0, 0), one.key().section(QLatin1Char('\n'), 1), 0, 0, 0,
                                       one->first - here.first, std::max<qint64>(0, one->second - here.second), true});
            }
        }
    }
    if (!history.wide) {
        // The sheet has what the page's figures have: not the reading of a game that is
        // no longer in the library.
        records.removeIf([this](const History::Record& one) { return !history.counted.contains(one.day + QLatin1Char('\n') + one.game); });
    }
    history.records = records + history.others;
    std::stable_sort(history.records.begin(), history.records.end(), [](const History::Record& a, const History::Record& b) { return a.day > b.day; });
    history.loading = false;
    HistoryChanged();
}

void HomeWindow::HistoryChanged() {
    if (history.wide) {
        HistoryColumns(history.columns.value(history.column).key);
    }
    history.games.clear();
    QHash<QString, int> places;
    for (int i = 0; i < history.records.size(); ++i) {
        const History::Record& one = history.records[i];
        if (one.day < history.from) {
            continue;
        }
        const QString& key = history_by_day ? one.day : one.game;
        if (!places.contains(key)) {
            places.insert(key, static_cast<int>(history.games.size()));
            history.games.append({history_by_day ? HistoryDayRow : HistoryGameRow, key, false, {}, 0, 0});
        }
        History::Row& row = history.games[places[key]];
        row.records.append(i);
        row.chars += one.chars;
        row.ms += one.ms;
    }
    if (!history_by_day) { // the days have the records' order, the last one first
        std::stable_sort(history.games.begin(), history.games.end(), [](const History::Row& a, const History::Row& b) { return a.chars > b.chars; });
    }
    if (history.wide) {
        // The one in hand stays in hand; the rows beside it are its.
        QString& chosen = history_by_day ? history.day : history.game;
        const auto same = std::find_if(history.games.cbegin(), history.games.cend(), [&](const History::Row& row) { return row.key == chosen; });
        if (same != history.games.cend()) {
            history.game_at = static_cast<int>(same - history.games.cbegin());
        } else {
            history.in_games = true; // all of it was deleted: the list has the keys, not the next one's rows
            history.at = 0;
        }
        history.game_at = std::clamp(history.game_at, 0, std::max(0, static_cast<int>(history.games.size()) - 1));
        chosen = history.games.value(history.game_at).key;
        history.view = history_by_day ? History::Day : History::Game;
    }
    HistoryRows();
    if (history.from_list && history.rows.isEmpty() && !history.loading) {
        history.view = History::Games; // nothing of it is left
        history.from_list = false;
        HistoryRows();
    }
    if (history.wide && history.rows.isEmpty()) {
        history.in_games = true;
    }
    update();
}

/// What the graph shows, with the column `in_hand` in hand or else the last one with reading.
void HomeWindow::HistoryColumns(const QString& in_hand) {
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    const auto& records = history.records; // the last day first
    const std::string first = records.isEmpty() ? std::string() : records.last().day.toStdString();
    const std::string last = (records.isEmpty() ? today : std::max(today, records.first().day)).toStdString();
    QHash<QString, int> places;
    const bool had = !history.columns.isEmpty();
    history.columns.clear();
    for (const std::string& key : ReadingHistory::GraphColumns(first, last, history.month.toStdString())) {
        places.insert(QString::fromStdString(key), static_cast<int>(history.columns.size()));
        history.columns.append({QString::fromStdString(key), 0, 0, 0, {}});
    }
    QList<QHash<QString, qint64>> games(history.columns.size());
    QList<QSet<QString>> days(history.columns.size());
    const int length = history.month.isEmpty() ? 7 : 10;
    for (const History::Record& one : records) {
        const int at = places.value(one.day.left(length), -1);
        if (at < 0) {
            continue;
        }
        history.columns[at].chars += one.chars;
        history.columns[at].ms += one.ms;
        games[at][one.game] += one.chars;
        days[at].insert(one.day);
    }
    history.column = places.value(in_hand, -1);
    for (int at = 0; at < history.columns.size(); ++at) {
        History::Column& column = history.columns[at];
        column.days = static_cast<int>(days[at].size());
        for (auto game = games[at].cbegin(); game != games[at].cend(); ++game) {
            column.games.append({game.key(), game.value()});
        }
        std::sort(column.games.begin(), column.games.end(),
                  [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    }
    for (int at = static_cast<int>(history.columns.size()) - 1; history.column < 0 && at >= 0; --at) {
        if (history.columns[at].chars > 0) {
            history.column = at;
        }
    }
    if (history.column < 0) {
        history.column = static_cast<int>(history.columns.size()) - 1;
    }
    if (!had) {
        history.columns_first = static_cast<int>(history.columns.size()); // the latest months
        history.grown_ms = clock.elapsed();
    }
}

void HomeWindow::ShowHistoryGraph(QString month, QString in_hand) {
    history.graph = true;
    history.from_graph = false;
    history.said = false;
    history.month = month;
    history.columns.clear();
    HistoryColumns(in_hand);
    update();
}

/// A month opens into its days, a day into what was read on it.
void HomeWindow::OpenHistoryColumn(int at) {
    const History::Column column = history.columns.value(at);
    if (column.chars <= 0) {
        sounds.Play(Sound::Refuse);
        return;
    }
    history.column = at;
    if (history.month.isEmpty()) {
        ShowHistoryGraph(column.key, {});
    } else {
        history.graph = false;
        history.from_graph = true;
        history.said = false;
        history.in_games = false;
        history_by_day = true; // for this visit; the list chosen by its name stays the one kept
        history.day = column.key;
        history.at = history.first = 0;
        HistoryChanged();
    }
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::HistoryRows() {
    history.rows.clear();
    if (history.view == History::Games) {
        history.rows = history.games;
    } else {
        const bool by_game = history.view == History::Day;
        std::vector<ReadingHistory::Record> records;
        QList<int> places;
        for (int i = 0; i < history.records.size(); ++i) {
            const History::Record& one = history.records[i];
            if (by_game ? one.day == history.day : one.game == history.game && one.day >= history.from) {
                records.push_back({(by_game ? one.game : one.day).toStdString(), one.other});
                places.append(i);
            }
        }
        for (const ReadingHistory::Row& row : ReadingHistory::Rows(records, by_game)) {
            History::Row made{row.kind, QString::fromStdString(records[static_cast<std::size_t>(row.records.front())].key), row.under, {}, 0, 0};
            for (const int at : row.records) {
                const History::Record& one = history.records[places[at]];
                made.records.append(places[at]);
                made.chars += one.chars;
                made.ms += one.ms;
            }
            history.rows.append(made);
        }
    }
    history.at = std::clamp(history.at, HistoryWhole().chars > 0 ? -1 : 0, std::max(0, static_cast<int>(history.rows.size()) - 1));
}

HomeWindow::History::Row HomeWindow::HistoryWhole() const {
    History::Row whole{history.view == History::Day ? static_cast<int>(ReadingHistory::Row::Group) : HistoryGameRow,
                       history.view == History::Day ? history.day : history.game, false, {}, 0, 0};
    if (history.view == History::Games) {
        return whole;
    }
    for (const History::Row& row : history.rows) {
        if (row.kind == ReadingHistory::Row::Session) {
            whole.records += row.records;
            whole.chars += row.chars;
            whole.ms += row.ms;
        }
    }
    return whole;
}

void HomeWindow::AskHistory(const History::Row& row) {
    History::Row own = row;
    own.records.removeIf([this](int at) { return history.records[at].other; });
    if (own.records.isEmpty() || history.busy || history.loading) {
        sounds.Play(Sound::Refuse);
        return;
    }
    own.chars = own.ms = 0;
    for (const int at : std::as_const(own.records)) {
        own.chars += history.records[at].chars;
        own.ms += history.records[at].ms;
    }
    history.ask_others = own.records.size() != row.records.size() ||
                         (row.kind == HistoryGameRow && std::any_of(history.others.cbegin(), history.others.cend(), [&](const History::Record& one) {
                              return one.game == row.key && one.day >= history.from;
                          }));
    history.ask = own;
    history.yes = false;
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::DeleteHistory() {
    if (!history.ask || history.busy) {
        return;
    }
    QList<std::pair<qint64, QString>> records;
    for (const int at : std::as_const(history.ask->records)) {
        records.append({history.records[at].session, history.records[at].day});
    }
    const qint64 chars = history.ask->chars;
    history.ask.reset();
    history.busy = true;
    auto deletion = std::make_shared<qint64>(0);
    ReaderUi::ReaderSession::Instance().ChangeReading(
        [records, deletion](ReaderApp::ReaderDatabase& database) {
            *deletion = database.DeleteReading(records, QDateTime::currentMSecsSinceEpoch());
        },
        [this, chars, deletion] {
            if (*deletion == 0) {
                history.busy = false;
                Say(QStringLiteral("Couldn't delete statistics. Try again."));
                return;
            }
            history.undo.append({*deletion, chars});
            history.said = true;
            ReadingDeleted();
        });
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::UndoHistory() {
    if (history.undo.isEmpty() || history.busy) {
        return;
    }
    history.busy = true;
    const qint64 deletion = history.undo.last().first;
    auto restored = std::make_shared<bool>(false);
    ReaderUi::ReaderSession::Instance().ChangeReading(
        [deletion, restored](ReaderApp::ReaderDatabase& database) {
            database.RestoreReading(deletion);
            *restored = true;
        },
        [this, deletion, restored] {
            if (!*restored) {
                history.busy = false;
                Say(QStringLiteral("Couldn't restore statistics. Try again."));
                return;
            }
            history.undo.removeIf([deletion](const auto& one) { return one.first == deletion; });
            history.said = false;
            ReadingDeleted();
        });
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::ReadingDeleted() {
    if (history.open) {
        LoadHistory(); // the list takes the next question once it has come
    } else {
        history.busy = false;
    }
    CountDeletedReading();
    if (reading_deleted) {
        reading_deleted();
    }
}

void HomeWindow::CountDeletedReading() {
    auto& session = ReaderUi::ReaderSession::Instance();
    session.AfterWrites([self = QPointer<HomeWindow>(this), database = &session.Database()] {
        qint64 chars = 0;
        try {
            chars = database->DeletedCharacters(QDateTime::currentMSecsSinceEpoch());
        } catch (const std::exception& error) {
            qWarning("statistics: %s", error.what());
        }
        PostTo(self, [chars](HomeWindow& window) {
            if (std::exchange(window.deleted_chars, chars) != chars) {
                window.update();
            }
        });
    });
}

void HomeWindow::RestoreDeletedReading() {
    Ask(QStringLiteral("Restore %1 characters?").arg(CountText(deleted_chars)), {QStringLiteral("Cancel"), QStringLiteral("Restore")}, [this](int index) {
        if (index != 1) {
            return;
        }
        auto restored = std::make_shared<bool>(false);
        ReaderUi::ReaderSession::Instance().ChangeReading(
            [restored](ReaderApp::ReaderDatabase& database) {
                database.RestoreReading();
                *restored = true;
            },
            [this, restored] {
                if (!*restored) {
                    Say(QStringLiteral("Couldn't restore statistics. Try again."));
                    return;
                }
                history.undo.clear();
                ReadingDeleted();
            });
    });
}

bool HomeWindow::HistoryKey(int key) {
    if (history.ask) {
        switch (key) {
        case Qt::Key_Left:
        case Qt::Key_Right:
            history.yes = key == Qt::Key_Right;
            sounds.Play(Sound::Move);
            break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            if (history.yes) {
                DeleteHistory();
                break;
            }
            [[fallthrough]];
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
            history.ask.reset();
            sounds.Play(Sound::Back);
            break;
        default:
            return key != Qt::Key_F2 && key != Qt::Key_F11;
        }
        update();
        return true;
    }
    if (history.graph) {
        const auto go = [&](int to) {
            to = std::clamp(to, 0, std::max(0, static_cast<int>(history.columns.size()) - 1));
            if (to != history.column) {
                history.column = to;
                sounds.Play(Sound::Move);
                update();
            }
        };
        // Twelve months at a time, with the months drawn; a week of days.
        const auto page = [&](int by) {
            history.columns_first += history.month.isEmpty() ? by * HistoryGraphMonths : 0;
            go(history.column + by * (history.month.isEmpty() ? HistoryGraphMonths : 7));
        };
        switch (key) {
        case Qt::Key_Left:
            go(history.column - 1);
            return true;
        case Qt::Key_Right:
            go(history.column + 1);
            return true;
        case Qt::Key_PageUp:
            page(-1);
            return true;
        case Qt::Key_PageDown:
            page(1);
            return true;
        case Qt::Key_Home:
            go(0);
            return true;
        case Qt::Key_End:
            go(static_cast<int>(history.columns.size()));
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            OpenHistoryColumn(history.column);
            return true;
        case Qt::Key_E:
            ListHistoryBy(false);
            return true;
        case Qt::Key_Z:
        case Qt::Key_F5:
            UndoHistory();
            return true;
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
            HistoryBack();
            return true;
        default:
            return key != Qt::Key_F2 && key != Qt::Key_F11;
        }
    }
    const bool left = history.wide && history.in_games;
    const QList<History::Row>& rows = left ? history.games : history.rows;
    int& at = left ? history.game_at : history.at;
    const auto go = [&](int by) {
        const int lowest = !left && HistoryWhole().chars > 0 ? -1 : 0;
        const int to = std::clamp(at + by, by < -1 ? std::min(at, 0) : lowest, std::max(lowest, static_cast<int>(rows.size()) - 1));
        if (to == at) {
            return;
        }
        at = to;
        if (left) {
            (history_by_day ? history.day : history.game) = rows[at].key;
            history.at = 0;
            history.first = 0;
            HistoryRows();
        }
        sounds.Play(Sound::Move);
        update();
    };
    switch (key) {
    case Qt::Key_Up:
        go(-1);
        return true;
    case Qt::Key_Down:
        go(1);
        return true;
    case Qt::Key_Q:
    case Qt::Key_E:
        if (left || (!history.wide && history.view == History::Games)) {
            if (left && key == Qt::Key_Q && !history_by_day) {
                ShowHistoryGraph({}, {});
                sounds.Play(Sound::Move);
                return true;
            }
            ListHistoryBy(key == Qt::Key_E);
            return true;
        }
        go(key == Qt::Key_Q ? -5 : 5);
        return true;
    case Qt::Key_PageUp:
        go(-5);
        return true;
    case Qt::Key_PageDown:
        go(5);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (at < 0) {
            AskHistory(HistoryWhole());
        } else if (at < rows.size()) {
            rows[at].kind >= HistoryGameRow ? OpenHistoryRow(at) : AskHistory(rows[at]);
        }
        return true;
    case Qt::Key_Right:
        if (left && !rows.isEmpty()) {
            OpenHistoryRow(at);
        }
        return true;
    case Qt::Key_Delete:
        if (at < 0) {
            AskHistory(HistoryWhole());
        } else if (at < rows.size()) {
            AskHistory(rows[at]);
        }
        return true;
    case Qt::Key_Z:
    case Qt::Key_F5: // the controller's upper button
        UndoHistory();
        return true;
    case Qt::Key_Left:
        if (!history.wide || left) {
            return true;
        }
        [[fallthrough]];
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        HistoryBack();
        return true;
    default:
        return key != Qt::Key_F2 && key != Qt::Key_F11;
    }
}

void HomeWindow::OpenHistoryRow(int at) {
    (history_by_day ? history.day : history.game) = history.games.value(at).key;
    history.game_at = at;
    history.at = 0;
    history.first = 0;
    history.said = false;
    if (history.wide) {
        history.in_games = false;
    } else {
        history.view = history_by_day ? History::Day : History::Game;
        history.from_list = true;
    }
    HistoryRows();
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::ListHistoryBy(bool by_day) {
    if (history_by_day == by_day && !history.graph) {
        return;
    }
    history.graph = history.from_graph = false;
    if (history.wide) {
        history.in_games = true;
    }
    history_by_day = by_day;
    QSettings().setValue(QStringLiteral("statistics/list_by_day"), by_day);
    history.game.clear();
    history.day.clear();
    history.at = history.first = history.game_at = history.games_first = 0;
    HistoryChanged();
    sounds.Play(Sound::Move);
}

void HomeWindow::HistoryBack() {
    if (history.graph && !history.month.isEmpty()) {
        ShowHistoryGraph({}, history.month);
    } else if (history.wide && !history.graph && (history.from_graph || history.in_games)) {
        // To the graph as it was left: the day opened from it is still the one in hand.
        if (history.from_graph) {
            ShowHistoryGraph(history.month, history.columns.value(history.column).key);
        } else {
            ShowHistoryGraph({}, {});
        }
    } else if (history.wide && !history.graph) {
        history.in_games = true;
    } else if (history.from_list) {
        const QString left = history_by_day ? history.day : history.game;
        history.view = History::Games;
        history.from_list = false;
        HistoryRows();
        const auto same = std::find_if(history.rows.cbegin(), history.rows.cend(), [&](const History::Row& row) { return row.key == left; });
        history.at = same != history.rows.cend() ? static_cast<int>(same - history.rows.cbegin()) : 0;
    } else {
        const auto undo = history.wide ? QList<std::pair<qint64, qint64>>{} : history.undo;
        history = History{};
        history.undo = undo;
    }
    sounds.Play(Sound::Back);
    update();
}

bool HomeWindow::HistoryClick(const QPointF& at) {
    const QList<Hit> hits(shelf_hits.crbegin(), shelf_hits.crend());
    for (const Hit& hit : hits) {
        if (!hit.area.contains(at)) {
            continue;
        }
        const bool left = hit.kind == HistoryGameHit || hit.kind == HistoryGameDeleteHit;
        if (hit.kind == HistoryDoHit) {
            switch (hit.index) {
            case HistoryBackKey:
                if (history.ask) {
                    history.ask.reset();
                    update();
                } else {
                    if (history.wide) {
                        history.in_games = true; // a level up, whichever column is in hand
                    }
                    HistoryBack();
                }
                break;
            case HistoryDeleteShown:
                AskHistory(HistoryWhole());
                break;
            case HistoryUndoKey:
                UndoHistory();
                break;
            case HistoryCancelKey:
                history.ask.reset();
                sounds.Play(Sound::Back);
                update();
                break;
            case HistoryDeleteKey:
                DeleteHistory();
                break;
            case HistoryGraph:
                if (!history.ask && !history.graph) {
                    ShowHistoryGraph({}, {});
                    sounds.Play(Sound::Move);
                }
                break;
            case HistoryEarlier:
            case HistoryLater:
                HistoryKey(hit.index == HistoryEarlier ? Qt::Key_PageUp : Qt::Key_PageDown);
                break;
            case HistoryByGame:
            case HistoryByDay:
                if (!history.ask) {
                    history.in_games = history.wide;
                    ListHistoryBy(hit.index == HistoryByDay);
                }
                break;
            default:
                break;
            }
            return true;
        }
        if (history.ask) {
            return true; // the question first
        }
        if (hit.kind == 11) {
            HistoryKey(hit.index);
            return true;
        }
        if (hit.kind == HistoryColumnHit) {
            OpenHistoryColumn(hit.index);
            return true;
        }
        if (hit.kind == HistoryDeleteHit || hit.kind == HistoryGameDeleteHit) {
            const QList<History::Row>& rows = left ? history.games : history.rows;
            if (hit.index < rows.size()) {
                AskHistory(rows[hit.index]);
            }
            return true;
        }
        if (left) {
            history.game_at = hit.index;
            OpenHistoryRow(hit.index);
            history.in_games = true;
            return true;
        }
        if (hit.kind == HistoryRowHit && hit.index < history.rows.size()) {
            if (history.rows[hit.index].kind >= HistoryGameRow) {
                OpenHistoryRow(hit.index);
            } else {
                history.in_games = false;
                history.at = hit.index;
                sounds.Play(Sound::Move);
                update();
            }
            return true;
        }
    }
    return true;
}

void HomeWindow::HistoryWheel(int notches) {
    if (history.ask) {
        return;
    }
    if (history.graph) {
        history.column = std::clamp(history.column - notches, 0, std::max(0, static_cast<int>(history.columns.size()) - 1));
        update();
        return;
    }
    const bool left = history.wide && (shelf_hover_kind == HistoryGameHit || shelf_hover_kind == HistoryGameDeleteHit || (history.in_games && shelf_hover_kind < 0));
    const int count = static_cast<int>(left ? history.games.size() : history.rows.size());
    const int shown = std::max(1, left ? history.games_shown : history.rows_shown);
    int& first = left ? history.games_first : history.first;
    first = std::clamp(first - notches, 0, std::max(0, count - shown));
    int& at = left ? history.game_at : history.at;
    const int to = std::clamp(at, first, std::max(first, first + shown - 1));
    if (to != at) {
        at = to;
        if (left) {
            (history_by_day ? history.day : history.game) = history.games.value(at).key;
            history.at = history.first = 0;
            HistoryRows();
        }
    }
    update();
}

void HomeWindow::PaintHistoryRows(QPainter& p, const QRectF& area, const QList<History::Row>& rows, bool games, bool in_hand) {
    const ShelfLook& l = *shelf_look;
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14), mono = ShelfFont(l.mono, 12);
    const QFont title = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 13.5);
    if (rows.isEmpty()) {
        if (!history.loading && !games) {
            Put(p, tiny, area.center().x(), area.center().y(), QStringLiteral("NO READING RECORDED"), l.muted, 2);
        }
        return;
    }
    const bool narrow = games && history.wide;
    const double tall = games && !history_by_day ? 52 : 36;
    const int shown = std::max(1, static_cast<int>(area.height() / tall));
    const int at = games && history.wide ? history.game_at : history.at;
    int& first = games && history.wide ? history.games_first : history.first;
    (games && history.wide ? history.games_shown : history.rows_shown) = shown;
    first = std::clamp(first, std::max(0, at - shown + 1), std::max(0, at));
    first = std::clamp(first, 0, std::max(0, static_cast<int>(rows.size()) - shown));
    const int row_hit = narrow ? HistoryGameHit : HistoryRowHit, delete_hit = narrow ? HistoryGameDeleteHit : HistoryDeleteHit;
    for (int i = first; i < std::min<int>(static_cast<int>(rows.size()), first + shown); ++i) {
        const History::Row& row = rows[i];
        const QRectF r(area.left(), area.top() + (i - first) * tall, area.width(), tall);
        const double base = r.center().y() + 4.5;
        const bool other = row.kind == ReadingHistory::Row::Other;
        const bool on = i == at && (in_hand || narrow);
        const bool pointed = ShelfHovered(row_hit, i) || ShelfHovered(delete_hit, i);
        if (on) {
            p.fillRect(r.adjusted(0, 1, 0, -1), Faded(l.accent, in_hand ? 0.12 : 0.06));
            if (in_hand) {
                p.fillRect(QRectF(r.left(), r.top() + 6, 3, tall - 12), l.accent);
            }
        } else if (pointed) {
            p.fillRect(r.adjusted(0, 1, 0, -1), Faded(l.ink, 0.05));
        }
        p.fillRect(QRectF(r.left(), r.bottom() - 0.5, r.width(), 1), Faded(l.rule, 0.6));
        shelf_hits.append({r, row_hit, i});

        // From the right: the delete button of the row in hand or under the pointer, the speed,
        // the time and the characters, each in its column.
        double right = r.right() - 12;
        const bool deletes = !other && ((on && in_hand) || pointed);
        const QString remove = QStringLiteral("DELETE");
        const double key_w = Advance(tiny, remove) + 18;
        if (deletes) {
            const QRectF button(right - key_w, r.center().y() - 11, key_w, 22);
            const bool lit = ShelfHovered(delete_hit, i);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(lit ? l.accent : l.rule, 1));
            p.drawRoundedRect(button, 6, 6);
            Put(p, tiny, button.center().x(), button.center().y() + 3.5, remove, lit ? SmallAccent(ColoursOf(l)) : l.ink, 2);
            shelf_hits.append({button, delete_hit, i});
        }
        right -= key_w + 14;
        const QColor ink = other ? l.muted : l.ink;
        if (!narrow) {
            const double hours = static_cast<double>(row.ms) / 3'600'000.0;
            const double speed = hours > 0 ? static_cast<double>(row.chars) / hours : 0;
            const QString pace = speed <= 0 ? QStringLiteral("—")
                                 : QStringLiteral("%1 / H").arg(speed >= 1000 ? QStringLiteral("%1K").arg(QLocale(QLocale::English).toString(speed / 1000, 'f', 1))
                                                                              : QString::number(std::lround(speed)));
            Put(p, tiny, right, base - 0.5, pace, ReadingHistory::IsTooFast(row.chars, row.ms) ? SmallAccent(ColoursOf(l)) : l.muted, 1);
            right -= 108;
            Put(p, tiny, right, base - 0.5, ShortHours(row.ms), l.muted, 1);
            right -= 62;
        }
        right -= Put(p, mono, right, base, CountText(row.chars), ink, 1) + 16;

        double x = r.left() + (row.under ? 34 : 14);
        const History::Record& one = history.records[row.records.front()];
        const auto name = history.names.value(row.key);
        if (row.kind == HistoryGameRow) {
            Put(p, tiny, x, base - 0.5, name.second, l.muted); // empty for a game no longer in the library
            x += 74;
        }
        const bool by_game = row.kind == HistoryGameRow || (row.kind != HistoryDayRow && history.view == History::Day);
        if (row.under) {
            Put(p, tiny, x, base - 0.5, HistoryTimes(one.started, one.last), l.muted);
            continue;
        }
        if (row.kind == HistoryDayRow) {
            // The day, then what was read in it, the most read first.
            QList<std::pair<QString, qint64>> read;
            for (const int place : row.records) {
                const History::Record& of = history.records[place];
                const QString& known = history.names.value(of.game).first;
                const QString called = known.isEmpty() ? of.game : known;
                const auto same = std::find_if(read.begin(), read.end(), [&](const auto& have) { return have.first == called; });
                if (same != read.end()) {
                    same->second += of.chars;
                } else {
                    read.append({called, of.chars});
                }
            }
            std::stable_sort(read.begin(), read.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
            QStringList called;
            for (const auto& have : std::as_const(read)) {
                called.append(have.first);
            }
            const double names_at = x + std::max(narrow ? 101.0 : 116.0, Put(p, mono, x, base, HistoryDayText(row.key), ink) + 14);
            if (right - names_at > 40) {
                Put(p, title, names_at, base, Paint::Fit(called.join(QStringLiteral(", ")), title, right - names_at), l.muted);
            }
            continue;
        }
        const QString aside = row.kind == ReadingHistory::Row::Session ? HistoryTimes(one.started, one.last)
                              : other                                  ? QStringLiteral("ANOTHER DEVICE")
                                                                       : QString();
        const double aside_w = aside.isEmpty() ? 0 : Advance(tiny, aside) + 14;
        const double name_w = by_game ? Put(p, title, x, base, Paint::Fit(name.first.isEmpty() ? row.key : name.first, title, std::max(60.0, right - x - aside_w)), ink)
                                      : Put(p, mono, x, base, HistoryDayText(row.key), ink);
        if (!aside.isEmpty()) {
            Put(p, tiny, x + name_w + 14, base - 0.5, aside, l.muted);
        }
    }
}

void HomeWindow::PaintHistoryFoot(QPainter& p, double left, double right, double base) {
    const ShelfLook& l = *shelf_look;
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont text = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 13);
    const auto button = [&](double at_right, const QString& said, int what, bool on) {
        const double w = Advance(tiny, said) + 24;
        const QRectF r(at_right - w, base - 17, w, 26);
        const bool lit = on || ShelfHovered(HistoryDoHit, what);
        p.setPen(QPen(lit ? l.accent : l.rule, 1));
        p.setBrush(on ? QBrush(l.accent) : QBrush(Qt::NoBrush));
        p.drawRoundedRect(r, 6, 6);
        Put(p, tiny, r.center().x(), r.center().y() + 3.5, said, on ? KeyInk(l.accent, l.ground) : l.ink, 2);
        shelf_hits.append({r, HistoryDoHit, what});
        return r.left() - 10;
    };
    if (history.ask) {
        const History::Row& row = *history.ask;
        const History::Record& one = history.records[row.records.front()];
        const QString game = history.names.value(one.game).first, day = HistoryDayText(one.day).section(QStringLiteral(" · "), -1);
        const QString what = row.kind == HistoryGameRow                     ? game
                             : row.kind == ReadingHistory::Row::Session     ? day + QStringLiteral(", ") + HistoryTimes(one.started, one.last)
                             : row.key == one.game                          ? game + QStringLiteral(", ") + day
                                                                            : day;
        double at = button(right, QStringLiteral("DELETE"), HistoryDeleteKey, history.yes);
        at = button(at, QStringLiteral("CANCEL"), HistoryCancelKey, !history.yes);
        const QString asked = row.kind == HistoryGameRow ? QStringLiteral("Delete %1 characters for %2?") : QStringLiteral("Delete %1 characters from %2?");
        Put(p, text, left, base - 5, Paint::Fit(asked.arg(CountText(row.chars), what), text, at - left - 10), l.ink);
        Put(p, tiny, left, base + 11, history.ask_others ? QStringLiteral("TEXT STAYS IN THE BACKLOG · READING FROM OTHER DEVICES IS KEPT") : QStringLiteral("TEXT STAYS IN THE BACKLOG"), l.muted);
        return;
    }
    if (!notice.isEmpty()) {
        Put(p, text, left, base, Paint::Fit(notice, text, (right - left) * 0.6), l.ink); // the page's own is under the list
    } else if (history.said && !history.undo.isEmpty()) {
        const double w = Put(p, tiny, left, base, QStringLiteral("DELETED %1 CHARACTERS").arg(CountText(history.undo.last().second)), l.ink);
        button(left + w + 14 + Advance(tiny, QStringLiteral("UNDO")) + 24, QStringLiteral("UNDO"), HistoryUndoKey, false);
    }
    const bool games = history.graph || (history.wide ? history.in_games : history.view == History::Games);
    QList<QPair<QString, int>> keys{{games ? QStringLiteral("ENTER OPEN") : QStringLiteral("ENTER DELETE"), Qt::Key_Return}};
    if (history.graph) {
        keys.append({QStringLiteral("E BY GAME"), Qt::Key_E});
    } else if (games) {
        if (history.wide && !history_by_day) {
            keys.append({QStringLiteral("Q GRAPH"), Qt::Key_Q});
        }
        keys.append(history_by_day ? QPair<QString, int>{QStringLiteral("Q BY GAME"), Qt::Key_Q} : QPair<QString, int>{QStringLiteral("E BY DATE"), Qt::Key_E});
    }
    if (!history.undo.isEmpty()) {
        keys.append({QStringLiteral("F5 UNDO"), Qt::Key_F5});
    }
    keys.append({games && !history.wide ? QStringLiteral("ESC CLOSE") : QStringLiteral("ESC BACK"), Qt::Key_Escape});
    PutKeys(p, tiny, right, base, keys);
}

/// The ways to look at what was read, side by side, the one in use underlined: the page has the graph too.
void HomeWindow::PaintHistoryBy(QPainter& p, double left, double base) {
    const ShelfLook& l = *shelf_look;
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QList<int> ways = history.wide ? QList<int>{HistoryGraph, HistoryByGame, HistoryByDay} : QList<int>{HistoryByGame, HistoryByDay};
    for (const int what : ways) {
        const bool on = history.graph ? what == HistoryGraph : what == (history_by_day ? HistoryByDay : HistoryByGame);
        const double w = Put(p, tiny, left, base, what == HistoryGraph ? QStringLiteral("GRAPH") : what == HistoryByDay ? QStringLiteral("BY DATE") : QStringLiteral("BY GAME"),
                             on || ShelfHovered(HistoryDoHit, what) ? l.ink : l.muted);
        if (on) {
            p.fillRect(QRectF(left, base + 7, w, 2), l.accent);
        }
        shelf_hits.append({QRectF(left - 9, base - 18, w + 18, 32), HistoryDoHit, what});
        left += w + 22;
    }
}

/// The pointer takes a column of the graph in hand, and the keys go on from there.
void HomeWindow::HistoryHover(int kind, int index) {
    if (history.open && history.graph && !history.ask && kind == HistoryColumnHit && index < history.columns.size()) {
        history.column = index;
    }
}

/// The graph of the wide page: a column of dots for each month or day, the one in hand in the
/// accent colour with what was read in it underneath.
void HomeWindow::PaintHistoryGraph(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14), mono = ShelfFont(l.mono, 12);
    const QFont title = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 13.5);
    const bool months = history.month.isEmpty();
    const int count = static_cast<int>(history.columns.size());
    const int shown = months ? std::min(HistoryGraphMonths, count) : count;
    qint64 chars = 0, ms = 0, most = 0;
    int read_days = 0;
    for (const History::Column& column : std::as_const(history.columns)) {
        chars += column.chars;
        ms += column.ms;
        read_days += column.days;
        most = std::max(most, column.chars);
    }
    if (chars <= 0) {
        if (!history.loading) {
            Put(p, tiny, SheetW / 2, 340, QStringLiteral("NO READING RECORDED"), l.muted, 2);
        }
        return;
    }
    Put(p, tiny, ShelfRight, 105,
        QStringLiteral("%1 CHARACTERS · %2 · %3").arg(CountText(chars), ShortHours(ms), HistoryCount(read_days, QStringLiteral("1 DAY"), QStringLiteral("%1 DAYS"))), l.muted, 1);
    int& first = history.columns_first;
    first = std::clamp(std::clamp(first, history.column - shown + 1, history.column), 0, count - shown);

    constexpr double Pitch = 10, Bottom = 470;
    constexpr int DotRows = 30;
    const double left = ShelfLeft + 52, right = ShelfRight - 20;
    const qint64 top = ReadingHistory::GraphTop(most);
    for (int tick = 1; tick <= 3; ++tick) {
        const double y = Bottom - DotRows * Pitch * tick / 3;
        p.fillRect(QRectF(left, y, right - left, 1), Faded(l.rule, 0.45));
        Put(p, tiny, left - 10, y + 3.5, ShortCount(top * tick / 3), l.muted, 1);
    }
    p.fillRect(QRectF(left, Bottom, right - left, 1), l.rule);
    const int active = history.column;
    const double slot = (right - left) / shown;
    const int wide = std::max(1, static_cast<int>((slot - 8) / Pitch));
    // The columns rise from the line as they come, by the clock.
    const double risen = std::clamp(static_cast<double>(clock.elapsed() - history.grown_ms) / 260.0, 0.0, 1.0);
    const double eased = 1.0 - std::pow(1.0 - risen, 3.0);
    QPolygonF unlit, lit, in_hand;
    for (int at = first; at < first + shown; ++at) {
        const History::Column& column = history.columns[at];
        const double middle = left + (at - first + 0.5) * slot;
        const int height = static_cast<int>(std::ceil(ReadingHistory::GraphDots(column.chars, top, DotRows) * eased));
        for (int across = 0; across < wide; ++across) {
            const double x = middle + (across - (wide - 1) / 2.0) * Pitch;
            for (int up = 0; up < DotRows; ++up) {
                (up >= height ? unlit : at == active ? in_hand : lit).append(QPointF(x, Bottom - (up + 0.5) * Pitch));
            }
        }
        const QDate day = QDate::fromString(months ? column.key + QStringLiteral("-01") : column.key, Qt::ISODate);
        const QColor ink = at == active ? l.ink : l.muted;
        Put(p, tiny, middle, Bottom + 20, months ? day.toString(QStringLiteral("MMM")).toUpper() : QString::number(day.day()), ink, 2);
        if (months && (at == first || day.month() == 1)) {
            Put(p, tiny, middle, Bottom + 35, QString::number(day.year()), ink, 2);
        }
        shelf_hits.append({QRectF(middle - slot / 2, Bottom - DotRows * Pitch, slot, DotRows * Pitch + 26), HistoryColumnHit, at});
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Faded(l.muted, 0.22), 2.4, Qt::SolidLine, Qt::RoundCap));
    p.drawPoints(unlit);
    p.setPen(QPen(l.ink, 6.4, Qt::SolidLine, Qt::RoundCap));
    p.drawPoints(lit);
    p.setPen(QPen(l.accent, 6.4, Qt::SolidLine, Qt::RoundCap));
    p.drawPoints(in_hand);
    if (risen < 1.0) {
        update();
    }
    // Months beyond the twelve drawn, earlier and later.
    const auto beyond = [&](double x, const QString& mark, int what) {
        const QRectF area(x - 18, Bottom + 4, 36, 32);
        Put(p, mono, x, Bottom + 21, mark, ShelfHovered(HistoryDoHit, what) ? SmallAccent(ColoursOf(l)) : l.ink, 2);
        shelf_hits.append({area, HistoryDoHit, what});
    };
    if (first > 0) {
        beyond(ShelfLeft + 14, QStringLiteral("‹"), HistoryEarlier);
    }
    if (first + shown < count) {
        beyond(ShelfRight - 4, QStringLiteral("›"), HistoryLater);
    }

    // What was read in the one in hand, the most read games first.
    p.fillRect(QRectF(ShelfLeft, 520, ShelfRight - ShelfLeft, 1), l.rule);
    const History::Column& column = history.columns[active];
    const QString name = months ? QDate::fromString(column.key + QStringLiteral("-01"), Qt::ISODate).toString(QStringLiteral("MMMM yyyy")).toUpper() : HistoryDayText(column.key);
    Put(p, ShelfFont(l.display, 14, 0.08), ShelfLeft, 552, name, l.ink);
    Put(p, tiny, ShelfLeft, 574, column.chars <= 0 ? QStringLiteral("NO READING") : QStringLiteral("%1 CHARACTERS · %2").arg(CountText(column.chars), ShortHours(column.ms)), l.muted);
    if (column.chars > 0) {
        Put(p, tiny, ShelfLeft, 592,
            (months ? HistoryCount(column.days, QStringLiteral("1 DAY"), QStringLiteral("%1 DAYS")) + QStringLiteral(" · ") : QString()) +
                HistoryCount(column.games.size(), QStringLiteral("1 GAME"), QStringLiteral("%1 GAMES")),
            l.muted);
    }
    constexpr double Games = 470;
    for (int i = 0; i < std::min<int>(3, static_cast<int>(column.games.size())); ++i) {
        const auto& [game, read] = column.games[i];
        const double y = 545 + i * 34;
        const QString called = history.names.value(game).first;
        const double number = Put(p, mono, ShelfRight, y, CountText(read), l.ink, 1);
        Put(p, title, Games, y, Paint::Fit(called.isEmpty() ? game : called, title, ShelfRight - Games - number - 20), l.ink);
        p.fillRect(QRectF(Games, y + 8, ShelfRight - Games, 4), Faded(l.muted, 0.20));
        p.fillRect(QRectF(Games, y + 8, (ShelfRight - Games) * static_cast<double>(read) / static_cast<double>(std::max<qint64>(1, column.games.first().second)), 4), i == 0 ? l.accent : l.ink);
    }
}

void HomeWindow::PaintHistory(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14), small = ShelfFont(l.mono, 11, 0.14);
    shelf_hits.clear();
    p.save();
    const History::Row whole = HistoryWhole();
    qint64 chars = 0, ms = 0;
    QSet<QString> days;
    int sessions = 0;
    for (const History::Row& row : std::as_const(history.rows)) {
        if (row.kind == ReadingHistory::Row::Group) {
            continue; // its sessions are counted
        }
        chars += row.chars;
        ms += row.ms;
        sessions += row.kind == ReadingHistory::Row::Session ? 1 : 0;
        for (const int at : row.records) {
            days.insert(history.records[at].day);
        }
    }
    // The name of what is listed, its figures, and the button that deletes all of it.
    const auto heading = [&](double left, double right, double top) {
        const QFont name = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 16);
        static const char* const Ranges[4] = {"WEEK", "MONTH", "YEAR", "ALL TIME"};
        if (whole.chars > 0) {
            const QString said = history.view == History::Day ? QStringLiteral("DELETE DAY") : QStringLiteral("DELETE STATS");
            const double w = Advance(tiny, said) + 24;
            const QRectF r(right - w, top, w, 26);
            const bool on = history.at < 0 && !history.in_games && !history.ask;
            p.setPen(QPen(on || ShelfHovered(HistoryDoHit, HistoryDeleteShown) ? l.accent : l.rule, 1));
            p.setBrush(on ? QBrush(l.accent) : QBrush(Qt::NoBrush));
            p.drawRoundedRect(r, 6, 6);
            Put(p, tiny, r.center().x(), r.center().y() + 3.5, said, on ? KeyInk(l.accent, l.ground) : l.ink, 2);
            shelf_hits.append({r, HistoryDoHit, HistoryDeleteShown});
            right = r.left() - 14;
        }
        if (history.view == History::Games) {
            Put(p, ShelfFont(l.display, 14, 0.08), left, top + 14, QStringLiteral("READING · %1").arg(QString::fromLatin1(Ranges[std::clamp(history.range, 0, 3)])), l.ink);
        } else if (history.view == History::Day) {
            Put(p, ShelfFont(l.display, 14, 0.08), left, top + 14, HistoryDayText(history.day), l.ink);
        } else {
            const QString said = history.names.value(history.game).first;
            Put(p, name, left, top + 14, Paint::Fit(said.isEmpty() ? history.game : said, name, right - left), l.ink);
        }
        if (!history.loading) {
            const bool counts_days = history.view == History::Game || (history.view == History::Games && history_by_day);
            const QString count = counts_days                     ? HistoryCount(days.size(), QStringLiteral("1 DAY"), QStringLiteral("%1 DAYS"))
                                  : history.view == History::Games ? HistoryCount(history.rows.size(), QStringLiteral("1 GAME"), QStringLiteral("%1 GAMES"))
                                  : sessions == 0                  ? QString() // read on other devices alone
                                                                   : HistoryCount(sessions, QStringLiteral("1 SESSION"), QStringLiteral("%1 SESSIONS"));
            Put(p, tiny, left, top + 34, QStringLiteral("%1 CHARACTERS · %2").arg(CountText(chars), ShortHours(ms)) + (count.isEmpty() ? QString() : QStringLiteral(" · ") + count), l.muted);
        }
    };
    if (history.wide) {
        p.fillRect(QRectF(0, 0, SheetW, SheetH), l.ground);
        const bool lit = ShelfHovered(HistoryDoHit, HistoryBackKey);
        const bool in_month = history.graph && !history.month.isEmpty();
        double w = Put(p, small, ShelfLeft, 49, QStringLiteral("‹  MANAGE STATISTICS"), lit ? SmallAccent(ColoursOf(l)) : in_month ? l.muted : l.ink);
        if (in_month) {
            w += Put(p, small, ShelfLeft + w, 49, QStringLiteral(" · ") + QDate::fromString(history.month + QStringLiteral("-01"), Qt::ISODate).toString(QStringLiteral("MMMM yyyy")).toUpper(), l.ink);
        }
        Put(p, small, ShelfRight, 49, shelf_minute, l.ink, 1);
        p.fillRect(QRectF(ShelfLeft, 64, ShelfRight - ShelfLeft, 1), l.rule);
        constexpr double Middle = 500;
        PaintHistoryBy(p, ShelfLeft + 14, 105);
        if (history.graph) {
            PaintHistoryGraph(p);
            p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
            PaintHistoryFoot(p, ShelfLeft, ShelfRight, 674);
            shelf_hits.append({QRectF(ShelfLeft, 30, w + 10, 30), HistoryDoHit, HistoryBackKey});
            p.restore();
            return;
        }
        PaintHistoryRows(p, QRectF(ShelfLeft, 136, Middle - ShelfLeft - 24, 498), history.games, true, history.in_games && !history.ask);
        p.fillRect(QRectF(Middle, 84, 1, 542), l.rule);
        if (!history.games.isEmpty()) {
            heading(Middle + 24, ShelfRight, 88);
            PaintHistoryRows(p, QRectF(Middle + 24, 136, ShelfRight - Middle - 24, 490), history.rows, false, !history.in_games && !history.ask);
        } else if (!history.loading) {
            Put(p, tiny, (Middle + ShelfRight) / 2, 340, QStringLiteral("NO READING RECORDED"), l.muted, 2);
        }
        p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
        PaintHistoryFoot(p, ShelfLeft, ShelfRight, 674);
        shelf_hits.append({QRectF(ShelfLeft, 30, w + 10, 30), HistoryDoHit, HistoryBackKey});
        p.restore();
        return;
    }
    p.fillRect(QRectF(0, 0, SheetW, SheetH), Faded(l.ground, 0.72));
    const QRectF card((SheetW - 760) / 2, (SheetH - 500) / 2, 760, 500);
    QColor ground = l.ground;
    ground.setAlphaF(0.97F);
    p.setBrush(ground);
    p.setPen(QPen(l.rule, 1.2));
    p.drawRoundedRect(card, 12, 12);
    shelf_hits.append({QRectF(0, 0, SheetW, SheetH), HistoryDoHit, HistoryBackKey});
    shelf_hits.append({card, HistoryDoHit, HistoryNothing});
    // The way out at the right, or back to the games at the left of the name.
    const bool games = history.view == History::Games;
    const bool nested = history.from_list;
    const QString out = nested ? QStringLiteral("‹ BACK") : QStringLiteral("CLOSE");
    const double out_w = Advance(tiny, out) + 24;
    const QRectF out_r(nested ? card.left() + 24 : card.right() - 24 - out_w, card.top() + 20, out_w, 26);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(ShelfHovered(HistoryDoHit, HistoryBackKey) ? l.accent : l.rule, 1));
    p.drawRoundedRect(out_r, 6, 6);
    Put(p, tiny, out_r.center().x(), out_r.center().y() + 3.5, out, l.ink, 2);
    shelf_hits.append({out_r, HistoryDoHit, HistoryBackKey});
    heading(nested ? out_r.right() + 16 : card.left() + 26, nested ? card.right() - 24 : out_r.left() - 12, card.top() + 20);
    if (games) {
        PaintHistoryBy(p, out_r.left() - 26 - 2 * Advance(tiny, QStringLiteral("BY GAME")) - 22, card.top() + 37);
    }
    p.fillRect(QRectF(card.left() + 22, card.top() + 70, card.width() - 44, 1), l.rule);
    PaintHistoryRows(p, QRectF(card.left() + 22, card.top() + 74, card.width() - 44, games ? 364 : 360), history.rows, games, !history.ask);
    p.fillRect(QRectF(card.left() + 22, card.bottom() - 54, card.width() - 44, 1), l.rule);
    PaintHistoryFoot(p, card.left() + 26, card.right() - 24, card.bottom() - 22);
    p.restore();
}
