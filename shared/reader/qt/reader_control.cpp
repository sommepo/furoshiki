// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <exception>
#include <functional>
#include <memory>
#include <vector>
#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QCursor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QPolygonF>
#include <QTableWidget>
#include <QTimer>
#include <QWindow>
#include <QTreeWidget>
#include "reader/qt/host.h"
#include "reader/core/audio_tap.h"
#include "reader/core/engine.h"
#include "reader/core/emulator.h"
#include "reader/core/input_filter.h"
#include "reader/qt/open_line_flow.h"
#include "reader/qt/reader_control.h"
#include "reader/qt/reader_pad.h"
#include "reader/qt/reader_steam.h"
#include "reader/qt/reader_controller.h"
#include "reader/qt/reader_games.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi {

namespace {

constexpr int PointerPress = 0;
constexpr int PointerMove = 1;
constexpr int PointerRelease = 2;

QJsonArray Rect(const QRectF& rect) {
    const auto round = [](qreal value) { return std::round(value * 100.0) / 100.0; };
    return QJsonArray{round(rect.x()), round(rect.y()), round(rect.width()), round(rect.height())};
}

QString Json(const QJsonObject& object) {
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QString Plain(QString text) {
    text.remove(u'&');
    return text;
}

} // namespace

void ReaderControl::StartIfWanted(QMainWindow* main_window, QWidget* render_window,
                                  ReaderController* controller) {
    QString path = qEnvironmentVariable("READER_DESKTOP_CONTROL");
    if (path.isEmpty()) {
        // A companion's channel (Furoshiki's add-ons): the same commands, for a program that
        // runs beside the game, without a test run's ways (the text server, the first start
        // and the window's size go on as always: they look at READER_DESKTOP_CONTROL alone).
        path = qEnvironmentVariable("READER_COMPANION_CONTROL");
    }
    if (path.isEmpty()) {
        return;
    }
    new ReaderControl(path, main_window, render_window, controller);
}

ReaderControl::ReaderControl(const QString& path, QMainWindow* main_window_,
                             QWidget* render_window_, ReaderController* controller_)
    : QObject(main_window_), main_window{main_window_}, render_window{render_window_},
      controller{controller_} {
    QLocalServer::removeServer(path);
    server = new QLocalServer(this);
    if (!server->listen(path)) {
        LOG_ERROR(Frontend, "[Reader] The control channel cannot listen at {}: {}",
                  path.toStdString(), server->errorString().toStdString());
        return;
    }
    LOG_INFO(Frontend, "[Reader] Control channel at {}", path.toStdString());
    connect(server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket* socket = server->nextPendingConnection()) {
            connections.insert(socket, {});
            connect(socket, &QLocalSocket::readyRead, this, [this, socket] { OnData(socket); });
            connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
                connections.remove(socket);
                socket->deleteLater();
            });
            OnData(socket);
        }
    });
}

void ReaderControl::OnData(QLocalSocket* socket) {
    auto found = connections.find(socket);
    if (found == connections.end()) {
        return;
    }
    found->buffer += socket->readAll();
    while (true) {
        const qsizetype end = found->buffer.indexOf('\n');
        if (end < 0) {
            break;
        }
        const QString line = QString::fromUtf8(found->buffer.left(end)).trimmed();
        found->buffer.remove(0, end + 1);
        if (!line.isEmpty()) {
            found->commands.append(line);
        }
    }
    Pump(socket);
}

void ReaderControl::Pump(QLocalSocket* socket) {
    auto found = connections.find(socket);
    if (found == connections.end() || found->busy || found->commands.isEmpty()) {
        return;
    }
    found->busy = true;
    const QString command = found->commands.takeFirst();
    const QPointer<QLocalSocket> alive(socket);
    Run(command, [this, alive](const QString& answer) {
        if (!alive) {
            return;
        }
        alive->write(answer.toUtf8() + '\n');
        alive->flush();
        auto connection = connections.find(alive.data());
        if (connection != connections.end()) {
            connection->busy = false;
            // The next command after this one has gone through the event loop: a click's
            // effects are in place before what follows is run.
            QTimer::singleShot(0, this, [this, alive] {
                if (alive) {
                    Pump(alive.data());
                }
            });
        }
    });
}

void ReaderControl::SendPointer(const QPointF& position, int kind,
                                Qt::KeyboardModifiers modifiers, Qt::MouseButton with) {
    pointer_at = position;
    const QPoint local = position.toPoint();
    const QPoint global = render_window->mapToGlobal(local);
    // Where the pointer is, for whoever asks where it is now rather than where the event was.
    SetPointerPositionForTests(global);
    const QEvent::Type type = kind == PointerPress     ? QEvent::MouseButtonPress
                              : kind == PointerRelease ? QEvent::MouseButtonRelease
                                                       : QEvent::MouseMove;
    const Qt::MouseButton button = kind == PointerMove ? Qt::NoButton : with;
    const Qt::MouseButtons buttons = kind == PointerPress ? with : Qt::NoButton;
    // To the game's display surface where an emulator draws into a window of its own embedded
    // in the main window (PCSX2's DisplaySurface): a real pointer's events arrive there and the
    // reader takes them; to the render window otherwise.
    for (QWindow* window : QGuiApplication::allWindows()) {
        if (window->isVisible() &&
            QString::fromLatin1(window->metaObject()->className()) == QStringLiteral("DisplaySurface")) {
            QMouseEvent event(type, QPointF(window->mapFromGlobal(global)), QPointF(global), button,
                              buttons, modifiers);
            QCoreApplication::sendEvent(window, &event);
            return;
        }
    }
    QMouseEvent event(type, QPointF(local), QPointF(global), button, buttons, modifiers);
    QCoreApplication::sendEvent(render_window, &event);
}

