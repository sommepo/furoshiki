// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QApplication>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <QPalette>
#include <QTextBrowser>
#include <QTextLayout>
#include <QThreadPool>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include "reader/qt/host.h"
#include "reader/core/engine.h"
#include "reader/desktop/anki.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/explain.h"
#include "reader/qt/lookup_flow.h"
#include "reader/qt/reader_dialogs.h"
#include "reader/qt/lookup_popup.h"
#include "reader/desktop/popup_model.h"
#include "reader/qt/popup_web.h"
#include "reader/qt/reader_overlay.h"
#include "reader/qt/reader_session.h"
#include "reader/core/console.h"

namespace ReaderUi {

using ReaderApp::ReadingCounters;

namespace {

QString Tr(const char* text) {
    return QCoreApplication::translate("ReaderUi", text);
}

/// Runs `work` on a thread of its own while the window stays alive, and returns when it is
/// done. For the few things that take a moment: asking Anki, importing a dictionary.
void RunBlocking(const std::function<void()>& work) {
    QEventLoop loop;
    QThreadPool pool;
    pool.setMaxThreadCount(1);
    pool.start([&work, &loop] {
        work();
        QMetaObject::invokeMethod(&loop, [&loop] { loop.quit(); }, Qt::QueuedConnection);
    });
    loop.exec(QEventLoop::ExcludeUserInputEvents);
    pool.waitForDone();
}

QString Number(qint64 value) {
    return QLocale().toString(value);
}

QString Speed(const ReadingCounters& counters) {
    const std::optional<double> speed = counters.CharactersPerHour();
    if (!speed || counters.active_ms < ReaderApp::SessionSummary::SpeedAfterMs) {
        return QStringLiteral("–");
    }
    return Number(static_cast<qint64>(*speed / 10.0 + 0.5) * 10) + QStringLiteral("/h");
}

QString When(qint64 epoch_ms) {
    return QDateTime::fromMSecsSinceEpoch(epoch_ms).toString(QStringLiteral("yyyy/MM/dd HH:mm"));
}

// ---- A line of text whose words can be clicked ----

/// Shows one line of the backlog as text of the window's own; a click on a character says
/// which one, and a range of it can be marked.
class LineView : public QWidget {
public:
    explicit LineView(QWidget* parent) : QWidget(parent) {
        QFont big = font();
        big.setFamilies(Style::JapaneseFamilies());
        big.setPointSizeF(big.pointSizeF() * 1.5);
        setFont(big);
        setCursor(Qt::IBeamCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        setMinimumHeight(fontMetrics().height() * 3);
    }

    /// The character clicked: its index in the line's text and where it is in this view.
    std::function<void(int offset, const QRect& where)> on_click;

    void SetLine(const QString& text_) {
        text = text_;
        mark_first = -1;
        mark_last = -1;
        Relayout();
    }

    void SetMark(int first, int last) {
        mark_first = first;
        mark_last = last;
        update();
    }

    [[nodiscard]] QSize sizeHint() const override {
        return QSize(400, std::max(static_cast<int>(text_height) + 8, minimumHeight()));
    }

protected:
    void resizeEvent(QResizeEvent*) override {
        Relayout();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        QList<QTextLayout::FormatRange> selections;
        if (mark_first >= 0 && mark_last >= mark_first) {
            QTextLayout::FormatRange range;
            range.start = mark_first;
            range.length = mark_last - mark_first + 1;
            range.format.setBackground(palette().highlight());
            range.format.setForeground(palette().highlightedText());
            selections.append(range);
        }
        painter.setPen(palette().color(QPalette::Text));
        layout.draw(&painter, QPointF(4, 4), selections);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || !on_click) {
            return;
        }
        const QPointF point = event->position() - QPointF(4, 4);
        for (int i = 0; i < layout.lineCount(); ++i) {
            const QTextLine line = layout.lineAt(i);
            if (point.y() < line.y() || point.y() >= line.y() + line.height()) {
                continue;
            }
            if (point.x() < 0 || point.x() > line.naturalTextWidth()) {
                return;
            }
            const int offset = line.xToCursor(point.x(), QTextLine::CursorOnCharacter);
            if (offset < 0 || offset >= text.size()) {
                return;
            }
            const qreal left = line.cursorToX(offset);
            const qreal right = line.cursorToX(offset + 1);
            on_click(offset, QRectF(left + 4, line.y() + 4, std::max(right - left, 1.0),
                                    line.height())
                                 .toAlignedRect());
            return;
        }
    }

private:
    void Relayout() {
        // A line break inside the text is kept as one character, so that offsets stay those
        // of the line's text.
        QString shown = text;
        shown.replace(u'\n', QChar::LineSeparator);
        layout.setText(shown);
        layout.setFont(font());
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        qreal y = 0;
        while (true) {
            QTextLine line = layout.createLine();
            if (!line.isValid()) {
                break;
            }
            line.setLineWidth(std::max(width() - 8, 40));
            line.setPosition(QPointF(0, y));
            y += line.height();
        }
        layout.endLayout();
        text_height = y;
        updateGeometry();
        update();
    }

    QString text;
    QTextLayout layout;
    qreal text_height{};
    int mark_first{-1};
    int mark_last{-1};
};

// ---- A line explained ----

QString ExplanationsFile() {
    return ReaderSession::DataDirectory() + QStringLiteral("/explanations.json");
}

/// The line in English with its grammar, asked of Claude Code unless it was asked before;
/// the English is then the line's {translation} on a card.
void Explain(QWidget* parent, const ReaderApp::PresentedLine& presented) {
    auto& session = ReaderSession::Instance();
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr("Explain"));
    dialog.resize(720, 560);
    auto* layout = new QVBoxLayout(&dialog);
    auto* line = new QLabel(presented.line.text);
    QFont line_font = line->font();
    line_font.setFamilies(Style::JapaneseFamilies());
    line_font.setPointSizeF(line_font.pointSizeF() * 1.35);
    line->setFont(line_font);
    line->setWordWrap(true);
    line->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(line);
    auto* view = new QTextBrowser;
    QFont view_font = view->font();
    view_font.setFamilies(Style::JapaneseFamilies());
    view->setFont(view_font);
    view->setOpenLinks(false);
    layout->addWidget(view, 1);
    auto* buttons = new QHBoxLayout;
    auto* again = new QPushButton(Tr("Ask again"));
    auto* card = new QPushButton(Tr("Add card with translation"));
    auto* close = new QPushButton(Tr("Close"));
    buttons->addWidget(again);
    buttons->addStretch(1);
    buttons->addWidget(card);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    card->setEnabled(false);

