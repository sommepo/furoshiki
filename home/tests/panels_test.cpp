// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The settings panels that change or delete a reader's data, on real files in a folder of the
// test's own: dictionaries imported, replaced, put in another order and deleted, the
// recommended downloads offered, and save states deleted. The Game menu's keys and lists too. Runs without a screen
// (QT_QPA_PLATFORM=offscreen).

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMouseEvent>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <quazip.h>
#include <quazipfile.h>
#include <quazipnewinfo.h>
#include "ask_card.h"
#include "dictionary_panel.h"
#include "dictionary_replace.h"
#include "dictionary_shelf.h"
#include "jiten_list.h"
#include "order_history.h"
#include "reader/desktop/recommended_dictionaries.h"
#include "saves_panel.h"
#include "section_menu.h"
#include "state_trash.h"

namespace {

int failures = 0;

#define CHECK(what)                                                                     \
    do {                                                                                \
        if (!(what)) {                                                                  \
            ++failures;                                                                 \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #what); \
        }                                                                               \
    } while (false)

/// Lets the program's events run until `done`; false after `most` milliseconds.
bool Until(const std::function<bool()>& done, int most = 20000) {
    QElapsedTimer clock;
    clock.start();
    while (!done()) {
        if (clock.elapsed() > most) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return true;
}

void Pass(int ms) {
    QElapsedTimer clock;
    clock.start();
    Until([&] { return clock.elapsed() >= ms; }, ms + 1000);
}

bool Write(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

/// A small dictionary: `title`, `revision` and one word with `meaning`.
QString MakeDictionary(const QString& path, const QString& title, const QString& revision, const QString& meaning) {
    QuaZip zip(path);
    if (!zip.open(QuaZip::mdCreate)) {
        return {};
    }
    const auto add = [&](const char* name, const QString& text) {
        QuaZipFile out(&zip);
        if (out.open(QIODevice::WriteOnly, QuaZipNewInfo(QLatin1String(name)))) {
            out.write(text.toUtf8());
            out.close();
        }
    };
    add("index.json", QStringLiteral(R"({"title":"%1","revision":"%2","format":3})").arg(title, revision));
    add("term_bank_1.json", QStringLiteral(R"([["食べる","たべる","","",0,["%1"],0,""]])").arg(meaning));
    zip.close();
    return path;
}

QStringList Titles(Home::DictionaryShelf& shelf) {
    QStringList out;
    for (const Home::DictionaryEntry& one : shelf.List()) {
        if (!one.names) {
            out.append(one.title);
        }
    }
    return out;
}

const Home::DictionaryEntry* Find(const QList<Home::DictionaryEntry>& list, const QString& title) {
    for (const Home::DictionaryEntry& one : list) {
        if (one.title == title) {
            return &one;
        }
    }
    return nullptr;
}

Home::DictionaryPanel::Style TestStyle() {
    Home::DictionaryPanel::Style style;
    style.ground = QColor(0x10, 0x18, 0x30);
    style.raised = QColor(0x18, 0x20, 0x40);
    style.ink = QColor(0xf0, 0xe8, 0xd8);
    style.muted = QColor(0x90, 0x98, 0xc0);
    style.accent = QColor(0xe0, 0x40, 0x30);
    style.rule = QColor(0x40, 0x48, 0x70);
    const auto face = [](double px) {
        QFont font;
        font.setPixelSize(static_cast<int>(px));
        return font;
    };
    style.row = face(14);
    style.mono = face(11);
    style.mono_small = face(10);
    style.head = face(10);
    style.heading = face(20);
    return style;
}

/// The order kept for Undo and Redo, by itself.
void TestOrderHistory() {
    using Order = Home::OrderHistory::Order;
    Home::OrderHistory history;
    const Order a{1, 2, 3, 4}, b{2, 1, 3, 4}, c{2, 3, 1, 4};
    CHECK(!history.CanUndo(a) && !history.CanRedo(a));
    history.Changed(a, a); // nothing changed
    CHECK(!history.CanUndo(a));
    history.Changed(a, b);
    history.Changed(b, c);
    CHECK(history.CanUndo(c) && !history.CanRedo(c));
    CHECK(history.Undo(c) == b);
    CHECK(history.Undo(b) == a);
    CHECK(!history.Undo(a).has_value());
    CHECK(history.Redo(a) == b);
    CHECK(history.Redo(b) == c);
    CHECK(!history.Redo(c).has_value());
    // A change after an undo: what was undone cannot come back.
    CHECK(history.Undo(c) == b);
    const Order d{4, 2, 1, 3};
    history.Changed(b, d);
    CHECK(!history.CanRedo(d));
    CHECK(history.Undo(d) == b);
    // One deleted and one added since: gone from the earlier order, and kept after its neighbour.
    CHECK(Home::OrderHistory::Fit({1, 2, 3, 4}, {4, 9, 2, 1}) == Order({1, 2, 4, 9}));
    CHECK(Home::OrderHistory::Fit({1, 2}, {7, 2, 1}) == Order({7, 1, 2}));
    history.Clear();
    CHECK(!history.CanUndo(d) && !history.CanRedo(d));
}

void TestReplacements() {
    const auto without = [](const QString& title) { return title.section(QStringLiteral(" ["), 0, 0); };
    const auto installed = [](qint64 id, const QString& title, const QString& revision, bool names = false) {
        Home::DictionaryEntry one;
        one.id = id;
        one.title = title;
        one.revision = revision;
        one.names = names;
        return one;
    };
    const QList<Home::DictionaryEntry> list{installed(1, QStringLiteral("JMdict [2026-01-01]"), QStringLiteral("JMdict.2026-01-01")),
                                            installed(2, QStringLiteral("大辞泉"), QStringLiteral("2")),
                                            installed(3, QStringLiteral("ゲーム"), QStringLiteral("1"), true)};
    const auto of = [&](const QString& title, const QString& revision) {
        return Home::FindReplacements({{QStringLiteral("/a.zip"), title, revision}}, list, without);
    };
    CHECK(of(QStringLiteral("JMdict [2026-12-24]"), QStringLiteral("JMdict.2026-12-24")).value(0).id == 1);
    CHECK(!of(QStringLiteral("JMdict [2026-12-24]"), QStringLiteral("JMdict.2026-12-24")).value(0).older);
    CHECK(of(QStringLiteral("大辞泉"), QStringLiteral("3")).value(0).id == 2);
    CHECK(of(QStringLiteral("大辞泉"), QStringLiteral("1")).value(0).older);
    CHECK(of(QStringLiteral("大辞泉"), QStringLiteral("2")).isEmpty());    // the same file again
    CHECK(of(QStringLiteral("大辞林"), QStringLiteral("9")).isEmpty());    // another dictionary
    CHECK(of(QStringLiteral("ゲーム"), QStringLiteral("2")).isEmpty());    // a game's own names
    CHECK(of(QString(), QString()).isEmpty());                             // no dictionary at all
    // Two files for one dictionary: it is replaced once.
    CHECK(Home::FindReplacements({{QStringLiteral("/a.zip"), QStringLiteral("大辞泉"), QStringLiteral("3")},
                                  {QStringLiteral("/b.zip"), QStringLiteral("大辞泉"), QStringLiteral("4")}},
                                 list, without)
              .size() == 1);
}

void TestDictionaries(QWidget& window, const QDir& place) {
    const auto shelf = Home::MakeReaderDictionaryShelf();
    CHECK(shelf != nullptr);
    if (shelf == nullptr) {
        return;
    }
    Home::DictionaryPanel panel(&window, shelf.get());
    panel.SetStyle(TestStyle());
    panel.setGeometry(0, 0, 800, 552);
    QStringList said, menu_said;
    std::function<void(int)> menu_take;
    panel.ask = [&](const QString&, const QStringList& choices, int, std::function<void(int)> take) {
        menu_said = choices;
        menu_take = std::move(take);
    };
    panel.say = [&](const QString& text) { said.append(text); };
    shelf->say = panel.say;
    shelf->changed = [&] { panel.Reload(); };
    int choosers = 0;
    panel.import_ask = [&] { ++choosers; };
    panel.Reload();
    panel.show();
    panel.SetActive(true);
    const auto idle = [&] { return !shelf->Work().busy; };
    // An Actions entry by its words; false where it is not offered.
    const auto act = [&](const QString& name) {
        menu_said.clear();
        panel.Key(Qt::Key_Return);
        const qsizetype at = menu_said.indexOf(name);
        if (at < 0) {
            return false;
        }
        menu_take(static_cast<int>(at));
        QCoreApplication::processEvents();
        return true;
    };

    // Nothing installed: the page offers the downloads and Import, by keys too.
    CHECK(shelf->List().isEmpty());
    const QList<Home::RecommendedEntry> offered = shelf->Recommended();
    CHECK(offered.size() == 3);
    CHECK(std::all_of(offered.begin(), offered.end(), [](const Home::RecommendedEntry& one) { return one.chosen && one.megabytes > 0; }));
    panel.Key(Qt::Key_Right);
    panel.Key(Qt::Key_Return);
    CHECK(choosers == 1);
    CHECK(!panel.grab().isNull());

    // Three dictionaries, in the order of the files.
    const QString a = MakeDictionary(place.filePath(QStringLiteral("a.zip")), QStringLiteral("Alpha"), QStringLiteral("1"), QStringLiteral("eat"));
    const QString b = MakeDictionary(place.filePath(QStringLiteral("b.zip")), QStringLiteral("Beta [2026-01-01]"), QStringLiteral("2026-01-01"), QStringLiteral("eat"));
    const QString c = MakeDictionary(place.filePath(QStringLiteral("c.zip")), QStringLiteral("Gamma"), QStringLiteral("1"), QStringLiteral("eat"));
    shelf->Import({a, b, c});
    CHECK(Until([&] { return idle() && shelf->List().size() == 3; }));
    CHECK(Titles(*shelf) == QStringList({QStringLiteral("Alpha"), QStringLiteral("Beta [2026-01-01]"), QStringLiteral("Gamma")}));
    CHECK(Home::AskCard::Current() == nullptr); // nothing was replaced, so nothing was asked
    CHECK(QFile::exists(a));

    // The order changed twice, and back through both and forward again.
    const QStringList first = Titles(*shelf);
    panel.Key(Qt::Key_End);
    CHECK(act(QStringLiteral("Move to top")));
    const QStringList second = Titles(*shelf);
    CHECK(second.first() == QStringLiteral("Gamma"));
    panel.Key(Qt::Key_End);
    CHECK(act(QStringLiteral("Move to top")));
    const QStringList third = Titles(*shelf);
    CHECK(third != second);
    CHECK(act(QStringLiteral("Undo order change")));
    CHECK(Titles(*shelf) == second);
    CHECK(act(QStringLiteral("Undo order change")));
    CHECK(Titles(*shelf) == first);
    CHECK(!act(QStringLiteral("Undo order change")));
    CHECK(act(QStringLiteral("Redo order change")));
    CHECK(Titles(*shelf) == second);
    CHECK(act(QStringLiteral("Undo order change")));
    CHECK(Titles(*shelf) == first);

    // What the reader set on Beta, which its next edition has to keep.
    const qint64 beta = Find(shelf->List(), QStringLiteral("Beta [2026-01-01]"))->id;
    shelf->SetOwnName(beta, QStringLiteral("My beta"));
    shelf->SetOwnCss(beta, QStringLiteral(".x{}"));
    shelf->SetKind({beta}, QStringLiteral("grammar"));
    shelf->SetCategory({beta}, QStringLiteral("bilingual"));
    shelf->SetEnabled({beta}, false);

    // A later edition: asked, and with Cancel nothing changes.
    const QString b2 = MakeDictionary(place.filePath(QStringLiteral("b2.zip")), QStringLiteral("Beta [2026-06-01]"), QStringLiteral("2026-06-01"), QStringLiteral("to eat"));
    shelf->Import({b2});
    CHECK(Until([] { return Home::AskCard::Current() != nullptr; }));
    if (Home::AskCard* card = Home::AskCard::Current()) {
        CHECK(card->Asked().title.contains(QStringLiteral("Beta [2026-01-01]")));
        CHECK(card->Asked().others.size() == 1); // Keep both
        card->Key(Qt::Key_Escape);
    }
    Pass(300);
    CHECK(idle());
    CHECK(Titles(*shelf) == first);

    // Replaced: the same place, name, CSS, category and switch, and the reader's file is left alone.
    shelf->Import({b2});
    CHECK(Until([] { return Home::AskCard::Current() != nullptr; }));
    if (Home::AskCard* card = Home::AskCard::Current()) {
        CHECK(!card->CancelInHand());
        card->Key(Qt::Key_Return);
    }
    CHECK(Until([&] { return idle() && Find(shelf->List(), QStringLiteral("Beta [2026-06-01]")) != nullptr; }));
    CHECK(Titles(*shelf) == QStringList({QStringLiteral("Alpha"), QStringLiteral("Beta [2026-06-01]"), QStringLiteral("Gamma")}));
    const QList<Home::DictionaryEntry> replaced_list = shelf->List();
    if (const Home::DictionaryEntry* now = Find(replaced_list, QStringLiteral("Beta [2026-06-01]"))) {
        CHECK(now->own_name == QStringLiteral("My beta"));
        CHECK(now->own_css == QStringLiteral(".x{}"));
        CHECK(now->kind == QStringLiteral("grammar") && now->kind_chosen);
        CHECK(now->category == QStringLiteral("bilingual") && now->category_chosen);
        CHECK(!now->enabled);
    }
    CHECK(QFile::exists(b2));
    CHECK(shelf->Problems().isEmpty());

    // The same title with an older version: Cancel is in hand, so Enter alone keeps the newer one.
    const QString a2 = MakeDictionary(place.filePath(QStringLiteral("a2.zip")), QStringLiteral("Alpha"), QStringLiteral("2"), QStringLiteral("to eat"));
    shelf->Import({a2});
    CHECK(Until([] { return Home::AskCard::Current() != nullptr; }));
    if (Home::AskCard* card = Home::AskCard::Current()) {
        CHECK(card->Asked().others.isEmpty()); // two of one title cannot both be there
        card->Key(Qt::Key_Return);
    }
    CHECK(Until([&] {
        const QList<Home::DictionaryEntry> list = shelf->List();
        const Home::DictionaryEntry* one = Find(list, QStringLiteral("Alpha"));
        return idle() && one != nullptr && one->revision == QStringLiteral("2");
    }));
    shelf->Import({a});
    CHECK(Until([] { return Home::AskCard::Current() != nullptr; }));
    if (Home::AskCard* card = Home::AskCard::Current()) {
        CHECK(card->CancelInHand());
        card->Key(Qt::Key_Return);
    }
    Pass(300);
    {
        const QList<Home::DictionaryEntry> list = shelf->List();
        CHECK(Find(list, QStringLiteral("Alpha")) != nullptr && Find(list, QStringLiteral("Alpha"))->revision == QStringLiteral("2"));
    }

    // Several at once: a switch for each. The one switched off stays as it is, and is not lost.
    const QString b3 = MakeDictionary(place.filePath(QStringLiteral("b3.zip")), QStringLiteral("Beta [2026-09-01]"), QStringLiteral("2026-09-01"), QStringLiteral("to eat"));
    const QString c2 = MakeDictionary(place.filePath(QStringLiteral("c2.zip")), QStringLiteral("Gamma"), QStringLiteral("2"), QStringLiteral("to eat"));
    const QString d = MakeDictionary(place.filePath(QStringLiteral("d.zip")), QStringLiteral("Delta"), QStringLiteral("1"), QStringLiteral("eat"));
    shelf->Import({b3, c2, d});
    CHECK(Until([] { return Home::AskCard::Current() != nullptr; }));
    if (Home::AskCard* card = Home::AskCard::Current()) {
        CHECK(card->Asked().options.size() == 2);
        card->Key(Qt::Key_Up);    // from the buttons to the last switch, Gamma
        card->Key(Qt::Key_Space); // off
        card->Key(Qt::Key_Down);
        card->Key(Qt::Key_Return);
    }
    CHECK(Until([&] { return idle() && shelf->List().size() == 4; }));
    CHECK(Titles(*shelf).contains(QStringLiteral("Beta [2026-09-01]")) && !Titles(*shelf).contains(QStringLiteral("Beta [2026-06-01]")));
    CHECK(Titles(*shelf).contains(QStringLiteral("Delta")));
    {
        const QList<Home::DictionaryEntry> list = shelf->List();
        CHECK(Find(list, QStringLiteral("Gamma")) != nullptr && Find(list, QStringLiteral("Gamma"))->revision == QStringLiteral("1"));
    }

    // A file that is no dictionary changes nothing, and says so.
    const QStringList before = Titles(*shelf);
    Write(place.filePath(QStringLiteral("broken.zip")), "not a zip");
    shelf->Import({place.filePath(QStringLiteral("broken.zip"))});
    Until(idle);
    Pass(200);
    CHECK(Titles(*shelf) == before);

    // Deleting asks, with Cancel in hand: Enter alone deletes nothing.
    panel.Key(Qt::Key_Home);
    panel.Key(Qt::Key_Delete);
    CHECK(Until([] { return Home::AskCard::Current() != nullptr; }));
    if (Home::AskCard* card = Home::AskCard::Current()) {
        CHECK(card->CancelInHand());
        CHECK(card->Asked().title.contains(QStringLiteral("“Alpha”")));
        card->Key(Qt::Key_Return);
    }
    Pass(200);
    CHECK(Titles(*shelf) == before);
    // The page left with the question open: nothing is deleted either.
    panel.Key(Qt::Key_Delete);
    CHECK(Home::AskCard::Current() != nullptr);
    panel.hide();
    Pass(200);
    CHECK(Home::AskCard::Current() == nullptr);
    CHECK(Titles(*shelf) == before);
    panel.show();
    panel.Key(Qt::Key_Home);
    panel.Key(Qt::Key_Delete);
    if (Home::AskCard* card = Home::AskCard::Current()) {
        card->Key(Qt::Key_Right);
        card->Key(Qt::Key_Return);
    }
    CHECK(Until([&] { return idle() && !Titles(*shelf).contains(QStringLiteral("Alpha")); }));
    CHECK(shelf->List().size() == 3);

    // The recommended card: nothing is fetched on Cancel.
    CHECK(Home::AskCard::Current() == nullptr);
    said.clear();
    // Import while the page is not on the screen asks nobody, and so replaces nothing.
    panel.hide();
    shelf->Import({c2});
    Pass(500);
    CHECK(Home::AskCard::Current() == nullptr);
    {
        const QList<Home::DictionaryEntry> list = shelf->List();
        CHECK(Find(list, QStringLiteral("Gamma")) != nullptr && Find(list, QStringLiteral("Gamma"))->revision == QStringLiteral("1"));
    }
}

void TestRecommended() {
    using namespace ReaderApp;
    const auto to_fetch = [](const QStringList& titles) {
        QStringList out;
        for (const RecommendedDictionary& one : RecommendedDictionaries) {
            if (!RecommendedInstalled(one, titles) && !RecommendedCovered(one, titles)) {
                out.append(QString::fromLatin1(one.name));
            }
        }
        return out;
    };
    CHECK(to_fetch({}).size() == 3);
    // A Jitendex does JMdict's work, and is no Jiten.
    const QStringList with = to_fetch({QStringLiteral("Jitendex.org [2026-10-01]")});
    CHECK(!with.contains(QStringLiteral("JMdict")));
    CHECK(with.contains(QStringLiteral("Jiten")));
    CHECK(!to_fetch({QStringLiteral("JMdict [2026-12-24]")}).contains(QStringLiteral("JMdict")));
}

void TestStates(QWidget& window, const QDir& place) {
    // The files as the program keeps them: the states, their pictures and the resume state's note.
    const QString states = place.filePath(QStringLiteral("states"));
    const auto one = [&](const QString& name) {
        Home::StateFiles files{states + QLatin1Char('/') + name + QStringLiteral(".state"),
                               states + QStringLiteral("/pictures/") + name + QStringLiteral(".jpg"),
                               states + QStringLiteral("/resume/") + name + QStringLiteral(".json")};
        Write(files.state, "s");
        Write(files.picture, "p");
        Write(files.note, "{}");
        return files;
    };
    const Home::StateFiles x = one(QStringLiteral("x")), y = one(QStringLiteral("y"));
    const QString own = place.filePath(QStringLiteral("saves/memory-card.ps2"));
    Write(own, "the game's own");
    // No trash: everything stays, picture and note too.
    CHECK(Home::RemoveStates({x, y}, [](const QString&) { return false; }).size() == 2);
    CHECK(QFile::exists(x.state) && QFile::exists(x.picture) && QFile::exists(x.note));
    // One that the trash refuses is kept whole, the other goes.
    const QList<Home::StateFiles> kept = Home::RemoveStates({x, y}, [&](const QString& file) { return file != y.state && QFile::remove(file); });
    CHECK(kept.size() == 1 && kept.first().state == y.state);
    CHECK(!QFile::exists(x.state) && !QFile::exists(x.picture) && !QFile::exists(x.note));
    CHECK(QFile::exists(y.state) && QFile::exists(y.picture) && QFile::exists(y.note));
#if !defined(_WIN32) && !defined(__APPLE__)
    // The system's trash, which on Linux is a folder that XDG_DATA_HOME names.
    CHECK(Home::RemoveStates({y}, Home::MoveToTrash).isEmpty());
    CHECK(!QFile::exists(y.state));
    CHECK(QFile::exists(qEnvironmentVariable("XDG_DATA_HOME") + QStringLiteral("/Trash/files/y.state")));
#endif
    CHECK(QFile::exists(own));

    // The panel: PS2 states of one game.
    Home::SavesPanel panel(&window);
    panel.SetStyle(TestStyle());
    panel.setGeometry(0, 0, 800, 552);
    const QString console_states = place.filePath(QStringLiteral("ps2/states"));
    const QString console_saves = place.filePath(QStringLiteral("ps2/saves"));
    const auto state = [&](int slot) { return QStringLiteral("%1/SLPS-25088 (12345678).%2.p2s").arg(console_states).arg(slot, 2, 10, QLatin1Char('0')); };
    Write(state(1), "one");
    Write(state(2), "two");
    Write(console_saves + QStringLiteral("/Mcd001.ps2"), "card");
    panel.consoles = [&] { return QList<Home::SavesPanel::Console>{{QStringLiteral("ps2"), QStringLiteral("PS2"), console_states, console_saves}}; };
    panel.games = [] { return QList<Home::SavesPanel::LibraryGame>{}; };
    QStringList said, trashed;
    bool trash = true;
    panel.say = [&](const QString& text) { said.append(text); };
    panel.to_trash = [&](const QString& file) {
        if (trash) {
            trashed.append(QFileInfo(file).fileName());
        }
        return trash && QFile::remove(file);
    };
    panel.show();
    panel.SetActive(true);
    panel.ChooseTab(Home::SavesPanel::States);
    panel.Reload();
    Pass(300); // the folders are read on a thread
    panel.Key(Qt::Key_Down);
    const auto kept_states = [&] { return (QFile::exists(state(1)) ? 1 : 0) + (QFile::exists(state(2)) ? 1 : 0); };
    CHECK(kept_states() == 2);
    panel.Key(Qt::Key_Delete);
    CHECK(Home::AskCard::Current() != nullptr);
    if (Home::AskCard* card = Home::AskCard::Current()) {
        CHECK(card->CancelInHand());
        CHECK(card->Asked().body.contains(QStringLiteral("own saves won't be affected")));
        card->Key(Qt::Key_Return);
    }
    Pass(200);
    CHECK(kept_states() == 2);
    // The system has no trash: asked again, and nothing goes unless that is accepted as well.
    trash = false;
    panel.Key(Qt::Key_Delete);
    if (Home::AskCard* card = Home::AskCard::Current()) {
        card->Key(Qt::Key_Right);
        card->Key(Qt::Key_Return);
    }
    QCoreApplication::processEvents();
    CHECK(kept_states() == 2);
    CHECK(Home::AskCard::Current() != nullptr);
    if (Home::AskCard* card = Home::AskCard::Current()) {
        CHECK(card->Asked().title.contains(QStringLiteral("permanently")));
        CHECK(card->CancelInHand());
        card->Key(Qt::Key_Return);
    }
    Pass(200);
    CHECK(kept_states() == 2);
    trash = true;
    panel.Key(Qt::Key_Delete);
    if (Home::AskCard* card = Home::AskCard::Current()) {
        card->Key(Qt::Key_Right);
        card->Key(Qt::Key_Return);
    }
    Pass(200);
    CHECK(kept_states() == 1);
    CHECK(trashed.size() == 1);
    CHECK(QFile::exists(console_saves + QStringLiteral("/Mcd001.ps2")));
}

} // namespace

/// The user's list on Jiten, against a stand-in for its service on this computer.
void TestJitenList() {
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    qputenv("READER_HOME_JITEN", "http://127.0.0.1:" + QByteArray::number(server.serverPort()));
    QList<QByteArray> asked; // each request's first line and body
    bool keys = true;        // every one had the key
    QByteArray entries = R"({"status": 2, "entries": [{"id": 7, "charactersRead": 100, "isCurrent": true}]})";
    int code = 200;
    QObject::connect(&server, &QTcpServer::newConnection, [&] {
        while (QTcpSocket* socket = server.nextPendingConnection()) {
            auto buffer = std::make_shared<QByteArray>();
            QObject::connect(socket, &QTcpSocket::readyRead, [&, socket, buffer] {
                buffer->append(socket->readAll());
                const qsizetype head = buffer->indexOf("\r\n\r\n");
                if (head < 0) {
                    return;
                }
                const QByteArray top = buffer->left(head).toLower();
                const qsizetype at = top.indexOf("content-length:");
                const qsizetype length = at < 0 ? 0 : top.mid(at + 15, top.indexOf('\r', at) < 0 ? -1 : top.indexOf('\r', at) - at - 15).trimmed().toLongLong();
                if (buffer->size() < head + 4 + length) {
                    return;
                }
                keys = keys && top.contains("x-api-key: ak_test0123456789");
                asked.append(buffer->left(buffer->indexOf(" HTTP")) + " " + buffer->mid(head + 4));
                buffer->clear();
                socket->write("HTTP/1.1 " + QByteArray::number(code) + " X\r\nConnection: close\r\nContent-Length: " +
                              QByteArray::number(entries.size()) + "\r\n\r\n" + entries);
                socket->disconnectFromHost();
            });
        }
    });
    const auto wait = [&](qsizetype requests) {
        QElapsedTimer time;
        time.start();
        while (time.elapsed() < (asked.size() < requests ? 5000 : 200)) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
    };

    Home::JitenList list(nullptr);
    CHECK(!Home::JitenList::HasKey() && !Home::JitenList::SendsCharacters());
    list.SendCharacters(283, 5000); // no key
    CHECK(!Home::JitenList::SetKey(QStringLiteral("a password")) && !Home::JitenList::HasKey());
    CHECK(Home::JitenList::SetKey(QStringLiteral(" ak_test0123456789 ")) && Home::JitenList::HasKey());
    list.SendCharacters(283, 5000); // the switch is off
    wait(0);
    CHECK(asked.isEmpty());

    Home::JitenList::SetSendsCharacters(true);
    list.SendCharacters(283, 5000);
    wait(2);
    CHECK(asked == (QList<QByteArray>{"GET /api/user/media-list/entries/283 ", R"(PUT /api/user/media-list/entries/283/7 {"charactersRead":5000})"}));
    asked.clear();
    list.SendCharacters(283, 60); // fewer than Jiten has
    wait(1);
    CHECK(asked.size() == 1);
    entries = R"({"status": 5, "entries": [{"id": 7, "charactersRead": 100, "isCurrent": true}]})";
    list.SendCharacters(283, 5000); // paused there
    wait(2);
    CHECK(asked.size() == 2 && keys);

    code = 401;
    QString said;
    list.Status(283, [&](std::optional<JitenAccount::Status> status, const QString& error) {
        CHECK(!status);
        said = error;
    });
    wait(3);
    CHECK(!said.isEmpty() && !said.contains(QStringLiteral("ak_")));
    CHECK(Home::JitenList::SetKey(QString()) && !Home::JitenList::HasKey());
    qunsetenv("READER_HOME_JITEN");
}

/// The Game menu: sections that stop at both ends, a list in the rows' place, and a menu that
/// stays up when what a row did gives it its rows again.
void TestSectionMenu(QWidget& window) {
    Home::ChoicePicker::Colours colours;
    colours.card = Qt::black;
    colours.txt = colours.sel = colours.dim = colours.accent = colours.rule = Qt::white;
    colours.blur = false;
    QPointer<Home::SectionMenu> menu;
    bool on = false;
    int resumed = 0, loaded = 0;
    std::function<std::vector<Home::MenuSection>()> rows;
    std::function<void()> slots_list = [&] {
        menu->ShowList(QStringLiteral("Load state"), {QStringLiteral("‹ Game"), QStringLiteral("Slot 1  ·  Today  ·  Quick load")}, 1,
                       [&](int index) { index == 1 ? static_cast<void>(++loaded) : menu->SetSections(rows()); }, QStringLiteral("A note"));
    };
    rows = [&] {
        std::vector<Home::MenuSection> out{
            {QStringLiteral("Game"),
             {{QStringLiteral("Resume"), {}, false, [&] { ++resumed; }},
              {QStringLiteral("Fast forward"), on ? QStringLiteral("ON") : QStringLiteral("OFF"), false,
               [&] {
                   on = !on;
                   menu->SetSections(rows());
               }},
              {QStringLiteral("Load state"), {}, true, slots_list}}},
            {QStringLiteral("Reading"), {}},
            {QStringLiteral("Quit"), {{QStringLiteral("Quit game"), {}, true, {}}}}};
        for (int i = 1; i <= 12; ++i) {
            out[1].rows.push_back({QStringLiteral("Row %1").arg(i), {}, false, {}});
        }
        return out;
    };
    const auto run = [] { Until([] { return false; }, 30); };
    const auto open = [&](const char* section, const char* row) {
        delete menu;
        menu = Home::SectionMenu::Open(&window, colours, rows(), QString::fromUtf8(section), QString::fromUtf8(row));
    };
    const auto said = [&](const char* what) { return menu != nullptr && menu->Said() == QString::fromUtf8(what); };

    open("", "");
    CHECK(said("Game › Resume"));
    menu->Key(Qt::Key_Left); // no section before the first
    CHECK(said("Game › Resume"));
    menu->Key(Qt::Key_Right);
    CHECK(said("Reading › Row 1"));
    menu->Key(Qt::Key_Up); // round to the last row, past what the card shows
    CHECK(said("Reading › Row 12"));
    menu->Key(Qt::Key_PageDown);
    menu->Key(Qt::Key_E); // none after the last
    CHECK(said("Quit › Quit game"));
    CHECK(!menu->grab().isNull());

    // A switch: the menu stays where it is, with what it stands at now.
    open("", "Fast forward");
    menu->Key(Qt::Key_Return);
    CHECK(menu->Leaving());
    run();
    CHECK(menu != nullptr && !menu->Leaving() && said("Game › Fast forward · ON"));

    // A list in the rows' place; its way back is Escape, or Left, and goes to its row.
    menu->Key(Qt::Key_Down);
    menu->Key(Qt::Key_Return);
    run();
    CHECK(said("Load state › Slot 1 · Today  ·  Quick load") && menu->InList());
    CHECK(!menu->grab().isNull());
    menu->Key(Qt::Key_Right); // a list has no sections to change
    CHECK(menu->InList());
    menu->Key(Qt::Key_Escape);
    run();
    CHECK(said("Game › Load state") && !menu->InList() && !menu->Leaving());
    menu->Key(Qt::Key_Return);
    run();
    Until([] { return false; }, 300);
    menu->Key(Qt::Key_Left);
    run();
    CHECK(said("Game › Load state"));
    CHECK(loaded == 0);

    // What is taken from a list does it once, and the menu goes.
    menu->Key(Qt::Key_Return);
    run();
    menu->Key(Qt::Key_Return);
    menu->Key(Qt::Key_Return);
    CHECK(Until([&] { return menu == nullptr; }, 2000));
    CHECK(loaded == 1 && resumed == 0);

    // Escape in a section leaves; a section that is not there opens at the first.
    open("Nothing", "");
    CHECK(said("Game › Resume"));
    menu->Key(Qt::Key_Escape);
    CHECK(Until([&] { return menu == nullptr; }, 2000));
    CHECK(resumed == 0);

    // The mouse: a section, a row, and a click beside the card. The card is 740 by 458 in the
    // middle of a window of 1280 by 720; its rows are 44 high, under a head of 56 and an edge of 5.
    const auto press = [&](double x, double y) {
        const QPointF at(270 + x, 131 + y);
        QMouseEvent event(QEvent::MouseButtonPress, at, menu->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(menu, &event);
    };
    const auto row = [](int index) { return 56 + 5 + 44 * (index + 0.5); };
    open("", "");
    press(90, row(1));
    CHECK(said("Reading › Row 1") && !menu->Leaving());
    press(90, row(0));
    press(400, row(2));
    run();
    CHECK(said("Load state › Slot 1 · Today  ·  Quick load"));
    press(90, row(2)); // out of the list, to another section
    CHECK(said("Quit › Quit game") && !menu->InList());
    press(-40, 100);
    CHECK(menu->Leaving());
    CHECK(Until([&] { return menu == nullptr; }, 2000));
}

int main(int argc, char** argv) {
    QTemporaryDir folder;
    // Everything the program would keep goes into the test's own folder.
    for (const char* name : {"READER_HOME_DIR", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"}) {
        const QString path = folder.filePath(QString::fromLatin1(name).toLower());
        QDir().mkpath(path);
        qputenv(name, path.toUtf8());
    }
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QApplication app(argc, argv);
    Home::AskCard::Theme() = [](QWidget*) {
        const Home::DictionaryPanel::Style style = TestStyle();
        Home::AskCard::Colours out;
        out.theme = style;
        out.card = style.raised;
        out.on_accent = style.ground;
        out.title = style.heading;
        out.body = out.field_text = style.row;
        out.note = out.small = out.button = style.mono;
        return out;
    };
    QWidget window;
    window.resize(1280, 720);
    window.show();
    const QDir place(folder.path());
    TestJitenList();
    TestOrderHistory();
    TestReplacements();
    TestRecommended();
    TestStates(window, place);
    TestSectionMenu(window);
    TestDictionaries(window, place);
    if (failures > 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("panels: all checks passed");
    return 0;
}