QString ReaderControl::Status() const {
    auto& session = ReaderSession::Instance();
    QJsonObject root;
    root.insert(QStringLiteral("active"), session.IsActive());
    // Game frames counted so far: says whether the game is going on.
    root.insert(QStringLiteral("frame"), static_cast<qint64>(Reader::Engine::Instance().Frame()));
    root.insert(QStringLiteral("title_id"), session.GameKey());
    root.insert(QStringLiteral("title"), session.GameTitle());
    const ProfileStatus& profile = session.Profile();
    root.insert(QStringLiteral("profile"),
                QJsonObject{{QStringLiteral("loaded"), profile.loaded},
                            {QStringLiteral("hooks"), profile.hooks},
                            {QStringLiteral("error"), profile.error}});
    if (session.Current()) {
        root.insert(QStringLiteral("current"),
                    QJsonObject{{QStringLiteral("id"), session.Current()->backlog_id},
                                {QStringLiteral("speaker"), session.Current()->line.speaker},
                                {QStringLiteral("text"), session.Current()->line.text},
                                {QStringLiteral("window"), session.Current()->line.window},
                                {QStringLiteral("source"), session.Current()->line.source_id},
                                {QStringLiteral("audio"), session.Current()->line.audio_position},
                                {QStringLiteral("read_before"), controller->LineReadBefore()}});
    }
    if (session.CurrentChoices()) {
        root.insert(QStringLiteral("choices"), session.CurrentChoices()->line.text);
    }
    if (session.SessionActivity()) {
        root.insert(QStringLiteral("session"),
                    QJsonObject{{QStringLiteral("characters"), session.SessionActivity()->characters},
                                {QStringLiteral("lines"), session.SessionActivity()->lines},
                                {QStringLiteral("active_ms"), session.SessionActivity()->active_ms}});
    }
    root.insert(QStringLiteral("window"),
                QJsonArray{render_window->width(), render_window->height()});
    root.insert(QStringLiteral("render_visible"), render_window->isVisible());
    root.insert(QStringLiteral("picture"), Rect(controller->PictureArea()));

    QJsonArray texts;
    for (const ReaderApp::PlacedText& text : controller->Placed()) {
        QJsonArray characters;
        for (const ReaderApp::PlacedText::Glyph& glyph : text.characters) {
            characters.append(QJsonObject{{QStringLiteral("offset"), glyph.offset},
                                          {QStringLiteral("row"), glyph.row},
                                          {QStringLiteral("cell"), Rect(glyph.drawn)}});
        }
        texts.append(QJsonObject{{QStringLiteral("window"), text.window},
                                 {QStringLiteral("id"), text.presented.backlog_id},
                                 {QStringLiteral("text"), text.presented.line.text},
                                 {QStringLiteral("box"), Rect(text.box)},
                                 {QStringLiteral("rows"), Rect(text.rows)},
                                 {QStringLiteral("characters"), characters}});
    }
    root.insert(QStringLiteral("texts"), texts);

    const ReaderOverlay* overlay = controller->Overlay();
    QJsonArray marks;
    for (const QRectF& mark : overlay->Marks()) {
        marks.append(Rect(mark));
    }
    root.insert(QStringLiteral("overlay"),
                QJsonObject{{QStringLiteral("visible"), overlay->isVisible()},
                            {QStringLiteral("geometry"), Rect(overlay->geometry())},
                            {QStringLiteral("marks"), marks},
                            {QStringLiteral("session"), overlay->SessionLine()},
                            {QStringLiteral("stats_paused_mark"), overlay->PauseMark()},
                            {QStringLiteral("message"), overlay->Message()}});

    const LookupPopup* popup = controller->Lookups().Popup();
    QJsonObject popup_state{{QStringLiteral("open"), popup->IsOpen()}};
    if (popup->IsOpen()) {
        const QPoint origin =
            popup->Box().topLeft() - render_window->mapToGlobal(QPoint(0, 0));
        const auto in_box = [within = popup->BoxInWindow().topLeft()](const QRect& box) {
            return Rect(box.isNull() ? box : box.translated(-within));
        };
        popup_state.insert(QStringLiteral("rect"), Rect(QRectF(origin, popup->Box().size())));
        popup_state.insert(QStringLiteral("text"), popup->PlainText());
        QJsonArray boxes;
        for (int i = 0; i < popup->ResultCount(); ++i) {
            using State = LookupPopup::CardState;
            const State state = popup->GetCardState(i);
            boxes.append(QJsonObject{
                {QStringLiteral("state"), state == State::Add        ? QStringLiteral("add")
                                          : state == State::Working  ? QStringLiteral("working")
                                          : state == State::Checking ? QStringLiteral("checking")
                                          : state == State::Away     ? QStringLiteral("away")
                                                                     : QStringLiteral("in-deck")},
                {QStringLiteral("add"), in_box(popup->AddBox(i))},
                {QStringLiteral("book"), in_box(popup->BookBox(i))}});
        }
        popup_state.insert(QStringLiteral("results"), boxes);
        popup_state.insert(QStringLiteral("scrolled"), popup->Scrolled());
    }
    root.insert(QStringLiteral("popup"), popup_state);
    const AudioPrompt* prompt = controller->Lookups().Prompt();
    QJsonObject asking{{QStringLiteral("up"), controller->Lookups().IsAsking()}};
    if (prompt->isVisible()) {
        const QPoint origin =
            prompt->mapToGlobal(QPoint(0, 0)) - render_window->mapToGlobal(QPoint(0, 0));
        asking.insert(QStringLiteral("rect"), Rect(QRectF(origin, prompt->size())));
        asking.insert(QStringLiteral("playing"), prompt->IsPlaying());
    }
    root.insert(QStringLiteral("question"), asking);
    root.insert(QStringLiteral("dialog"), QApplication::activeModalWidget() != nullptr);
    return Json(root);
}