    ReaderApp::Explain::Request request;
    request.line = presented.line.text;
    request.title = session.GameTitle();
    if (presented.backlog_id >= 0 && !session.GameKey().isEmpty()) {
        try {
            const qint64 before = presented.first_backlog_id >= 0 ? presented.first_backlog_id
                                                                   : presented.backlog_id;
            for (const ReaderApp::BacklogEntry& entry :
                 session.Database().RecentLines(session.GameKey(), 3, before)) {
                request.before.prepend(entry.line.text);
            }
        } catch (const std::exception& error) {
            LOG_WARNING(Frontend, "[Reader] The lines before an explanation: {}", error.what());
        }
    }
    ReaderApp::Explain::Setup setup;
    setup.command = session.Settings().ExplainCommand();
    setup.model = session.Settings().ExplainModel();

    const auto show = [view, card, again](const ReaderApp::Explain::Answer& answer) {
        view->setHtml(ReaderApp::Explain::ToHtml(answer));
        card->setEnabled(answer.error.isEmpty());
        again->setEnabled(true);
    };
    const auto ask = [&dialog, view, again, card, request, setup, show] {
        view->setHtml(QStringLiteral("<p>") + Tr("Asking…") + QStringLiteral("</p>"));
        again->setEnabled(false);
        card->setEnabled(false);
        QPointer<QDialog> alive(&dialog);
        const QString service = ExplainService() ? ExplainService()() : QString();
        const QString game_id = ReaderSession::Instance().GameKey();
        QThreadPool::globalInstance()->start([alive, request, setup, show, service, game_id] {
            // The user's service first, where there is one (the same answer on every device);
            // Claude Code on this computer when it does not answer.
            ReaderApp::Explain::Answer answer;
            if (!service.isEmpty()) {
                answer = ReaderApp::Explain::AskService(service, request, game_id);
            }
            if (service.isEmpty() || !answer.error.isEmpty()) {
                const ReaderApp::Explain::Answer here = ReaderApp::Explain::Ask(setup, request);
                if (here.error.isEmpty() || service.isEmpty()) {
                    answer = here;
                }
            }
            ReaderApp::Explain::Cache(ExplanationsFile()).Keep(request.line, answer);
            if (alive) {
                QMetaObject::invokeMethod(alive.data(), [show, answer] { show(answer); },
                                          Qt::QueuedConnection);
            }
        });
    };
    if (const auto kept = ReaderApp::Explain::Cache(ExplanationsFile()).Of(request.line)) {
        show(*kept);
    } else {
        ask();
    }
    LookupFlow flow(&dialog);
    flow.notify = [&dialog](const QString& text) { dialog.setWindowTitle(text); };
    QObject::connect(again, &QPushButton::clicked, &dialog, ask);
    QObject::connect(card, &QPushButton::clicked, &dialog,
                     [&flow, presented] { flow.MineSentence(presented); });
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    Style::DressDialog(&dialog);
    dialog.exec();
    flow.Close();
}

// ---- Backlog ----

constexpr int BacklogPage = 200;

void Backlog(QWidget* parent) {
    auto& session = ReaderSession::Instance();
    auto& database = session.Database();

    QDialog dialog(parent);
    dialog.setWindowTitle(Tr("Backlog"));
    dialog.resize(820, 620);
    auto* layout = new QVBoxLayout(&dialog);

    auto* top = new QHBoxLayout;
    auto* games = new QComboBox;
    QString current_game = session.GameKey();
    try {
        for (const ReaderApp::GameTotals& game : database.AllGameTotals()) {
            games->addItem(game.title, game.game);
        }
    } catch (const std::exception& error) {
        LOG_ERROR(Frontend, "[Reader] Backlog: {}", error.what());
    }
    if (!current_game.isEmpty() && games->findData(current_game) < 0) {
        games->insertItem(0, session.GameTitle(), current_game);
    }
    if (!current_game.isEmpty()) {
        games->setCurrentIndex(games->findData(current_game));
    }
    auto* search = new QLineEdit;
    search->setPlaceholderText(Tr("Search"));
    search->setClearButtonEnabled(true);
    top->addWidget(games, 1);
    top->addWidget(search, 2);
    layout->addLayout(top);

    auto* list = new QListWidget;
    QFont list_font = list->font();
    list_font.setFamilies(Style::JapaneseFamilies());
    list->setFont(list_font);
    list->setWordWrap(true);
    list->setAlternatingRowColors(true);
    // Several lines chosen (Shift or Ctrl) make one card of the exchange.
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(list, 1);

    auto* speaker = new QLabel;
    layout->addWidget(speaker);
    auto* view = new LineView(&dialog);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setWidget(view);
    scroll->setMinimumHeight(view->minimumHeight() + 12);
    scroll->setMaximumHeight(220);
    layout->addWidget(scroll);

    auto* status = new QLabel(Tr("Click a word to look it up."));
    layout->addWidget(status);
    auto* buttons = new QHBoxLayout;
    auto* older = new QPushButton(Tr("Older lines"));
    auto* card = new QPushButton(Tr("Add sentence card"));
    auto* explain = new QPushButton(Tr("Explain"));
    auto* close = new QPushButton(Tr("Close"));
    buttons->addWidget(older);
    buttons->addStretch(1);
    buttons->addWidget(explain);
#ifdef READER_NO_EXPLAIN // a published Furoshiki has no Explain
    explain->hide();
#endif
    buttons->addWidget(card);
    buttons->addWidget(close);
    layout->addLayout(buttons);

    auto entries = std::make_shared<QList<ReaderApp::BacklogEntry>>();
    LookupFlow flow(&dialog);
    flow.over_owner = true;
    flow.mark = [view, entries, list](qint64 backlog_id, int first, int last) {
        const int row = list->currentRow();
        if (first < 0 || (row >= 0 && row < entries->size() && entries->at(row).id == backlog_id)) {
            view->SetMark(first, last);
        }
    };
    flow.notify = [status](const QString& text) { status->setText(text); };
    flow.open_dictionaries = [&dialog] { DictionaryPages()(); };

    const auto game_key = [games] { return games->currentData().toString(); };
    const auto show_entries = [list, entries] {
        list->clear();
        for (const ReaderApp::BacklogEntry& entry : std::as_const(*entries)) {
            QString text = entry.line.text;
            text.replace(u'\n', u' ');
            if (!entry.line.speaker.isEmpty()) {
                text = entry.line.speaker + QStringLiteral("： ") + text;
            }
            list->addItem(text);
        }
    };
    const auto reload = [&, show_entries] {
        flow.Close();
        entries->clear();
        const QString game = game_key();
        if (!game.isEmpty()) {
            try {
                const QString query = search->text().trimmed();
                *entries = query.isEmpty() ? database.RecentLines(game, BacklogPage)
                                           : database.SearchLines(game, query, BacklogPage);
            } catch (const std::exception& error) {
                status->setText(QString::fromUtf8(error.what()));
            }
        }
        show_entries();
        older->setEnabled(search->text().trimmed().isEmpty() && entries->size() >= BacklogPage);
        if (!entries->isEmpty()) {
            list->setCurrentRow(0);
        } else {
            view->SetLine({});
            speaker->clear();
        }
    };
    const auto selected = [list, entries]() -> std::optional<ReaderApp::PresentedLine> {
        const int row = list->currentRow();
        if (row < 0 || row >= entries->size()) {
            return std::nullopt;
        }
        const ReaderApp::BacklogEntry& entry = entries->at(row);
        // A line of this run still has its place in the game's audio.
        if (auto recent = ReaderSession::Instance().RecentLine(entry.id)) {
            return recent;
        }
        ReaderApp::PresentedLine presented;
        presented.line = entry.line;
        presented.backlog_id = entry.id;
        presented.game = entry.game;
        return presented;
    };

    QObject::connect(list, &QListWidget::currentRowChanged, &dialog, [&, selected](int) {
        flow.Close();
        const auto presented = selected();
        view->SetLine(presented ? presented->line.text : QString());
        speaker->setText(presented ? presented->line.speaker : QString());
        card->setEnabled(presented.has_value());
    });
    view->on_click = [&, selected](int offset, const QRect& where) {
        const auto presented = selected();
        if (!presented) {
            return;
        }
        LookupFlow::Anchor anchor;
        anchor.owner = &dialog;
        anchor.bounds = dialog.rect();
        const QPoint origin = view->mapTo(&dialog, QPoint(0, 0));
        anchor.keep_clear = QRect(origin + where.topLeft(), where.size()).adjusted(0, -4, 0, 4);
        anchor.near_x = origin.x() + where.left();
        flow.Lookup(*presented, offset, anchor);
    };
    QObject::connect(search, &QLineEdit::textChanged, &dialog, [reload] { reload(); });
    QObject::connect(games, &QComboBox::currentIndexChanged, &dialog, [reload] { reload(); });
    QObject::connect(older, &QPushButton::clicked, &dialog, [&, show_entries] {
        if (entries->isEmpty()) {
            return;
        }
        try {
            const auto more = database.RecentLines(game_key(), BacklogPage, entries->last().id);
            const int row = list->currentRow();
            entries->append(more);
            show_entries();
            list->setCurrentRow(row);
            older->setEnabled(more.size() >= BacklogPage);
        } catch (const std::exception& error) {
            status->setText(QString::fromUtf8(error.what()));
        }
    });
    // The chosen lines as one, oldest first (the list is newest first).
    const auto chosen = [list, entries, selected]() -> std::optional<ReaderApp::PresentedLine> {
        QList<int> rows;
        for (const QListWidgetItem* item : list->selectedItems()) {
            rows.append(list->row(item));
        }
        if (rows.size() < 2) {
            return selected();
        }
        std::sort(rows.begin(), rows.end(), std::greater<int>());
        QList<ReaderApp::PresentedLine> lines;
        for (const int row : rows) {
            if (row < 0 || row >= entries->size()) {
                continue;
            }
            const ReaderApp::BacklogEntry& entry = entries->at(row);
            if (auto recent = ReaderSession::Instance().RecentLine(entry.id)) {
                lines.append(*recent);
            } else {
                ReaderApp::PresentedLine presented;
                presented.line = entry.line;
                presented.line.audio_position = -1;
                presented.backlog_id = entry.id;
                presented.game = entry.game;
                lines.append(presented);
            }
        }
        return ReaderApp::PresentedLine::Join(lines);
    };
    QObject::connect(list, &QListWidget::itemSelectionChanged, &dialog, [list, card] {
        const int count = static_cast<int>(list->selectedItems().size());
        card->setText(count > 1 ? Tr("Add card (%1 lines)").arg(count)
                                : Tr("Add sentence card"));
    });
    QObject::connect(explain, &QPushButton::clicked, &dialog, [&, chosen] {
        if (const auto presented = chosen()) {
            Explain(&dialog, *presented);
        }
    });
    QObject::connect(card, &QPushButton::clicked, &dialog, [&, chosen] {
        if (const auto presented = chosen()) {
            status->setText(Tr("Adding card…"));
            flow.MineSentence(*presented);
        }
    });
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);

    reload();
    Style::DressDialog(&dialog);
    dialog.exec();
    flow.Close();
}

// ---- Statistics ----

QStringList CounterColumns(const ReadingCounters& counters) {
    return {Number(counters.characters),      Number(counters.unique_characters),
            Number(counters.reread_characters), Number(counters.lines),
            ReaderApp::SessionSummary::Duration(counters.active_ms), Speed(counters)};
}

QTreeWidget* MakeTable(const QStringList& first_columns) {
    auto* tree = new QTreeWidget;
    QStringList headers = first_columns;
    headers << Tr("Characters") << Tr("New") << Tr("Reread") << Tr("Lines") << Tr("Time")
            << Tr("Speed");
    tree->setHeaderLabels(headers);
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setAlternatingRowColors(true);
    tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    return tree;
}

void Statistics(QWidget* parent) {
    auto& session = ReaderSession::Instance();
    auto& database = session.Database();

    QDialog dialog(parent);
    dialog.setWindowTitle(Tr("Reading statistics"));
    dialog.resize(860, 600);
    auto* layout = new QVBoxLayout(&dialog);

    auto* summary = new QLabel;
    summary->setTextFormat(Qt::PlainText);
    layout->addWidget(summary);

    auto* tabs = new QTabWidget;
    auto* days = MakeTable({Tr("Reading day")});
    auto* games = MakeTable({Tr("Game")});
    auto* sessions = MakeTable({Tr("Started"), Tr("Game")});
    tabs->addTab(days, Tr("Days"));
    tabs->addTab(games, Tr("Games"));
    tabs->addTab(sessions, Tr("Sessions"));
    layout->addWidget(tabs, 1);

    auto* paused = new QCheckBox(Tr("Pause stats"));
    paused->setChecked(session.Settings().StatsPaused());
    layout->addWidget(paused);

    auto* buttons = new QHBoxLayout;
    auto* delete_session = new QPushButton(Tr("Delete session"));
    auto* export_json = new QPushButton(Tr("Export JSON…"));
    auto* export_csv = new QPushButton(Tr("Export CSV…"));
    auto* strip = new QPushButton(Tr("Remove duplicate text…"));
    strip->setToolTip(Tr("Removes repeated text from the counts"));
    auto* clear_game = new QPushButton(Tr("Clear this game"));
    auto* clear_all = new QPushButton(Tr("Clear everything"));
    auto* close = new QPushButton(Tr("Close"));
    buttons->addWidget(delete_session);
    buttons->addWidget(export_json);
    buttons->addWidget(export_csv);
    buttons->addWidget(strip);
    buttons->addStretch(1);
    buttons->addWidget(clear_game);
    buttons->addWidget(clear_all);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    clear_game->setEnabled(session.IsActive());

    const auto refresh = [&] {
        try {
            const QString today = ReaderApp::ReadingRules::ReadingDay(
                QDateTime::currentMSecsSinceEpoch());
            const auto line = [](const QString& label, const ReadingCounters& counters) {
                return QStringLiteral("%1: %2 %3 · %4 · %5\n")
                    .arg(label, Number(counters.characters), Tr("characters"),
                         ReaderApp::SessionSummary::Duration(counters.active_ms), Speed(counters));
            };
            QString text = line(Tr("Today"), database.DayTotals(today));
            if (session.IsActive()) {
                text += line(session.GameTitle(), database.Totals(session.GameKey()));
            }
            text += line(Tr("All games"), database.Totals());
            summary->setText(text.trimmed());

            QHash<QString, QString> titles;
            games->clear();
            for (const ReaderApp::GameTotals& game : database.AllGameTotals()) {
                titles.insert(game.game, game.title);
                new QTreeWidgetItem(games, QStringList{game.title} + CounterColumns(game.counters));
            }
            days->clear();
            for (const auto& [day, counters] : database.DailyHistory({}, 30)) {
                new QTreeWidgetItem(days, QStringList{day} + CounterColumns(counters));
            }
            sessions->clear();
            for (const ReaderApp::SessionRecord& record : database.Sessions()) {
                auto* item = new QTreeWidgetItem(
                    sessions, QStringList{When(record.started),
                                          titles.value(record.game, record.game)} +
                                  CounterColumns(record.counters));
                item->setData(0, Qt::UserRole, record.id);
            }
        } catch (const std::exception& error) {
            summary->setText(QString::fromUtf8(error.what()));
        }
    };

    const QPointer<QDialog> alive(&dialog);
    // What has not been saved yet goes in first.
    const auto flush_and_refresh = [&session, alive, refresh] {
        session.Flush([alive, refresh] {
            if (alive) {
                refresh();
            }
        });
    };

    QObject::connect(paused, &QCheckBox::toggled, &dialog, [&session](bool on) {
        session.Settings().SetStatsPaused(on);
        session.OnSettingsChanged();
    });
    QObject::connect(delete_session, &QPushButton::clicked, &dialog, [&] {
        QTreeWidgetItem* item = sessions->currentItem();
        if (!item || tabs->currentWidget() != sessions) {
            tabs->setCurrentWidget(sessions);
            return;
        }
        if (QMessageBox::question(&dialog, Tr("Delete session"),
                                  Tr("Delete this session?")) !=
            QMessageBox::Yes) {
            return;
        }
        database.DeleteSession(item->data(0, Qt::UserRole).toLongLong());
        session.OnActivityCleared();
        refresh();
    });
    const auto save = [&dialog](const QString& name, const QString& filter,
                                const QByteArray& bytes) {
        const QString path = QFileDialog::getSaveFileName(&dialog, Tr("Export"), name, filter);
        if (path.isEmpty()) {
            return;
        }
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
            QMessageBox::warning(&dialog, Tr("Export"), Tr("Couldn't save the file. Choose a folder you can write to"));
        }
    };
    QObject::connect(export_json, &QPushButton::clicked, &dialog, [&, save] {
        save(QString::fromLatin1(Reader::ConsoleTraits::AppKey) + QStringLiteral("-activity.json"), QStringLiteral("JSON (*.json)"),
             QJsonDocument(database.ExportActivityJson()).toJson(QJsonDocument::Indented));
    });
    QObject::connect(export_csv, &QPushButton::clicked, &dialog, [&, save] {
        save(QString::fromLatin1(Reader::ConsoleTraits::AppKey) + QStringLiteral("-sessions.csv"), QStringLiteral("CSV (*.csv)"),
             database.ExportSessionsCsv().toUtf8());
    });
    const auto clear = [&](const QString& game, const QString& question) {
        if (QMessageBox::question(&dialog, Tr("Clear statistics"), question) != QMessageBox::Yes) {
            return;
        }
        // Sessions and totals only: the backlog and what counts as already read stay.
        database.ClearActivity(game);
        session.OnActivityCleared();
        refresh();
    };
    QObject::connect(clear_game, &QPushButton::clicked, &dialog, [&, clear] {
        clear(session.GameKey(), Tr("Clear statistics for this game?"));
    });
    QObject::connect(strip, &QPushButton::clicked, &dialog, [&] {
        try {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const qint64 found = database.StripOverlaps(false);
            QApplication::restoreOverrideCursor();
            if (found == 0) {
                QMessageBox::information(&dialog, Tr("Remove duplicate text"),
                                         Tr("No duplicate text found"));
                return;
            }
            if (QMessageBox::question(&dialog, Tr("Remove duplicate text"),
                                      Tr("Remove %1 duplicate characters from the counts?")
                                          .arg(Number(found))) != QMessageBox::Yes) {
                return;
            }
            QApplication::setOverrideCursor(Qt::WaitCursor);
            database.StripOverlaps(true);
            QApplication::restoreOverrideCursor();
        } catch (const std::exception& error) {
            QApplication::restoreOverrideCursor();
            QMessageBox::warning(&dialog, Tr("Remove duplicate text"), QString::fromUtf8(error.what()));
        }
        refresh();
    });
    QObject::connect(clear_all, &QPushButton::clicked, &dialog, [&, clear] {
        clear({}, Tr("Clear all statistics?"));
    });
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);

    refresh();
    flush_and_refresh();
    Style::DressDialog(&dialog);
    dialog.exec();
}