QString ReaderControl::DescribeDialog() const {
    QWidget* dialog = QApplication::activeModalWidget();
    if (!dialog) {
        return QStringLiteral("{}");
    }
    QJsonObject root{{QStringLiteral("class"), QString::fromLatin1(dialog->metaObject()->className())},
                     {QStringLiteral("title"), dialog->windowTitle()},
                     {QStringLiteral("size"), QJsonArray{dialog->width(), dialog->height()}}};
    QJsonArray labels;
    for (const QLabel* label : dialog->findChildren<QLabel*>()) {
        if (label->isVisible() && !label->text().isEmpty()) {
            labels.append(label->text());
        }
    }
    root.insert(QStringLiteral("labels"), labels);
    QJsonArray buttons;
    for (const QAbstractButton* button : dialog->findChildren<QAbstractButton*>()) {
        if (button->isVisible() && !button->text().isEmpty()) {
            buttons.append(QJsonObject{{QStringLiteral("text"), Plain(button->text())},
                                       {QStringLiteral("checked"), button->isChecked()},
                                       {QStringLiteral("enabled"), button->isEnabled()}});
        }
    }
    root.insert(QStringLiteral("buttons"), buttons);
    QJsonArray edits;
    for (const QLineEdit* edit : dialog->findChildren<QLineEdit*>()) {
        if (edit->isVisible()) {
            edits.append(edit->text());
        }
    }
    root.insert(QStringLiteral("edits"), edits);
    QJsonArray lists;
    for (const QListWidget* list : dialog->findChildren<QListWidget*>()) {
        QJsonArray items;
        for (int i = 0; i < std::min(list->count(), 12); ++i) {
            items.append(list->item(i)->text());
        }
        lists.append(QJsonObject{{QStringLiteral("count"), list->count()},
                                 {QStringLiteral("items"), items}});
    }
    root.insert(QStringLiteral("lists"), lists);
    QJsonArray trees;
    for (const QTreeWidget* tree : dialog->findChildren<QTreeWidget*>()) {
        QJsonArray rows;
        for (int i = 0; i < std::min(tree->topLevelItemCount(), 8); ++i) {
            QStringList columns;
            for (int column = 0; column < tree->columnCount(); ++column) {
                columns.append(tree->topLevelItem(i)->text(column));
            }
            rows.append(columns.join(QStringLiteral(" | ")));
        }
        trees.append(QJsonObject{{QStringLiteral("count"), tree->topLevelItemCount()},
                                 {QStringLiteral("rows"), rows}});
    }
    root.insert(QStringLiteral("trees"), trees);
    QJsonArray tables;
    for (const QTableWidget* table : dialog->findChildren<QTableWidget*>()) {
        QJsonArray rows;
        for (int row = 0; row < table->rowCount(); ++row) {
            QString value;
            if (const auto* combo = qobject_cast<QComboBox*>(table->cellWidget(row, 1))) {
                value = combo->currentText();
            }
            rows.append(QString(table->item(row, 0)->text() + QStringLiteral(" = ") + value));
        }
        tables.append(rows);
    }
    root.insert(QStringLiteral("tables"), tables);
    return Json(root);
}

QImage ReaderControl::Compose(const QImage& frame, bool pointer) const {
    // What a player would see: the game's picture where the window shows it, and over it
    // what the reader draws and the popup.
    QImage canvas(render_window->size(), QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::black);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    // The whole window where the emulator can give it (both of a console's screens as the
    // window shows them); the game's picture where it is drawn otherwise.
    const QImage window = controller->WindowPicture();
    if (!window.isNull()) {
        painter.drawImage(canvas.rect(), window);
    } else if (!frame.isNull()) {
        painter.drawImage(controller->PictureArea(), frame);
    }
    ReaderOverlay* overlay = controller->Overlay();
    if (overlay->isVisible()) {
        painter.drawPixmap(0, 0, overlay->grab());
    }
    LookupPopup* popup = controller->Lookups().Popup();
    if (popup->IsOpen()) {
        // Where the reader placed it (a stand-in screen may show it elsewhere).
        const QVariant placed = popup->property("placed_at");
        const QRect box = popup->BoxInWindow();
        painter.drawPixmap((placed.isValid() ? placed.toPoint()
                                             : popup->mapToGlobal(QPoint(0, 0)) - render_window->mapToGlobal(QPoint(0, 0))) +
                               box.topLeft(),
                           popup->grab(box));
    }
    AudioPrompt* prompt = controller->Lookups().Prompt();
    if (prompt->isVisible()) {
        painter.drawPixmap(prompt->mapToGlobal(QPoint(0, 0)) - render_window->mapToGlobal(QPoint(0, 0)),
                           prompt->grab());
    }
    if (pointer && pointer_at.x() >= 0) {
        // An arrow where the channel put the pointer (the stand-in screen draws none).
        const QPointF p = pointer_at;
        const QPolygonF arrow({p, p + QPointF(0, 19), p + QPointF(5, 14), p + QPointF(9, 22),
                               p + QPointF(12, 21), p + QPointF(8, 13), p + QPointF(14, 13)});
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(20, 20, 30), 1.2));
        painter.setBrush(Qt::white);
        painter.drawPolygon(arrow);
    }
    painter.end();
    return canvas;
}