// ---- Anki ----

void AnkiSetup(QWidget* parent) {
    auto& settings = ReaderSession::Instance().Settings();
    using Settings = ReaderApp::ReaderSettings;

    QDialog dialog(parent);
    dialog.setWindowTitle(Tr("Anki setup"));
    dialog.resize(680, 620);
    auto* layout = new QVBoxLayout(&dialog);

    auto* enabled = new QCheckBox(Tr("Add cards to Anki"));
    enabled->setChecked(settings.AnkiTransport() == QStringLiteral("ankiconnect"));
    layout->addWidget(enabled);

    auto* form = new QFormLayout;
    auto* url = new QLineEdit(settings.AnkiConnectUrl());
    auto* key = new QLineEdit(settings.AnkiConnectKey());
    key->setPlaceholderText(Tr("Optional"));
    auto* connect_row = new QHBoxLayout;
    auto* connect_button = new QPushButton(Tr("Connect"));
    auto* connection = new QLabel;
    connection->setWordWrap(true);
    connect_row->addWidget(connect_button);
    connect_row->addWidget(connection, 1);
    auto* deck = new QComboBox;
    auto* model = new QComboBox;
    deck->setEditable(true);
    model->setEditable(true);
    deck->setCurrentText(settings.AnkiDeck());
    model->setCurrentText(settings.AnkiModel());
    form->addRow(Tr("AnkiConnect address"), url);
    form->addRow(Tr("API key"), key);
    form->addRow(QString(), connect_row);
    form->addRow(Tr("Deck"), deck);
    form->addRow(Tr("Note type"), model);
    layout->addLayout(form);

    auto* fields = new QTableWidget(0, 2);
    fields->setHorizontalHeaderLabels({Tr("Field"), Tr("Content")});
    fields->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    fields->horizontalHeader()->setStretchLastSection(true);
    fields->verticalHeader()->setVisible(false);
    layout->addWidget(fields, 1);
    auto* fields_empty = new QLabel(Tr("No fields yet"));
    layout->addWidget(fields_empty);
    // Which dictionaries the {monolingual-definition} and {bilingual-definition} markers take
    // from, in the user's order, and a word when a field uses one that no dictionary is set to.
    auto* categories_said = new QLabel;
    categories_said->setWordWrap(true);
    categories_said->setTextFormat(Qt::PlainText);
    layout->addWidget(categories_said);
    auto* suggest = new QPushButton(Tr("Auto-fill fields"));
    auto* suggest_row = new QHBoxLayout;
    suggest_row->addWidget(suggest);
    suggest_row->addStretch(1);
    layout->addLayout(suggest_row);

    auto* form2 = new QFormLayout;
    auto* tags = new QLineEdit(settings.AnkiTags());
    tags->setPlaceholderText(QStringLiteral("furoshiki {source} {console} {speaker}"));
    tags->setToolTip(Tr("Words with spaces between. {source} is the game's title, {console} its console, {speaker} who is speaking."));
    form2->addRow(Tr("Tags"), tags);
    layout->addLayout(form2);
    auto* duplicates = new QCheckBox(Tr("Allow duplicate cards"));
    duplicates->setChecked(settings.AnkiAllowDuplicates());
    auto* anywhere = new QCheckBox(Tr("Check for duplicates in all decks"));
    anywhere->setChecked(settings.AnkiDuplicatesAnywhere());
    auto* update_existing = new QCheckBox(Tr("Update the existing card"));
    update_existing->setChecked(settings.AnkiUpdateExisting());
    layout->addWidget(duplicates);
    layout->addWidget(anywhere);
    layout->addWidget(update_existing);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addWidget(box);

    auto mapping = std::make_shared<QMap<QString, QString>>(
        ReaderApp::CardBuilder::ParseMapping(settings.AnkiFieldMap()));
    auto field_order = std::make_shared<QStringList>();

    const auto template_of = [fields](int row) {
        auto* combo = qobject_cast<QComboBox*>(fields->cellWidget(row, 1));
        return combo ? combo->currentText() : QString();
    };
    const auto read_table = [fields, mapping, template_of] {
        for (int row = 0; row < fields->rowCount(); ++row) {
            mapping->insert(fields->item(row, 0)->text(), template_of(row));
        }
    };
    // Each installed dictionary of terms has a marker of its own ({single-glossary-...}).
    const auto dictionary_markers = std::make_shared<QList<std::pair<QString, QString>>>();
    try {
        QStringList titles;
        for (const ReaderApp::DictionaryInfo& info : ReaderSession::Instance().Dictionaries().Dictionaries()) {
            // Not a game's own names dictionary: there is one a game, and {name-glossary} is
            // their marker (typed by hand, such a dictionary's own still works).
            if (info.term_count > 0 && info.scope.isEmpty()) {
                titles.append(info.title);
            }
        }
        *dictionary_markers = ReaderApp::CardBuilder::SingleGlossaryMarkers(titles);
    } catch (const std::exception&) {
        // Without the list the common markers are still offered.
    }
    const auto of_category = std::make_shared<QHash<QString, QStringList>>();
    try {
        const QHash<QString, QString> chosen = settings.DictionaryCategories();
        for (const ReaderApp::DictionaryInfo& info : ReaderSession::Instance().Dictionaries().Dictionaries()) {
            if (info.term_count > 0 && info.enabled) {
                (*of_category)[ReaderApp::CardBuilder::CategoryOf(info.title, chosen, !info.scope.isEmpty())].append(info.title);
            }
        }
    } catch (const std::exception&) {
        // Without the list nothing is said.
    }
    const auto say_categories = [fields, categories_said, of_category, template_of] {
        QString used;
        for (int row = 0; row < fields->rowCount(); ++row) {
            used += template_of(row) + u' ';
        }
        // Said only to a user whose fields take a category's definitions: nobody else needs it.
        QStringList lines;
        const bool any = used.contains(QStringLiteral("{monolingual-definition")) || used.contains(QStringLiteral("{bilingual-definition"));
        const auto line = [&](const QString& category, const QString& name) {
            const QStringList titles = of_category->value(category);
            const bool wanted = used.contains(u'{' + category + QStringLiteral("-definition"));
            if (!any) {
                return;
            }
            if (!titles.isEmpty()) {
                lines.append(name + QStringLiteral(": ") + titles.join(QStringLiteral(", ")));
            } else if (wanted) {
                lines.append(Tr("No dictionary is set to %1. Set one in Dictionaries, or that field stays empty.").arg(name));
            }
        };
        line(QStringLiteral("monolingual"), Tr("Monolingual"));
        line(QStringLiteral("bilingual"), Tr("Bilingual"));
        const QStringList never = of_category->value(QStringLiteral("exclude"));
        if (!never.isEmpty() && (any || used.contains(QStringLiteral("glossary")))) {
            lines.append(Tr("Never on cards") + QStringLiteral(": ") + never.join(QStringLiteral(", ")));
        }
        categories_said->setText(lines.join(u'\n'));
        categories_said->setVisible(!lines.isEmpty());
    };
    const auto fill_table = [fields, mapping, field_order, fields_empty, dictionary_markers, say_categories] {
        fields->setRowCount(0);
        QStringList names = *field_order;
        if (names.isEmpty()) {
            names = mapping->keys(); // not connected: what was saved, in no particular order
        }
        for (const QString& name : std::as_const(names)) {
            const int row = fields->rowCount();
            fields->insertRow(row);
            auto* item = new QTableWidgetItem(name);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            fields->setItem(row, 0, item);
            auto* combo = new QComboBox;
            combo->setEditable(true);
            combo->addItem(QString());
            // The common markers first; under a line the ones for a user with several
            // dictionaries: a category's definitions, and each dictionary's own.
            QList<std::pair<QString, QString>> common, more;
            for (const auto& one : ReaderApp::CardBuilder::Markers()) {
                (one.first.contains(QStringLiteral("lingual-definition")) ? more : common).append(one);
            }
            more += *dictionary_markers;
            for (const auto& [marker, description] : std::as_const(common)) {
                combo->addItem(u'{' + marker + u'}');
                combo->setItemData(combo->count() - 1, description, Qt::ToolTipRole);
            }
            combo->insertSeparator(combo->count());
            for (const auto& [marker, description] : std::as_const(more)) {
                combo->addItem(u'{' + marker + u'}');
                combo->setItemData(combo->count() - 1, description, Qt::ToolTipRole);
            }
            combo->setCurrentText(mapping->value(name));
            fields->setCellWidget(row, 1, combo);
            QObject::connect(combo, &QComboBox::currentTextChanged, fields, [say_categories] { say_categories(); });
        }
        fields_empty->setVisible(fields->rowCount() == 0);
        say_categories();
    };
    const auto client = [url, key] {
        return ReaderApp::AnkiConnectClient(url->text().trimmed(), key->text(), 4000, 15000);
    };
    const auto load_fields = [&, read_table, fill_table, client] {
        const QString name = model->currentText().trimmed();
        if (name.isEmpty()) {
            return;
        }
        read_table();
        QStringList names;
        QString problem;
        QGuiApplication::setOverrideCursor(Qt::WaitCursor);
        RunBlocking([&names, &problem, name, client] {
            try {
                auto anki = client();
                names = anki.FieldNames(name);
            } catch (const ReaderApp::AnkiError& error) {
                problem = error.Message();
            }
        });
        QGuiApplication::restoreOverrideCursor();
        if (!problem.isEmpty()) {
            connection->setText(problem);
            return;
        }
        *field_order = names;
        // A note type none of whose fields has anything yet (a first setup): what its field
        // names suggest, as the Suggest button gives, so that a common mining note type needs
        // no filling in by hand.
        const bool untouched = std::all_of(names.cbegin(), names.cend(), [&](const QString& field) { return mapping->value(field).isEmpty(); });
        if (untouched) {
            const auto suggested = ReaderApp::CardBuilder::SuggestMapping(names);
            for (auto it = suggested.constBegin(); it != suggested.constEnd(); ++it) {
                mapping->insert(it.key(), it.value());
            }
        }
        fill_table();
    };
    QObject::connect(connect_button, &QPushButton::clicked, &dialog, [&, client, load_fields] {
        QStringList decks;
        QStringList models;
        QString problem;
        bool key_refused = false;
        QString first_deck, first_model;
        int version = 0;
        const bool choose = deck->currentText().trimmed().isEmpty() && model->currentText().trimmed().isEmpty();
        connection->setText(Tr("Connecting…"));
        QGuiApplication::setOverrideCursor(Qt::WaitCursor);
        RunBlocking([&decks, &models, &problem, &key_refused, &version, &first_deck, &first_model, choose, client] {
            try {
                auto anki = client();
                version = anki.Version();
                decks = anki.DeckNames();
                models = anki.ModelNames();
                if (choose) {
                    // Nothing chosen yet: the deck cards are mined into and the note type most
                    // of its notes are (CardBuilder::ChooseDeck, ChooseNoteType). Shown, not saved.
                    first_deck = ReaderApp::CardBuilder::ChooseDeck(decks);
                    first_model = ReaderApp::CardBuilder::ChooseNoteType(
                        models,
                        [&](const QString& each) {
                            return anki.FindNotesWhere(QStringLiteral("\"deck:%1\" \"note:%2\"")
                                                           .arg(ReaderApp::AnkiSearch::Escape(first_deck), ReaderApp::AnkiSearch::Escape(each)))
                                .size();
                        },
                        [&](const QString& each) { return anki.FieldNames(each); });
                }
            } catch (const ReaderApp::AnkiKeyRefused& error) {
                problem = error.Message();
                key_refused = true;
            } catch (const ReaderApp::AnkiError& error) {
                problem = error.Message();
            }
        });
        QGuiApplication::restoreOverrideCursor();
        if (!problem.isEmpty()) {
            // What a first connection needs, said where it failed (not over the settings).
            connection->setText(key_refused
                                    ? problem + Tr(". Check it, then press Connect.")
                                    : problem + u' ' + Tr("Anki must be open, with the AnkiConnect add-on (code 2055492159)."));
            return;
        }
        connection->setText(Tr("Connected (AnkiConnect %1): %2 decks, %3 note types")
                                .arg(version)
                                .arg(decks.size())
                                .arg(models.size()));
        QString chosen_deck = deck->currentText();
        QString chosen_model = model->currentText();
        decks.sort(Qt::CaseInsensitive);
        models.sort(Qt::CaseInsensitive);
        if (choose) {
            chosen_deck = first_deck;
            chosen_model = first_model;
        }
        {
            const QSignalBlocker block_deck(deck);
            const QSignalBlocker block_model(model);
            deck->clear();
            deck->addItems(decks);
            deck->setCurrentText(chosen_deck);
            model->clear();
            model->addItems(models);
            model->setCurrentText(chosen_model);
        }
        load_fields();
        if (choose && !chosen_deck.isEmpty() && !chosen_model.isEmpty()) {
            connection->setText(Tr("Connected. Chosen for you: deck \"%1\", note type \"%2\". Check them and the fields, then Save.")
                                    .arg(chosen_deck, chosen_model));
        } else if (choose) {
            connection->setText(Tr("Connected. Choose the deck and the note type your cards use, then Save."));
        }
    });
    QObject::connect(model, &QComboBox::activated, &dialog, [load_fields] { load_fields(); });
    QObject::connect(suggest, &QPushButton::clicked, &dialog, [&, fill_table] {
        QStringList names;
        for (int row = 0; row < fields->rowCount(); ++row) {
            names.append(fields->item(row, 0)->text());
        }
        const auto suggested = ReaderApp::CardBuilder::SuggestMapping(names);
        for (auto it = suggested.constBegin(); it != suggested.constEnd(); ++it) {
            mapping->insert(it.key(), it.value());
        }
        fill_table();
    });
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, [&, read_table] {
        read_table();
        // Only the fields of the chosen note type are kept.
        QMap<QString, QString> kept;
        for (int row = 0; row < fields->rowCount(); ++row) {
            const QString name = fields->item(row, 0)->text();
            kept.insert(name, mapping->value(name));
        }
        // Cards with nothing in them help nobody: said here, while the fields are in front of
        // the user, instead of at the first card.
        const bool any = std::any_of(kept.cbegin(), kept.cend(), [](const QString& value) { return !value.trimmed().isEmpty(); });
        if (enabled->isChecked() && fields->rowCount() > 0 && !any) {
            connection->setText(Tr("No field has any content yet, so nothing was saved. Choose what goes in at least one field (the word is {expression}), then press Save."));
            return;
        }
        settings.SetValue(Settings::KeyAnkiTransport, enabled->isChecked()
                                                          ? QStringLiteral("ankiconnect")
                                                          : QStringLiteral("none"));
        settings.SetValue(Settings::KeyAnkiConnectUrl, url->text().trimmed());
        settings.SetValue(Settings::KeyAnkiConnectKey, key->text());
        settings.SetValue(Settings::KeyAnkiDeck, deck->currentText().trimmed());
        settings.SetValue(Settings::KeyAnkiModel, model->currentText().trimmed());
        settings.SetValue(Settings::KeyAnkiFields, ReaderApp::CardBuilder::MappingToJson(kept));
        settings.SetValue(Settings::KeyAnkiTags, tags->text().trimmed());
        settings.SetValue(Settings::KeyAnkiDuplicates, duplicates->isChecked());
        settings.SetValue(Settings::KeyAnkiDuplicatesAnywhere, anywhere->isChecked());
        settings.SetValue(Settings::KeyAnkiUpdateExisting, update_existing->isChecked());
        // The note type's first field is what Anki tells notes apart by: recorded while it
        // is known, so that asking "does Anki have this word" needs no extra question.
        if (!field_order->isEmpty()) {
            settings.SetValue(Settings::KeyAnkiKeyField,
                              Settings::KeyFieldValue(model->currentText().trimmed(),
                                                      field_order->first()));
        }
        settings.Sync();
        Miner::Forget();
        dialog.accept();
    });

    fill_table();
    Style::DressDialog(&dialog);
    dialog.exec();
}

} // namespace

std::function<QString()>& ExplainService() {
    static std::function<QString()> where;
    return where;
}

std::function<QString()>& AnkiElsewhere() {
    static std::function<QString()> where;
    return where;
}

std::function<AnkiPlace(const QString& game)>& AnkiPlaceOfGame() {
    static std::function<AnkiPlace(const QString& game)> where;
    return where;
}

std::function<QStringList()>& AnkiDecksOfGames() {
    static std::function<QStringList()> decks;
    return decks;
}

CardScenes& ScenesOfCards() {
    static CardScenes scenes;
    return scenes;
}

std::function<void()>& DictionaryPages() {
    static std::function<void()> open;
    return open;
}

std::function<void(const QString& game, qint64 line)>& BacklogAtLine() {
    static std::function<void(const QString&, qint64)> open;
    return open;
}

std::function<void()>& BacklogPage() {
    static std::function<void()> open;
    return open;
}

std::function<void()>& ExplainPage() {
    static std::function<void()> open;
    return open;
}

std::function<bool(const QString&)>& AddressAsk() {
    static std::function<bool(const QString&)> ask;
    return ask;
}

bool OpenAddress(const QString& address) {
    const QUrl url(address, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() ||
        (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))) {
        return false;
    }
    if (AddressAsk() && !AddressAsk()(address)) {
        return true;
    }
    return QDesktopServices::openUrl(url);
}