void ReaderControl::Grab(const QString& file, const Reply& reply) {
    controller->CaptureFrame(1920, [this, file, reply](const QImage& frame) {
        const QImage canvas = Compose(frame, false);
        reply(canvas.save(file) ? QStringLiteral("OK %1%2").arg(file, frame.isNull()
                                                                          ? QStringLiteral(" (no frame)")
                                                                          : QString())
                                : QStringLiteral("ERR cannot write ") + file);
    });
}

void ReaderControl::Record(const QString& folder, int ms, int fps, const Reply& reply) {
    // The game's frame is asked for again whenever the last one has come; the reader's layer
    // and the popup are drawn at every tick, so the mark's glide is seen as it is drawn.
    struct Take {
        QImage frame;
        bool asking = false;
        std::vector<QImage> pictures;
        QTimer timer;
        QElapsedTimer clock;
    };
    auto take = std::make_shared<Take>();
    QDir().mkpath(folder);
    const int interval = std::max(10, 1000 / std::clamp(fps, 1, 60));
    take->timer.setInterval(interval);
    take->clock.start();
    QObject::connect(&take->timer, &QTimer::timeout, this, [this, take, folder, ms, reply] {
        if (!take->asking) {
            take->asking = true;
            controller->CaptureFrame(1920, [take](const QImage& frame) {
                if (!frame.isNull()) {
                    take->frame = frame;
                }
                take->asking = false;
            });
        }
        take->pictures.push_back(Compose(take->frame, true));
        if (take->clock.elapsed() < ms) {
            return;
        }
        take->timer.stop();
        int written = 0;
        for (const QImage& picture : take->pictures) {
            if (picture.save(QStringLiteral("%1/f%2.png").arg(folder).arg(written, 4, 10, QLatin1Char('0')))) {
                ++written;
            }
        }
        reply(QStringLiteral("OK %1 pictures in %2").arg(written).arg(folder));
        // The timer's connection holds `take`: let it go, but not from inside its own timeout.
        QTimer::singleShot(0, this, [take] { take->timer.disconnect(); });
    });
    // The first frame before the first tick.
    take->asking = true;
    controller->CaptureFrame(1920, [take](const QImage& frame) {
        take->frame = frame;
        take->asking = false;
        take->timer.start();
    });
}

void ReaderControl::Run(const QString& command, const Reply& reply) {
    const QStringList parts = command.split(u' ', Qt::SkipEmptyParts);
    const QString name = parts.value(0);
    const QString rest = command.mid(name.size()).trimmed();
    const auto number = [&parts](int index) { return parts.value(index).toDouble(); };
    const auto ok = [&reply](const QString& text = {}) {
        reply(text.isEmpty() ? QStringLiteral("OK") : QStringLiteral("OK ") + text);
    };
    try {
        // A place on the picture is two numbers.
        if (name == QStringLiteral("click") || name == QStringLiteral("right-click") ||
            name == QStringLiteral("press") || name == QStringLiteral("release") ||
            name == QStringLiteral("move")) {
            bool x = false, y = false;
            (void)parts.value(1).toDouble(&x);
            (void)parts.value(2).toDouble(&y);
            if (!x || !y) {
                reply(QStringLiteral("ERR %1 X Y").arg(name));
                return;
            }
        }
        // The console's own commands first (qt/host.cpp): its buttons, its menu, its memory;
        // a fork may answer one of the commands below in its own way there.
        if (HostCommand(name, parts, rest, reply, this)) {
            return;
        }
        if (name == QStringLiteral("answer")) {
            // Which answer of the choice on screen the profile says the cursor is on.
            const auto cursor = Reader::Engine::Instance().Cursor();
            ok(cursor ? QStringLiteral("%1%2").arg(cursor->index).arg(cursor->horizontal ? QStringLiteral(" horizontal") : QString())
                      : QStringLiteral("none"));
        } else if (name == QStringLiteral("status")) {
            ok(Status());
        } else if (name == QStringLiteral("click")) {
            const QPointF at(number(1), number(2));
            SendPointer(at, PointerPress, Qt::NoModifier);
            SendPointer(at, PointerRelease, Qt::NoModifier);
            ok();
        } else if (name == QStringLiteral("right-click")) {
            // right-click X Y [MS]: held a moment, as a game reads its mouse once a frame.
            const QPointF at(number(1), number(2));
            const int hold = parts.size() > 3 ? parts.value(3).toInt() : 60;
            SendPointer(at, PointerPress, Qt::NoModifier, Qt::RightButton);
            QTimer::singleShot(hold, this, [this, at, reply] {
                SendPointer(at, PointerRelease, Qt::NoModifier, Qt::RightButton);
                reply(QStringLiteral("OK"));
            });
        } else if (name == QStringLiteral("press")) {
            SendPointer(QPointF(number(1), number(2)), PointerPress, Qt::NoModifier);
            ok();
        } else if (name == QStringLiteral("release")) {
            SendPointer(QPointF(number(1), number(2)), PointerRelease, Qt::NoModifier);
            ok();
        } else if (name == QStringLiteral("move")) {
            SendPointer(QPointF(number(1), number(2)), PointerMove, Qt::NoModifier);
            ok();
        } else if (name == QStringLiteral("key")) {
            // A key of the keyboard, held for a moment: the game's buttons are bound to keys.
            const QKeySequence sequence(parts.value(1));
            if (sequence.isEmpty()) {
                reply(QStringLiteral("ERR unknown key"));
                return;
            }
            const int key = sequence[0].key();
            const int hold = parts.size() > 2 ? parts.value(2).toInt() : 100;
            QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier);
            QCoreApplication::sendEvent(render_window, &down);
            QTimer::singleShot(hold, this, [this, key, reply] {
                QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier);
                QCoreApplication::sendEvent(render_window, &up);
                reply(QStringLiteral("OK"));
            });
        } else if (name == QStringLiteral("pad")) {
            // pad BIT [MS]: a button of the console, by its bit in its button word (as
            // reader/core/console.h numbers them), held a moment.
            const int bit = parts.value(1).toInt();
            const int hold = parts.size() > 2 ? parts.value(2).toInt() : 100;
            Reader::Emu::PressButton(bit, true);
            QTimer::singleShot(hold, this, [bit, reply] {
                Reader::Emu::PressButton(bit, false);
                reply(QStringLiteral("OK"));
            });
        } else if (name == QStringLiteral("lua")) {
            // lua CODE: a piece of Lua in the profile's own state (mem, text, reader).
            std::string output;
            const bool fine = Reader::Engine::Instance().Execute(rest.toStdString(), output);
            reply((fine ? QStringLiteral("OK ") : QStringLiteral("ERR ")) +
                  QString::fromStdString(output).replace(u'\n', QStringLiteral("\\n")));
        } else if (name == QStringLiteral("next-choice")) {
            // next-choice: starts going on to the next choice, or stops it; "next-choice ?"
            // only says whether it is going.
            if (parts.value(1) != QStringLiteral("?")) {
                Reader::Emu::ToggleNextChoice();
            }
            ok(parts.value(1) != QStringLiteral("?") ? QStringLiteral("asked")
               : Reader::Emu::GoingToNextChoice() ? QStringLiteral("going") : QStringLiteral("not going"));
        } else if (name == QStringLiteral("skip-read")) {
            // skip-read: starts going on to the first line that was not read before, or stops it;
            // "skip-read ?" only says whether it is going.
            if (parts.value(1) != QStringLiteral("?")) {
                controller->SkipToUnread();
            }
            ok(parts.value(1) != QStringLiteral("?") ? QStringLiteral("asked")
               : Reader::Emu::SkippingToUnread() ? QStringLiteral("going") : QStringLiteral("not going"));
        } else if (name == QStringLiteral("progress")) {
            // progress: what the game's script offers to mark, one "id done|- label" a line;
            // "progress ID on|off" marks one (reader.progress).
            auto& engine = Reader::Engine::Instance();
            QString out;
            if (parts.size() >= 3) {
                std::string error;
                if (!engine.MarkProgress(parts.value(1).toStdString(),
                                         parts.value(2) == QStringLiteral("on"), error)) {
                    out = QStringLiteral("not marked: %1\n").arg(QString::fromStdString(error));
                }
            }
            if (const auto list = engine.Progress()) {
                for (const Reader::ProgressItem& item : list->items) {
                    out += QStringLiteral("%1 %2 %3\n")
                               .arg(QString::fromStdString(item.id),
                                    item.done ? QStringLiteral("done") : QStringLiteral("-"),
                                    QString::fromStdString(item.label));
                }
            } else {
                out += QStringLiteral("nothing offered");
            }
            ok(out.trimmed());
        } else if (name == QStringLiteral("audio")) {
            // The audio history: how much was kept, and how loud its last five seconds are.
            Reader::AudioTap& tap = Reader::AudioTap::Instance();
            const u64 end = tap.Position();
            const u64 span = Reader::AudioTap::SampleRate * 5;
            u64 from = 0;
            const std::vector<s16> last = tap.Read(end > span ? end - span : 0, end, from);
            int peak = 0;
            for (const s16 sample : last) {
                peak = std::max(peak, std::abs(static_cast<int>(sample)));
            }
            QJsonObject out;
            out[QStringLiteral("enabled")] = tap.IsEnabled();
            out[QStringLiteral("frames")] = static_cast<qint64>(end);
            out[QStringLiteral("peak")] = peak;
            ok(QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
        } else if (name == QStringLiteral("steam-report")) {
            // steam-report HEX: as if a Steam Controller had sent this report; the answer says
            // what the bridge has done so far. "steam-report" alone only asks.
            if (!rest.isEmpty()) {
                controller->Steam()->InjectReport(QByteArray::fromHex(rest.toLatin1()));
            }
            ok(controller->Steam()->Describe());
        } else if (name == QStringLiteral("back-button")) {
            // back-button N: as if back button N (1 to 5) of a controller had been pressed.
            controller->Pad()->Inject(parts.value(1).toInt());
            ok(QStringLiteral("%1 controller(s) with back buttons; game paused by the user: %2")
                   .arg(controller->Pad()->Sources())
                   .arg(controller->GamePausedByUser() ? QStringLiteral("yes") : QStringLiteral("no")));
        } else if (name == QStringLiteral("cursor-button")) {
            // The cursor's button as an emulated controller would report it: down or up.
            auto& filter = Reader::InputFilter::Instance();
            const int button = ReaderSession::Instance().Settings().CursorButton();
            const bool taken = filter.OnButton(this, static_cast<std::size_t>(std::max(button, 0)),
                                               parts.value(1) == QStringLiteral("down"));
            ok(taken ? QStringLiteral("taken") : QStringLiteral("passed to the game"));
        } else if (name == QStringLiteral("pad-button")) {
            // pad-button N: any button (the number the reader's input filter hears for it,
            // console.h) as an emulated controller would report it: a press and its release.
            auto& filter = Reader::InputFilter::Instance();
            const auto button = static_cast<std::size_t>(std::max(parts.value(1).toInt(), 0));
            const bool taken = filter.OnButton(this, button, true);
            filter.OnButton(this, button, false);
            ok(taken ? QStringLiteral("taken") : QStringLiteral("passed to the game"));
        } else if (name == QStringLiteral("stick")) {
            // A stick: which (0 left, 1 right), then x and y from -1 to 1, up being positive.
            const bool taken = Reader::InputFilter::Instance().OnStick(
                static_cast<std::size_t>(parts.value(1).toInt()), static_cast<float>(number(2)),
                static_cast<float>(number(3)));
            ok(taken ? QStringLiteral("taken") : QStringLiteral("passed to the game"));
        } else if (name == QStringLiteral("stick-press")) {
            auto& filter = Reader::InputFilter::Instance();
            const bool down = filter.OnButton(this, 4, true);
            const bool up = filter.OnButton(this, 4, false);
            ok(down && up ? QStringLiteral("taken") : QStringLiteral("passed to the game"));
        } else if (name == QStringLiteral("cursor")) {
            const StickCursor* cursor = controller->Cursor();
            ok(Json(QJsonObject{{QStringLiteral("active"), cursor->IsActive()},
                                {QStringLiteral("x"), cursor->Position().x()},
                                {QStringLiteral("y"), cursor->Position().y()}}));
        } else if (name == QStringLiteral("resize")) {
            // The main window, to a size of the render window: W H.
            const QSize wanted(static_cast<int>(number(1)), static_cast<int>(number(2)));
            main_window->resize(main_window->size() + wanted - render_window->size());
            ok();
        } else if (name == QStringLiteral("toplevels")) {
            QJsonArray windows;
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                if (!widget->isVisible()) {
                    continue;
                }
                QJsonObject window{{QStringLiteral("class"),
                                    QString::fromLatin1(widget->metaObject()->className())},
                                   {QStringLiteral("title"), widget->windowTitle()},
                                   {QStringLiteral("geometry"), Rect(widget->geometry())}};
                if (const auto* popup = qobject_cast<LookupPopup*>(widget)) {
                    window.insert(QStringLiteral("text"), popup->PlainText());
                }
                windows.append(window);
            }
            ok(QString::fromUtf8(QJsonDocument(windows).toJson(QJsonDocument::Compact)));
        } else if (name == QStringLiteral("toplevel-grab")) {
            // A visible window by its class name, then the file.
            const QString wanted = parts.value(1);
            const QString file = rest.mid(wanted.size()).trimmed();
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                if (widget->isVisible() &&
                    QString::fromLatin1(widget->metaObject()->className()).endsWith(wanted)) {
                    ok(widget->grab().save(file) ? file : QStringLiteral("(not written)"));
                    return;
                }
            }
            reply(QStringLiteral("ERR no such window"));
        } else if (name == QStringLiteral("wait")) {
            QTimer::singleShot(std::clamp(parts.value(1).toInt(), 0, 60000), this,
                               [reply] { reply(QStringLiteral("OK")); });
        } else if (name == QStringLiteral("grab")) {
            Grab(rest, reply);
        } else if (name == QStringLiteral("open-line")) {
            // open-line down|up|tap|say: the action's button, or how the line stands. at N: an open one
            // stands still at N of its way (0 to 1), to look at how it moves. type own|game: which letters.
            const QString what = parts.value(1);
            if (what == QStringLiteral("down") || what == QStringLiteral("up")) {
                controller->HoldAction(QStringLiteral("reader_open_line"), what == QStringLiteral("down"));
            } else if (what == QStringLiteral("tap")) {
                controller->RunAction(QStringLiteral("reader_open_line"));
            } else if (what == QStringLiteral("type")) {
                controller->OpenedLine().OwnType(parts.value(2) == QStringLiteral("own"));
            } else if (what == QStringLiteral("at")) {
                controller->OpenedLine().StandAt(parts.value(2).toDouble());
            }
            ok(controller->OpenedLine().Said());
        } else if (name == QStringLiteral("record")) {
            // record DIR MS [FPS]: pictures of what a player sees for the README's demos.
            Record(parts.value(1), parts.value(2).toInt(), parts.size() > 3 ? parts.value(3).toInt() : 30,
                   reply);
        } else if (name == QStringLiteral("shot")) {
            controller->CaptureFrame(1920, [rest, reply](const QImage& frame) {
                reply(!frame.isNull() && frame.save(rest) ? QStringLiteral("OK ") + rest
                                                          : QStringLiteral("ERR no frame"));
            });
        } else if (name == QStringLiteral("grab-window")) {
            // The emulator's picture is OpenGL's and not in a widget's grab.
            RequestSurfaceGrab(rest);
            ok(rest);
        } else if (name == QStringLiteral("action")) {
            // Not from here: a window of the reader's runs a loop of its own until it is
            // closed, and this command is answered before that.
            QTimer::singleShot(0, controller, [this, rest] { controller->TriggerAction(rest); });
            ok();
        } else if (name == QStringLiteral("line-voice")) {
            // line-voice [press|end|save FILE]: the newest line's voice played again (the
            // action reader_line_audio), and what it does now as JSON; FILE gets the sound as it is
            // played, as a WAV.
            LineVoice& voice = controller->Voice();
            const QString& what = parts.value(1);
            if (what == QStringLiteral("press")) {
                controller->RunAction(QStringLiteral("reader_line_audio"));
            } else if (what == QStringLiteral("end")) {
                voice.End();
            }
            ok(voice.Describe(what == QStringLiteral("save") ? parts.value(2) : QString()));
        } else if (name == QStringLiteral("lookup")) {
            // lookup TEXT: what a lookup at the start of TEXT finds while the running game runs
            // (its names dictionary used and first), as JSON: each headword, its reading, its
            // dictionaries, and whether it is a name of this game.
            auto& session = ReaderSession::Instance();
            QJsonArray found;
            for (const ReaderApp::LookupResult& result : session.Lookup().Lookup(rest, 8, session.NamesKey())) {
                QJsonArray dictionaries;
                for (const ReaderApp::TermEntry& entry : result.entries) {
                    dictionaries.append(entry.dictionary);
                }
                found.append(QJsonObject{{QStringLiteral("expression"), result.expression},
                                         {QStringLiteral("reading"), result.reading},
                                         {QStringLiteral("dictionaries"), dictionaries},
                                         {QStringLiteral("name"), !result.entries.isEmpty() &&
                                                                      result.entries.first().scoped}});
            }
            ok(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("game"), session.GameKey()},
                                                           {QStringLiteral("results"), found}})
                                     .toJson(QJsonDocument::Compact)));
        } else if (name == QStringLiteral("dialog")) {
            ok(DescribeDialog());
        } else if (name == QStringLiteral("dialog-grab")) {
            QWidget* dialog = QApplication::activeModalWidget();
            if (dialog && dialog->grab().save(rest)) {
                ok(rest);
            } else {
                reply(QStringLiteral("ERR no window to grab"));
            }
        } else if (name == QStringLiteral("dialog-button")) {
            QWidget* dialog = QApplication::activeModalWidget();
            QAbstractButton* wanted = nullptr;
            if (dialog) {
                for (QAbstractButton* button : dialog->findChildren<QAbstractButton*>()) {
                    if (button->isVisible() && Plain(button->text()).contains(rest)) {
                        wanted = button;
                        break;
                    }
                }
            }
            if (!wanted) {
                reply(QStringLiteral("ERR no such button"));
                return;
            }
            QTimer::singleShot(0, wanted, [wanted] { wanted->click(); });
            ok(Plain(wanted->text()));
        } else if (name == QStringLiteral("dialog-select")) {
            // Makes the first row of a list or tree in the open window whose text has TEXT the
            // current one, as a click on it would.
            QWidget* dialog = QApplication::activeModalWidget();
            if (dialog) {
                for (QTreeWidget* tree : dialog->findChildren<QTreeWidget*>()) {
                    const auto found = tree->findItems(rest, Qt::MatchContains | Qt::MatchRecursive);
                    if (!found.isEmpty()) {
                        tree->setCurrentItem(found.first());
                        tree->scrollToItem(found.first());
                        ok(found.first()->text(0).section(u'\n', 0, 0));
                        return;
                    }
                }
                for (QListWidget* list : dialog->findChildren<QListWidget*>()) {
                    const auto found = list->findItems(rest, Qt::MatchContains);
                    if (!found.isEmpty()) {
                        list->setCurrentItem(found.first());
                        ok(found.first()->text().section(u'\n', 0, 0));
                        return;
                    }
                }
            }
            reply(QStringLiteral("ERR no such row"));
        } else if (name == QStringLiteral("dialog-close")) {
            if (QWidget* dialog = QApplication::activeModalWidget()) {
                QTimer::singleShot(0, dialog, [dialog] { dialog->close(); });
                ok();
            } else {
                reply(QStringLiteral("ERR no window open"));
            }
        } else if (name == QStringLiteral("dialog-click")) {
            // A click at a point of the reader's window that is open: X Y, in its own
            // coordinates.
            QWidget* dialog = QApplication::activeModalWidget();
            QWidget* target = dialog ? dialog->childAt(QPoint(static_cast<int>(number(1)),
                                                              static_cast<int>(number(2))))
                                     : nullptr;
            if (!target) {
                reply(QStringLiteral("ERR nothing there"));
                return;
            }
            const QPoint local = target->mapFrom(dialog, QPoint(static_cast<int>(number(1)),
                                                                static_cast<int>(number(2))));
            const QPoint global = target->mapToGlobal(local);
            for (const QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, QPointF(local), QPointF(global), Qt::LeftButton,
                                  type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                                  Qt::NoModifier);
                QCoreApplication::sendEvent(target, &event);
            }
            ok(QString::fromLatin1(target->metaObject()->className()));
        } else if (name == QStringLiteral("popup-add") || name == QStringLiteral("popup-book")) {
            LookupPopup* popup = controller->Lookups().Popup();
            const int index = parts.value(1).toInt();
            const QRect box = name == QStringLiteral("popup-add") ? popup->AddBox(index)
                                                                  : popup->BookBox(index);
            if (!popup->IsOpen() || box.isNull()) {
                reply(QStringLiteral("ERR no such box"));
                return;
            }
            const QPoint local = box.center();
            for (const QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, QPointF(local), QPointF(popup->mapToGlobal(local)),
                                  Qt::LeftButton,
                                  type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                                  Qt::NoModifier);
                QCoreApplication::sendEvent(popup, &event);
            }
            ok();
        } else if (name == QStringLiteral("window-click") || name == QStringLiteral("window-move")) {
            // The pointer at a point of the main window, X Y: on a menu that lies over the game.
            const QPoint at(static_cast<int>(number(1)), static_cast<int>(number(2)));
            QWidget* target = main_window->childAt(at);
            if (!target) {
                reply(QStringLiteral("ERR nothing there"));
                return;
            }
            const QPoint local = target->mapFrom(main_window, at);
            const QPoint global = main_window->mapToGlobal(at);
            for (const QEvent::Type type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, QPointF(local), QPointF(global), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                                  type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(target, &event);
                if (name == QStringLiteral("window-move")) {
                    break;
                }
            }
            ok(QString::fromLatin1(target->metaObject()->className()));
        } else if (name == QStringLiteral("popup-say")) {
            // The controller's play button on the open popup's page: a word's audio, or a kept line.
            controller->Lookups().Popup()->PadSay();
            ok();
        } else if (name == QStringLiteral("badge")) {
            // A game list picture as the game of this ID would get it.
            QPixmap picture(128, 128);
            picture.fill(QColor(0x4A, 0x6A, 0x8A));
            const QString file = rest.mid(parts.value(1).size()).trimmed();
            const QString id = parts.value(1);
            ok(QStringLiteral("covered=%1 %2")
                   .arg(Games::Covers(id))
                   .arg(Games::Badged(picture, id).save(file) ? file : QStringLiteral("(not written)")));
        } else if (name == QStringLiteral("menu")) {
            // The reader's actions as they are now.
            controller->TriggerAction(QStringLiteral("reader_refresh_menu"));
            QJsonArray entries;
            const std::function<void(const QMenu*, const QString&)> walk =
                [&entries, &walk](const QMenu* menu, const QString& indent) {
                    for (const QAction* action : menu->actions()) {
                        if (action->isSeparator()) {
                            continue;
                        }
                        entries.append(QString(indent + Plain(action->text()) +
                                               (action->isChecked() ? QStringLiteral(" [x]") : QString()) +
                                               (action->isEnabled() ? QString() : QStringLiteral(" (off)"))));
                        if (action->menu()) {
                            walk(action->menu(), indent + QStringLiteral("  "));
                        }
                    }
                };
            walk(controller->Menu(), QString());
            ok(QString::fromUtf8(QJsonDocument(entries).toJson(QJsonDocument::Compact)));
        } else if (name == QStringLiteral("answer")) {
            // The question about a card's audio: listen, keep or drop.
            AudioPrompt* prompt = controller->Lookups().Prompt();
            QAbstractButton* wanted = nullptr;
            const QList<QAbstractButton*> buttons = prompt->findChildren<QAbstractButton*>();
            const int index = rest == QStringLiteral("listen") ? 0
                              : rest == QStringLiteral("keep") ? 1
                              : rest == QStringLiteral("drop") ? 2
                                                               : -1;
            if (prompt->isVisible() && index >= 0 && index < buttons.size()) {
                wanted = buttons.at(index);
            }
            if (!wanted) {
                reply(QStringLiteral("ERR no question is up"));
                return;
            }
            wanted->click();
            ok(Plain(wanted->accessibleName()));
        } else if (name == QStringLiteral("import-dictionary")) {
            ReaderApp::DictionaryImporter importer(ReaderSession::Instance().Dictionaries());
            const auto result = importer.Import(rest);
            LOG_INFO(Frontend, "[Reader] Dictionary {}", result.Summary().toStdString());
            if (result.ok) {
                ReaderSession::Instance().Dictionaries().Compact();
                ok(QStringLiteral("%1: %2 terms, %3 meta").arg(result.title).arg(result.terms).arg(result.metas));
            } else {
                reply(QStringLiteral("ERR ") + result.error);
            }
        } else if (name == QStringLiteral("set")) {
            const QString key = parts.value(1);
            const QString value = rest.mid(key.size()).trimmed();
            ReaderSession::Instance().Settings().SetValue(key, value);
            ReaderSession::Instance().Settings().Sync();
            controller->TriggerAction(QStringLiteral("reader_apply_settings"));
            ok();
        } else if (name == QStringLiteral("main-action")) {
            // One of the main window's own actions by its name, such as action_Stop (stop
            // the game) or action_Exit (close the app as its user would).
            QAction* action = main_window->findChild<QAction*>(rest);
            if (!action) {
                reply(QStringLiteral("ERR no such action"));
                return;
            }
            QTimer::singleShot(0, action, [action] { action->trigger(); });
            ok();
        } else if (name == QStringLiteral("backlog")) {
            auto& session = ReaderSession::Instance();
            QJsonArray lines;
            for (const ReaderApp::BacklogEntry& entry :
                 session.Database().RecentLines(session.GameKey(), std::max(1, parts.value(1).toInt()))) {
                lines.append(QJsonObject{{QStringLiteral("id"), entry.id},
                                         {QStringLiteral("speaker"), entry.line.speaker},
                                         {QStringLiteral("text"), entry.line.text},
                                         {QStringLiteral("reread"), entry.reread}});
            }
            ok(QString::fromUtf8(QJsonDocument(lines).toJson(QJsonDocument::Compact)));
        } else {
            reply(QStringLiteral("ERR unknown command: ") + name);
        }
    } catch (const std::exception& error) {
        reply(QStringLiteral("ERR ") + QString::fromUtf8(error.what()));
    }
}

} // namespace ReaderUi