// ---- Progress set by hand (reader.progress) ----

/// The routes (or whatever else the game's script offers to mark) with a box each: for
/// progress made in another copy of the game. A box changed is written into the game's memory
/// at once by the script; the game keeps it as it keeps its own progress (the note says how).
static void ProgressWindow(QWidget* parent) {
    auto& engine = Reader::Engine::Instance();
    std::optional<Reader::ProgressList> list = engine.Progress();
    if (!list || list->items.empty()) {
        QMessageBox::information(parent, Tr("Routes and progress"),
                                 Tr("This game has nothing to mark"));
        return;
    }
    QDialog dialog(parent);
    dialog.setWindowTitle(list->title.empty() ? Tr("Routes and progress")
                                              : QString::fromStdString(list->title));
    dialog.resize(560, 640);
    auto* layout = new QVBoxLayout(&dialog);
    auto* intro = new QLabel(Tr("Mark what you've completed elsewhere."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto* tree = new QTreeWidget;
    tree->setHeaderHidden(true);
    tree->setRootIsDecorated(false);
    QFont tree_font = tree->font();
    tree_font.setFamilies(Style::JapaneseFamilies());
    tree->setFont(tree_font);
    layout->addWidget(tree, 1);

    auto* note = new QLabel(QString::fromStdString(list->note));
    note->setWordWrap(true);
    note->setVisible(!list->note.empty());
    layout->addWidget(note);
    auto* status = new QLabel;
    status->setWordWrap(true);
    layout->addWidget(status);

    QHash<QString, QTreeWidgetItem*> rows;
    QHash<QString, QTreeWidgetItem*> groups;
    for (const Reader::ProgressItem& item : list->items) {
        QTreeWidgetItem* under = nullptr;
        if (!item.group.empty()) {
            const QString group = QString::fromStdString(item.group);
            under = groups.value(group);
            if (!under) {
                under = new QTreeWidgetItem(tree, QStringList{group});
                under->setFlags(Qt::ItemIsEnabled);
                QFont bold = tree_font;
                bold.setBold(true);
                under->setFont(0, bold);
                groups.insert(group, under);
            }
        }
        auto* row = under ? new QTreeWidgetItem(under) : new QTreeWidgetItem(tree);
        row->setText(0, QString::fromStdString(item.label));
        row->setData(0, Qt::UserRole, QString::fromStdString(item.id));
        row->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        row->setCheckState(0, item.done ? Qt::Checked : Qt::Unchecked);
        rows.insert(QString::fromStdString(item.id), row);
    }
    tree->expandAll();

    // A mark may change others (a route's light, say): every box shows the game's state.
    bool refreshing = false;
    const auto refresh = [&] {
        const auto now = engine.Progress();
        if (!now) {
            return;
        }
        refreshing = true;
        for (const Reader::ProgressItem& item : now->items) {
            if (QTreeWidgetItem* row = rows.value(QString::fromStdString(item.id))) {
                row->setCheckState(0, item.done ? Qt::Checked : Qt::Unchecked);
            }
        }
        refreshing = false;
    };
    QObject::connect(tree, &QTreeWidget::itemChanged, &dialog,
                     [&](QTreeWidgetItem* row, int) {
                         if (refreshing) {
                             return;
                         }
                         const QString id = row->data(0, Qt::UserRole).toString();
                         if (id.isEmpty()) {
                             return;
                         }
                         const bool done = row->checkState(0) == Qt::Checked;
                         std::string error;
                         if (engine.MarkProgress(id.toStdString(), done, error)) {
                             status->setText((done ? Tr("Completed: %1")
                                                   : Tr("Not completed: %1"))
                                                 .arg(row->text(0)));
                         } else {
                             status->setText(Tr("Couldn't change: %1")
                                                 .arg(QString::fromStdString(error).left(200)));
                         }
                         refresh();
                     });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

bool ProgressOffered() {
    const auto list = Reader::Engine::Instance().Progress();
    return list && !list->items.empty();
}

void RunProgressDialog(QWidget* parent) {
    ProgressWindow(parent);
}

void RunExplainDialog(QWidget* parent) {
    if (const auto& current = ReaderSession::Instance().Current()) {
        Explain(parent, *current);
    }
}

QString ExplainedTranslation(const QString& line) {
    return ReaderApp::Explain::Cache(ExplanationsFile()).TranslationOf(line);
}

void RunBacklogDialog(QWidget* parent) {
    Backlog(parent);
}

void RunStatisticsDialog(QWidget* parent) {
    Statistics(parent);
}

void RunAnkiSetupDialog(QWidget* parent) {
    AnkiSetup(parent);
}

} // namespace ReaderUi
