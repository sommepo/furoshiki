// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// What the reader apps' files amount to, with made-up files; the sounds' form; the one
// program's settings and their layers; the window's themes as their files say them; the game
// add-ons.

#include <cmath>
#include <functional>
#include <cstdio>
#include <cstdlib>
#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#include <unistd.h>
#endif
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include "add_check.h"
#include "addons.h"
#include "app_icon.h"
#include "app_folders.h"
#include "edition.h"
#include "loopback_audio.h"
#include "restart.h"
#include "art_fetch.h"
#include "preview_shots.h"
#include "crt_layers.h"
#include "library.h"
#include "hook_engine.h"
#include "hook_fetch.h"
#include "hook_processes.h"
#include "cover_files.h"
#include "hook_runner.h"
#include "core_hooks.h"
#include "hook_scripts.h"
#include "line_clean.h"
#include "line_feed.h"
#include "line_titles.h"
#include "ocr_client.h"
#include "ocr_engines.h"
#include "ocr_local.h"
#include "steam_pad.h"
#include "ocr_gate.h"
#include "window_list.h"
#include <QImage>
#include <QUrl>
#include "ws_client.h"
#include "look.h"
#include "old_settings.h"
#include "shared_stats.h"
#include "log_report.h"
#include "settings_file.h"
#ifndef READER_NO_SAVE_SYNC
#include "pairing.h"
#include "release_notice.h"
#include "services.h"
#include "updater.h"
#endif
#include "play_settings.h"
#include "popup_controls.h"
#include "popup_custom.h"
#include "popup_design.h"
#include "popup_style.h"
#include "reader/desktop/json_file.h"
#include "reader/desktop/settings.h"
#include "sounds.h"
#include "pad_names.h"
#include "pad_bluetooth.h"
#include "goal_abacus.h"
#include "menu_text.h"
#include "jiten.h"
#include "dictionary_setup.h"
#include "pc_launch.h"
#include "pc_face_click.h"
#include "pointer_hiding.h"
#include "setting_search.h"
#include "shelf_time.h"
#include "state_picture.h"
#include "tea_check.h"
#include "reader/qt/reader_link.h"

namespace {

int failures = 0;
#define CHECK(what)                                                                     \
    do {                                                                                \
        if (!(what)) {                                                                  \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #what);              \
            ++failures;                                                                 \
        }                                                                               \
    } while (false)

void Write(const QString& path, const QByteArray& text) {
    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(text);
    }
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir folder;
    QDir().mkpath(folder.filePath(QStringLiteral("apps")));
    {
        // Adding a game: which hook thread says what stands on the screen, else where OCR reads.
        namespace Add = Home::AddCheck;
        // A window's reading: rows of text, each {row's top, text}, letters 0.03 wide from 0.1.
        qint64 at = 0; // a reading each 500 ms
        const auto show = [&at](Add::Judge& judge, const QList<QPair<double, QString>>& rows, int times = 3) {
            QString text;
            QList<QRectF> boxes;
            for (const auto& row : rows) {
                for (int i = 0; i < row.second.size(); ++i) {
                    text.append(row.second[i]);
                    boxes.append(QRectF(0.1 + 0.03 * i, row.first, 0.028, 0.05));
                }
            }
            bool counted = false;
            for (int i = 0; i < times; ++i) {
                counted = judge.Screen(text, boxes, at += 500) || counted;
            }
            return counted;
        };
        const QString menu = QStringLiteral("設定保存"), first = QStringLiteral("山道は細く、曲がりくねっている。"), second = QStringLiteral("助手席の奈美は、まだ眠っていた。"),
                      third = QStringLiteral("雨が降り始めた。ワイパーを動かす。");
        const auto doubled = [](const QString& text) {
            QString out;
            for (const QChar c : text) {
                out.append(c).append(c);
            }
            return out;
        };
        CHECK(Add::Likeness(QStringLiteral("「山道は、細く……」"), QStringLiteral("山道は細く")) == 1);
        CHECK(Add::Likeness(doubled(first), first) < 0.7);
        CHECK(Add::Likeness(first, second) < 0.6);
        CHECK(Add::Likeness(QString(), first) == 0);
        {
            Add::Judge judge;
            CHECK(!show(judge, {{0.02, menu}, {0.75, first}})); // stood there before
            CHECK(judge.SawText() && judge.Lines() == 0 && !judge.Area().isValid());
            judge.Hook(QStringLiteral("glyphs"), doubled(second));
            judge.Hook(QStringLiteral("title"), QStringLiteral("怪盗の夜"));
            judge.Hook(QStringLiteral("text"), second);
            CHECK(!show(judge, {{0.02, menu}, {0.75, second.left(6)}}, 2)); // still being written
            CHECK(show(judge, {{0.02, menu}, {0.75, second}}));
            CHECK(judge.Lines() == 1);
            CHECK(!show(judge, {{0.02, menu}, {0.75, second}}, 4)); // nothing new
            judge.Hook(QStringLiteral("glyphs"), doubled(third));
            judge.Hook(QStringLiteral("text"), third);
            CHECK(show(judge, {{0.02, menu}, {0.75, third}}));
            CHECK(judge.Lines() == 2 && judge.Latest() == third);
            CHECK(judge.Thread() == QStringLiteral("text"));
            CHECK(judge.Said(QStringLiteral("text")) == third);
            CHECK(judge.Line() == third); // with its punctuation, without the menu
            // The dialogue's box, with room below and to the right, and not the menu.
            const QRectF area = judge.Area();
            CHECK(area.top() > 0.6 && area.bottom() <= 1 && area.bottom() > 0.9 && area.left() < 0.1 && area.right() > 0.9);
        }
        {
            // A speaker's name before the text, text given row by row, and one letter misread.
            Add::Judge judge;
            show(judge, {{0.75, first}});
            judge.Hook(QStringLiteral("a"), QStringLiteral("奈美") + second);
            judge.Hook(QStringLiteral("rows"), second.left(8));
            judge.Hook(QStringLiteral("rows"), second.mid(8));
            show(judge, {{0.75, QString(second).replace(QStringLiteral("席"), QStringLiteral("度"))}});
            judge.Hook(QStringLiteral("rows"), third.left(8));
            judge.Hook(QStringLiteral("rows"), third.mid(8));
            show(judge, {{0.75, third}});
            CHECK(judge.Thread() == QStringLiteral("rows"));
        }
        {
            // A hook that says something else, or nothing: OCR.
            Add::Judge judge;
            show(judge, {{0.75, first}});
            judge.Hook(QStringLiteral("other"), QStringLiteral("今日の天気は晴れです。"));
            show(judge, {{0.75, second}});
            show(judge, {{0.75, third}});
            CHECK(judge.Lines() == 2 && judge.Thread().isEmpty());
            CHECK(judge.Latest() == QStringLiteral("今日の天気は晴れです。"));
            CHECK(judge.Count(QStringLiteral("other")) == 1);
            // Another engine: counted from the beginning, what stands there is no new line.
            judge.Restart();
            CHECK(judge.Lines() == 0 && !show(judge, {{0.75, third}}));
            judge.Hook(QStringLiteral("good"), first);
            CHECK(show(judge, {{0.75, first}}));
            CHECK(judge.Thread() == QStringLiteral("good")); // one long line, exactly the same
        }
        {
            // The box emptied between two lines: the same line shown again counts.
            Add::Judge judge;
            show(judge, {{0.75, first}});
            show(judge, {});
            CHECK(show(judge, {{0.75, first}}));
            // OCR reading one letter another way is no line.
            CHECK(!show(judge, {{0.75, QString(first).replace(QStringLiteral("細"), QStringLiteral("紬"))}}));
        }
        {
            // While OCR reads the game: its lines against what a hook says.
            Add::Judge judge;
            judge.Hook(QStringLiteral("glyphs"), doubled(first));
            judge.Hook(QStringLiteral("text"), first);
            CHECK(!judge.Read(QStringLiteral("……。"), false) && judge.Lines() == 0); // says nothing
            CHECK(judge.Read(first.left(9), false) && judge.Read(first, true) && judge.Lines() == 1); // read half, then whole
            CHECK(judge.Thread() == QStringLiteral("text"));
            Add::Judge other;
            for (const QString& line : {first, second, third}) {
                other.Hook(QStringLiteral("glyphs"), doubled(line));
                CHECK(other.Read(line, false));
            }
            // A hook that says each character twice can be cleaned, and is taken where no other reads.
            CHECK(other.Lines() == Add::Judge::Wanted && other.Thread() == QStringLiteral("glyphs"));
            CHECK((Home::Lines::Suggested(other.Pairs(QStringLiteral("glyphs"))) == QStringList{QStringLiteral("characters")}));
            Add::Judge tagged;
            tagged.Hook(QStringLiteral("glyphs"), doubled(first));
            CHECK(tagged.Read(first, false) && tagged.Thread().isEmpty()); // one line is not enough for it
            tagged.Hook(QStringLiteral("tags"), QStringLiteral("WindowMessage\n") + first.left(5) + QStringLiteral("[r]") + first.mid(5) + QStringLiteral("[l][p]"));
            CHECK(tagged.Thread() == QStringLiteral("tags"));
        }
        {
            // Where the text stands in a picture nobody clicked through: the dialogue, not the menu.
            const auto area = [](const QList<QPair<double, QString>>& rows) {
                QString text;
                QList<QRectF> boxes;
                for (const auto& row : rows) {
                    for (int i = 0; i < row.second.size(); ++i) {
                        text.append(row.second[i]);
                        boxes.append(QRectF(0.1 + 0.03 * i, row.first, 0.028, 0.05));
                    }
                }
                return Add::TextArea(text, boxes);
            };
            const QRectF box = area({{0.02, menu}, {0.75, first}, {0.82, second}});
            CHECK(box.top() > 0.6 && box.bottom() > 0.9 && box.left() < 0.1 && box.right() > 0.9);
            CHECK(!area({{0.02, menu}}).isValid() && !area({}).isValid());
        }
        CHECK(Add::WindowRank(QStringLiteral("怪盗の夜"), QStringLiteral("kaitou.exe")) == 0);
        CHECK(Add::WindowRank(QStringLiteral("Tale"), QStringLiteral("tale.exe")) == 1);
        CHECK(Add::WindowRank(QStringLiteral("日本語 - Google Chrome"), QStringLiteral("Chrome.exe")) == 2);
        CHECK(Add::NameOf(QStringLiteral("怪盗の夜 ver1.02")) == QStringLiteral("怪盗の夜"));
        CHECK(Add::NameOf(QStringLiteral("Tale (v1.2.3)")) == QStringLiteral("Tale"));
        CHECK(Add::NameOf(QStringLiteral("428")) == QStringLiteral("428"));
        CHECK(Add::NameOf(QStringLiteral("Never7")) == QStringLiteral("Never7"));
    }
    {
        // The search for a setting: by the start of a word of its label first, then by its page
        // or the other words people use for it.
        using Home::SettingSearch::Match;
        const QString display = QStringLiteral("Display"), theme = QStringLiteral("Theme"), opacity = QStringLiteral("Opacity");
        CHECK(Match(QStringLiteral("the"), theme, display) == 2);
        CHECK(Match(QStringLiteral("THEME"), theme, display) == 2);
        CHECK(Match(QStringLiteral("eme"), theme, display) == 0);
        CHECK(Match(QStringLiteral("dark mode"), theme, display) == 1);
        CHECK(Match(QStringLiteral("transparency"), opacity, QStringLiteral("Popup")) == 1);
        CHECK(Match(QStringLiteral("popup opac"), opacity, QStringLiteral("Popup")) == 1);
        CHECK(Match(QStringLiteral("popup theme"), opacity, QStringLiteral("Popup")) == 0);
        CHECK(Match(QStringLiteral("rare"), QStringLiteral("Trigger"), {}, QStringLiteral("common rare")) == 1);
        CHECK(Match(QStringLiteral("  "), theme, display) == 0);
    }
    {
        // A step from between two steps goes to the next one on that side; the ends hold.
        CHECK(Home::Stepped(1250, 1, 500, 0, 50000) == 1500);
        CHECK(Home::Stepped(1250, -1, 500, 0, 50000) == 1000);
        CHECK(Home::Stepped(1000, 1, 500, 0, 50000) == 1500);
        CHECK(Home::Stepped(200, -1, 500, 0, 50000) == 0);
        CHECK(Home::Stepped(98, 1, 5, 40, 100) == 100);
        CHECK(Home::Stepped(40, -1, 5, 40, 100) == 40);
        CHECK(std::abs(Home::Stepped(1.1, 1, 0.1, 0.2, 3.0) - 1.2) < 1e-9);
    }
    {
        // Pictures by folder: only pictures, by their whole name.
        QTemporaryDir covers;
        Write(covers.filePath(QStringLiteral("ゲーム.png")), "x");
        Write(covers.filePath(QStringLiteral("notes.txt")), "x");
        Home::PictureFolders pictures;
        CHECK(pictures.Has(covers.path(), QStringLiteral("ゲーム.png")));
        CHECK(!pictures.Has(covers.path(), QStringLiteral("ゲーム.jpg")));
        CHECK(!pictures.Has(covers.path(), QStringLiteral("notes.txt")));
        CHECK(!pictures.Has(covers.filePath(QStringLiteral("nowhere")), QStringLiteral("ゲーム.png")));
    }
    {
        // Figures put in the files that are there: every console's, with its own games' only.
        QTemporaryDir home;
        QDir().mkpath(home.filePath(QStringLiteral("apps")));
        const QByteArray was = qgetenv("READER_HOME_DIR");
        qputenv("READER_HOME_DIR", home.path().toUtf8());
        const auto file = [&](const char* name) { return home.filePath(QStringLiteral("apps/") + QLatin1String(name)); };
        const auto read = [&](const char* name) {
            QFile one(file(name));
            return one.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(one.readAll()).object() : QJsonObject();
        };
        Write(file("reader-home-ps1.json"), R"({"app":"reader-home-ps1","system":"PlayStation","games":[{"id":"A","cover":"a.png"}],
            "stats":{"games":{"A":"One","GONE":"Two"},"days":[{"day":"2026-01-01","game":"A","chars":9},{"day":"2026-01-01","game":"GONE","chars":5}]}})");
        Write(file("reader-home-psp.json"), R"({"app":"reader-home-psp","games":[{"id":"B"}]})");
        Write(file("reader-home-lines.json"), R"({"app":"reader-home-lines","games":[{"id":"A"}]})");
        Write(file("other-app.json"), R"({"app":"other-app","games":[{"id":"A"}]})");
        ReaderUi::HomeLink::WriteStats(QStringLiteral("reader-home-"), QStringLiteral("reader-home-lines"), QJsonDocument::fromJson(R"({"install":"x",
            "games":{"A":"One","B":"Three"},"days":[{"day":"2026-01-01","game":"A","chars":4},{"day":"2026-01-02","game":"B","chars":7}]})").object());
        const QJsonObject ps1 = read("reader-home-ps1.json"), stats = ps1.value(QStringLiteral("stats")).toObject();
        CHECK(stats.value(QStringLiteral("days")).toArray().size() == 1); // what was deleted is gone from the figures
        CHECK(stats.value(QStringLiteral("days")).toArray().first().toObject().value(QStringLiteral("chars")).toInt() == 4);
        CHECK(stats.value(QStringLiteral("games")).toObject().keys() == QStringList{QStringLiteral("A")});
        CHECK(ps1.value(QStringLiteral("system")).toString() == QStringLiteral("PlayStation"));
        CHECK(ps1.value(QStringLiteral("games")).toArray().first().toObject().value(QStringLiteral("cover")).toString() == QStringLiteral("a.png"));
        CHECK(read("reader-home-psp.json").value(QStringLiteral("stats")).toObject().value(QStringLiteral("days")).toArray().size() == 1);
        CHECK(!read("reader-home-lines.json").contains(QStringLiteral("stats")));
        CHECK(!read("other-app.json").contains(QStringLiteral("stats")));
        was.isNull() ? qunsetenv("READER_HOME_DIR") : qputenv("READER_HOME_DIR", was);
    }
    {
        // A state's picture, with the core's two answers in either order.
        QTemporaryDir states;
        const QString picture = states.filePath(QStringLiteral("99.png")), staged = picture + QStringLiteral(".new-1");
        const auto text = [](const QString& path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("none");
        };
        for (const bool picture_first : {true, false}) {
            Write(picture, "old");
            Home::StatePictureFile file(picture, staged);
            if (picture_first) {
                Write(staged, "new");
                file.Grabbed();
                CHECK(text(picture) == "old");
                file.StateDone(true);
            } else {
                file.StateDone(true);
                CHECK(text(picture) == "none");
                Write(staged, "new");
                file.Grabbed();
            }
            CHECK(text(picture) == "new" && text(staged) == "none");
        }
        // A state that was not written keeps the old picture, and only the first answer counts.
        Write(picture, "old");
        Home::StatePictureFile failed(picture, staged);
        failed.StateDone(false);
        failed.StateDone(true);
        Write(staged, "new");
        failed.Grabbed();
        CHECK(text(picture) == "old" && text(staged) == "none");
        // No picture came: the old one shows another moment and goes.
        Home::StatePictureFile without(picture, staged);
        without.Grabbed();
        without.StateDone(true);
        CHECK(text(picture) == "none" && text(staged) == "none");
    }
    {
        // Of several programs of a name, the one that shows a window.
        QList<Home::Hooks::Program> programs(3);
        programs[0].name = QStringLiteral("game.exe");
        programs[1].name = QStringLiteral("game.exe");
        programs[1].window = QStringLiteral("The game");
        programs[2].name = QStringLiteral("other.exe");
        const auto found = Home::Hooks::ProgramNamed(QStringLiteral("game.exe"), programs);
        CHECK(found && found->window == QStringLiteral("The game"));
        CHECK(!Home::Hooks::ProgramNamed(QStringLiteral("absent.exe"), programs));
        CHECK(!Home::Hooks::ProgramNamed(QString(), programs));
    }
    const QString program = folder.filePath(QStringLiteral("made-up-reader"));
    Write(program, "x");
    Write(folder.filePath(QStringLiteral("apps/b-reader.json")),
          QByteArray(R"({"app":"b-reader","name":"B Reader","system":"Dreamcast","program":")") + program.toUtf8() +
              R"(","game_args":["-fullscreen","%ROM%"],"menu_args":["-menu"],"written":1000,
              "games":[{"id":"T-1","title":"あるゲーム","path":"/games/one.chd","cover":""},
                       {"id":"T-2","title":"Zebra","path":"/games/two.chd"},
                       {"id":"T-3","title":"Not for reading","path":"/games/three.chd","readable":false},
                       {"id":"T-4","title":"No file"}],
              "stats":{"games":{"T-2":"Zebra"},"days":[
                {"day":"2026-10-01","game":"T-2","chars":100,"active_ms":60000},
                {"day":"2026-10-03","game":"T-2","chars":50,"active_ms":120000}]}})");
    Write(folder.filePath(QStringLiteral("apps/a-reader.json")),
          R"({"app":"a-reader","name":"A Reader","system":"Nintendo Switch","program":"/nowhere/a",
              "games":[{"id":"0100","title":"Alpha","path":"/games/alpha.nsp"}],
              "stats":{"days":[{"day":"2026-10-03","game":"0100","chars":7,"active_ms":1000},
                               {"day":"2026-10-03","game":"gone","chars":1,"active_ms":1}]}})");
    Write(folder.filePath(QStringLiteral("apps/c-reader.json")),
          R"({"app":"c-reader","name":"C Reader","system":"PlayStation 2","program":"/nowhere/c",
              "games":[{"id":"S-1","title":"Twice","path":"/games/Twice (Japan) (Disc 1).iso"},
                       {"id":"S-1","title":"Twice","path":"/games/Twice (Japan) (Disc 2).iso"},
                       {"id":"S-2","title":"Copy","path":"/games/copy a.iso"},
                       {"id":"S-2","title":"Copy","path":"/games/copy b.iso"}]})");
    // An app whose games are installed titles, started by their ID; with its console's label,
    // place on the line and words for full screen of its own.
    Write(folder.filePath(QStringLiteral("apps/d-reader.json")),
          R"({"format":1,"app":"d-reader","name":"D Reader","system":"Made-up Handheld","short":"MUH","order":5,
              "program":"/nowhere/d","game_args":["-r","%ID%"],"fullscreen_args":["-F"],
              "games":[{"id":"ABCD00001","title":"Installed"},{"id":"","title":"No ID"}]})");
    Write(folder.filePath(QStringLiteral("apps/newer.json")), R"({"format":2,"app":"newer-reader"})");
    Write(folder.filePath(QStringLiteral("apps/broken.json")), "{ not json");
    Write(folder.filePath(QStringLiteral("apps/other.json")), R"({"something":"else"})");

    Home::Library library = Home::Load(folder.path());
    const Home::Library whole = library;
    {
        // Consecutive reading streak: today does not need activity yet; a missed day breaks the streak.
        const QList<Home::Day> days{{QStringLiteral("2026-11-05"), 900, 0}, {QStringLiteral("2026-11-07"), 10, 0},
                                    {QStringLiteral("2026-11-08"), 0, 0},   {QStringLiteral("2026-11-09"), 1200, 0},
                                    {QStringLiteral("2026-11-10"), 300, 0}};
        CHECK(Home::CharsOn(days, QStringLiteral("2026-11-09")) == 1200);
        CHECK(Home::CharsOn(days, QStringLiteral("2026-11-06")) == 0);
        CHECK(Home::Streak(days, QStringLiteral("2026-11-10")) == 2);
        CHECK(Home::Streak(days, QStringLiteral("2026-11-11")) == 2); // no reading recorded yet today
        CHECK(Home::Streak(days, QStringLiteral("2026-11-12")) == 0);
        CHECK(Home::Streak(days, QStringLiteral("2026-11-08")) == 1); // counts Nov 7; Nov 8 has 0 chars
        CHECK(Home::Streak({}, QStringLiteral("2026-11-10")) == 0);
    }
    // The consoles in their order, whatever the files are called.
    CHECK(library.apps.size() == 4);
    CHECK(library.apps[0].app == QStringLiteral("d-reader")); // its own order, before the Switch's
    library.apps.removeFirst();
    CHECK(library.apps[0].app == QStringLiteral("a-reader"));
    CHECK(library.apps[1].app == QStringLiteral("c-reader"));
    CHECK(library.apps[2].app == QStringLiteral("b-reader"));
    CHECK(!library.apps[0].program_found);
    CHECK(library.apps[2].program_found);
    QStringList twice;
    for (const Home::Game& game : library.apps[1].games) {
        twice.append(game.title);
    }
    CHECK(twice == (QStringList{QStringLiteral("Twice · Disc 1"), QStringLiteral("Twice · Disc 2"),
                                QStringLiteral("Copy · copy a"), QStringLiteral("Copy · copy b")}));
    CHECK(library.apps[0].game_args == QStringList{QStringLiteral("%ROM%")});
    CHECK(library.problems.size() == 3); // broken, other, and newer (a format of the future)
    CHECK(library.problems.filter(QStringLiteral("newer.json")).size() == 1);
    // Only what can be read and has a file (or, for an app that starts games by ID, an ID);
    // the last read first, then by title.
    CHECK(library.games.size() == 8);
    library.games.removeIf([](const Home::Game& game) { return game.app == QStringLiteral("d-reader"); });
    CHECK(library.games.size() == 7);
    CHECK(library.games[0].title == QStringLiteral("Alpha") || library.games[0].title == QStringLiteral("Zebra"));
    CHECK(library.games[0].chars > 0);
    CHECK(library.games[6].chars == 0);
    for (const Home::Game& game : library.games) {
        if (game.id == QStringLiteral("T-2")) {
            CHECK(game.chars == 150);
            CHECK(game.active_ms == 180000);
            CHECK(game.last_day == QStringLiteral("2026-10-03"));
            CHECK(game.system == QStringLiteral("Dreamcast"));
        }
    }
    // The days of every app together, oldest first; a game no longer listed still counts.
    CHECK(library.days.size() == 2);
    CHECK(library.days[0].day == QStringLiteral("2026-10-01"));
    CHECK(library.days[1].chars == 58);
    CHECK(library.chars == 158);
    CHECK(library.apps[2].chars == 150);
    Home::Game two;
    two.id = QStringLiteral("T-2");
    two.path = QStringLiteral("/games/two.chd");
    CHECK(Home::GameArguments(library.apps[2], two, false) ==
          (QStringList{QStringLiteral("-fullscreen"), QStringLiteral("/games/two.chd")}));
    CHECK(Home::GameArguments(library.apps[2], two, true) == QStringList{QStringLiteral("/games/two.chd")});
    // By ID, with the app's own word for full screen added unless games start in a window.
    const Home::App& by_id = whole.apps[0];
    CHECK(!Home::NeedsFile(by_id));
    CHECK(by_id.games.size() == 1);
    CHECK(by_id.games[0].title == QStringLiteral("Installed"));
    CHECK(Home::GameArguments(by_id, by_id.games[0], false) ==
          (QStringList{QStringLiteral("-F"), QStringLiteral("-r"), QStringLiteral("ABCD00001")}));
    CHECK(Home::GameArguments(by_id, by_id.games[0], true) ==
          (QStringList{QStringLiteral("-r"), QStringLiteral("ABCD00001")}));
    // Words for full screen that only mean it together, beside others of the same kind.
    Home::App two_words;
    two_words.game_args = {QStringLiteral("-config"), QStringLiteral("x=1"), QStringLiteral("%ROM%")};
    two_words.fullscreen_args = {QStringLiteral("-config"), QStringLiteral("window:fullscreen=yes")};
    CHECK(Home::GameArguments(two_words, two, true) ==
          (QStringList{QStringLiteral("-config"), QStringLiteral("x=1"), QStringLiteral("/games/two.chd")}));
    CHECK(Home::GameArguments(two_words, two, false) ==
          (QStringList{QStringLiteral("-config"), QStringLiteral("window:fullscreen=yes"), QStringLiteral("-config"),
                       QStringLiteral("x=1"), QStringLiteral("/games/two.chd")}));
    CHECK(Home::WithoutFullScreen(two_words, Home::GameArguments(two_words, two, false)) ==
          Home::GameArguments(two_words, two, true));
    // The consoles' labels: the app's own, Furoshiki's, or the name.
    CHECK(Home::ShortSystem(whole, QStringLiteral("Made-up Handheld")) == QStringLiteral("MUH"));
    CHECK(Home::ShortSystem(whole, QStringLiteral("PlayStation 2")) == QStringLiteral("PS2"));
    CHECK(Home::ShortSystem(whole, QStringLiteral("Some Console")) == QStringLiteral("SOME CONSOLE"));
    CHECK(Home::CountText(12345) == QStringLiteral("12,345"));
    // The shared settings come back as they were written.
    QJsonObject steam;
    steam.insert(QStringLiteral("sensitivity"), 1.5);
    QJsonObject shared;
    shared.insert(QStringLiteral("steam"), steam);
    CHECK(Home::LoadShared(folder.path()).isEmpty());
    CHECK(Home::SaveShared(folder.path(), shared));
    CHECK(Home::LoadShared(folder.path()) == shared);
    // An empty folder is an empty library.
    CHECK(Home::Load(folder.filePath(QStringLiteral("none"))).apps.isEmpty());

    // Each sound is a WAV file with something in it, and short.
    for (int i = 0; i < static_cast<int>(Home::Sound::Count); ++i) {
        const QByteArray wav = Home::MakeSound(static_cast<Home::Sound>(i));
        CHECK(wav.startsWith("RIFF"));
        CHECK(wav.mid(8, 4) == "WAVE");
        CHECK(wav.size() > 44 + 1000);
        CHECK(wav.size() < 44 + 2 * 3 * 44100);
        bool loud = false;
        for (int at = 44; at + 1 < wav.size(); at += 2) {
            const int sample = static_cast<qint16>(static_cast<quint8>(wav[at]) | (static_cast<quint8>(wav[at + 1]) << 8));
            loud = loud || std::abs(sample) > 3000;
        }
        CHECK(loud);
    }
    // The settings for playing, in layers: a game's, a console's, all consoles', the core's.
    {
        const QString file = folder.filePath(QStringLiteral("program/settings.json"));
        Home::PlaySetting resolution{QStringLiteral("picture.resolution"), {}, Home::PlaySetting::Number,
                                     QStringLiteral("1"), 1, 8, 1, {}};
        Home::PlaySetting true_color{QStringLiteral("ps1.true_color"), QStringLiteral("True colour"),
                                     Home::PlaySetting::Switch, QStringLiteral("0"), 0, 0, 0, {}};
        Home::PlaySetting aspect{QStringLiteral("picture.aspect"), {}, Home::PlaySetting::Choice, QStringLiteral("auto"),
                                 0, 0, 0, {QStringLiteral("auto"), QStringLiteral("4:3"), QStringLiteral("16:9")}};
        Home::PlaySetting crt{QStringLiteral("picture.crt"), {}, Home::PlaySetting::Text, {}, 0, 0, 0, {}};
        CHECK(resolution.Common() && !true_color.Common() && crt.Hidden() && !aspect.Hidden());
        {
            // A choice said by the name its core gives it (reader_core_info.setting_choice_labels),
            // else by its value.
            Home::PlaySetting layout{QStringLiteral("3ds.layout"), {}, Home::PlaySetting::Choice, QStringLiteral("top_bottom"),
                                     0, 0, 0, {QStringLiteral("top_bottom"), QStringLiteral("side_by_side")},
                                     {QStringLiteral("Top and bottom"), QString()}};
            CHECK(layout.Said(QStringLiteral("top_bottom")) == QStringLiteral("Top and bottom"));
            CHECK(layout.Shown(QStringLiteral("top_bottom")) == QStringLiteral("TOP AND BOTTOM"));
            CHECK(layout.Said(QStringLiteral("side_by_side")) == QStringLiteral("Side by side"));
            CHECK(aspect.Said(QStringLiteral("4:3")) == QStringLiteral("4:3"));
        }
        Home::PlaySettings settings(file);
        // Nothing set: the core's own.
        CHECK(settings.Value(resolution, QStringLiteral("ps1")).value == QStringLiteral("1"));
        CHECK(settings.Value(resolution, QStringLiteral("ps1")).from == Home::PlaySettings::Layer::Default);
        // All consoles, then one console differing, then one game.
        settings.Set(QStringLiteral("picture.resolution"), QStringLiteral("2"));
        CHECK(settings.Value(resolution, QStringLiteral("ps1")).value == QStringLiteral("2"));
        CHECK(settings.Value(resolution, QStringLiteral("ps1")).from == Home::PlaySettings::Layer::All);
        settings.Set(QStringLiteral("picture.resolution"), QStringLiteral("4"), QStringLiteral("ps1"));
        CHECK(settings.Value(resolution, QStringLiteral("ps1")).value == QStringLiteral("4"));
        CHECK(settings.Value(resolution, QStringLiteral("ps2")).value == QStringLiteral("2"));
        settings.Set(QStringLiteral("picture.resolution"), QStringLiteral("3"), QStringLiteral("ps1"), QStringLiteral("SLPS-01645"));
        CHECK(settings.Value(resolution, QStringLiteral("ps1"), QStringLiteral("SLPS-01645")).from ==
              Home::PlaySettings::Layer::Game);
        CHECK(settings.HasGame(QStringLiteral("ps1"), QStringLiteral("SLPS-01645")));
        CHECK((settings.GamesKept() == QList<QPair<QString, QString>>{{QStringLiteral("ps1"), QStringLiteral("SLPS-01645")}}));
        CHECK(settings.Value(resolution, QStringLiteral("ps1"), QStringLiteral("SLPS-01794")).value == QStringLiteral("4"));
        // A console's own setting is not taken from all consoles' layer.
        settings.Set(QStringLiteral("ps1.true_color"), QStringLiteral("1"));
        CHECK(settings.Value(true_color, QStringLiteral("ps1")).value == QStringLiteral("0"));
        settings.Clear(QStringLiteral("ps1.true_color"));
        settings.Set(QStringLiteral("ps1.true_color"), QStringLiteral("1"), QStringLiteral("ps1"));
        // "Use the shared value" takes the console's away.
        settings.Clear(QStringLiteral("picture.resolution"), QStringLiteral("ps1"));
        CHECK(!settings.IsSet(QStringLiteral("picture.resolution"), QStringLiteral("ps1")));
        CHECK(settings.Value(resolution, QStringLiteral("ps1")).value == QStringLiteral("2"));
        // Kept in its file and read back.
        CHECK(settings.Save());
        CHECK(settings.FileFound() == Home::PlaySettings::Found::Read);
        {
            // A file that is there but could not be read is not replaced by the next change.
            // (A folder of the file's name: it exists and cannot be opened, whoever runs the test.)
            QTemporaryDir unread;
            const QString path = unread.filePath(QStringLiteral("settings.json"));
            const QByteArray kept = R"({"all":{"picture.resolution":"2","sound.volume":"70"},"format":1})";
            CHECK(QDir().mkpath(path));
            Home::PlaySettings blocked(path);
            CHECK(blocked.FileFound() == Home::PlaySettings::Found::Unreadable);
            blocked.Set(QStringLiteral("picture.aspect"), QStringLiteral("16:9"));
            blocked.SetFolders(QStringLiteral("ps1"), {QStringLiteral("/games/ps1")});
            CHECK(!blocked.Save()); // nothing written while it cannot be read
            CHECK(QFileInfo(path).isDir());
            CHECK(blocked.Raw(QStringLiteral("picture.aspect")) == QStringLiteral("16:9")); // shown meanwhile
            // Readable again: the changes go on top of what the file holds.
            CHECK(QDir().rmdir(path));
            {
                QFile out(path);
                CHECK(out.open(QIODevice::WriteOnly));
                out.write(kept);
            }
            CHECK(blocked.Save());
            const Home::PlaySettings merged(path);
            CHECK(merged.Raw(QStringLiteral("picture.resolution")) == QStringLiteral("2"));
            CHECK(merged.Raw(QStringLiteral("sound.volume")) == QStringLiteral("70"));
            CHECK(merged.Raw(QStringLiteral("picture.aspect")) == QStringLiteral("16:9"));
            CHECK(merged.Folders(QStringLiteral("ps1")) == QStringList{QStringLiteral("/games/ps1")});

            // A file cut short: the original is kept beside the new one before it is replaced.
            const QByteArray cut = kept.left(30);
            for (int round = 1; round <= 2; ++round) {
                {
                    QFile out(path);
                    CHECK(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
                    out.write(cut + QByteArray::number(round));
                }
                Home::PlaySettings damaged(path);
                CHECK(damaged.FileFound() == Home::PlaySettings::Found::Damaged);
                damaged.Set(QStringLiteral("sound.volume"), QStringLiteral("40"));
                CHECK(damaged.Save());
                QFile copy(path + (round == 1 ? QStringLiteral(".damaged") : QStringLiteral(".damaged-2")));
                CHECK(copy.open(QIODevice::ReadOnly));
                CHECK(copy.readAll() == cut + QByteArray::number(round));
                CHECK(Home::PlaySettings(path).Raw(QStringLiteral("sound.volume")) == QStringLiteral("40"));
            }
            // No file and an empty file are both nothing set, with nothing to keep.
            CHECK(QFile::remove(path));
            CHECK(Home::PlaySettings(path).FileFound() == Home::PlaySettings::Found::Missing);
            {
                QFile out(path);
                CHECK(out.open(QIODevice::WriteOnly));
            }
            Home::PlaySettings empty(path);
            CHECK(empty.FileFound() == Home::PlaySettings::Found::Missing);
            empty.Set(QStringLiteral("sound.volume"), QStringLiteral("55"));
            CHECK(empty.Save());
            CHECK(!QFileInfo::exists(path + QStringLiteral(".damaged-3")));
        }
        const Home::PlaySettings again(file);
        CHECK(again.Value(true_color, QStringLiteral("ps1")).value == QStringLiteral("1"));
        CHECK(again.Value(resolution, QStringLiteral("ps1"), QStringLiteral("SLPS-01645")).value == QStringLiteral("3"));
        // What a core is handed: every setting it understands, the reader's own left out.
        const Home::PlayConsole ps1{QStringLiteral("ps1"), QStringLiteral("PS1"), QStringLiteral("station-reader"),
                                    {resolution, true_color, aspect, crt}};
        const auto values = again.ValuesFor(ps1);
        CHECK(values.size() == 3);
        CHECK(values.contains({QStringLiteral("picture.resolution"), QStringLiteral("2")}));
        CHECK(values.contains({QStringLiteral("ps1.true_color"), QStringLiteral("1")}));
        CHECK(values.contains({QStringLiteral("picture.aspect"), QStringLiteral("auto")}));
        // A page's moves: a switch flips, a choice goes round, a number stays within its ends.
        CHECK(true_color.Moved(QStringLiteral("0"), 1) == QStringLiteral("1"));
        CHECK(true_color.Moved(QStringLiteral("1"), -1) == QStringLiteral("0"));
        CHECK(aspect.Moved(QStringLiteral("16:9"), 1) == QStringLiteral("auto"));
        CHECK(aspect.Moved(QStringLiteral("auto"), -1) == QStringLiteral("16:9"));
        CHECK(resolution.Moved(QStringLiteral("8"), 1) == QStringLiteral("8"));
        CHECK(resolution.Moved(QStringLiteral("2"), 1) == QStringLiteral("3"));
        CHECK(resolution.Shown(QStringLiteral("3")) == QStringLiteral("3×"));
    }

    // The popup's look in the layers (popup_style.h): set for all consoles, one console or one
    // game; nothing set leaves the reader's own setting; a style file out and back in.
    {
        QTemporaryDir program;
        const QString folder = Home::PopupStyle::Folder(program.path());
        // A design over Yomitan dark (popup_design.h): its values and its order as the page's CSS.
        Home::PopupDesign::Design mine{QStringLiteral("yomitan-dark-mine"), QStringLiteral("yomitan-dark"),
                                       QJsonObject{{QStringLiteral("headword.size"), 31}, {QStringLiteral("glosses.colour"), QStringLiteral("#ff00ff")},
                                                   {QStringLiteral("popup.radius"), 99}, {QStringLiteral("no.such"), 1}},
                                       {QStringLiteral("senses"), QStringLiteral("head")}, {}};
        mine = Home::PopupDesign::FromJson(Home::PopupDesign::ToJson(mine)); // what is no setting of an element, or out of bounds, is left or brought in
        CHECK(!mine.values.contains(QStringLiteral("no.such")) && mine.values.value(QStringLiteral("popup.radius")).toDouble() == 28);
        CHECK(Home::PopupDesign::Save(folder, mine));
        const QString css = Home::PopupDesign::Css(mine);
        CHECK(css.contains(QStringLiteral(".headword { font-size: calc(31px * var(--scale)) !important; }")));
        CHECK(css.contains(QStringLiteral("color: #ff00ff !important")) && css.contains(QStringLiteral(".entry > .head { order: 2 !important; }")));
        // A look the app no longer has: a design over it is over the closest one, and so is a layer.
        const Home::PopupDesign::Design over_old = Home::PopupDesign::FromJson(
            {{QStringLiteral("base"), QStringLiteral("notebook")}, {QStringLiteral("values"), QJsonObject{{QStringLiteral("headword.size"), 30}}}});
        CHECK(over_old.base == QStringLiteral("paper") && over_old.values.size() == 1);
        {
            Home::PlaySettings old(program.filePath(QStringLiteral("old-looks.json")));
            const QString key = QStringLiteral("popup.theme"), ps2 = QStringLiteral("ps2"), game = QStringLiteral("SLPM-65550");
            old.Set(key, QStringLiteral("kon-neo"));
            old.Set(key, QStringLiteral("obsidian"), ps2);
            old.Set(key, QStringLiteral("ki"), ps2, game);
            old.Set(key, QStringLiteral("glass"), QStringLiteral("ps1"));
            old.Set(key, QStringLiteral("classic"), QStringLiteral("switch"));
            CHECK(Home::PopupStyle::CarryOver(old) == 4 && Home::PopupStyle::CarryOver(old) == 0);
            CHECK(old.Raw(key, QStringLiteral("switch")) == QStringLiteral("kon"));
            CHECK(old.Raw(key) == QStringLiteral("kon") && old.Raw(key, ps2) == QStringLiteral("kumihan"));
            CHECK(old.Raw(key, ps2, game) == QStringLiteral("paper") && old.Raw(key, QStringLiteral("ps1")) == QStringLiteral("glass"));
        }
        CHECK(Home::PopupDesign::FreeName(folder, QStringLiteral("yomitan-dark")) == QStringLiteral("yomitan-dark-mine-2"));
        CHECK(Home::PopupDesign::Shown(mine.name, mine.base) == QStringLiteral("Serif noir · custom"));
        CHECK(Home::PopupDesign::InFolder(folder, QStringLiteral("paper")).isEmpty() && Home::PopupDesign::InFolder(folder, QStringLiteral("yomitan-dark")).size() == 1);
        const QList<Home::PlaySetting> popup = Home::PopupStyle::Settings(folder);
        CHECK(!popup[0].choices.contains(QStringLiteral("classic")));
        CHECK(popup.size() == 19 && popup[0].Common() && popup[1].key == QStringLiteral("popup.design") && popup[1].choices.contains(mine.name));
        Home::PlaySettings settings(program.filePath(QStringLiteral("settings.json")));
        const auto layered = [&](const char* key, const char* console = "", const char* game = "") {
            return Home::PopupStyle::Layered(settings, folder, QString::fromLatin1(key), QString::fromLatin1(console),
                                             QString::fromLatin1(game));
        };
        CHECK(!layered("reader_popup_theme").has_value());
        CHECK(settings.Value(popup[0], {}, {}).value == QStringLiteral("kon"));
        settings.Set(QStringLiteral("popup.theme"), QStringLiteral("paper"));
        settings.Set(QStringLiteral("popup.theme"), QStringLiteral("yomitan-dark"), QStringLiteral("ps2"));
        settings.Set(QStringLiteral("popup.design"), mine.name, QStringLiteral("ps2"), QStringLiteral("SLPM-65550"));
        settings.Set(QStringLiteral("popup.design"), mine.name, QStringLiteral("ps1"));
        settings.Set(QStringLiteral("popup.mark_unknown"), QStringLiteral("0"), QStringLiteral("ps1"));
        CHECK(layered("reader_popup_theme", "ps1") == QStringLiteral("paper"));
        CHECK(layered("reader_popup_theme", "ps2") == QStringLiteral("yomitan-dark"));
        // Drawn over its own look only: on the PS1 the look is Paper, and nothing is drawn over it;
        // with no design the reader's CSS of before is not drawn either.
        CHECK(layered("reader_popup_css", "ps2", "SLPM-65550") == css);
        CHECK(layered("reader_popup_css", "ps1") == QString());
        CHECK(layered("reader_popup_css", "ps2") == QString());
        CHECK(layered("reader_popup_mark_unknown", "ps1") == QStringLiteral("false"));
        CHECK(!layered("reader_crt").has_value());
        // A width of nothing is the look's own: a step up from it starts at the least there is,
        // and a step down from the least gives the look's own back.
        const auto width = std::find_if(popup.cbegin(), popup.cend(), [](const Home::PlaySetting& one) { return one.key == QStringLiteral("popup.width"); });
        CHECK(width != popup.cend());
        if (width != popup.cend()) {
            CHECK(width->Moved(QStringLiteral("0"), 1) == QStringLiteral("280"));
            CHECK(width->Moved(QStringLiteral("280"), 1) == QStringLiteral("300"));
            CHECK(width->Moved(QStringLiteral("280"), -1) == QStringLiteral("0"));
            CHECK(width->Moved(QStringLiteral("0"), -1) == QStringLiteral("0"));
        }
        // Text settings of the popup go by console and game too.
        settings.Set(QStringLiteral("popup.audio_sources"), QStringLiteral("https://example.org/{term}"), QStringLiteral("ps1"));
        CHECK(layered("reader_word_audio_sources", "ps1") == QStringLiteral("https://example.org/{term}"));
        CHECK(!layered("reader_word_audio_sources", "ps2").has_value());
        // No core is handed the popup's.
        const Home::PlayConsole ps2{QStringLiteral("ps2"), QStringLiteral("PS2"), QStringLiteral("pcsx2-reader"), popup};
        CHECK(settings.ValuesFor(ps2, QStringLiteral("SLPM-65550")).isEmpty());
        // A game's cards: its own deck, else its console's; not handed to the core.
        const Home::PlaySetting& deck = Home::AnkiSettings()[0];
        CHECK(deck.group == QStringLiteral("Anki"));
        CHECK(!deck.Hidden());
        CHECK(deck.Said({}) == QStringLiteral("Same as Anki setup"));
        CHECK(deck.Shown(QStringLiteral("Mining::Clannad")) == QStringLiteral("Mining::Clannad"));
        Home::PlaySettings cards;
        cards.Set(deck.key, QStringLiteral("Mining::PS2"), QStringLiteral("ps2"));
        cards.Set(deck.key, QStringLiteral("Mining::Clannad"), QStringLiteral("ps2"), QStringLiteral("SLPM-65550"));
        CHECK(cards.Value(deck, QStringLiteral("ps2"), QStringLiteral("SLPM-65550")).value == QStringLiteral("Mining::Clannad"));
        CHECK(cards.Value(deck, QStringLiteral("ps2"), QStringLiteral("SLPM-1")).value == QStringLiteral("Mining::PS2"));
        // Scene links: on for each console until it is turned off, and a game can differ from its console.
        const Home::PlaySetting& scenes = Home::AnkiSettings()[2];
        CHECK(scenes.group == QStringLiteral("Anki") && !scenes.Hidden());
        CHECK(cards.Value(scenes, QStringLiteral("ps2"), QStringLiteral("SLPM-1")).value == QStringLiteral("1"));
        cards.Set(scenes.key, QStringLiteral("0"), QStringLiteral("ps2"));
        cards.Set(scenes.key, QStringLiteral("1"), QStringLiteral("ps2"), QStringLiteral("SLPM-65550"));
        CHECK(cards.Value(scenes, QStringLiteral("ps2"), QStringLiteral("SLPM-1")).value == QStringLiteral("0"));
        CHECK(cards.Value(scenes, QStringLiteral("ps2"), QStringLiteral("SLPM-65550")).value == QStringLiteral("1"));
        CHECK(cards.Value(scenes, QStringLiteral("psp")).value == QStringLiteral("1"));
        CHECK(cards.ValuesFor(Home::PlayConsole{QStringLiteral("ps2"), {}, {}, {scenes}}, {}).isEmpty());
        // Out as one file (its design whole, its stylesheet as "css" for the Android apps), and in
        // again for another console, the design a file of its own.
        const QJsonObject style = Home::PopupStyle::Export(settings, folder, QStringLiteral("ps2"), QStringLiteral("SLPM-65550"),
                                                           [](const QString&) { return QStringLiteral("count"); });
        CHECK(style.value(QStringLiteral("theme")).toString() == QStringLiteral("yomitan-dark"));
        CHECK(style.value(QStringLiteral("css")).toString() == css && style.value(QStringLiteral("design")).toObject().value(QStringLiteral("base")).toString() == QStringLiteral("yomitan-dark"));
        CHECK(style.value(QStringLiteral("lookups")).toString() == QStringLiteral("count"));
        CHECK(Home::PopupStyle::Import(style, settings, folder, QStringLiteral("from ps2!"), QStringLiteral("psp"), {}).isEmpty());
        CHECK(layered("reader_popup_theme", "psp") == QStringLiteral("yomitan-dark"));
        CHECK(settings.Raw(QStringLiteral("popup.design"), QStringLiteral("psp")) == QStringLiteral("from-ps2-"));
        CHECK(layered("reader_popup_css", "psp") == Home::PopupDesign::Css(*Home::PopupDesign::Load(folder, QStringLiteral("from-ps2-"))));
        {
            // A style file never takes the place of another file: a free name each time, and the
            // same file twice adds nothing.
            const QString here = Home::PopupStyle::Folder(program.filePath(QStringLiteral("imports")));
            Home::PlaySettings into(program.filePath(QStringLiteral("imports.json")));
            const auto import = [&](const QString& name, int size) {
                QJsonObject file = style, design = style.value(QStringLiteral("design")).toObject();
                design.insert(QStringLiteral("values"), QJsonObject{{QStringLiteral("headword.size"), size}});
                file.insert(QStringLiteral("design"), design);
                return Home::PopupStyle::Import(file, into, here, name, {}, {}).isEmpty() ? into.Raw(QStringLiteral("popup.design")) : QString();
            };
            const auto size_of = [&](const QString& name) {
                const auto one = Home::PopupDesign::Load(here, name);
                return one ? one->values.value(QStringLiteral("headword.size")).toInt() : 0;
            };
            const QString shared = QStringLiteral("popup-style");
            CHECK(import(shared, 20) == shared && import(shared, 24) == shared + QStringLiteral("-2"));
            CHECK(size_of(shared) == 20 && size_of(shared + QStringLiteral("-2")) == 24);
            CHECK(import(shared, 20) == shared && import(shared, 24) == shared + QStringLiteral("-2"));
            CHECK(Home::PopupDesign::InFolder(here).size() == 2);
            // The user's own changes to a style, though the same.
            const QString own = QStringLiteral("yomitan-dark-mine");
            CHECK(Home::PopupDesign::Save(here, {own, QStringLiteral("yomitan-dark"), {{QStringLiteral("headword.size"), 26}}, {}, {}, QStringLiteral("all")}));
            CHECK(import(own, 26) == own + QStringLiteral("-2") && import(own, 28) == own + QStringLiteral("-3"));
            CHECK(size_of(own) == 26 && Home::PopupDesign::Load(here, own)->place == QStringLiteral("all"));
            // A style file exported to this folder stays a style file.
            const QString exported = here + QStringLiteral("/exported.json");
            CHECK(JsonFile::Write(exported, style) && !Home::PopupDesign::IsDesignFile(exported));
            CHECK(import(QStringLiteral("exported"), 22) == QStringLiteral("exported-2"));
            CHECK(JsonFile::Read(exported) == style && Home::PopupDesign::IsDesignFile(here + QStringLiteral("/exported-2.json")));
            // Names in Japanese keep apart; one with no letter in it is named after its style.
            CHECK(import(QStringLiteral("かっこいい"), 21) == QStringLiteral("かっこいい") && import(QStringLiteral("和紙"), 23) == QStringLiteral("和紙"));
            CHECK(size_of(QStringLiteral("かっこいい")) == 21 && size_of(QStringLiteral("和紙")) == 23);
            CHECK(import(QStringLiteral("？！"), 25) == own + QStringLiteral("-4"));
            CHECK(Home::PopupDesign::Remove(here, QStringLiteral("和紙")) && size_of(QStringLiteral("和紙")) == 0);
        }
        CHECK(!Home::PopupStyle::Import(QJsonObject{{QStringLiteral("theme"), QStringLiteral("paper")}}, settings, folder,
                                        QStringLiteral("x"), {}, {}).isEmpty());
        // The popup's editor: a style's font and three colours, its own changes for all consoles,
        // a console or a game (popup_custom.h).
        {
            namespace Custom = Home::PopupCustom;
            namespace Style = Home::PopupStyle;
            Custom::StyleSheet() = [](const QString& style) {
                QFile css(QStringLiteral(HOME_SOURCE_DIR "/../shared/popup/themes/%1.css").arg(style));
                return css.open(QIODevice::ReadOnly) ? QString::fromUtf8(css.readAll()) : QString();
            };
            const Custom::Own kon = Custom::OwnOf(Custom::StyleSheet()(QStringLiteral("kon")));
            CHECK(kon.ground == QColor(0x10, 0x1a, 0x3a) && kon.text == QColor(0xec, 0xe5, 0xd3) && kon.top);
            CHECK(!Custom::OwnOf(Custom::StyleSheet()(QStringLiteral("glass"))).top);
#ifndef HOME_PUBLIC  // The one style lit from its corners is not in a published build.
            {
                // A style lit from its corners has the colour chosen in them too, each as easy to read on.
                const Custom::Own ff7 = Custom::OwnOf(Custom::StyleSheet()(QStringLiteral("ff7")));
                CHECK(ff7.corners && !kon.corners);
                for (const Custom::Swatch& ground : Custom::Grounds()) {
                    const QJsonObject values{{Custom::Ground, ground.colour.name()}};
                    const QString css = Custom::Css(values, ff7);
                    CHECK(css.contains(QStringLiteral("--win-tl: %1 !important").arg(ground.colour.name())));
                    const QColor text = Custom::DrawnWith(values, ff7).text;
                    static const QRegularExpression corner(QStringLiteral("--win-..: (#[0-9a-f]{6}) !important"));
                    int corners = 0;
                    for (auto it = corner.globalMatch(css); it.hasNext(); ++corners) {
                        CHECK(Custom::Contrast(text, QColor(it.next().captured(1))) >= Custom::Contrast(text, ground.colour) - 0.01);
                    }
                    CHECK(corners == 4 && css.contains(QStringLiteral("text-shadow: none")) == (text.lightness() < 128));
                    CHECK(!Custom::Css(values, kon).contains(QStringLiteral("--win-")));
                }
                CHECK(!Custom::Css({{Custom::Text, QStringLiteral("#ece5d3")}}, ff7).contains(QStringLiteral("--win-")));
            }
#endif
            // Whatever is chosen can be read, on every style.
            for (const QString& name : ReaderApp::ReaderSettings::PopupThemes()) {
                const Custom::Own own = Custom::OwnOf(Custom::StyleSheet()(name));
                for (const Custom::Swatch& ground : Custom::Grounds()) {
                    const Custom::Drawn drawn = Custom::DrawnWith({{Custom::Ground, ground.colour.name()}}, own);
                    CHECK(Custom::Contrast(drawn.text, drawn.ground) >= 4.5 && Custom::Contrast(drawn.accent, drawn.ground) >= 1.6);
                    CHECK(Custom::TextsOn(ground.colour).size() >= 4);
                }
            }
            QTemporaryDir other;
            const QString files = Style::Folder(other.path());
            Home::PlaySettings play(other.filePath(QStringLiteral("settings.json")));
            const Style::Layer all, ps2_layer{QStringLiteral("ps2"), {}}, game{QStringLiteral("ps2"), QStringLiteral("SLPM-65550")};
            const auto now = [&](const Style::Layer& layer) {
                const Style::Choices choices = Style::ChoicesOn(play, files, layer);
                return choices.all.value(choices.now).name;
            };
            const auto choose = [&](const QString& name, const Style::Layer& layer) {
                for (const Style::Choice& one : Style::ChoicesOn(play, files, layer).all) {
                    if (one.name == name) {
                        Style::Choose(play, one, layer);
                        return true;
                    }
                }
                return false;
            };
            const auto css_on = [&](const Style::Layer& layer) {
                return Style::Layered(play, files, QStringLiteral("reader_popup_css"), layer.console, layer.game).value_or(QString());
            };
            CHECK(now(all) == QStringLiteral("Kon") && css_on(all).isEmpty());
            CHECK(Style::SetCustom(play, files, all, Custom::Ground, QStringLiteral("#fbf8f1")));
            CHECK(now(all) == QStringLiteral("Kon · custom") && css_on(all).contains(QStringLiteral("--ground: #fbf8f1 !important")));
            CHECK(css_on(all).contains(QStringLiteral("--text: #1c2026 !important"))); // Kon's cream would not show
            CHECK(css_on(game) == css_on(all));
            // Text that a new background hides goes back to the style's own.
            CHECK(Style::SetCustom(play, files, all, Custom::Ground, QStringLiteral("#08080a")));
            CHECK(Style::SetCustom(play, files, all, Custom::Text, QStringLiteral("#f2c97a")));
            CHECK(css_on(all).contains(QStringLiteral("--text: #f2c97a")));
            CHECK(Style::SetCustom(play, files, all, Custom::Ground, QStringLiteral("#ffffff")));
            CHECK(!Style::InUseOn(play, files, all).values.contains(Custom::Text));
            // Each style keeps its own changes.
            CHECK(choose(QStringLiteral("Paper"), all) && now(all) == QStringLiteral("Paper") && css_on(all).isEmpty());
            CHECK(choose(QStringLiteral("Kon · custom"), all) && css_on(all).contains(QStringLiteral("--ground: #ffffff")));
            // A console's changes are its own, made from all consoles', and stay its own.
            CHECK(Style::SetCustom(play, files, ps2_layer, Custom::Font, QStringLiteral("dot")));
            CHECK(css_on(ps2_layer).contains(QStringLiteral("DotGothic16")) && css_on(ps2_layer).contains(QStringLiteral("--ground: #ffffff")));
            CHECK(!css_on(all).contains(QStringLiteral("DotGothic16")) && css_on(game) == css_on(ps2_layer));
            CHECK(choose(QStringLiteral("Paper"), all) && now(ps2_layer) == QStringLiteral("Kon · custom"));
            // Reset there: the style as it is, though all consoles have changes to it.
            CHECK(Style::ResetCustom(play, files, ps2_layer) && now(ps2_layer) == QStringLiteral("Kon") && css_on(ps2_layer).isEmpty());
            CHECK(Style::HasOwn(play, files, ps2_layer));
            Style::ClearOwn(play, files, ps2_layer);
            CHECK(!Style::HasOwn(play, files, ps2_layer) && now(ps2_layer) == QStringLiteral("Paper"));
            CHECK(choose(QStringLiteral("Kon · custom"), all) && Style::ResetCustom(play, files, all));
            CHECK(now(all) == QStringLiteral("Kon") && Home::PopupDesign::InFolder(files).isEmpty());
            // A design with a name of its own stands beside its style, and is changed where it is.
            Home::PopupDesign::Design old{QStringLiteral("kon-mine"), QStringLiteral("kon"), {{QStringLiteral("headword.size"), 31}}, {}, {}, {}};
            CHECK(Home::PopupDesign::Save(files, old) && now(all) == QStringLiteral("Kon"));
            CHECK(Style::SetCustom(play, files, all, Custom::Highlight, QStringLiteral("#3fb0a3")) && now(all) == QStringLiteral("Kon · custom"));
            CHECK(choose(QStringLiteral("Kon · custom 2"), all) && css_on(all).contains(QStringLiteral("calc(31px")));
            CHECK(Style::SetCustom(play, files, all, Custom::Highlight, QStringLiteral("#d9472b")));
            CHECK(css_on(all).contains(QStringLiteral("calc(31px")) && css_on(all).contains(QStringLiteral("--accent: #d9472b")));
            CHECK(Style::ResetCustom(play, files, all) && now(all) == QStringLiteral("Kon · custom 2"));
            // A console's own text size comes before the reader's; all consoles' is the reader's alone.
            CHECK(!Style::Layered(play, files, QStringLiteral("reader_popup_scale"), QStringLiteral("ps2"), {}).has_value());
            play.Set(QStringLiteral("popup.scale"), QStringLiteral("130"), QStringLiteral("ps2"));
            CHECK(Style::Layered(play, files, QStringLiteral("reader_popup_scale"), QStringLiteral("ps2"), {}) == QStringLiteral("130"));
        }
        // The look's own settings (how solid, the corners, how many senses, a name's picture) are
        // layered and travel in the file as "look"; a number is said whole ("70").
        settings.Set(QStringLiteral("popup.opacity"), QStringLiteral("70"), QStringLiteral("ps2"));
        settings.Set(QStringLiteral("popup.portrait"), QStringLiteral("large"), QStringLiteral("ps2"));
        CHECK(layered("reader_popup_opacity", "ps2") == QStringLiteral("70"));
        CHECK(!layered("reader_popup_radius", "ps2").has_value());
        const QJsonObject look = Home::PopupStyle::Export(settings, folder, QStringLiteral("ps2"), {}, [](const QString&) {
                                     return QString();
                                 }).value(QStringLiteral("look")).toObject();
        CHECK(look.value(QStringLiteral("opacity")).toInt() == 70);
        CHECK(look.value(QStringLiteral("radius")).toInt() == 12);
        CHECK(look.value(QStringLiteral("portrait")).toString() == QStringLiteral("large"));
        CHECK(!look.value(QStringLiteral("hideTags")).toBool());
        const QJsonObject styled{{QStringLiteral("format"), 1},
                                 {QStringLiteral("kind"), QStringLiteral("reader-popup-style")},
                                 {QStringLiteral("theme"), QStringLiteral("glass")},
                                 {QStringLiteral("look"), QJsonObject{{QStringLiteral("opacity"), 55},
                                                                      {QStringLiteral("compact"), 3},
                                                                      {QStringLiteral("radius"), 99},
                                                                      {QStringLiteral("hideTags"), true}}}};
        CHECK(Home::PopupStyle::Import(styled, settings, folder, QStringLiteral("y"), QStringLiteral("3ds"), {}).isEmpty());
        CHECK(layered("reader_popup_theme", "3ds") == QStringLiteral("glass"));
        CHECK(layered("reader_popup_opacity", "3ds") == QStringLiteral("55"));
        CHECK(layered("reader_popup_compact", "3ds") == QStringLiteral("3"));
        CHECK(layered("reader_popup_radius", "3ds") == QStringLiteral("28"));
        CHECK(layered("reader_popup_hide_tags", "3ds") == QStringLiteral("true"));
    }

    // Popup style controls (popup_controls.h): stored as a managed block in custom CSS, parsed
    // back identically, updated in place, and removed when all controls match theme defaults.
    {
        namespace Controls = Home::PopupControls;
        const QString mine = QStringLiteral(".popup { border-radius: 9px; }\n");
        CHECK(Controls::Read(mine).isEmpty());
        Controls::Values values{{QStringLiteral("headword"), QStringLiteral("30")},
                                {QStringLiteral("background"), QStringLiteral("#802b2119")},
                                {QStringLiteral("font"), QStringLiteral("mincho")}};
        const QString with = Controls::With(mine, values);
        CHECK(with.startsWith(mine));
        CHECK(with.contains(QStringLiteral(".headword { font-size: calc(30px * var(--scale)) !important; }")));
        CHECK(with.contains(QStringLiteral("rgba(43, 33, 25, 0.502)")));
        CHECK(with.contains(QStringLiteral("Noto Serif JP")));
        CHECK(Controls::Read(with) == values);
        values.insert(QStringLiteral("corners"), QStringLiteral("0"));
        values.remove(QStringLiteral("headword"));
        const QString again = Controls::With(with, values);
        CHECK(again.count(QStringLiteral("furoshiki-controls end")) == 1 && !again.contains(QStringLiteral("30px")));
        CHECK(again.contains(QStringLiteral("border-radius: 0px !important;")));
        CHECK(Controls::With(again, {}) == mine);
        for (const Controls::Control& control : Controls::Controls()) {
            Controls::Values one{{control.key, control.kind == Controls::Control::Colour ? QStringLiteral("#ff102030")
                                               : control.kind == Controls::Control::Font ? QStringLiteral("rounded")
                                                                                         : QString::number(control.low)}};
            CHECK(Controls::Block(one).count(QLatin1Char('{')) >= 2); // a rule of its own, besides the kept values
        }
    }

    // The old apps' settings: only what differs from each emulator's own defaults.
    {
        using Home::OldSettings::Value;
        const auto has = [](const QList<Value>& values, const char* console, const char* key, const char* value) {
            for (const Value& one : values) {
                if (one.console == QLatin1String(console) && one.key == QLatin1String(key)) {
                    return one.value == QLatin1String(value);
                }
            }
            return false;
        };
        // DuckStation config as Station Reader writes it with all defaults...
        const QString station = QStringLiteral(
            "[Console]\nRegion = Auto\n\n[GPU]\nRenderer = OpenGL\nResolutionScale = 1\nTrueColor = false\n"
            "TextureFilter = Nearest\nPGXPEnable = false\n\n[Display]\nAspectRatio = Auto (Game Native)\n"
            "Stretch = false\nVSync = false\n\n[CDROM]\nReadSpeedup = 1\n\n[Audio]\nOutputVolume = 100\n"
            "OutputMuted = false\n\n[BIOS]\nPatchFastBoot = false\n\n[Reader]\nPlayStationHome = true\n");
        CHECK(Home::OldSettings::FromStation(station).isEmpty());
        // ...and with custom overrides.
        QString changed = station;
        changed.replace(QStringLiteral("ResolutionScale = 1"), QStringLiteral("ResolutionScale = 3"))
            .replace(QStringLiteral("TrueColor = false"), QStringLiteral("TrueColor = true"))
            .replace(QStringLiteral("TextureFilter = Nearest"), QStringLiteral("TextureFilter = JINC2"))
            .replace(QStringLiteral("AspectRatio = Auto (Game Native)"), QStringLiteral("AspectRatio = 4:3"))
            .replace(QStringLiteral("OutputVolume = 100"), QStringLiteral("OutputVolume = 60"))
            .replace(QStringLiteral("Region = Auto"), QStringLiteral("Region = NTSC-J"));
        const QList<Value> from_station = Home::OldSettings::FromStation(changed);
        CHECK(from_station.size() == 6);
        CHECK(has(from_station, "ps1", "picture.resolution", "3"));
        CHECK(has(from_station, "ps1", "ps1.true_color", "1"));
        CHECK(has(from_station, "ps1", "ps1.texture_filter", "jinc2"));
        CHECK(has(from_station, "ps1", "picture.aspect", "4:3"));
        CHECK(has(from_station, "ps1", "sound.volume", "60"));
        CHECK(has(from_station, "ps1", "ps1.region", "ntsc-j"));
        // Flycast emu.cfg: USA region and English language are defaults, not custom overrides.
        const QString flycast = QStringLiteral(
            "[config]\nDreamcast.Language = 1\nDreamcast.Region = 1\naica.Volume = 100\nrend.Resolution = 1440\n"
            "rend.TextureFiltering = 0\nrend.WideScreen = yes\n[window]\n");
        const QList<Value> from_flycast = Home::OldSettings::FromFlycast(flycast);
        CHECK(from_flycast.size() == 2);
        CHECK(has(from_flycast, "dc", "picture.resolution", "3"));
        CHECK(has(from_flycast, "dc", "dc.widescreen", "1"));
        // PPSSPP's ppsspp.ini, with its old volume of 0 to 10.
        const QList<Value> from_ppsspp = Home::OldSettings::FromPpsspp(QStringLiteral(
            "[CPU]\nCPUCore = 1\n[Graphics]\nInternalResolution = 2\nTextureFiltering = 1\n[Sound]\n"
            "GlobalVolume = 5\n[SystemParam]\nGameLanguage = 0\nButtonPreference = 0\n"));
        CHECK(from_ppsspp.size() == 4);
        CHECK(has(from_ppsspp, "psp", "picture.resolution", "2"));
        CHECK(has(from_ppsspp, "psp", "sound.volume", "50"));
        CHECK(has(from_ppsspp, "psp", "psp.language", "japanese"));
        CHECK(has(from_ppsspp, "psp", "psp.confirm", "circle"));
#if !defined(_WIN32)
        // Read once, from where Flycast Reader keeps its file on Linux, into the console's
        // layer where the console has no value of its own.
        QTemporaryDir old_home;
        QDir(old_home.path()).mkpath(QStringLiteral("config/flycast-reader"));
        QFile cfg(old_home.filePath(QStringLiteral("config/flycast-reader/emu.cfg")));
        CHECK(cfg.open(QIODevice::WriteOnly));
        cfg.write(flycast.toUtf8());
        cfg.close();
        const QByteArray config_before = qgetenv("XDG_CONFIG_HOME");
        const QByteArray data_before = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_CONFIG_HOME", old_home.filePath(QStringLiteral("config")).toUtf8());
        qputenv("XDG_DATA_HOME", old_home.filePath(QStringLiteral("data")).toUtf8());
        Home::PlaySettings settings(old_home.filePath(QStringLiteral("settings.json")));
        settings.Set(QStringLiteral("dc.widescreen"), QStringLiteral("0"), QStringLiteral("dc"));
        const QList<Value> taken = Home::OldSettings::ReadOnce(settings, old_home.path());
        CHECK(taken.size() == 1 && has(taken, "dc", "picture.resolution", "3"));
        CHECK(settings.IsSet(QStringLiteral("picture.resolution"), QStringLiteral("dc")));
        CHECK(!settings.IsSet(QStringLiteral("picture.resolution")));
        Home::PlaySettings later(old_home.filePath(QStringLiteral("settings.json")));
        CHECK(later.OldAppsRead());
        CHECK(Home::OldSettings::ReadOnce(later, old_home.path()).isEmpty());
        for (const auto& [name, before] : {std::pair{"XDG_CONFIG_HOME", config_before}, std::pair{"XDG_DATA_HOME", data_before}}) {
            before.isEmpty() ? qunsetenv(name) : qputenv(name, before);
        }
#endif
    }

#if !defined(_WIN32)
    // The apps' saves where the apps keep them on Linux: Eden Reader's folder in the data home,
    // PPSSPP Reader's memory stick in the config home only when it is the reader app's.
    {
        QTemporaryDir apps;
        const QByteArray config_before = qgetenv("XDG_CONFIG_HOME");
        const QByteArray data_before = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_CONFIG_HOME", apps.filePath(QStringLiteral("config")).toUtf8());
        qputenv("XDG_DATA_HOME", apps.filePath(QStringLiteral("data")).toUtf8());
        CHECK(Home::AppFolders::Of(QStringLiteral("switch"), {}).saves.isEmpty());
        CHECK(Home::AppFolders::Of(QStringLiteral("psp"), {}).saves.isEmpty());
        const QString eden = apps.filePath(QStringLiteral("data/eden-reader"));
        QDir(eden).mkpath(QStringLiteral("nand"));
        const Home::AppFolders::Folders the_switch = Home::AppFolders::Of(QStringLiteral("switch"), {});
        CHECK(the_switch.system == eden && the_switch.saves == eden + QStringLiteral("/nand"));
        // The program's own Switch folder counts as populated only when keys are present; Eden
        // creates nand/ automatically, which would otherwise shadow an existing keys folder.
        const QString own = apps.filePath(QStringLiteral("own-switch"));
        QDir(own).mkpath(QStringLiteral("nand"));
        CHECK(!Home::AppFolders::HasSystemFiles(QStringLiteral("switch"), own));
        CHECK(Home::AppFolders::HasSystemFiles(QStringLiteral("ps2"), own));
        QDir(own).mkpath(QStringLiteral("keys"));
        QFile keys(QDir(own).filePath(QStringLiteral("keys/prod.keys")));
        CHECK(keys.open(QIODevice::WriteOnly) && keys.write("header_key = 00\n") > 0);
        keys.close();
        CHECK(Home::AppFolders::HasSystemFiles(QStringLiteral("switch"), own));
        // A plain PPSSPP's memory stick is not taken; the reader app's is.
        const QString stick = apps.filePath(QStringLiteral("config/ppsspp"));
        QDir(stick).mkpath(QStringLiteral("PSP/SAVEDATA"));
        QDir(stick).mkpath(QStringLiteral("PSP/SYSTEM"));
        QFile ini(QDir(stick).filePath(QStringLiteral("PSP/SYSTEM/ppsspp.ini")));
        CHECK(ini.open(QIODevice::WriteOnly));
        ini.write("[General]\nThemeName = Default\n");
        ini.close();
        CHECK(Home::AppFolders::Of(QStringLiteral("psp"), {}).saves.isEmpty());
        CHECK(ini.open(QIODevice::WriteOnly | QIODevice::Truncate));
        ini.write("[General]\nThemeName = PSP\n");
        ini.close();
        CHECK(Home::AppFolders::Of(QStringLiteral("psp"), {}).saves == stick);
        for (const auto& [name, before] : {std::pair{"XDG_CONFIG_HOME", config_before}, std::pair{"XDG_DATA_HOME", data_before}}) {
            before.isEmpty() ? qunsetenv(name) : qputenv(name, before);
        }
    }
#endif

    // Colours and gradients read as a browser reads them.
    {
        bool ok = false;
        CHECK(Home::ParseColour(QStringLiteral("rgba(148,144,136,.26)"), &ok) == QColor::fromRgbF(148 / 255.0, 144 / 255.0, 136 / 255.0, 0.26) && ok);
        CHECK(Home::ParseColour(QStringLiteral("#fff")) == QColor(255, 255, 255));
        CHECK(Home::ParseColour(QStringLiteral("#e0463a")) == QColor(0xe0, 0x46, 0x3a));
        (void)Home::ParseColour(QStringLiteral("not a colour"), &ok);
        CHECK(!ok);
        const Home::Fill bar = Home::ParseFill(QStringLiteral("linear-gradient(90deg,rgba(150,236,214,0),rgba(150,236,214,.95) 9%,rgba(172,242,224,0))"));
        CHECK(bar.layers.size() == 1 && bar.layers[0].kind == Home::Layer::Linear && bar.layers[0].angle == 90);
        CHECK(bar.layers.size() == 1 && bar.layers[0].stops.size() == 3 && std::abs(bar.layers[0].stops[1].place - 0.09) < 1e-9);
        const Home::Fill bg = Home::ParseFill(QStringLiteral(
            "linear-gradient(to right,rgba(0,0,0,.035) 0 25%,rgba(0,0,0,0) 0 50%),radial-gradient(ellipse at 40% 28%,#cdc9be 0%,#9f9a8e 100%)"));
        CHECK(bg.layers.size() == 2 && bg.layers[0].kind == Home::Layer::Linear && bg.layers[0].angle == 90);
        CHECK(bg.layers.size() == 2 && bg.layers[0].stops.size() == 4); // "colour 0 25%": two stops
        CHECK(bg.layers.size() == 2 && bg.layers[1].kind == Home::Layer::Radial && std::abs(bg.layers[1].at.y() - 0.28) < 1e-9);
    }

    // The icon: every colour in icon/icon.json drawn, the default white on Kon's blue until one is chosen.
    {
        const QList<Home::IconColours>& choices = Home::IconChoices();
        CHECK(choices.size() == 37);
        CHECK(Home::ChosenIcon() == QStringLiteral("37"));
        CHECK(Home::IconLabel(QStringLiteral("30")) == QStringLiteral("Solarized"));
        for (const Home::IconColours& colours : choices) {
            const QImage image = Home::IconImage(colours.key, 64);
            CHECK(image.pixelColor(2, 2) == colours.ground);   // the corner, off the mark
            CHECK(image.pixelColor(40, 37) == colours.ink);    // inside ふ's long stroke
        }
    }

    // Logical desktop area after the taskbar and frame. No fixed ceiling on larger displays.
    CHECK(Home::FirstWindowSize(QSize(2560, 1400)) == QSize(2240, 1260));
    CHECK(Home::FirstWindowSize(QSize(3440, 1400)) == QSize(2240, 1260));
    CHECK(Home::FirstWindowSize(QSize(1920, 1000)) == QSize(1600, 900));
    CHECK(Home::FirstWindowSize(QSize(3840, 2100)) == QSize(3360, 1890));
    CHECK(Home::FirstWindowSize(QSize(1280, 770)) == QSize(1152, 648));

#ifndef READER_NO_SAVE_SYNC
    // A pairing link, as server.py pair writes it, and its https form.
    {
        const QString link = QStringLiteral(
            "readersync://pair?v=1&sync=192.168.1.50:8642,box.example.ts.net:8642,%5Bfd7a%3A%3A1%5D:8642"
            "&code=ABCD-EFGH-JKLM&id=0123456789abcdef&name=My%20server&bridge=http://x:1&token=t");
        QString error;
        const std::optional<Home::Pairing> pairing = Home::ParsePairing(link, &error);
        CHECK(pairing.has_value());
        if (pairing) {
            CHECK(pairing->sync == (QStringList{QStringLiteral("192.168.1.50:8642"), QStringLiteral("box.example.ts.net:8642"),
                                                QStringLiteral("[fd7a::1]:8642")}));
            CHECK(pairing->code == QStringLiteral("ABCD-EFGH-JKLM"));
            CHECK(pairing->id == QStringLiteral("0123456789abcdef"));
            CHECK(pairing->name == QStringLiteral("My server"));
            CHECK(pairing->Addresses() == QStringLiteral("192.168.1.50:8642, box.example.ts.net:8642, [fd7a::1]:8642"));
        }
        CHECK(Home::LooksLikePairing(QStringLiteral("  READERSYNC://pair?v=1")));
        CHECK(!Home::LooksLikePairing(QStringLiteral("/games/a.iso")));
        // Optional service URLs included in a pairing link; unknown keys are ignored.
        const auto with = Home::ParsePairing(QStringLiteral(
            "readersync://pair?v=1&sync=10.0.0.2&code=X&tracker=http%3A//10.0.0.5%3A8788&furochibi=https://box.example.ts.net:8794/&bridge=x"));
        CHECK(with.has_value());
        CHECK(with->services.size() == 2);
        CHECK(with->services.value(QStringLiteral("tracker")) == QStringLiteral("http://10.0.0.5:8788"));
        CHECK(Home::Services::FromPairAnswer(R"({"v":1,"services":{"guides":"http://h:8100/","nonsense":"x","anki":""}})")
                  .value(QStringLiteral("guides")) == QStringLiteral("http://h:8100"));
        CHECK(Home::Services::FromPairAnswer("not json").isEmpty());
        // A newer release on GitHub: the program's own, with a package for this system.
        const auto release = [](const QByteArray& tag, const QByteArray& more, const QByteArray& page) {
            return Home::ReleaseNotice::Read(R"({"tag_name":")" + tag + R"(",)" + more + R"("html_url":")" + page +
                                                 R"(","assets":[{"name":"Furoshiki-9.1.0-windows.zip"},{"name":"Furoshiki-9.1.0-android.apk"}]})",
                                             QStringLiteral("-windows.zip"));
        };
        const QByteArray tag_page = "https://github.com/sommepo/furoshiki/releases/tag/v9.1.0";
        CHECK(release("v9.1.0", "", tag_page).version == QStringLiteral("9.1.0"));
        CHECK(release("v9.1.0", "", tag_page).page == QString::fromLatin1(tag_page));
        CHECK(release("v9.1.0", R"("prerelease":true,)", tag_page).IsNone());
        CHECK(release("cores-ppsspp-r3", "", tag_page).IsNone());
        CHECK(release("v9.1.0", "", "https://example.com/x").IsNone());
        CHECK(Home::ReleaseNotice::Read(R"({"tag_name":"v9.1.0","html_url":")" + tag_page + R"(","assets":[{"name":"Furoshiki-9.1.0-android.apk"}]})",
                                        QStringLiteral("-windows.zip")).IsNone());
        CHECK(Home::ReleaseNotice::Read("no answer", QStringLiteral("-windows.zip")).IsNone());
        constexpr qint64 hour = 3600000;
        CHECK(Home::ReleaseNotice::Due(100 * hour, 0, 0));
        CHECK(!Home::ReleaseNotice::Due(100 * hour, 90 * hour, 90 * hour));
        CHECK(!Home::ReleaseNotice::Due(100 * hour, 0, 100 * hour - 1));
        CHECK(Home::ReleaseNotice::Due(100 * hour, 200 * hour, 200 * hour));
        // A build offered from the Files page's index: another file than this one, whole address.
        const QByteArray index = R"({"items":[{"id":"other","sha256":"x","url":"/o"},
            {"id":"prog","sha256":"AB12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12","url":"/downloads/data/p.bin",
             "version":"3","changes":["First","Second"]}]})";
        const Home::Updater::Offer offer = Home::Updater::Read(index, QStringLiteral("https://box:8789"), QStringLiteral("prog"), QStringLiteral("ffff"));
        CHECK(offer.url == QStringLiteral("https://box:8789/downloads/data/p.bin"));
        CHECK(offer.changes == QStringLiteral("First"));
        CHECK(Home::Updater::Read(index, QStringLiteral("https://box:8789"), QStringLiteral("prog"),
                                  QStringLiteral("ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12")).IsNone());
        CHECK(Home::Updater::Read(index, QStringLiteral("https://box:8789"), QStringLiteral("none"), QString()).IsNone());
        CHECK(Home::Updater::Read(index, QStringLiteral("https://box:8789"), QStringLiteral("other"), QString()).IsNone()); // no real hash
        // Never a step back: a build written before this program is not offered.
        const QByteArray dated = R"({"items":[{"id":"prog","sha256":"AB12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12ab12",
            "url":"/p.bin","modified":1000}]})";
        CHECK(Home::Updater::Read(dated, QStringLiteral("https://box"), QStringLiteral("prog"), QStringLiteral("ffff"), 2000).IsNone());
        CHECK(!Home::Updater::Read(dated, QStringLiteral("https://box"), QStringLiteral("prog"), QStringLiteral("ffff"), 500).IsNone());
        CHECK(!Home::Updater::Read(dated, QStringLiteral("https://box"), QStringLiteral("prog"), QStringLiteral("ffff"), 0).IsNone());
        // Which other device read a game last: this install's own days left out.
        const auto read = Home::Services::ReadElsewhere(R"({"devices":[
            {"id":"aaaa","device":"Z13","days":[{"day":"2026-11-10","game":"G1","chars":50}]},
            {"id":"bbbb","device":"Thor","days":[{"day":"2026-11-08","game":"G1","chars":900},{"day":"2026-11-09","game":"G2","chars":10},
                                                  {"day":"2026-11-10","game":"G3","chars":0}]},
            {"id":"cccc","app":"reader-home","days":[{"day":"2026-11-09","game":"G1","chars":5}]}]})", QStringLiteral("AAAA"));
        CHECK(read.size() == 2);
        CHECK(read.value(QStringLiteral("G1")).device == QStringLiteral("reader-home"));
        CHECK(read.value(QStringLiteral("G1")).day == QStringLiteral("2026-11-09"));
        CHECK(read.value(QStringLiteral("G2")).device == QStringLiteral("Thor"));
        const auto page = Home::ParsePairing(QStringLiteral("https://box.example.ts.net:8789/pair#v=1&sync=10.0.0.2&code=XY+Z"));
        CHECK(page && page->sync == QStringList{QStringLiteral("10.0.0.2")} && page->code == QStringLiteral("XY Z"));
        for (const char* bad : {"", "hello", "https://example.org/", "readersync://pair?v=2&sync=a&code=b",
                                "readersync://pair?v=1&code=ABCD", "readersync://pair?v=1&sync=a:1", "ftp://x/#v=1&sync=a&code=b"}) {
            if (Home::ParsePairing(QString::fromLatin1(bad))) {
                std::printf("FAILED: %s read as a pairing link\n", bad);
                ++failures;
            }
        }
        CHECK(!Home::ParsePairing(QStringLiteral("readersync://pair?v=7&sync=a&code=b"), &error) && error.contains(QStringLiteral("version 7")));
    }
#endif

    // The folder of the program's former name becomes Furoshiki's, once, all of it.
    {
        QTemporaryDir data;
        const QByteArray was = qgetenv("XDG_DATA_HOME");
        const QByteArray dir = qgetenv("READER_HOME_DIR");
        qputenv("XDG_DATA_HOME", data.path().toUtf8());
        qunsetenv("READER_HOME_DIR");
        QDir().mkpath(data.filePath(QStringLiteral("reader-home/program")));
        Write(data.filePath(QStringLiteral("reader-home/program/settings.json")), "{}");
        CHECK(Home::SharedFolder() == data.filePath(QStringLiteral("reader-home")));
        CHECK(Home::MoveOldFolder());
        CHECK(Home::SharedFolder() == data.filePath(QStringLiteral("Furoshiki")));
        CHECK(QFile::exists(data.filePath(QStringLiteral("Furoshiki/program/settings.json"))));
        CHECK(!QFile::exists(data.filePath(QStringLiteral("reader-home"))));
        CHECK(!Home::MoveOldFolder());
        qputenv("XDG_DATA_HOME", was);
        if (!dir.isEmpty()) {
            qputenv("READER_HOME_DIR", dir);
        }
    }

    // The CRT filter preview's screenshot: safe, of the game's own console, Japanese first.
    {
        using namespace Home::Art;
        const auto shot = [](const char* url, double sexual, const char* platform, const QStringList& languages) {
            QJsonArray spoken;
            for (const QString& language : languages) {
                spoken.append(QJsonObject{{QStringLiteral("lang"), language}});
            }
            return QJsonObject{{QStringLiteral("url"), QString::fromLatin1(url)}, {QStringLiteral("sexual"), sexual}, {QStringLiteral("violence"), 0},
                               {QStringLiteral("release"), QJsonObject{{QStringLiteral("platforms"), QJsonArray{QString::fromLatin1(platform)}},
                                                                       {QStringLiteral("languages"), spoken}}}};
        };
        const QStringList ja{QStringLiteral("ja")}, en{QStringLiteral("en")}, both{QStringLiteral("en"), QStringLiteral("ja")};
        const QJsonArray entries{
            QJsonObject{{QStringLiteral("id"), QStringLiteral("v1")},
                        {QStringLiteral("screenshots"), QJsonArray{shot("one-title", 0, "ps2", ja), shot("one-pc", 0, "win", ja), shot("one-no", 0.2, "ps2", ja)}}},
            QJsonObject{{QStringLiteral("id"), QStringLiteral("v2")},
                        {QStringLiteral("screenshots"), QJsonArray{shot("two-en", 0, "ps2", en), shot("two-both", 0, "ps2", both), shot("two-a", 0, "ps2", ja),
                                                                   shot("two-b", 0, "ps2", ja), shot("two-c", 0, "ps2", ja)}}},
            QJsonObject{{QStringLiteral("id"), QStringLiteral("v3")}, {QStringLiteral("screenshots"), QJsonArray{shot("three", 1, "psp", ja)}}}};
        const PreviewGame one{{}, {}, QStringLiteral("v1"), QStringLiteral("ps2")}, two{{}, {}, QStringLiteral("v2"), QStringLiteral("ps2")},
            three{{}, {}, QStringLiteral("v3"), QStringLiteral("psp")}, none{QStringLiteral("No record"), {}, {}, QStringLiteral("ps2")};
        CHECK(PickPreview({one, two}, entries).url == QStringLiteral("two-b")); // several before a single one
        CHECK(PickPreview({none, one}, entries).url == QStringLiteral("one-title"));
        CHECK(PickPreview({one}, entries).platform == QStringLiteral("ps2"));
        CHECK(PickPreview({three}, entries).url.isEmpty()); // rated unsafe
        CHECK(ShotsOf(entries[1].toObject(), QStringLiteral("ps2"), false).kind == 3);
        CHECK(ShotsOf(entries[1].toObject(), QStringLiteral("drc"), false).urls.isEmpty());
        // Without one of its own console, a game's other releases lend theirs; a strict game's do not.
        const PreviewGame vita{{}, {}, QStringLiteral("v1"), QStringLiteral("psv")}, strict{{}, {}, QStringLiteral("v1"), QStringLiteral("psv"), true};
        CHECK(PickPreview({vita}, entries).url == QStringLiteral("one-pc") && PickPreview({vita}, entries).platform == QStringLiteral("psv"));
        CHECK(PickPreview({vita, one}, entries).url == QStringLiteral("one-title")); // its own console first
        CHECK(PickPreview({strict}, entries).url.isEmpty());
        // A screenshot without a rating is never taken.
        CHECK(ShotsOf(QJsonObject{{QStringLiteral("screenshots"), QJsonArray{QJsonObject{{QStringLiteral("url"), QStringLiteral("x")},
                  {QStringLiteral("release"), QJsonObject{{QStringLiteral("platforms"), QJsonArray{QStringLiteral("ps2")}}}}}}}}, QStringLiteral("ps2"), false).urls.isEmpty());
        // Another at random: never the one shown, one not rated safe only when allowed, and marked so.
        QRandomGenerator random(7);
        for (int i = 0; i < 40; ++i) {
            const PreviewPick other = PickAnother({one, two, three}, entries, false, QStringLiteral("two-a"), random);
            CHECK(!other.nsfw && (other.url == QStringLiteral("one-title") || other.url == QStringLiteral("two-b") || other.url == QStringLiteral("two-c")));
        }
        CHECK(PickAnother({one}, entries, false, QStringLiteral("one-title"), random).url == QStringLiteral("one-pc"));
        CHECK(PickAnother({strict}, entries, false, {}, random).url.isEmpty());
        CHECK(PickAnother({three}, entries, false, {}, random).url.isEmpty());
        CHECK(PickAnother({three}, entries, true, {}, random).url == QStringLiteral("three"));
        CHECK(PickAnother({three}, entries, true, {}, random).nsfw);
        CHECK(PickAnother({three}, entries, true, QStringLiteral("three"), random).url.isEmpty());
        // Every console a core plays has its lines and a first picture.
        for (const char* key : {"ps1", "ps2", "psp", "dc", "psvita", "switch", "bgi"}) {
            CHECK(PreviewPlatformOf(PlatformOfConsole(QString::fromLatin1(key))).url.startsWith(QStringLiteral("https://t.vndb.org/")));
        }
        CHECK(PreviewPlatformOf(PlatformOfConsole(QStringLiteral("psvita"))).lines == 544);
        // The two-screen handhelds take no screenshots, and keep their lines for a running game's picture.
        CHECK(PreviewPlatformOf(QStringLiteral("nds")).url.isEmpty() && PreviewPlatformOf(QStringLiteral("nds")).lines == 192);
        CHECK(PreviewPlatformOf(QStringLiteral("n3d")).url.isEmpty() && PreviewPlatformOf(QStringLiteral("n3d")).lines == 240);
    }

    // One-time CRT disable migration: any stored CRT config with enabled=1 is switched to
    // enabled=0 while preserving all other parameters; configs without enabled=1 are unchanged,
    // and every layer with an explicit CRT override is enumerated.
    {
        using namespace Home::CrtLayers;
        CHECK(Off(QStringLiteral("enabled=1.000;warp=0.300;frame=2.000")) == QStringLiteral("enabled=0.000;warp=0.300;frame=2.000"));
        CHECK(Off(QStringLiteral("frame=2.000;enabled=1")) == QStringLiteral("frame=2.000;enabled=0.000"));
        CHECK(Off(QStringLiteral("warp=0.300")) == QStringLiteral("warp=0.300"));
        CHECK(Off(QStringLiteral("enabled=0.000;warp=0.300")) == QStringLiteral("enabled=0.000;warp=0.300"));
        CHECK(Off(QString()).isEmpty());
        QTemporaryDir off_folder;
        Home::PlaySettings play(off_folder.filePath(QStringLiteral("settings.json")));
        play.Set(OldKey, QStringLiteral("enabled=1.000;scanlines=0.300"));
        play.Set(OldKey, QStringLiteral("warp=0.100"), QStringLiteral("ps1"));
        play.Set(OldKey, QStringLiteral("enabled=1.000"), QStringLiteral("ps2"), QStringLiteral("SLPM-66302"));
        play.Set(QStringLiteral("picture.resolution"), QStringLiteral("2"), QStringLiteral("psp"));
        // A two-screen handheld's games never have the filter, whatever is kept for them.
        play.Set(Key, QStringLiteral("screen=3.000"));
        play.Set(Key, QStringLiteral("screen=2.000"), QStringLiteral("3ds"));
        CHECK(Resolved(play, QStringLiteral("ps2")).value(QStringLiteral("screen")) == 3);
        CHECK(Resolved(play, QStringLiteral("3ds")).value(QStringLiteral("screen")) == 0);
        CHECK(Resolved(play, QStringLiteral("nds"), QStringLiteral("NTR-AWIJ")).value(QStringLiteral("screen")) == 0);
        const auto layers = play.LayersWith(OldKey);
        CHECK(layers.size() == 3);
        CHECK(layers.contains(QPair<QString, QString>(QString(), QString())));
        CHECK(layers.contains(QPair<QString, QString>(QStringLiteral("ps1"), QString())));
        CHECK(layers.contains(QPair<QString, QString>(QStringLiteral("ps2"), QStringLiteral("SLPM-66302"))));
    }

    // The settings row's word for every console: a filter only some consoles have is not "Off".
    {
        using namespace Home::CrtLayers;
        QTemporaryDir folder;
        Home::PlaySettings play(folder.filePath(QStringLiteral("settings.json")));
        const QStringList consoles{QStringLiteral("ps1"), QStringLiteral("ps2"), QStringLiteral("psp"), QStringLiteral("nds"),
                                   QStringLiteral("psvita")};
        const QString off = ScreenName(play);
        CHECK(!Takes(QStringLiteral("psvita")));
        CHECK(Summary(play, consoles) == off);
        CHECK(Summary(play, {}) == off);
        play.Set(Key, QStringLiteral("screen=2.000"), QStringLiteral("ps2"), QStringLiteral("SLPM-66302"));
        CHECK(Summary(play, consoles) == QStringLiteral("On · 1 game"));
        play.Set(Key, QStringLiteral("screen=2.000"), QStringLiteral("ps2"));
        CHECK(Summary(play, consoles) == QStringLiteral("On · 1 console"));
        CHECK(ScreenName(play, QStringLiteral("ps2")) != off);
        CHECK(ScreenName(play, QStringLiteral("ps1")) == off);
        play.Set(Key, QStringLiteral("screen=3.000"), QStringLiteral("ps1"));
        CHECK(Summary(play, consoles) == QStringLiteral("On · 2 consoles"));
        // All of them the same (the DS never has it and is not counted): the screen's name.
        for (const QString& console : consoles) {
            play.Set(Key, QString(), console);
        }
        play.Set(Key, QStringLiteral("screen=2.000"));
        CHECK(Summary(play, consoles) == ScreenName(play));
        CHECK(ScreenName(play) != off);
    }

    // The CRT filter in the layers: each layer keeps what differs from the ones under it.
    {
        using namespace Home::CrtLayers;
        const QString strength = QStringLiteral("strength"), frame = QStringLiteral("frame"), screen = QStringLiteral("screen");
        QTemporaryDir crt_folder;
        Home::PlaySettings play(crt_folder.filePath(QStringLiteral("settings.json")));
        Values all = Resolved(play, {});
        CHECK(all.size() == Initial().size() && all.value(screen) == 0);
        CHECK(!all.contains(QStringLiteral("hdr_white"))); // the program's own to fill in
        CHECK(Target(play, QStringLiteral("ps1"), QStringLiteral("SLPS-00001")).console.isEmpty());
        all.insert(screen, 2);
        all.insert(strength, 0.3);
        Store(play, all, {});
        CHECK(play.Raw(Key) == QStringLiteral("screen=2.000;strength=0.300"));
        // The PS1: a frame; it still follows all consoles' strength.
        Values ps1 = Resolved(play, QStringLiteral("ps1"));
        ps1.insert(frame, 1);
        Store(play, ps1, QStringLiteral("ps1"));
        CHECK(play.Raw(Key, QStringLiteral("ps1")) == QStringLiteral("frame=1.000"));
        all.insert(strength, 0.8);
        Store(play, all, {});
        CHECK(std::fabs(Resolved(play, QStringLiteral("ps1")).value(strength) - 0.8) < 1e-6);
        CHECK(Resolved(play, QStringLiteral("dc")).value(frame) == 0);
        // One game: off; the console's other games keep theirs.
        Values game = Resolved(play, QStringLiteral("ps1"), QStringLiteral("SLPS-00001"));
        game.insert(screen, 0);
        Store(play, game, QStringLiteral("ps1"), QStringLiteral("SLPS-00001"));
        CHECK(Resolved(play, QStringLiteral("ps1"), QStringLiteral("SLPS-00001")).value(screen) == 0);
        CHECK(Resolved(play, QStringLiteral("ps1"), QStringLiteral("SLPS-00002")).value(screen) == 2);
        CHECK(Target(play, QStringLiteral("ps1"), QStringLiteral("SLPS-00001")).game == QStringLiteral("SLPS-00001"));
        CHECK(Target(play, QStringLiteral("ps1"), QStringLiteral("SLPS-00002")).console == QStringLiteral("ps1"));
        CHECK(Target(play, QStringLiteral("ps1"), QStringLiteral("SLPS-00002")).game.isEmpty());
        // Back to what is under it: the layer's own is gone.
        Store(play, Resolved(play, QStringLiteral("ps1")), QStringLiteral("ps1"), QStringLiteral("SLPS-00001"));
        CHECK(!play.IsSet(Key, QStringLiteral("ps1"), QStringLiteral("SLPS-00001")));
        CHECK(Parse(QStringLiteral("strength=0.5;nonsense=3;warmth=x;;frame")) == (Values{{strength, 0.5}}));
        CHECK(play.Save());
        Home::PlaySettings again(crt_folder.filePath(QStringLiteral("settings.json")));
        CHECK(again.Raw(Key, QStringLiteral("ps1")) == QStringLiteral("frame=1.000"));
    }

    // The older CRT settings carried over: on stays on and off stays off in each layer, a layer
    // keeps only what differs, and the older ones stay as they were.
    {
        using namespace Home::CrtLayers;
        const QString screen = QStringLiteral("screen");
        QTemporaryDir old_folder;
        Home::PlaySettings play(old_folder.filePath(QStringLiteral("settings.json")));
        const QString base = QStringLiteral("enabled=0.000;warp=0.200;frame=2.000");
        const QString trinitron = QStringLiteral("enabled=1.000;lines=0.000;scanlines=0.650;beam=0.600;sharpness=0.850;mask=1.000;"
                                                 "mask_strength=0.450;warp=0.150;corners=0.100;vignette=0.200;glass=0.000;glow=0.250;"
                                                 "halation=0.200;bloom=0.500;brightness=1.050;warmth=0.100;colour=1.050;convergence=0.050;"
                                                 "grain=0.050;flicker=0.000");
        play.Set(OldKey, trinitron, QStringLiteral("ps1"));
        play.Set(OldKey, QStringLiteral("enabled=0.000"), QStringLiteral("ps1"), QStringLiteral("SLPS-00001"));
        play.Set(OldKey, QStringLiteral("enabled=1.000"), QStringLiteral("dc"), QStringLiteral("HDR-0072"));
        CHECK(CarryOver(play, base) == 4); // reader.ini's line is all consoles'
        CHECK(Resolved(play, {}).value(screen) == 0);
        CHECK(Resolved(play, QStringLiteral("ps2")).value(screen) == 0);
        CHECK(Resolved(play, QStringLiteral("ps1")).value(screen) == 3);
        CHECK(Resolved(play, QStringLiteral("ps1"), QStringLiteral("SLPS-00002")).value(screen) == 3);
        CHECK(Resolved(play, QStringLiteral("ps1"), QStringLiteral("SLPS-00001")).value(screen) == 0);
        CHECK(Resolved(play, QStringLiteral("dc"), QStringLiteral("HDR-0072")).value(screen) != 0);
        CHECK(Resolved(play, QStringLiteral("dc"), QStringLiteral("HDR-0072")).value(QStringLiteral("frame")) == 2);
        CHECK(play.Raw(OldKey, QStringLiteral("ps1")) == trinitron);
        CHECK(play.Raw(OldKey, QStringLiteral("ps1"), QStringLiteral("SLPS-00001")) == QStringLiteral("enabled=0.000"));
        // Nothing kept: nothing made.
        Home::PlaySettings none(old_folder.filePath(QStringLiteral("none.json")));
        CHECK(CarryOver(none, QString()) == 0 && !none.IsSet(Key));
    }

    // Game add-ons: discovered in shared/addons and beside the program directory; their scripts
    // are copied in (backing up any existing custom script once) and settings are applied once.
    {
        QTemporaryDir root;
        const QString shared = root.filePath(QStringLiteral("shared"));
        const QString program = root.filePath(QStringLiteral("Readers/ReaderHome"));
        QDir().mkpath(program);
        QDir().mkpath(shared + QStringLiteral("/addons/Kakuremino/profile"));
        Write(shared + QStringLiteral("/addons/Kakuremino/addon.json"),
              R"({"format":1,"name":"Kakuremino","console":"ps2","games":["SLPM-67002"],"scripts":"profile",
                  "settings":{"picture.aspect":"stretch"},
                  "companion":{"windows":["python/python.exe","-I","s.py"],"linux":["python3","-I","s.py"],
                               "env":{"KAKUREMINO_SOCKET":"{control}"},"url":"http://127.0.0.1:8813/"}})");
        Write(shared + QStringLiteral("/addons/Kakuremino/profile/SLPM-67002.lua"), "-- the add-on's\n");
        Write(shared + QStringLiteral("/addons/Kakuremino/profile/SLPM-67002.charset"), "table");
        QDir().mkpath(root.filePath(QStringLiteral("Readers/Karakuri")));
        Write(root.filePath(QStringLiteral("Readers/Karakuri/addon.json")),
              R"({"format":1,"name":"Karakuri","console":"dc","games":["HDR-0164"]})");
        QDir().mkpath(root.filePath(QStringLiteral("Readers/Other")));  // no addon.json: not one
        QDir().mkpath(root.filePath(QStringLiteral("Readers/Broken")));
        Write(root.filePath(QStringLiteral("Readers/Broken/addon.json")), "{ not json");
        QStringList problems;
        const QList<Home::Addon> found = Home::FindAddons(Home::AddonFolders(shared, program), &problems);
        CHECK(found.size() == 2);
        CHECK(problems.size() == 1);
        const Home::Addon* kakuremino = found.isEmpty() ? nullptr : &found[0];
        CHECK(kakuremino != nullptr && kakuremino->name == QStringLiteral("Kakuremino"));
        if (kakuremino != nullptr) {
            CHECK(kakuremino->For(QStringLiteral("ps2"), QStringLiteral("SLPM-67002")));
            CHECK(!kakuremino->For(QStringLiteral("ps1"), QStringLiteral("SLPM-67002")));
            CHECK(!kakuremino->For(QStringLiteral("ps2"), QString()));
            CHECK(kakuremino->companion.size() == 3);
            CHECK(kakuremino->url == QStringLiteral("http://127.0.0.1:8813/"));
            const QString profiles = root.filePath(QStringLiteral("profiles"));
            const QString state = root.filePath(QStringLiteral("program/addons.json"));
            QDir().mkpath(profiles);
            Write(profiles + QStringLiteral("/SLPM-67002.lua"), "-- the user's own\n");
            CHECK(Home::InstallScripts(*kakuremino, profiles, state).size() == 2);
            QFile copied(profiles + QStringLiteral("/SLPM-67002.lua"));
            CHECK(copied.open(QIODevice::ReadOnly) && copied.readAll() == "-- the add-on's\n");
            QFile kept(profiles + QStringLiteral("/SLPM-67002.lua.before-addon"));
            CHECK(kept.open(QIODevice::ReadOnly) && kept.readAll() == "-- the user's own\n");
            CHECK(Home::InstallScripts(*kakuremino, profiles, state).isEmpty());  // the same: nothing
            Home::PlaySettings play(root.filePath(QStringLiteral("program/settings.json")));
            CHECK(Home::ApplySettings(*kakuremino, play, QStringLiteral("ps2"), QStringLiteral("SLPM-67002"), state));
            CHECK(play.Raw(QStringLiteral("picture.aspect"), QStringLiteral("ps2"), QStringLiteral("SLPM-67002")) ==
                  QStringLiteral("stretch"));
            // Once cleared, the add-on does not re-apply the setting.
            play.Clear(QStringLiteral("picture.aspect"), QStringLiteral("ps2"), QStringLiteral("SLPM-67002"));
            CHECK(!Home::ApplySettings(*kakuremino, play, QStringLiteral("ps2"), QStringLiteral("SLPM-67002"), state));
            CHECK(!play.IsSet(QStringLiteral("picture.aspect"), QStringLiteral("ps2"), QStringLiteral("SLPM-67002")));
            CHECK(!Home::ApplySettings(*kakuremino, play, QStringLiteral("ps2"), QStringLiteral("SLPS-00001"), state));
        }
        const Home::CompanionChannel channel = Home::MakeCompanionChannel(root.filePath(QStringLiteral("program")));
        CHECK(!channel.listen.isEmpty() && !channel.address.isEmpty());
    }

    // Lines from a source that is no core. What makes text a
    // line: Furochibi's cleaner's rules (its test_compare), as far as they hold for text sent.
    {
        namespace Lines = Home::Lines;
        using Lines::Verdict;
        const auto Q = [](const char8_t* text) { return QString::fromUtf8(reinterpret_cast<const char*>(text)); };
        {
            using Lines::Cleaned, Lines::Offered, Lines::Suggested, Lines::Example;
            const auto with = [](const QStringList& kinds) { return Lines::Cleaning{kinds, {}}; };
            // A Unity game's line, as LunaHook reads it, and as it stands on the screen.
            const QString tagged = Q(u8"WindowMessage\nいくつか 大切な注意事項が ございますので[r]まずは落ち着いて お聞きくださいませ。[l][p]");
            const QString shown = Q(u8"いくつか大切な注意事項がございますのでまずは落ち着いてお聞きくださいませ。");
            CHECK(Cleaned({}, tagged) == tagged);
            CHECK((Offered({tagged}) == QStringList{Q(u8"labels"), Q(u8"tags"), Q(u8"letters"), Q(u8"symbols")}));
            CHECK((Suggested({{tagged, shown}}) == QStringList{Q(u8"labels"), Q(u8"tags")}));
            CHECK(Cleaned(with({Q(u8"tags"), Q(u8"labels")}), tagged) == shown);
            CHECK(Example(Q(u8"tags"), {tagged}) == Q(u8"[r] [l] [p]") && Example(Q(u8"labels"), {tagged}) == Q(u8"WindowMessage"));
            CHECK(Cleaned(with({Q(u8"tags")}), Q(u8"<color=#ff0000>赤</color>い\\n花{w}と[ruby text=\"かわ\"]川")) == Q(u8"赤い花と川"));
            CHECK(Cleaned(with({Q(u8"tags")}), Q(u8"[注意] 1 < 2 ＜強＞")) == Q(u8"[注意] 1 < 2＜強＞")); // no tags
            CHECK(Cleaned(with({Q(u8"labels")}), Q(u8"PARANORMASIGHTは怖い")) == Q(u8"PARANORMASIGHTは怖い"));
            // Each character twice, one that belongs there twice included, and a line break once.
            const QString twice = Q(u8"おおははよようう、、\nここここはは駅駅");
            CHECK(Cleaned(with({Q(u8"characters")}), twice) == Q(u8"おはよう、ここは駅"));
            CHECK((Suggested({{twice, Q(u8"おはよう、ここは駅")}}) == QStringList{Q(u8"characters")}));
            CHECK(Example(Q(u8"characters"), {twice}) == Q(u8"おお → お"));
            CHECK(Offered({Q(u8"おはよう、ここは駅"), Q(u8"はは")}).isEmpty());
            CHECK(Cleaned(with({Q(u8"characters")}), Q(u8"おはよう、ここは駅")) == Q(u8"おはよう、ここは駅"));
            CHECK(Cleaned(with({Q(u8"characters")}), Q(u8"𠮷𠮷野野")) == Q(u8"𠮷野"));
            CHECK(Cleaned(with({Q(u8"sentences")}), Q(u8"雨が降る。\n雨が降る。雨が降る。")) == Q(u8"雨が降る。"));
            CHECK(Offered({Q(u8"雨が降る。雨が止む。")}).isEmpty());
            // A name goes to the backlog's own place for it.
            QString who;
            const QString named = Q(u8"【駅員】切符《きっぷ》を見せてください。OKです。★");
            CHECK(Cleaned(with({Q(u8"speaker"), Q(u8"furigana")}), named, &who) == Q(u8"切符を見せてください。OKです。★") && who == Q(u8"駅員"));
            CHECK((Suggested({{named, Q(u8"切符を見せてください。OKです。")}}) == QStringList{Q(u8"speaker"), Q(u8"furigana")}));
            CHECK((Offered({Q(u8"【【駅駅員員】】はは、、いい")}).contains(Q(u8"speaker"))));
            CHECK(Cleaned(with({Q(u8"speaker")}), Q(u8"駅員\n「はい」"), &who) == Q(u8"「はい」"));
            CHECK(Cleaned(with({Q(u8"speaker")}), Q(u8"彼は「はい」と言った。")) == Q(u8"彼は「はい」と言った。"));
            CHECK(Cleaned(with({Q(u8"furigana")}), Q(u8"漢字(かんじ)と切符(3枚)")) == Q(u8"漢字と切符(3枚)"));
            CHECK(Cleaned(with({Q(u8"letters"), Q(u8"symbols")}), named) == Q(u8"駅員切符きっぷを見せてください。です。"));
            CHECK(Cleaned(with({Q(u8"symbols")}), Q(u8"「え……？　100％、ラーメン・々！」")) == Q(u8"「え……？100％、ラーメン・々！」"));
            // The user's own: on the line as it is shown, in order.
            Lines::Cleaning own;
            own.own = {{Q(u8"ので"), Q(u8"$&"), false, true}, {Q(u8"(大切)な(注意)"), Q(u8"$2$1$$"), true, true}, {Q(u8"いくつか"), {}, false, false}};
            CHECK(Cleaned(own, Q(u8"いくつか 大切な\n注意事項がございますので")) == Q(u8"いくつか注意大切$事項がございます$&"));
            QString mistake;
            CHECK(!Lines::CanUse({Q(u8"("), {}, true, true}, &mistake) && !mistake.isEmpty() && Lines::CanUse({Q(u8"("), {}, false, true}));
            CHECK(!Lines::CanUse({}));
            own.own = {{Q(u8"("), {}, true, true}};
            CHECK(Cleaned(own, shown) == shown);
            own.own = {{Q(u8"(あ+)+い"), {}, true, true}}; // would try for ever
            QElapsedTimer took;
            took.start();
            CHECK(Cleaned(own, Q(u8"あ").repeated(60)) == Q(u8"あ").repeated(60) && took.elapsed() < 500);
            own = {{Q(u8"tags"), Q(u8"newer")}, {{Q(u8"a"), Q(u8"b"), true, false}}};
            CHECK(Lines::CleaningOf(Lines::CleaningJson(own)) == own);
        }
        CHECK(Lines::Compare(QString(), Q(u8"こんにちは")) == Verdict::New);
        CHECK(Lines::Compare(Q(u8"こんにちは"), Q(u8"こんにちは")) == Verdict::Same);
        CHECK(Lines::Compare(Q(u8"こんにちは"), Q(u8"こんにちは。")) == Verdict::Same);
        CHECK(Lines::Compare(Q(u8"この先の森"), Q(u8"この先の森には近づくな")) == Verdict::CarriesOn);
        CHECK(Lines::Compare(Q(u8"この先の森には近づくな"), Q(u8"この先の森")) == Verdict::PartOf);
        CHECK(Lines::Compare(Q(u8"はい"), Q(u8"いいえ")) == Verdict::New);
        CHECK(Lines::Compare(Q(u8"はい"), Q(u8"▼")) == Verdict::Junk);
        CHECK(Lines::Compare(Q(u8"はい"), QStringLiteral("Yes")) == Verdict::Junk);
        CHECK(Lines::Compare(Q(u8"はい"), QString()) == Verdict::Junk);
        // Sent text is exact: a line one character from the last is another line (OCR's rule is not used).
        CHECK(Lines::Compare(Q(u8"青ルピーを手に入れた"), Q(u8"緑ルピーを手に入れた")) == Verdict::New);
        CHECK(Lines::Compare(Q(u8"ありがとうございます"), Q(u8"本当にありがとうございます")) == Verdict::New);
        // Layout's spaces and line breaks go; a space between Latin words stays.
        CHECK(Lines::Normalise(Q(u8"  この先の\n森には　近づくな ")) == Q(u8"この先の森には近づくな"));
        CHECK(Lines::Normalise(Q(u8"Steins Gate の 世界")) == Q(u8"Steins Gateの世界"));
        CHECK(Lines::IsJunk(QStringLiteral("123 abc")) && !Lines::IsJunk(Q(u8"ｱ")) && !Lines::IsJunk(Q(u8"𠮟る")));
        CHECK(Lines::Key(Q(u8"「はい、行こう！」")) == Q(u8"はい行こう"));
        // A texthooker's messages: the text itself, or a JSON object's "sentence" or "text".
        CHECK(Lines::MessageText(Q(u8"ただの行")) == Q(u8"ただの行"));
        CHECK(Lines::MessageText(Q(u8"{\"sentence\":\"文です\",\"process_path\":\"C:/game.exe\"}")) == Q(u8"文です"));
        CHECK(Lines::MessageText(Q(u8" {\"text\":\"行です\"}")) == Q(u8"行です"));
        CHECK(Lines::MessageText(QStringLiteral("{\"type\":\"status\"}")).isEmpty());
        CHECK(Lines::MessageText(Q(u8"{かっこで始まる行")) == Q(u8"{かっこで始まる行"));
        CHECK(Lines::GameId(QStringLiteral("anything"), QStringLiteral("steins-gate")) == QStringLiteral("LINES-STEINS-GATE"));
        // A hooked line laid over what OCR saw: each of its characters given the box of the same
        // one there, none for one OCR missed or misread; full-width and half-width alike.
        {
            QList<QRectF> seen_boxes;
            for (int i = 0; i < 6; ++i) {
                seen_boxes.append(QRectF(0.1 * i, 0.8, 0.09, 0.1));
            }
            int matched = 0;
            const QList<QRectF> placed = Lines::PlaceAlong(QStringLiteral("「雨だ」ＡＢ"), QStringLiteral("雨た」AB!"), seen_boxes, &matched);
            CHECK(placed.size() == 6 && matched == 4);
            CHECK(placed[0].isEmpty() && placed[1] == seen_boxes[0] && placed[2].isEmpty() && placed[3] == seen_boxes[2] && placed[4] == seen_boxes[3] && placed[5] == seen_boxes[4]);
        }
        CHECK(Lines::GameId(Q(u8"ある物語"), QString()) == Lines::GameId(Q(u8" ある物語 "), QString()));
        CHECK(Lines::GameId(Q(u8"ある物語"), QString()).size() == 14);
        CHECK(Lines::SourceId(Q(u8"はい、行こう")) == Lines::SourceId(Q(u8"はい行こう。")));

        // In order: a line waits a moment for more of itself, and is then a line.
        Lines::Feed feed;
        CHECK(feed.Take(Q(u8"この先"), 1000).isEmpty() && feed.HasPending());
        CHECK(feed.Take(Q(u8"この先の森には"), 1040).isEmpty());
        CHECK(feed.Take(Q(u8"この先の森には近づくな"), 1080).isEmpty());
        auto out = feed.Settle(1230);
        CHECK(out && out->text == Q(u8"この先の森には近づくな") && !out->takes_back);
        CHECK(!feed.HasPending() && !feed.Settle(1300));
        // The same again, and its beginning again, are dropped; English and marks too.
        CHECK(feed.Take(Q(u8"この先の森には近づくな。"), 1500).isEmpty() && !feed.HasPending());
        CHECK(feed.Take(Q(u8"この先の森"), 1600).isEmpty() && !feed.HasPending());
        CHECK(feed.Take(QStringLiteral("Loading..."), 1700).isEmpty() && !feed.HasPending());
        // More of a line already handed over: the whole takes the part back.
        CHECK(feed.Take(Q(u8"この先の森には近づくな、と彼は言った"), 2000).isEmpty() && feed.HasPending());
        out = feed.Settle(2150);
        CHECK(out && out->takes_back && *out->takes_back == Q(u8"この先の森には近づくな"));
        // Another line while one waits: the one that waited is handed over at once.
        CHECK(feed.Take(Q(u8"はい、行こう"), 3000).isEmpty());
        const QList<Lines::Feed::Out> at_once = feed.Take(Q(u8"いいえ"), 3050);
        CHECK(at_once.size() == 1 && at_once[0].text == Q(u8"はい、行こう"));
        out = feed.Settle(3200);
        CHECK(out && out->text == Q(u8"いいえ"));
        // Long after, a line's beginning is a line of its own (はい after はい、行こう).
        CHECK(feed.Take(Q(u8"はい、行こう"), 4000).isEmpty());
        CHECK(feed.Settle(4150).has_value());
        CHECK(feed.Take(Q(u8"はい"), 4150 + Lines::Feed::CarryMs + 1).isEmpty() && feed.HasPending());
        out = feed.Settle(20000);
        CHECK(out && out->text == Q(u8"はい") && !out->takes_back);
        // A line of its own that begins with the words of the one before, and the other way round.
        for (const auto& [first, second] : {std::pair{Q(u8"「はい」"), Q(u8"「はい、行こう」")}, std::pair{Q(u8"はい。"), Q(u8"はい、行こう。")}, std::pair{Q(u8"「はい、行こう」"), Q(u8"「はい」")}}) {
            Lines::Feed talk;
            CHECK(talk.Take(first, 1000).isEmpty() && talk.Settle(1150));
            CHECK(talk.Take(second, 2500).isEmpty());
            out = talk.Settle(2650);
            CHECK(out && out->text == second && !out->takes_back);
        }
        // A page whose whole text is sent again with each sentence added is still one line, and so is
        // a quoted line sent with its closing bracket as it is typed.
        {
            Lines::Feed page;
            CHECK(page.Take(Q(u8"雨が降る。"), 1000).isEmpty() && page.Settle(1150));
            CHECK(page.Take(Q(u8"雨が降る。風も吹く。"), 2500).isEmpty());
            out = page.Settle(2650);
            CHECK(out && out->takes_back && *out->takes_back == Q(u8"雨が降る。"));
            CHECK(page.Take(Q(u8"「この」"), 12000).isEmpty() && page.Take(Q(u8"「この先」"), 12050).isEmpty());
            out = page.Settle(12200);
            CHECK(out && out->text == Q(u8"「この先」") && !out->takes_back);
        }

        // The titles read from lines, and their file among the apps'.
        QTemporaryDir root;
        Lines::Sources sources = Lines::Load(root.path());
        CHECK(sources.address == Lines::DefaultAddress && sources.titles.isEmpty());
        const QString first = Lines::Add(sources, Q(u8" ある物語 "), QStringLiteral("websocket"), QString());
        CHECK(first.startsWith(QStringLiteral("LINES-")) && sources.titles.size() == 1 && sources.titles[0].title == Q(u8"ある物語"));
        CHECK(Lines::Add(sources, QStringLiteral("STEINS;GATE"), QStringLiteral("clipboard"), QStringLiteral("steins-gate")) ==
              QStringLiteral("LINES-STEINS-GATE"));
        CHECK(Lines::Add(sources, Q(u8"ある物語"), QStringLiteral("clipboard"), QString()) == first && sources.titles.size() == 2);
        CHECK(sources.titles[0].by == QStringLiteral("clipboard")); // the same title, read another way
        CHECK(Lines::Add(sources, QStringLiteral("  "), QStringLiteral("websocket"), QString()).isEmpty());
        CHECK(Lines::Add(sources, QStringLiteral("X"), QStringLiteral("telepathy"), QString()).isEmpty());
        sources.address = QStringLiteral("ws://127.0.0.1:9001");
        CHECK(Lines::Save(root.path(), sources));
        const Lines::Sources again = Lines::Load(root.path());
        CHECK(again.address == sources.address && again.titles.size() == 2 && again.titles[1].id == QStringLiteral("LINES-STEINS-GATE"));
        CHECK(Lines::WayOf(Lines::PathOf(again.titles[1])) == QStringLiteral("CLIPBOARD"));
        CHECK(Lines::WayOf(QStringLiteral("/games/one.chd")).isEmpty());
        const QJsonObject read{{QStringLiteral("days"), QJsonArray{QJsonObject{{QStringLiteral("day"), QStringLiteral("2026-11-10")},
                                                                               {QStringLiteral("game"), first},
                                                                               {QStringLiteral("chars"), 40},
                                                                               {QStringLiteral("active_ms"), 9000}}}}};
        CHECK(Lines::WriteApp(root.path(), again, QStringLiteral("/nowhere/reader-home"), &read));
        CHECK(Lines::WriteApp(root.path(), again, QStringLiteral("/nowhere/reader-home"), nullptr)); // the figures stay
        const Home::Library shelf = Home::Load(root.path());
        CHECK(shelf.apps.size() == 1 && shelf.apps[0].system == Lines::System && shelf.games.size() == 2);
        for (const Home::Game& game : shelf.games) {
            CHECK(game.app == Lines::AppKey && !Lines::WayOf(game.path).isEmpty());
            CHECK(game.id != first || (game.chars == 40 && game.last_day == QStringLiteral("2026-11-10")));
        }
        CHECK(Home::ShortSystem(shelf, Lines::System) == QStringLiteral("PC"));
    }

    // The console a window or a hooked program is an emulator of: by the emulator's whole name.
    {
        namespace Lines = Home::Lines;
        const QString psp = QStringLiteral("PlayStation Portable"), ps2 = QStringLiteral("PlayStation 2"), ds3 = QStringLiteral("Nintendo 3DS");
        CHECK(Lines::EmulatorConsole(QStringLiteral("PPSSPP v1.17.1 - ULJM05887"), true) == psp);
        CHECK(Lines::EmulatorConsole(QStringLiteral("PPSSPPWindows64.exe"), false) == psp && Lines::EmulatorConsole(QStringLiteral("PPSSPPSDL"), false) == psp);
        CHECK(Lines::EmulatorConsole(QStringLiteral("pcsx2-qtx64-avx2.exe"), false) == ps2 && Lines::EmulatorConsole(QStringLiteral("pcsx2x64.exe"), false) == ps2);
        CHECK(Lines::EmulatorConsole(QStringLiteral("Azahar 2120.1 | Game"), true) == ds3 && Lines::EmulatorConsole(QStringLiteral("Citra Nightly 2104"), true) == ds3);
        CHECK(Lines::EmulatorConsole(QStringLiteral("Flycast - Shenmue"), true) == QStringLiteral("Dreamcast"));
        CHECK(Lines::EmulatorConsole(QStringLiteral("Citra's Diary"), true).isEmpty() && Lines::EmulatorConsole(QStringLiteral("citrate.exe"), false).isEmpty());
        CHECK(Lines::EmulatorConsole(QStringLiteral("Eden's Garden"), true).isEmpty() && Lines::EmulatorConsole(QStringLiteral("Eden Garden"), true).isEmpty());
        CHECK(Lines::EmulatorConsole(QStringLiteral("edenproject.exe"), false).isEmpty());
        const QString nx = QStringLiteral("Nintendo Switch");
#ifdef HOME_PUBLIC
        const QString given;
        const QString shown = Lines::System;
#else
        const QString given = nx;
        const QString shown = nx;
#endif
        for (const char* title : {"Eden", "Eden | v0.0.3", "Eden v0.0.4-rc1 | Game", "yuzu Early Access 4176", "Ryujinx 1.1.1403 - Game"}) {
            CHECK(Lines::EmulatorConsole(QString::fromLatin1(title), true) == given);
        }
        CHECK(Lines::EmulatorConsole(QStringLiteral("eden.exe"), false) == given && Lines::EmulatorConsole(QStringLiteral("suyu-cmd"), false) == given);

        // A label kept from before, in the sources and in the shelf's file, follows the same rule.
        QTemporaryDir root;
        Lines::Sources sources;
        Lines::Title title{QStringLiteral("LINES-EDENS-GARDEN"), QStringLiteral("Eden's Garden"), QStringLiteral("ocr"), QStringLiteral("Eden's Garden"), QRectF(0.1, 0.7, 0.8, 0.2)};
        CHECK(Lines::ConsoleOf(title) == Lines::System);
        title.console = nx;
        CHECK(Lines::ConsoleOf(title) == shown);
        QDir().mkpath(root.filePath(QStringLiteral("apps")));
        QFile kept(root.filePath(QStringLiteral("apps/reader-home-lines.json")));
        CHECK(kept.open(QIODevice::WriteOnly));
        kept.write(R"({"format":1,"app":"reader-home-lines","name":"Furoshiki","system":"PC","short":"PC","program":"/nowhere","games":[
            {"id":"LINES-EDENS-GARDEN","title":"Eden's Garden","path":"lines://ocr/LINES-EDENS-GARDEN","system":"Nintendo Switch"}]})");
        kept.close();
        const Home::Library shelf = Home::Load(root.path());
        CHECK(shelf.games.size() == 1 && shelf.games.value(0).system == shown);
    }

    // The window picker's pictures: kept for the same window, dropped when its handle is another
    // program's, and taken for the windows in view alone.
    {
        namespace Windows = Home::Windows;
        QImage red(4, 4, QImage::Format_RGB32);
        red.fill(Qt::red);
        const QList<Windows::Shot> before{{{QStringLiteral("Game - 60 fps"), 11, {}}, 100, red, 5000}, {{QStringLiteral("Notes"), 12, {}}, 0, red, 5000}};
        const auto carried = [&](const QString& title, quintptr handle, qint64 owner) {
            return !Windows::CarryPictures(before, {{title, handle, {}}}, {owner}).value(0).picture.isNull();
        };
        CHECK(carried(QStringLiteral("Game - 59 fps"), 11, 100)); // the same program's window, its title changed
        CHECK(!carried(QStringLiteral("Game - 60 fps"), 11, 101)); // another program has the handle now
        CHECK(!carried(QStringLiteral("Game - 60 fps"), 13, 100)); // another window of the program
        CHECK(carried(QStringLiteral("Notes"), 12, 0) && !carried(QStringLiteral("Mail"), 12, 0)); // its program not known: by its title too
        QList<Windows::Shot> shots(12);
        CHECK(Windows::NextToPicture(shots, 5, 4, 12, 10000, 800) == 5); // the one in hand first
        shots[5].at = 10000;
        CHECK(Windows::NextToPicture(shots, 5, 4, 12, 10010, 800) == 4);
        for (int i = 4; i < 12; ++i) {
            shots[i].at = 10000 + i;
        }
        CHECK(Windows::NextToPicture(shots, 5, 4, 12, 10100, 800) == -1); // 0 to 3 were never pictured, and are out of view
        CHECK(Windows::NextToPicture(shots, 5, 4, 12, 10807, 800) == 5 && Windows::NextToPicture(shots, 0, 4, 12, 10807, 800) == 4);
        CHECK(Windows::NextToPicture({}, 0, 0, 8, 10000, 800) == -1);
    }

    // A window read by OCR: its title's window and area kept, the
    // OCR settings, the stand-in window list, and the OCR client against a stand-in service
    // made here on a loopback port of the system's choosing.
    {
        namespace Lines = Home::Lines;
        const auto Q = [](const char8_t* text) { return QString::fromUtf8(reinterpret_cast<const char*>(text)); };
        const auto until = [](const std::function<bool()>& done, int within_ms = 4000) {
            QElapsedTimer timer;
            timer.start();
            while (!done() && timer.elapsed() < within_ms) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            return done();
        };
        CHECK(Lines::CleanArea(QRectF(0.1, 0.7, 0.8, 0.25)) == QRectF(0.1, 0.7, 0.8, 0.25));
        CHECK(Lines::CleanArea(QRectF(0.9, 0.9, 0.5, 0.5)) == QRectF(0.9, 0.9, 0.1, 0.1)); // kept within the picture
        CHECK(Lines::CleanArea(QRectF(0.5, 0.5, -0.2, -0.2)) == QRectF(0.3, 0.3, 0.2, 0.2)); // drawn from its other corner
        CHECK(!Lines::CleanArea(QRectF(0.5, 0.5, 0.001, 0.4)).isValid());
        CHECK(Lines::CleanServiceAddress(QStringLiteral(" http://127.0.0.1:8794/ ")) == QStringLiteral("http://127.0.0.1:8794"));
        CHECK(Lines::CleanServiceAddress(QStringLiteral("https://ocr.example:8794")) == QStringLiteral("https://ocr.example:8794"));
        CHECK(Lines::CleanServiceAddress(QStringLiteral("ws://127.0.0.1:6677")).isEmpty());
        CHECK(Lines::CleanServiceAddress(QStringLiteral("127.0.0.1:8794")).isEmpty());

        QTemporaryDir root;
        Lines::Sources sources = Lines::Load(root.path());
        CHECK(sources.ocr.service_address.isEmpty() && sources.ocr.service_source == QStringLiteral("furoshiki")); // no address is built in
        const QString id = Lines::AddWindow(sources, Q(u8"森の物語"), QStringLiteral("Mori - Game Window"), QRectF(0.08, 0.7, 0.84, 0.25), QString());
        CHECK(id.startsWith(QStringLiteral("LINES-")) && sources.titles.size() == 1 && sources.titles[0].by == QStringLiteral("ocr"));
        CHECK(Lines::AddWindow(sources, QStringLiteral("STEINS;GATE"), QStringLiteral("STEINS;GATE"), QRectF(0, 0.6, 1, 0.4), QStringLiteral("steins-gate")) ==
              QStringLiteral("LINES-STEINS-GATE"));
        CHECK(Lines::AddWindow(sources, QStringLiteral("X"), QStringLiteral("X"), QRectF(0, 0, 0.001, 0.001), QString()).isEmpty() && sources.titles.size() == 2);
        // The same title again: another window and area, not a second title.
        CHECK(Lines::AddWindow(sources, Q(u8"森の物語"), QStringLiteral("Mori"), QRectF(0.1, 0.7, 0.8, 0.25), QString()) == id && sources.titles.size() == 2);
        // The program whose window it is, once seen, is kept: Continue starts it.
        sources.titles[0].process = QStringLiteral("SummerPocketsRB.exe");
        sources.titles[0].path = QStringLiteral("D:/GAME VN/Summer Pockets REFLECTION BLUE/SummerPocketsRB.exe");
        sources.ocr.service_address = QStringLiteral("http://127.0.0.1:18794");
        sources.ocr.service_source = QStringLiteral("z13");
        sources.ocr.service_token = QStringLiteral("a-token-of-the-service");
        CHECK(Lines::Save(root.path(), sources));
        const Lines::Sources again = Lines::Load(root.path());
        CHECK(again.titles[0].process == QStringLiteral("SummerPocketsRB.exe") && again.titles[0].path == sources.titles[0].path);
        CHECK(again.titles[1].process.isEmpty() && again.titles[1].path.isEmpty());
        CHECK(again.titles.size() == 2 && again.titles[0].window == QStringLiteral("Mori") && again.titles[0].area == QRectF(0.1, 0.7, 0.8, 0.25));
        CHECK(again.ocr.service_address == sources.ocr.service_address && again.ocr.service_source == QStringLiteral("z13") &&
              again.ocr.service_token == sources.ocr.service_token);
        CHECK(Lines::PathOf(again.titles[0]) == QStringLiteral("lines://ocr/") + id && Lines::WayOf(Lines::PathOf(again.titles[0])) == QStringLiteral("OCR"));
        Lines::Sources fewer = again;
        CHECK(Lines::Remove(fewer, id) && fewer.titles.size() == 1 && !Lines::Remove(fewer, id));

        // Where OCR runs: an engine built in, or the OCR service; both kept, one in use.
        {
            Lines::OcrSettings settings;
            CHECK(Lines::OcrWhere(settings, QString()) == Lines::OcrBuiltIn); // nothing set: the program reads itself
            CHECK(Lines::InUse(settings, QString()).address == Lines::BuiltInAddress);
            CHECK(Lines::OcrWhere(settings, QStringLiteral("https://ocr.example:8794")) == Lines::OcrOnService); // nothing set: the known service
            settings.where = Lines::OcrOnService;
            settings.service_token = QStringLiteral("the-service-token-0123");
            Lines::OcrSettings use = Lines::InUse(settings, QStringLiteral("https://ocr.example:8794/"));
            CHECK(use.address == QStringLiteral("https://ocr.example:8794") && use.token == settings.service_token &&
                  use.source == QStringLiteral("furoshiki"));
            settings.service_address = QStringLiteral("http://10.0.0.2:8794");
            settings.service_source = QStringLiteral("desk");
            use = Lines::InUse(settings, QStringLiteral("https://ocr.example:8794"));
            CHECK(use.address == QStringLiteral("http://10.0.0.2:8794") && use.source == QStringLiteral("desk")); // the one typed first
            settings.where = Lines::OcrBuiltIn;
            use = Lines::InUse(settings, QStringLiteral("https://ocr.example:8794"));
            CHECK(use.address == Lines::BuiltInAddress && use.token.isEmpty()); // chosen: whatever else is set
            // An old file that names a separate OCR program: the same engine, built in, reads.
            {
                QTemporaryDir old;
                QDir(old.path()).mkpath(QStringLiteral("program"));
                QFile file(old.path() + QStringLiteral("/program/sources.json"));
                CHECK(file.open(QIODevice::WriteOnly));
                file.write(R"({"ocr": {"address": "http://127.0.0.1:18435", "program": "C:/Readers/FurochibiHelper", "engine": "glens", "where": "computer"}})");
                file.close();
                Lines::OcrSettings moved = Lines::Load(old.path()).ocr;
                CHECK(moved.where == Lines::OcrBuiltIn && moved.builtin_engine == Lines::BuiltInLens);
                CHECK(Lines::InUse(moved, QStringLiteral("https://ocr.example:8794")).address == Lines::BuiltInAddress);
                // Saved again, the file no longer names that program and reads the same.
                CHECK(Lines::Save(old.path(), Lines::Load(old.path())));
                CHECK(file.open(QIODevice::ReadOnly));
                const QJsonObject saved = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("ocr")).toObject();
                file.close();
                CHECK(!saved.contains(QStringLiteral("address")) && !saved.contains(QStringLiteral("token")) && !saved.contains(QStringLiteral("program")));
                moved = Lines::Load(old.path()).ocr;
                CHECK(moved.where == Lines::OcrBuiltIn && moved.builtin_engine == Lines::BuiltInLens);
                // Its folder alone, with no choice and no address.
                CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
                file.write(R"({"ocr": {"program": "C:/Readers/FurochibiHelper", "engine": "screenai"}})");
                file.close();
                moved = Lines::Load(old.path()).ocr;
                CHECK(moved.where == Lines::OcrBuiltIn && moved.builtin_engine == Lines::BuiltInScreenAi);
                CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
                file.write(R"({"ocr": {"address": "http://127.0.0.1:18435", "engine": "meikiocr"}})");
                file.close();
                moved = Lines::Load(old.path()).ocr;
                CHECK(moved.where == Lines::OcrBuiltIn && moved.builtin_engine.isEmpty()); // meikiocr there: the default
                CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
                file.write(R"({"ocr": {"engine": "oneocr", "where": "service", "builtin": "screenai"}})");
                file.close();
                moved = Lines::Load(old.path()).ocr;
                CHECK(moved.where == Lines::OcrOnService && moved.builtin_engine == Lines::BuiltInScreenAi); // a choice made since stays
            }
            // Area suggestions are local to the editor. A saved area, even one read only on
            // request, takes precedence. Matching the ID on a different core is not enough.
            {
                Lines::CoreGame game;
                game.console = QStringLiteral("psp");
                game.id = QStringLiteral("ULJM05941");
                const auto dialogue = Lines::AreasForEditor(game);
                CHECK(dialogue.size() == 1 && !dialogue[0].ask && dialogue[0].rect == QRectF(0.025, 0.63, 0.94, 0.30));
                CHECK(!Lines::HasAreas(game));
                game.console = QStringLiteral("siglus");
                CHECK(Lines::AreasForEditor(game).isEmpty());
                game.id = QStringLiteral("SIGLUS_67A89228");
                const auto captions = Lines::AreasForEditor(game);
                CHECK(captions.size() == 1 && !captions[0].ask && captions[0].rect == QRectF(0.08, 0.455, 0.84, 0.09));
                const QRectF custom(0.3, 0.2, 0.5, 0.4);
                Lines::SetAreas(game, {{custom, true}});
                const auto saved = Lines::AreasForEditor(game);
                CHECK(saved.size() == 1 && saved[0].ask && saved[0].rect == custom);
                Lines::SetAreas(game, {{custom, false}});
                CHECK(Lines::AreasForEditor(game).value(0).rect == custom);
            }
            // Drawn text areas: the first read by itself is the game's area; beside a game script
            // every area may be read on request, and the game then has no area of its own.
            {
                Lines::CoreGame drawn;
                Lines::SetAreas(drawn, {{QRectF(0.5, 0.2, 0.4, 0.5), true}, {QRectF(0.1, 0.7, 0.8, 0.2), false}});
                CHECK(drawn.area == QRectF(0.1, 0.7, 0.8, 0.2) && drawn.more.size() == 1 && drawn.more[0].ask);
                CHECK(Lines::AreasOf(drawn).size() == 2 && !Lines::AreasOf(drawn)[0].ask && Lines::AreasOf(drawn)[1].ask);
                Lines::SetAreas(drawn, {{QRectF(0.5, 0.2, 0.4, 0.5), true}});
                CHECK(!drawn.area.isValid() && drawn.more.size() == 1 && Lines::HasAreas(drawn));
                drawn.id = QStringLiteral("SLPM-66302");
                QTemporaryDir asked;
                Lines::Sources only;
                CHECK(Lines::SetGame(only, drawn) && Lines::Save(asked.path(), only));
                const Lines::CoreGame* back = Lines::GameOf(Lines::Load(asked.path()), QStringLiteral("SLPM-66302"));
                CHECK(back != nullptr && !back->area.isValid() && back->more.size() == 1 && back->more[0].ask);
                Lines::SetAreas(drawn, {});
                CHECK(!Lines::HasAreas(drawn));
            }
            QTemporaryDir kept;
            Lines::Sources with;
            with.ocr = settings;
            with.ocr.where = Lines::OcrOnService;
            CHECK(Lines::SetGame(with, {QStringLiteral("SLPM-65123"), QStringLiteral("ps2"), Q(u8"ある"), QStringLiteral("/g/a.iso"), QRectF(0.1, 0.7, 0.8, 0.25),
                                        {{QRectF(0, 0, 0.3, 0.1), true}, {QRectF(0.5, 0.5, 0.0001, 0.2), false}}, true}));
            CHECK(Lines::SetGame(with, {QStringLiteral("SLPM-65999"), QStringLiteral("ps2"), QStringLiteral("B"), QString(), QRectF(), {}, false}));
            CHECK(!Lines::SetGame(with, {}));
            CHECK(Lines::Save(kept.path(), with));
            const Lines::Sources read = Lines::Load(kept.path());
            CHECK(read.ocr.where == Lines::OcrOnService && read.ocr.service_address == settings.service_address && read.ocr.service_source == QStringLiteral("desk") &&
                  read.ocr.service_token == settings.service_token);
            CHECK(read.ocr.auto_games); // on unless turned off
            with.ocr.auto_games = false;
            with.ocr.where = Lines::OcrBuiltIn;
            CHECK(Lines::Save(kept.path(), with));
            CHECK(!Lines::Load(kept.path()).ocr.auto_games && Lines::Load(kept.path()).ocr.where == Lines::OcrBuiltIn);
            CHECK(Lines::Load(kept.path()).ocr.builtin_engine.isEmpty());
            with.ocr.builtin_engine = Lines::BuiltInVocr;
            CHECK(Lines::Save(kept.path(), with));
            CHECK(Lines::Load(kept.path()).ocr.builtin_engine == Lines::BuiltInVocr);
            CHECK(Lines::InUse(Lines::Load(kept.path()).ocr, QString()).builtin_engine == Lines::BuiltInVocr);
            with.ocr.builtin_engine.clear();
            with.ocr.auto_games = true;
            with.ocr.where = Lines::OcrOnService;
            CHECK(Lines::Save(kept.path(), with));
            CHECK(read.games.size() == 2);
            const Lines::CoreGame* one = Lines::GameOf(read, QStringLiteral("SLPM-65123"));
            CHECK(one != nullptr && one->console == QStringLiteral("ps2") && one->title == Q(u8"ある") && one->area == QRectF(0.1, 0.7, 0.8, 0.25) && one->on);
            CHECK(one != nullptr && one->more.size() == 1 && one->more[0].ask); // a box too small to read is dropped
            const Lines::CoreGame* two = Lines::GameOf(read, QStringLiteral("SLPM-65999"));
            CHECK(two != nullptr && !two->on && !two->area.isValid());
            Lines::Sources less = read;
            CHECK(Lines::RemoveGame(less, QStringLiteral("SLPM-65999")) && less.games.size() == 1 && !Lines::RemoveGame(less, QStringLiteral("SLPM-65999")));
            CHECK(Lines::GameOf(Lines::Load(root.path()), QStringLiteral("SLPM-65123")) == nullptr);
        }

        // A core's picture read by OCR: sent only while its boxes change, and a moment after.
        {
            QImage frame(320, 240, QImage::Format_RGB32);
            frame.fill(Qt::black);
            const QList<QRectF> watched{QRectF(0.1, 0.7, 0.8, 0.25)};
            const QImage dark = Home::OcrGate::Signature(frame, watched);
            CHECK(!dark.isNull() && Home::OcrGate::Signature(QImage(), watched).isNull() && Home::OcrGate::Signature(frame, {}).isNull());
            CHECK(Home::OcrGate::ChangedShare(dark, dark) == 0.0 && Home::OcrGate::ChangedShare(QImage(), dark) == 1.0);
            QImage above = frame;
            above.fill(Qt::black);
            for (int y = 0; y < 100; ++y) {
                for (int x = 0; x < 320; ++x) {
                    above.setPixel(x, y, 0xffffffff); // a change outside the box
                }
            }
            CHECK(Home::OcrGate::ChangedShare(dark, Home::OcrGate::Signature(above, watched)) == 0.0);
            QImage text = frame;
            for (int y = 180; y < 220; ++y) {
                for (int x = 40; x < 200; ++x) {
                    text.setPixel(x, y, 0xffffffff);
                }
            }
            const QImage written = Home::OcrGate::Signature(text, watched);
            CHECK(Home::OcrGate::ChangedShare(dark, written) > 0.1);
            Home::OcrGate::Gate gate(1500, 10000);
            CHECK(gate.Want(dark, 0));      // the first picture
            CHECK(gate.Want(dark, 250));    // the first picture counts as new: a moment of it
            CHECK(!gate.Want(dark, 3000));  // the same since: nothing new
            CHECK(gate.Want(written, 3250) && gate.BeganAt() == 3250); // text came
            CHECK(gate.Want(written, 4000));  // a moment longer, for the OCR service to see it stand
            CHECK(gate.Want(written, 4750));
            CHECK(!gate.Want(written, 5000)); // it stood: no more
            CHECK(!gate.Want(written, 14000));
            CHECK(gate.Want(written, 14750)); // now and then all the same
            gate.Missed();
            CHECK(gate.Want(written, 15000)); // one that did not go is asked for again
            CHECK(gate.Seen() == 10 && gate.Passed() == 7);
            CHECK(!gate.Want(QImage(), 16000));
            {
                // A symbol that blinks beside the text is no new line, though its pictures are sent.
                QImage signed_text = text;
                for (int y = 205; y < 217; ++y) {
                    for (int x = 262; x < 274; ++x) {
                        signed_text.setPixel(x, y, 0xffffffff);
                    }
                }
                const QImage with = Home::OcrGate::Signature(signed_text, watched);
                Home::OcrGate::Gate blink(1500, 10000);
                qint64 now = 0;
                blink.Want(dark, now);
                blink.Want(written, now += 5000);
                CHECK(blink.BeganAt() == 5000);
                blink.ResetChange(); // its line was read
                for (int i = 0; i < 40; ++i) {
                    CHECK(blink.Want(i % 2 == 0 ? with : written, now += 250));
                    CHECK(i < 6 || blink.AsDelivered());
                    if (i == 6) {
                        blink.ResetChange();
                    }
                    CHECK(i <= 6 || blink.BeganAt() < 0);
                }
                CHECK(blink.Want(dark, now += 250) && blink.BeganAt() == now && !blink.AsDelivered()); // the line goes
            }

            // OCR's places, in the whole picture, on the console's screens.
            const QRectF picture(100, 0, 400, 600), upper(100, 0, 400, 300), lower(150, 300, 300, 300);
            const Home::OcrGate::OnScreen top = Home::OcrGate::Place(QRectF(0.25, 0.1, 0.5, 0.1), picture, upper, lower);
            CHECK(top.screen == 0 && std::abs(top.rect.y() - 0.2) < 1e-9 && std::abs(top.rect.width() - 0.5) < 1e-9);
            const Home::OcrGate::OnScreen bottom = Home::OcrGate::Place(QRectF(0.25, 0.75, 0.5, 0.1), picture, upper, lower);
            CHECK(bottom.screen == 1 && std::abs(bottom.rect.x() - 50.0 / 300) < 1e-9 && std::abs(bottom.rect.y() - 0.5) < 1e-9);
            CHECK(Home::OcrGate::Place(QRectF(0.0, 0.75, 0.05, 0.05), picture, upper, lower).screen == -1); // beside the lower screen
            const Home::OcrGate::OnScreen one = Home::OcrGate::Place(QRectF(0.1, 0.7, 0.8, 0.25), picture, QRectF(), QRectF());
            CHECK(one.screen == 0 && one.rect == QRectF(0.1, 0.7, 0.8, 0.25)); // one screen: the box as it is
        }

        // The stand-in window list: picture files named by the environment, read anew each time.
        const QString picture_file = root.filePath(QStringLiteral("game.png"));
        QImage game(64, 36, QImage::Format_RGB32);
        game.fill(Qt::darkBlue);
        CHECK(game.save(picture_file));
        qputenv("READER_HOME_FAKE_WINDOWS", (QStringLiteral("A Game=") + picture_file + QDir::listSeparator() + root.filePath(QStringLiteral("other.png"))).toUtf8());
        const QList<Home::Windows::Entry> windows = Home::Windows::List();
        CHECK(windows.size() >= 2 && windows[windows.size() - 2].title == QStringLiteral("A Game") && windows.last().title == QStringLiteral("other"));
        const Home::Windows::Entry found = Home::Windows::Find(QStringLiteral("A Game"));
        CHECK(found.title == QStringLiteral("A Game") && Home::Windows::Grab(found).size() == QSize(64, 36));
        CHECK(Home::Windows::Find(QStringLiteral("No Such Window")).title.isEmpty());
        CHECK(Home::Windows::Grab(Home::Windows::Find(QStringLiteral("other"))).isNull()); // the file is not there
        game = QImage(80, 45, QImage::Format_RGB32);
        game.fill(Qt::darkGreen);
        CHECK(game.save(picture_file) && Home::Windows::Grab(found).size() == QSize(80, 45));
        CHECK(Home::Windows::Place(found).isEmpty());
        qunsetenv("READER_HOME_FAKE_WINDOWS");

        // A game that shows its chapter and an in-game date in its window's title is found again after
        // they changed: by its program, or by the name its title begins with where that is not known.
        {
            using Home::Windows::Candidate;
            using Home::Windows::FindRenamed;
            const QString saved = QStringLiteral("Summer Pockets REFLECTION BLUE プロローグ 7月27日");
            const QString next = QStringLiteral("Summer Pockets REFLECTION BLUE プロローグ 7月28日");
            const QString bare = QStringLiteral("Summer Pockets REFLECTION BLUE");
            const QString exe = QStringLiteral("SummerPocketsRB.exe");
            const Candidate other{QStringLiteral("Discord"), QStringLiteral("Discord.exe")};
            CHECK(FindRenamed(saved, exe, {other, {next, QStringLiteral("summerpocketsrb.exe")}}) == 1);
            CHECK(FindRenamed(saved, exe, {other, {QStringLiteral("夏休み"), exe}}) == 1); // nothing alike, its program all the same
            CHECK(FindRenamed(saved, exe, {other, {next, QStringLiteral("notepad.exe")}}) == -1);
            CHECK(FindRenamed(saved, exe, {{QStringLiteral("設定"), exe}, {next, exe}}) == 1); // the one most like it
            CHECK(FindRenamed(saved, exe, {{next, exe}}, {next}) == 0); // one game added twice
            CHECK(FindRenamed(saved, exe, {{QStringLiteral("CLANNAD"), exe}}, {QStringLiteral("CLANNAD")}) == -1); // two games of one engine
            // Saved by 0.7.0, which kept no program.
            CHECK(FindRenamed(saved, {}, {other, {next, {}}}) == 1);
            CHECK(FindRenamed(saved, {}, {other, {bare, {}}}) == 1);
            CHECK(FindRenamed(bare, {}, {{next, {}}}) == 0);
            CHECK(FindRenamed(QStringLiteral("サクラノ詩 第1章"), {}, {{QStringLiteral("サクラノ詩 第2章"), {}}}) == 0);
            CHECK(FindRenamed(saved, {}, {{next, {}}, {bare, {}}}) == -1); // two: which one is not known
            CHECK(FindRenamed(saved, {}, {{next, {}}, {bare, {}}}, {bare}) == 0); // one of them is another game's
            CHECK(FindRenamed(saved, {}, {other, {QStringLiteral("Summer Vacation"), {}}}) == -1);
            CHECK(FindRenamed(QStringLiteral("The House in Fata Morgana"), {}, {{QStringLiteral("The Witcher"), {}}}) == -1);
            CHECK(FindRenamed({}, {}, {other}) == -1);
            // A browser's other pages are not the game.
            const QString chrome = QStringLiteral("chrome.exe");
            CHECK(FindRenamed(QStringLiteral("My Browser VN 1 - Google Chrome"), chrome, {{QStringLiteral("Inbox - Google Chrome"), chrome}}) == -1);
            CHECK(FindRenamed(QStringLiteral("My Browser VN 1 - Google Chrome"), chrome, {{QStringLiteral("My Browser VN 2 - Google Chrome"), chrome}}) == 0);
        }

        // The games document: this title made the game played, with its area; the others as they were.
        const QJsonObject games = QJsonDocument::fromJson(R"({"active": "g1", "games": [
            {"id": "g1", "name": "Other", "page": "", "source": "batocera", "areas": [{"id": "a1", "name": "Dialogue", "rect": [0, 0, 1, 1]}], "active_area": "a1"},
            {"id": "g2", "name": "Mori", "page": "p", "areas": [{"id": "m1", "name": "Menu", "rect": [0, 0, 0.5, 0.5]},
                                                               {"id": "furoshiki", "name": "Furoshiki", "rect": [0, 0, 0.1, 0.1]}], "active_area": "m1"}]})").object();
        QJsonObject with = Home::OcrClient::WithGame(games, QStringLiteral("Mori"), QRectF(0.1, 0.7, 0.8, 0.25), QStringLiteral("furoshiki"));
        const QJsonObject mori = with.value(QStringLiteral("games")).toArray()[1].toObject();
        CHECK(with.value(QStringLiteral("active")).toString() == QStringLiteral("g2") && with.value(QStringLiteral("games")).toArray().size() == 2);
        CHECK(with.value(QStringLiteral("games")).toArray()[0].toObject() == games.value(QStringLiteral("games")).toArray()[0].toObject());
        CHECK(mori.value(QStringLiteral("areas")).toArray().size() == 2 && mori.value(QStringLiteral("active_area")).toString() == QStringLiteral("furoshiki"));
        CHECK(mori.value(QStringLiteral("areas")).toArray()[1].toObject().value(QStringLiteral("rect")).toArray() == QJsonArray({0.1, 0.7, 0.8, 0.25}));
        CHECK(mori.value(QStringLiteral("page")).toString() == QStringLiteral("p") && mori.value(QStringLiteral("source")).toString() == QStringLiteral("furoshiki"));
        with = Home::OcrClient::WithGame(games, Q(u8"新しい"), QRectF(0, 0.5, 1, 0.5), QStringLiteral("furoshiki"));
        const QJsonArray three = with.value(QStringLiteral("games")).toArray();
        CHECK(three.size() == 3 && three[2].toObject().value(QStringLiteral("name")).toString() == Q(u8"新しい"));
        CHECK(with.value(QStringLiteral("active")).toString() == three[2].toObject().value(QStringLiteral("id")).toString());
        CHECK(Home::OcrClient::WithGame(games, Q(u8"新しい"), QRectF(0, 0.5, 1, 0.5), QStringLiteral("furoshiki")) == with); // the same ID next time
        const Home::OcrClient::Read read = Home::OcrClient::ReadOf(
            QJsonDocument::fromJson(Q(u8R"({"id": 12, "text": "森へ", "boxes": [[0.1, 0.8, 0.02, 0.05], null, [0.14, 0.8, 0.02, 0.05]]})").toUtf8()).object());
        CHECK(read.id == 12 && read.text == Q(u8"森へ") && read.boxes.size() == 3 && read.boxes[1].isEmpty() && read.boxes[2].x() == 0.14);

        // A stand-in service: enough of Furochibi's API for the client, what was asked kept.
        struct Asked {
            QString verb, path, token;
            QByteArray body;
        };
        QList<Asked> asked;
        QTcpServer service;
        CHECK(service.listen(QHostAddress::LocalHost, 0));
        QList<QTcpSocket*> held; // long polls with nothing to say are left open
        const QByteArray token = "stand-in-token-0123456789";
        QObject::connect(&service, &QTcpServer::newConnection, [&] {
            while (QTcpSocket* socket = service.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                QObject::connect(socket, &QTcpSocket::readyRead, [&, socket, buffer] {
                    buffer->append(socket->readAll());
                    const qsizetype head = buffer->indexOf("\r\n\r\n");
                    if (head < 0) {
                        return;
                    }
                    qsizetype length = 0;
                    Asked one;
                    const QList<QByteArray> lines = buffer->left(head).split('\n');
                    one.verb = QString::fromLatin1(lines[0].split(' ').value(0));
                    one.path = QString::fromLatin1(lines[0].split(' ').value(1));
                    for (const QByteArray& line : lines.mid(1)) {
                        const QByteArray name = line.left(line.indexOf(':')).trimmed().toLower(), value = line.mid(line.indexOf(':') + 1).trimmed();
                        if (name == "content-length") {
                            length = value.toLongLong();
                        } else if (name == "authorization") {
                            one.token = QString::fromLatin1(value.mid(7));
                        }
                    }
                    if (buffer->size() < head + 4 + length) {
                        return;
                    }
                    one.body = buffer->mid(head + 4, length);
                    buffer->clear();
                    asked.append(one);
                    int status = 200;
                    QByteArray answer = "{}";
                    const QString path = one.path;
                    if (path == QStringLiteral("/api/source") && one.verb == QStringLiteral("GET")) {
                        answer = R"({"source": "batocera", "sources": [{"id": "batocera", "name": "Box", "push": false},
                                    {"id": "furoshiki", "name": "Furoshiki: a window", "push": true}]})";
                    } else if (path == QStringLiteral("/api/regions") && one.verb == QStringLiteral("GET")) {
                        answer = R"({"active": "g1", "games": [{"id": "g1", "name": "Other", "areas": [], "active_area": null}]})";
                    } else if (path.startsWith(QStringLiteral("/api/feed/"))) {
                        if (one.token.toLatin1() != token) {
                            status = 403;
                            answer = "that is not this picture source's token";
                        } else {
                            answer = one.body.startsWith("\xff\xd8") && one.body.endsWith("\xff\xd9") ? R"({"taken": true, "in_use": true})" : R"({"error": "a frame is one JPEG picture"})";
                        }
                    } else if (path == QStringLiteral("/api/ocr/test")) {
                        answer = Q(u8R"({"text": "試しに読んだ行", "engine": "meikiocr", "ms": 40, "raw": []})").toUtf8();
                    } else if (path.startsWith(QStringLiteral("/api/lines?since=0&limit=1"))) {
                        // What was read before this reading began is not handed over.
                        answer = Q(u8R"({"lines": [{"id": 7, "text": "前の行", "source": "furoshiki", "boxes": []}], "replaced": [], "upto": 7})").toUtf8();
                    } else if (path.startsWith(QStringLiteral("/api/lines?since=7&"))) {
                        answer = Q(u8R"({"lines": [{"id": 9, "text": "この先の", "source": "furoshiki", "boxes": [[0.1, 0.8, 0.02, 0.05]]}], "replaced": [], "upto": 9})").toUtf8();
                    } else if (path.startsWith(QStringLiteral("/api/lines?since=9&"))) {
                        // Line 8 was another source's: passed over there, `upto` goes past it.
                        answer = Q(u8R"({"lines": [{"id": 11, "text": "この先の森には近づくな", "source": "furoshiki", "boxes": []}], "replaced": [9], "upto": 11})").toUtf8();
                    } else if (path.startsWith(QStringLiteral("/api/lines?since=11&"))) {
                        held.append(socket);
                        return;
                    } else if (path == QStringLiteral("/api/overlay?source=furoshiki")) {
                        answer = R"({"seq": 4, "source": "furoshiki", "line": {"id": 11, "source": "furoshiki"}})";
                    } else if (path.startsWith(QStringLiteral("/api/overlay?source=furoshiki&after=4"))) {
                        answer = R"({"seq": 5, "source": "furoshiki", "line": null})";
                    } else if (path.startsWith(QStringLiteral("/api/overlay"))) {
                        held.append(socket);
                        return;
                    }
                    socket->write("HTTP/1.1 " + QByteArray::number(status) + (status == 200 ? " OK" : " Forbidden") +
                                  "\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + QByteArray::number(answer.size()) +
                                  "\r\n\r\n" + answer);
                    socket->disconnectFromHost();
                });
            }
        });
        const QString address = QStringLiteral("http://127.0.0.1:%1").arg(service.serverPort());
        Home::OcrClient client;
        CHECK(!client.Configured() && !client.Push(game));
        QList<QPair<bool, QString>> answered, chosen, tested;
        QList<Home::OcrClient::Read> lines;
        QList<QList<qint64>> replaced;
        QList<qint64> on_screen;
        QObject::connect(&client, &Home::OcrClient::Answered, [&](bool ok, const QString& what) { answered.append({ok, what}); });
        QObject::connect(&client, &Home::OcrClient::Chosen, [&](bool ok, const QString& what) { chosen.append({ok, what}); });
        QObject::connect(&client, &Home::OcrClient::Tested, [&](bool ok, const QString& what) { tested.append({ok, what}); });
        QObject::connect(&client, &Home::OcrClient::Line, [&](const Home::OcrClient::Read& line, const QList<qint64>& gone) {
            lines.append(line);
            replaced.append(gone);
        });
        QObject::connect(&client, &Home::OcrClient::OnScreen, [&](qint64 line) { on_screen.append(line); });
        // A source the service does not have, then the one it has.
        client.Set({address, QStringLiteral("nothing"), QString::fromLatin1(token)});
        client.Ask();
        CHECK(until([&] { return answered.size() == 1; }) && !answered[0].first && answered[0].second.contains(QStringLiteral("nothing")));
        client.Set({address + QLatin1Char('/'), QStringLiteral("furoshiki"), QString::fromLatin1(token)});
        client.Ask();
        CHECK(until([&] { return answered.size() == 2; }) && answered[1].first && answered[1].second == QStringLiteral("Furoshiki: a window"));
        // Its source chosen there, the title made the game played with its area.
        asked.clear();
        client.Choose(QStringLiteral("Mori"), QRectF(0.1, 0.7, 0.8, 0.25));
        CHECK(until([&] { return chosen.size() == 1; }) && chosen[0].first && asked.size() == 3);
        if (asked.size() == 3) {
            CHECK(asked[0].verb == QStringLiteral("PUT") && asked[0].path == QStringLiteral("/api/source") &&
                  QJsonDocument::fromJson(asked[0].body).object().value(QStringLiteral("source")).toString() == QStringLiteral("furoshiki"));
            const QJsonObject put = QJsonDocument::fromJson(asked[2].body).object();
            CHECK(asked[2].verb == QStringLiteral("PUT") && asked[2].path == QStringLiteral("/api/regions") && put.value(QStringLiteral("games")).toArray().size() == 2);
            CHECK(put.value(QStringLiteral("active")).toString() == put.value(QStringLiteral("games")).toArray()[1].toObject().value(QStringLiteral("id")).toString());
        }
        // A picture goes as a JPEG with the token; the next waits until that one is answered.
        asked.clear();
        CHECK(client.Push(game) && !client.Push(game));
        CHECK(until([&] { return client.Taken() == 1; }) && client.Sent() == 1 && asked.size() == 1);
        CHECK(!asked.isEmpty() && asked[0].path == QStringLiteral("/api/feed/furoshiki") && asked[0].token.toLatin1() == token && asked[0].body.startsWith("\xff\xd8"));
        CHECK(client.Status().startsWith(QStringLiteral("reading")));
        client.Test(QRectF(0.1, 0.7, 0.8, 0.25));
        CHECK(until([&] { return tested.size() == 1; }) && tested[0].first && tested[0].second == Q(u8"試しに読んだ行"));
        CHECK(QJsonDocument::fromJson(asked.last().body).object().value(QStringLiteral("source")).toString() == QStringLiteral("furoshiki"));
        // Its lines from now on, in order, with what each replaced; and which is on the screen.
        client.Follow();
        CHECK(until([&] { return lines.size() == 2 && on_screen.size() == 2; }));
        if (lines.size() == 2 && on_screen.size() == 2) {
            CHECK(lines[0].id == 9 && lines[0].text == Q(u8"この先の") && lines[0].boxes.size() == 1 && replaced[0].isEmpty());
            CHECK(lines[1].id == 11 && lines[1].text == Q(u8"この先の森には近づくな") && replaced[1] == QList<qint64>{9});
            CHECK(on_screen[0] == 11 && on_screen[1] == -1);
        }
        client.Unfollow();
        // A wrong token is refused, and said.
        client.Set({address, QStringLiteral("furoshiki"), QStringLiteral("another-token-0123456789")});
        CHECK(client.Push(game));
        CHECK(until([&] { return client.Status().startsWith(QStringLiteral("refused")); }) && client.Taken() == 0);
        // No service there: said, not waited for.
        service.close();
        client.Set({address, QStringLiteral("furoshiki"), QString::fromLatin1(token)});
        client.Ask();
        CHECK(until([&] { return answered.size() == 3; }) && !answered[2].first && client.Status().startsWith(QStringLiteral("no answer")));
        qDeleteAll(held);
    }

    // The WebSocket lines come over, against a server made here on a loopback port of the
    // system's choosing: the handshake, text frames plain, long and in pieces, a ping answered,
    // and the server found again after it went away.
    {
        const auto until = [](const std::function<bool()>& done, int within_ms = 4000) {
            QElapsedTimer timer;
            timer.start();
            while (!done() && timer.elapsed() < within_ms) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            return done();
        };
        const auto frame = [](quint8 first, const QByteArray& payload) {
            QByteArray out(1, static_cast<char>(first));
            if (payload.size() < 126) {
                out.append(static_cast<char>(payload.size()));
            } else {
                out.append(static_cast<char>(126));
                out.append(static_cast<char>(payload.size() >> 8));
                out.append(static_cast<char>(payload.size() & 0xff));
            }
            return out + payload;
        };
        QTcpServer server;
        CHECK(server.listen(QHostAddress::LocalHost, 0));
        const quint16 port = server.serverPort();
        QTcpSocket* peer = nullptr;
        QByteArray request, received;
        bool shaken = false;
        QString asked_path;
        const auto accept = [&] {
            peer = server.nextPendingConnection();
            request.clear();
            received.clear();
            shaken = false;
            QObject::connect(peer, &QTcpSocket::readyRead, &server, [&] {
                if (shaken) {
                    received.append(peer->readAll());
                    return;
                }
                request.append(peer->readAll());
                if (!request.contains("\r\n\r\n")) {
                    return;
                }
                asked_path = QString::fromLatin1(request.left(request.indexOf('\r'))).section(QLatin1Char(' '), 1, 1);
                const qsizetype at = request.indexOf("Sec-WebSocket-Key: ") + 19;
                const QByteArray key = request.mid(at, request.indexOf('\r', at) - at);
                peer->write("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nsec-websocket-accept: " +
                            QCryptographicHash::hash(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", QCryptographicHash::Sha1).toBase64() +
                            "\r\n\r\n");
                shaken = true;
            });
        };
        QObject::connect(&server, &QTcpServer::newConnection, &server, accept);

        Home::WsClient client;
        client.retry_ms = 60;
        QStringList texts;
        QObject::connect(&client, &Home::WsClient::Text, &server, [&](const QString& text) { texts.append(text); });
        CHECK(!client.Open(QStringLiteral("http://127.0.0.1:1")) && !client.Open(QStringLiteral("localhost")));
        CHECK(client.Open(QStringLiteral("ws://127.0.0.1:%1/lines?x=1").arg(port)));
        CHECK(until([&] { return client.Connected(); }));
        CHECK(asked_path == QStringLiteral("/lines?x=1"));
        CHECK(client.Status().startsWith(QStringLiteral("connected · ws://127.0.0.1")));
        const QByteArray plain = QStringLiteral("一行目です").toUtf8();
        const QByteArray longer = QStringLiteral("長い行です。").repeated(30).toUtf8(); // more than 125 bytes
        const QByteArray json = QStringLiteral("{\"sentence\":\"三行目\"}").toUtf8();
        // Two frames in one write, then a ping between the two pieces of a third message.
        peer->write(frame(0x81, plain) + frame(0x81, longer) + frame(0x01, json.left(9)) + frame(0x89, "hi") + frame(0x80, json.mid(9)));
        CHECK(until([&] { return texts.size() == 3; }));
        CHECK(texts.value(0) == QString::fromUtf8(plain) && texts.value(1) == QString::fromUtf8(longer));
        CHECK(Home::Lines::MessageText(texts.value(2)) == QStringLiteral("三行目"));
        // The pong: masked, as a client's frames must be, with the ping's own bytes.
        CHECK(until([&] { return received.size() >= 8; }));
        CHECK(static_cast<quint8>(received[0]) == 0x8a && static_cast<quint8>(received[1]) == 0x82);
        CHECK(static_cast<char>(received[6] ^ received[2]) == 'h' && static_cast<char>(received[7] ^ received[3]) == 'i');
        // The server goes away and comes back: the client finds it again by itself.
        peer->abort();
        server.close();
        CHECK(until([&] { return !client.Connected(); }));
        CHECK(client.Status().startsWith(QStringLiteral("waiting · ")));
        CHECK(server.listen(QHostAddress::LocalHost, port));
        CHECK(until([&] { return client.Connected(); }));
        peer->write(frame(0x81, plain));
        CHECK(until([&] { return texts.size() == 4; }));
        // A server that is no WebSocket is let go, and tried again.
        client.Close();
        CHECK(!client.Connected() && client.Status() == QStringLiteral("not connected"));
    }

    // Hooks started by the program. What the engines write is made up here
    // from their documented forms: neither Textractor nor LunaHook was run.
    {
        using namespace Home;
        using namespace Home::Hooks;
        const auto U = [](const char8_t* text) { return QString::fromUtf8(reinterpret_cast<const char*>(text)); };
        CHECK(EngineOf(QStringLiteral("agent")) == Engine::Agent && EngineOf(QStringLiteral("LUNA")) == Engine::Luna && !EngineOf(QStringLiteral("ocr")));
        CHECK(KeyOf(Engine::Textractor) == QStringLiteral("textractor") && LabelOf(Engine::Luna) == QStringLiteral("LUNAHOOK"));
        // A thread's key keeps what stays from one start of a game to the next.
        CHECK(ThreadKey(QStringLiteral("KiriKiri"), QStringLiteral("HQ@1:game.exe"), 0x7FF6001B2A, 0) == QStringLiteral("KIRIKIRI|HQ@1:GAME.EXE|1B2A|0"));
        CHECK(ThreadKey(QStringLiteral("KiriKiri"), QStringLiteral("HQ@1:game.exe"), 0x7FF7AA1B2A, 0) == ThreadKey(QStringLiteral("KiriKiri"), QStringLiteral("HQ@1:game.exe"), 0x7FF6001B2A, 0));

        // frida-inject with Agent's runtime: a line of text, a script's log, its error, its storage.
        auto event = ReadInjectLine(QByteArray(reinterpret_cast<const char*>(u8"{\"type\":\"send\",\"payload\":{\"cmd\":\"copy\",\"text\":\"雨が降り始めた。\"}}")));
        CHECK(event && event->kind == Event::Text && event->thread.key == AgentThread && event->text == U(u8"雨が降り始めた。"));
        CHECK(!ReadInjectLine("{\"type\":\"send\",\"payload\":{\"cmd\":\"copy\",\"text\":null}}"));
        {
            // The engine's lines through a terminal (a game under Wine): the terminal's sequences
            // out, a message in parts joined, a part out of place dropping its message.
            InjectLines lines;
            CHECK(lines.Take("\x1b[?25l{\"type\":\"log\",\"payload\":\"a\"}\x1b[?25h\r\r") == QByteArray("{\"type\":\"log\",\"payload\":\"a\"}"));
            CHECK(lines.Take("plain words") == QByteArray("plain words") && lines.Take("\x1b[0;33myellow\x1b[0m") == QByteArray("yellow") && lines.Take("cut \x1b[12") == QByteArray("cut"));
            const auto part = [](int id, int n, int of, const char* data) {
                const QJsonObject payload{{QStringLiteral("cmd"), QStringLiteral("furoshiki_part")}, {QStringLiteral("id"), id}, {QStringLiteral("n"), n}, {QStringLiteral("of"), of}, {QStringLiteral("data"), QString::fromLatin1(data)}};
                return QJsonDocument(QJsonObject{{QStringLiteral("type"), QStringLiteral("send")}, {QStringLiteral("payload"), payload}}).toJson(QJsonDocument::Compact);
            };
            CHECK(!lines.Take(part(1, 1, 3, "{\"type\":\"send\",\"payload\":{\"cmd\":\"copy\",")));
            CHECK(!lines.Take("\x1b[?25l" + part(1, 2, 3, "\"text\":\"\\u96e8\\u304c") + "\x1b[?25h\r"));
            const auto whole = lines.Take(part(1, 3, 3, "\"}}"));
            CHECK(whole == QByteArray("{\"type\":\"send\",\"payload\":{\"cmd\":\"copy\",\"text\":\"\\u96e8\\u304c\"}}"));
            const auto joined = whole ? ReadInjectLine(*whole) : std::nullopt;
            CHECK(joined && joined->kind == Event::Text && joined->text == QString::fromUtf8("\xe9\x9b\xa8\xe3\x81\x8c"));
            // The second part lost: nothing of that message, and the next message whole.
            CHECK(!lines.Take(part(2, 1, 3, "abc")) && !lines.Take(part(2, 3, 3, "ghi")) && !lines.Take(part(2, 2, 3, "def")));
            CHECK(!lines.Take(part(3, 1, 2, "{\"type\":")) && lines.Take(part(3, 2, 2, "\"x\"}")) == QByteArray("{\"type\":\"x\"}"));
        }
        event = ReadInjectLine("[+] Agent loaded: ./NS_x.js");
        CHECK(event && event->kind == Event::Said && event->text == QStringLiteral("[+] Agent loaded: ./NS_x.js"));
        event = ReadInjectLine("\x1b[0;33mPlease update the game\x1b[0m");
        CHECK(event && event->kind == Event::Said && event->text == QStringLiteral("Please update the game"));
        event = ReadInjectLine("{\"type\":\"error\",\"description\":\"Error: unable to find export\",\"fileName\":\"/scripts/x.js\",\"lineNumber\":13}");
        CHECK(event && event->kind == Event::Fault && event->text == QStringLiteral("Error: unable to find export (/scripts/x.js:13)"));
        event = ReadInjectLine("{\"type\":\"send\",\"payload\":{\"cmd\":\"furoshiki_storage\",\"which\":\"sessionStorage\",\"op\":\"setItem\",\"args\":[\"k\",\"v\"]}}");
        CHECK(event && event->kind == Event::Storage && event->which == QStringLiteral("sessionStorage") && event->args == QStringList({QStringLiteral("k"), QStringLiteral("v")}));
        CHECK(!ReadInjectLine("") && !ReadInjectLine("{\"type\":\"send\",\"payload\":{\"cmd\":\"loadHtml\"}}"));
        // The placed pages the removed PC game modules sent are no longer read: nothing for them.
        CHECK(!ReadInjectLine(QByteArray(reinterpret_cast<const char*>(
            u8"{\"type\":\"send\",\"payload\":{\"cmd\":\"furoshiki_line\",\"text\":\"「はい」\",\"boxes\":[[0.1,0.7,0.02,0.04]],\"view\":[1280,720]}}"))));
        CHECK(!ReadInjectLine("{\"type\":\"send\",\"payload\":{\"cmd\":\"furoshiki_screen\",\"on\":false}}"));
        // A title added with one of them ("module:<slug>") is refused with what to do, and an
        // Agent script is not.
        CHECK(Agent::RemovedModule(QStringLiteral("module:rance-x")).contains(QStringLiteral("Add game")) && Agent::RemovedModule(QStringLiteral("PC_x.js")).isEmpty());

        // Textractor's CLI: UTF-16LE, in pieces that cut a character and a line in two; a
        // sentence over two lines; its Console and Clipboard threads.
        const QString said = U(u8"﻿Usage: {'attach'|'detach'|hookcode} -Pprocessid\n"
                               u8"[0:0:FFFFFFFFFFFFFFFF:FFFFFFFFFFFFFFFF:FFFFFFFFFFFFFFFF:Console:HB0@0] Textractor: pipe connected\n"
                               u8"[1:0:0:FFFFFFFFFFFFFFFF:FFFFFFFFFFFFFFFF:Clipboard:HB0@0] 写したもの\n"
                               u8"[3:1A2B:7FF61B2F40:7FF6001B2A:0:KiriKiri:HQN-C*0@1B2F40:kaitou.exe] 風が強い。\r\nマントが音を立てる。\n"
                               u8"[2:1A2B:7FFB1A2C0010:4012A0:0:GetGlyphOutlineA:HB4@0:gdi32.dll:GetGlyphOutlineA] 風風がが\n"
                               u8"[0:0:FFFFFFFFFFFFFFFF:FFFFFFFFFFFFFFFF:FFFFFFFFFFFFFFFF:Console:HB0@0] Textractor: architecture mismatch: only Textractor x86 can inject this process\n");
        const QByteArray bytes(reinterpret_cast<const char*>(said.utf16()), said.size() * 2);
        TextractorReader reader;
        QList<Event> events;
        for (qsizetype at = 0; at < bytes.size(); at += 7) {
            events += reader.Take(bytes.mid(at, 7));
        }
        CHECK(events.size() == 3); // the last sentence waits for what follows it
        CHECK(events.size() == 3 && events[0].kind == Event::Attached && events[0].text == QStringLiteral("Textractor: pipe connected"));
        CHECK(events.size() == 3 && events[1].kind == Event::Text && events[1].text == U(u8"風が強い。\nマントが音を立てる。") && events[1].thread.pid == 0x1A2B &&
              events[1].thread.name == QStringLiteral("KiriKiri") && events[1].thread.code == QStringLiteral("HQN-C*0@1B2F40:kaitou.exe") &&
              events[1].thread.ctx == 0x7FF6001B2AULL && events[1].thread.key == QStringLiteral("KIRIKIRI|HQN-C*0@1B2F40:KAITOU.EXE|1B2A|0"));
        CHECK(events.size() == 3 && events[2].thread.name == QStringLiteral("GetGlyphOutlineA") && events[2].thread.code == QStringLiteral("HB4@0:gdi32.dll:GetGlyphOutlineA"));
        const auto rest = reader.Rest();
        CHECK(rest && rest->kind == Event::Fault && !reader.Rest());
        // What it is told: UTF-16LE, attach first, then only what is a hook code (any other line ends it).
        const QByteArray commands = TextractorCommands(6699, {QStringLiteral("/HS-4@12345:game.exe"), QStringLiteral("rm -rf"), QStringLiteral("HQN-C*0@1B2F40:kaitou.exe")});
        CHECK(QString::fromUtf16(reinterpret_cast<const char16_t*>(commands.constData()), commands.size() / 2) ==
              QStringLiteral("attach -P6699\n/HS-4@12345:game.exe -P6699\nHQN-C*0@1B2F40:kaitou.exe -P6699\n"));
        CHECK(LooksLikeHookCode(QStringLiteral("/RS@41AF00")) && !LooksLikeHookCode(QStringLiteral("attach")) && !LooksLikeHookCode(QStringLiteral("/H S@1")));

        // Furoshiki's LunaHook host: lines of JSON.
        event = ReadLunaLine(QByteArray(reinterpret_cast<const char*>(u8"{\"text\":\"「今夜の獲物は」\",\"name\":\"KiriKiri\",\"code\":\"HQN-C*0@1B2F40:kaitou.exe\",\"pid\":6699,\"addr\":\"7FF61B2F40\",\"ctx\":\"7FF6001B2A\",\"ctx2\":\"0\"}")));
        CHECK(event && event->kind == Event::Text && event->thread.pid == 6699 && event->thread.addr == 0x7FF61B2F40ULL &&
              event->thread.key == QStringLiteral("KIRIKIRI|HQN-C*0@1B2F40:KAITOU.EXE|1B2A|0") && event->text == U(u8"「今夜の獲物は」"));
        CHECK(ReadLunaLine("{\"attached\":6699}")->kind == Event::Attached && ReadLunaLine("{\"gone\":6699}")->kind == Event::Gone);
        CHECK(ReadLunaLine("{\"fault\":\"LunaHost64.dll could not be loaded\"}")->kind == Event::Fault && ReadLunaLine("{\"said\":\"x\"}")->kind == Event::Said);
        CHECK(!ReadLunaLine("not json") && !ReadLunaLine("{\"other\":1}"));
        // The threads, in the order they came, each with the last thing it said.
        Threads threads;
        threads.Note(events[1]);
        threads.Note(events[2]);
        threads.Note(*event);
        CHECK(threads.All().size() == 2 && threads.All()[0].count == 2 && threads.All()[0].latest == U(u8"「今夜の獲物は」") && threads.All()[1].count == 1);
        CHECK(threads.Find(QStringLiteral("KIRIKIRI|HQN-C*0@1B2F40:KAITOU.EXE|1B2A|0")) != nullptr && threads.Find(QStringLiteral("none")) == nullptr);

        // 0xDC00's scripts: a folder of made-up ones (the authors' are never in this repository).
        QTemporaryDir made;
        const QString folder = made.path() + QStringLiteral("/program/hooks/scripts");
        QDir().mkpath(folder + QStringLiteral("/charsets"));
        Write(folder + QStringLiteral("/NS_0100AAAA00000000_Ame_no_Yamamichi.js"),
              "// ==UserScript==\n// @name         [0100AAAA00000000] Ame no Yamamichi\n// @version      1.0.1\n// @author       [Someone]\n"
              "// @description  Yuzu, Ryujinx\n// * A maker\n// ==/UserScript==\nconst { setHook } = require('./libYuzu.js');\nconst t = require(\"./charsets/table.json\");\n");
        Write(folder + QStringLiteral("/PC_Kaitou.js"), "// ==UserScript==\n// @name         Kaitou no Yoru\n// @version      \n// @author       A, B\n// @description  Steam\n// ==/UserScript==\n");
        Write(folder + QStringLiteral("/libYuzu.js"), "// @name libYuzu\nconst h = require('./libHelper.js');\nmodule.exports = {};\n");
        Write(folder + QStringLiteral("/libHelper.js"), "module.exports = {};\n");
        Write(folder + QStringLiteral("/libUnused.js"), "module.exports = {};\n");
        Write(folder + QStringLiteral("/charsets/table.json"), "{\"a\":1}");
        Write(folder + QStringLiteral("/notes.js"), "// no header\n");
        const QList<Agent::Script> scripts = Agent::List(folder);
        CHECK(scripts.size() == 2);
#ifdef HOME_PUBLIC
        const QString switch_platform = QStringLiteral("CONSOLE");
#else
        const QString switch_platform = QStringLiteral("SWITCH");
#endif
        // A published build names neither the console nor an emulator it once had.
        {
            const Agent::Script named = Agent::ReadHeader(QStringLiteral("NS_0100A1E00BFEA000_AMNESIA_for_Nintendo_Switch.js"),
                QStringLiteral("// @name  [0100A1E00BFEA000] AMNESIA for Nintendo Switch (アムネシア for Nintendo Switch)\n// @description  Eden\n"));
            const Agent::Script pc = Agent::ReadHeader(QStringLiteral("PC_Switch.js"), QStringLiteral("// @name  Switch\n"));
            CHECK(pc.name == QStringLiteral("Switch"));
#ifdef HOME_PUBLIC
            CHECK(named.name == QStringLiteral("AMNESIA (アムネシア)") && named.runs_on.isEmpty());
            CHECK(Agent::ShownText(named.file) == QStringLiteral("NS_0100A1E00BFEA000_AMNESIA.js"));
#else
            CHECK(named.name.endsWith(QStringLiteral("for Nintendo Switch)")) && named.runs_on == QStringLiteral("Eden") && Agent::ShownText(named.file) == named.file);
#endif
        }
        CHECK(scripts.size() == 2 && scripts[0].name == QStringLiteral("Ame no Yamamichi") && scripts[0].id == QStringLiteral("0100AAAA00000000") &&
              scripts[0].platform == switch_platform && scripts[0].version == QStringLiteral("1.0.1") && scripts[0].author == QStringLiteral("Someone") &&
              scripts[0].runs_on == QStringLiteral("Yuzu, Ryujinx"));
        CHECK(scripts.size() == 2 && scripts[1].name == QStringLiteral("Kaitou no Yoru") && scripts[1].id.isEmpty() && scripts[1].platform == QStringLiteral("PC"));
        CHECK(Agent::Search(scripts, switch_platform + QStringLiteral(" yama")).size() == 1 && Agent::Search(scripts, QStringLiteral("0100aaaa")).size() == 1 &&
              Agent::Search(scripts, QStringLiteral("kaitou switch")).isEmpty() && Agent::Search(scripts, QString()).size() == 2);
        // Suggested for the program a game window is of: by its file, folder and title; by the ID
        // an emulator's window shows; nothing for a program no script is like.
        {
            QList<Agent::Script> all = scripts;
            Agent::Script chaos;
            chaos.file = QStringLiteral("PC_Steam_MAGES_Chaos;Child.js");
            chaos.name = QStringLiteral("Chaos;Child");
            chaos.platform = QStringLiteral("PC");
            all.append(chaos);
            // Surely this game's: a whole name, never a part of one, as it is taken untested.
            {
                QList<Agent::Script> names = all;
                const auto add = [&](const char* file, const QString& name) {
                    Agent::Script made_up;
                    made_up.file = QString::fromLatin1(file);
                    made_up.name = name;
                    made_up.platform = QStringLiteral("PC");
                    names.append(made_up);
                };
                add("PC_Steam_Hoshi_Elite.js", QStringLiteral("HOSHI;GATE ELITE"));
                add("PC_Steam_Tabi.js", QStringLiteral("Tabi no Kiseki / Trails of Travel"));
                add("PC_Steam_Yama.js", QStringLiteral("Yama-Michi (山道の歌)"));
                add("PC_Steam_Twin.js", QStringLiteral("Twin Tale"));
                add("PC_Twin.js", QStringLiteral("Twin Tale"));
                const auto known = [&](const char* program, const char* path, const QString& window) {
                    const auto found = Agent::Known(names, QString::fromLatin1(program), QString::fromLatin1(path), window);
                    return found ? found->file : QString();
                };
                CHECK(known("ChaosChild.exe", "C:/x/ChaosChild.exe", QString()) == chaos.file);
                CHECK(known("a.exe", "C:/x/a.exe", QStringLiteral("Trails of Travel")) == QStringLiteral("PC_Steam_Tabi.js"));
                CHECK(known("a.exe", "C:/x/a.exe", U(u8"山道の歌 ver1.02")) == QStringLiteral("PC_Steam_Yama.js"));
                CHECK(known("a.exe", "C:/x/a.exe", QStringLiteral("HOSHI;GATE")).isEmpty() && known("a.exe", "C:/x/a.exe", QStringLiteral("HOSHI;GATE ELITE 2")).isEmpty());
                CHECK(known("a.exe", "C:/x/a.exe", QStringLiteral("Tabi no Kiseki II")).isEmpty());
                CHECK(known("a.exe", "C:/Steam/steamapps/common/Twin Tale/a.exe", QString()) == QStringLiteral("PC_Steam_Twin.js"));
                CHECK(known("a.exe", "D:/Twin Tale/a.exe", QString()) == QStringLiteral("PC_Twin.js"));
            }
            const auto first = [&](const QString& program, const QString& path, const QString& window) {
                const QList<Agent::Script> found = Agent::Suggest(all, program, path, window);
                return found.isEmpty() ? QString() : found.first().file;
            };
            CHECK(first(QStringLiteral("ChaosChild.exe"), QStringLiteral("C:/Steam/steamapps/common/CHAOS;CHILD/ChaosChild.exe"), QStringLiteral("CHAOS;CHILD")) == chaos.file);
            CHECK(first(QStringLiteral("kaitou.exe"), QStringLiteral("D:/Games/Kaitou no Yoru/kaitou.exe"), QStringLiteral("怪盗の夜 ver1.02")) == scripts[1].file);
            CHECK(first(QStringLiteral("yuzu.exe"), QStringLiteral("C:/yuzu/yuzu.exe"), QStringLiteral("yuzu 1734 | Ame no Yamamichi (0100AAAA00000000)")) == scripts[0].file);
            // A folder that holds many games is not a game's name, though a title has the word.
            Agent::Script nonary;
            nonary.file = QStringLiteral("PC_Steam_Zero_Escape_The_Nonary_Games_999.js");
            nonary.name = QStringLiteral("Zero Escape: The Nonary Games (999)");
            nonary.platform = QStringLiteral("PC");
            all.append(nonary);
            CHECK(first(QStringLiteral("月姫.exe"), QStringLiteral("C:/games/Tsukihime/月姫.exe"), QStringLiteral("月姫")).isEmpty());
            CHECK(first(QStringLiteral("ze1.exe"), QStringLiteral("C:/Steam/steamapps/common/Zero Escape The Nonary Games/ze1.exe"), QStringLiteral("Zero Escape: The Nonary Games")) == nonary.file);
            CHECK(first(QStringLiteral("notepad.exe"), QStringLiteral("C:/Windows/notepad.exe"), QStringLiteral("Untitled - Notepad")).isEmpty());
            CHECK(first(QStringLiteral("yuzu.exe"), QStringLiteral("C:/yuzu/yuzu.exe"), QStringLiteral("yuzu 1734")).isEmpty()); // no game in it yet
        }
        CHECK(Agent::Requires(QStringLiteral("require('./a.js'); require(\"../b.js\"); require('fs'); require('./a.js')")) == QStringList({QStringLiteral("./a.js"), QStringLiteral("../b.js")}));
        CHECK(Agent::CleanPath(QStringLiteral("./x/../lib.js")) == QStringLiteral("lib.js") && Agent::CleanPath(QStringLiteral("../../etc/passwd")).isEmpty());
        // The bundle: no runtime, no bundle; with it, the script and what it requires and no more.
        QString error;
        CHECK(!Agent::HasRuntime(folder) && Agent::Bundle(folder, scripts[0].file, QStringLiteral("HOST;"), {}, error).isEmpty() && error.contains(QStringLiteral("libLoader.js")));
        Write(folder + QStringLiteral("/libLoader.js"), "RUNTIME();");
        const QJsonObject kept{{QStringLiteral("localStorage"), QJsonObject{{QStringLiteral("seen"), QStringLiteral("1")}}}};
        const QString bundle = Agent::Bundle(folder, scripts[0].file, QStringLiteral("HOST;"), kept, error);
        CHECK(Agent::HasRuntime(folder) && bundle.contains(QStringLiteral("const MISSION = [\"NS_0100AAAA00000000_Ame_no_Yamamichi.js\"][0];")));
        CHECK(bundle.contains(QStringLiteral("\"libYuzu.js\":")) && bundle.contains(QStringLiteral("\"libHelper.js\":")) && bundle.contains(QStringLiteral("\"charsets/table.json\":")) &&
              !bundle.contains(QStringLiteral("libUnused")) && !bundle.contains(QStringLiteral("PC_Kaitou")));
        CHECK(bundle.contains(QStringLiteral("\"localStorage\":{\"seen\":\"1\"}")) && bundle.contains(QStringLiteral("\"sessionStorage\":{}")));
        CHECK(bundle.indexOf(QStringLiteral("HOST;")) > 0 && bundle.indexOf(QStringLiteral("HOST;")) < bundle.indexOf(QStringLiteral("RUNTIME();")) &&
              bundle.contains(QStringLiteral("__furoshiki.send, __furoshiki.recv")));
        CHECK(Agent::Bundle(folder, QStringLiteral("../outside.js"), QStringLiteral("HOST;"), {}, error).isEmpty());
        // What a script stored: kept a title; a session's only for the same process.
        QJsonObject storage = Agent::LoadStorage(made.path(), QStringLiteral("LINES-1"), 100);
        Agent::ApplyStorage(storage, QStringLiteral("sessionStorage"), QStringLiteral("setItem"), {QStringLiteral("blocks"), QStringLiteral("[1]")});
        Agent::ApplyStorage(storage, QStringLiteral("localStorage"), QStringLiteral("setItem"), {QStringLiteral("lang"), QStringLiteral("ja")});
        Agent::ApplyStorage(storage, QStringLiteral("elsewhere"), QStringLiteral("setItem"), {QStringLiteral("x"), QStringLiteral("y")});
        CHECK(Agent::SaveStorage(made.path(), QStringLiteral("LINES-1"), 100, storage));
        CHECK(Agent::LoadStorage(made.path(), QStringLiteral("LINES-1"), 100).value(QStringLiteral("sessionStorage")).toObject().value(QStringLiteral("blocks")).toString() == QStringLiteral("[1]"));
        const QJsonObject later = Agent::LoadStorage(made.path(), QStringLiteral("LINES-1"), 200);
        CHECK(later.value(QStringLiteral("sessionStorage")).toObject().isEmpty() && later.value(QStringLiteral("localStorage")).toObject().value(QStringLiteral("lang")).toString() == QStringLiteral("ja"));
        CHECK(Agent::LoadStorage(made.path(), QStringLiteral("LINES-2"), 100).value(QStringLiteral("localStorage")).toObject().isEmpty());

        // A title read by a hook, in the titles' file.
        Lines::Sources sources;
        Lines::Title hook;
        hook.engine = QStringLiteral("agent");
        hook.process = QStringLiteral("yuzu.exe");
        CHECK(Lines::AddHook(sources, QStringLiteral("Ame"), hook, QString()).isEmpty()); // an Agent hook is nothing without its script
        hook.script = scripts[0].file;
        const QString agent_id = Lines::AddHook(sources, QStringLiteral("Ame"), hook, QString());
        Lines::Title luna;
        luna.engine = QStringLiteral("luna");
        luna.process = QStringLiteral("kaitou.exe");
        luna.threads = {QStringLiteral("KIRIKIRI|HQN-C*0@1B2F40:KAITOU.EXE|1B2A|0")};
        luna.codes = {QStringLiteral("/HS-4@12345:kaitou.exe")};
        const QString luna_id = Lines::AddHook(sources, QStringLiteral("Kaitou"), luna, QString());
        CHECK(!agent_id.isEmpty() && !luna_id.isEmpty() && Lines::Save(made.path(), sources));
        const Lines::Sources read = Lines::Load(made.path());
        CHECK(read.titles.size() == 2);
        CHECK(read.titles.size() == 2 && read.titles[0].by == QStringLiteral("hook") && read.titles[0].engine == QStringLiteral("agent") && read.titles[0].script == scripts[0].file &&
              read.titles[0].process == QStringLiteral("yuzu.exe") && read.titles[0].hook_auto);
        CHECK(read.titles.size() == 2 && read.titles[1].threads == luna.threads && read.titles[1].codes == luna.codes);
        CHECK(Lines::PathOf(read.titles[0]) == QStringLiteral("lines://hook-agent/") + agent_id && Lines::ReadByOf(Lines::PathOf(read.titles[0])) == QStringLiteral("TEXT HOOK · AGENT"));
        CHECK(Lines::ReadByOf(Lines::PathOf(read.titles[1])) == QStringLiteral("TEXT HOOK · LUNAHOOK") && Lines::ReadByOf(QStringLiteral("lines://websocket/X")) == QStringLiteral("TEXTHOOKER") &&
              Lines::ReadByOf(QStringLiteral("lines://clipboard/X")) == QStringLiteral("CLIPBOARD") &&
              Lines::ReadByOf(QStringLiteral("lines://ocr/X")) == QStringLiteral("OCR · WINDOW") && Lines::ReadByOf(QStringLiteral("/games/x.iso")).isEmpty());
        // Read the other way: the title stays one, with what both ways need.
        {
            Lines::Sources both = read;
            CHECK(!Lines::ReadBy(both, luna_id, QStringLiteral("ocr"))); // it has no window yet
            both.titles[1].window = QStringLiteral("Kaitou");
            both.titles[1].area = Lines::LowerThird;
            CHECK(Lines::ReadBy(both, luna_id, QStringLiteral("ocr")) && both.titles[1].hooks == QStringLiteral("kept"));
            both.titles[1].tried = {QStringLiteral("textractor")};
            CHECK(Lines::Save(made.path(), both));
            Lines::Sources again = Lines::Load(made.path());
            CHECK(again.titles.size() == 2 && again.titles[1].by == QStringLiteral("ocr") && again.titles[1].threads == luna.threads &&
                  again.titles[1].tried == both.titles[1].tried && again.titles[1].process == QStringLiteral("kaitou.exe"));
            CHECK(Lines::HookedIn(again, QStringLiteral("kaitou.exe")).isEmpty()); // OCR reads it now
            CHECK(Lines::ReadBy(again, luna_id, QStringLiteral("hook")) && again.titles[1].id == luna_id && again.titles[1].hooks.isEmpty() &&
                  again.titles[1].area.isValid());
            CHECK(Lines::Save(made.path(), read));
        }
        // Read by itself when its program starts: only where one title names that program.
        CHECK(Lines::HookedIn(read, QStringLiteral("KAITOU.EXE")).size() == 1 && Lines::HookedIn(read, QStringLiteral("other.exe")).isEmpty());
        Lines::Sources two = read;
        hook.script = QStringLiteral("PC_Kaitou.js");
        Lines::AddHook(two, QStringLiteral("Another in yuzu"), hook, QString());
        CHECK(Lines::HookedIn(two, QStringLiteral("yuzu.exe")).isEmpty());

        // The programs running, as a test names them; this test itself among the real ones.
        qputenv("READER_HOME_FAKE_PROGRAMS", QByteArray(reinterpret_cast<const char*>(u8"5151|kaitou.exe|怪盗の夜|32;?|no-such-program-runs|x;77|tool")));
        const QList<Program> programs = Programs();
        CHECK(programs.size() == 2 && programs[0].pid == 5151 && programs[0].is32 && programs[0].window == U(u8"怪盗の夜") && programs[1].window.isEmpty());
        CHECK(ProgramNamed(QStringLiteral("KAITOU.EXE")) && !ProgramNamed(QStringLiteral("gone.exe")));
        qunsetenv("READER_HOME_FAKE_PROGRAMS");
        CHECK(Runs(QCoreApplication::applicationPid()) && !Runs(0));
#ifndef _WIN32
        bool has_parent = false;
        for (const Program& program : Programs()) {
            has_parent = has_parent || program.pid == getppid();
        }
        CHECK(has_parent); // this user's processes are listed (the one that started the tests)

        // A Windows game that Wine or Proton runs (the Steam Deck): a made-up /proc with a 32-bit
        // game under Proton, a program of Linux's and one of Wine's own with no command line.
        {
            const QString proc = made.path() + QStringLiteral("/wine/proc"), bin = made.path() + QStringLiteral("/wine/proton/files/bin");
            const QString compat = made.path() + QStringLiteral("/wine/compatdata/7777");
            QDir().mkpath(bin);
            Write(bin + QStringLiteral("/wine-preloader"), QByteArray("\x7f" "ELF\x01\x01", 6));
            Write(bin + QStringLiteral("/wine64-preloader"), QByteArray("\x7f" "ELF\x02\x01", 6));
            Write(bin + QStringLiteral("/wine"), "x");
            Write(bin + QStringLiteral("/wine64"), "x");
            Write(made.path() + QStringLiteral("/wine/tool"), "x");
            const auto process = [&](int pid, const QString& runs, const QByteArray& cmdline, const QByteArray& comm, const QByteArray& environ) {
                const QString folder = proc + QLatin1Char('/') + QString::number(pid);
                QDir().mkpath(folder);
                Write(folder + QStringLiteral("/cmdline"), cmdline);
                Write(folder + QStringLiteral("/comm"), comm);
                Write(folder + QStringLiteral("/environ"), environ);
                QFile::link(runs, folder + QStringLiteral("/exe"));
            };
            process(4242, bin + QStringLiteral("/wine-preloader"), QByteArray("Z:\\home\\deck\\Games\\Kaitou\\kaitou.exe\0-window\0", 46), "kaitou.exe\n",
                    QByteArray("HOME=/home/deck\0", 16) + "WINEPREFIX=" + compat.toUtf8() + QByteArray("/pfx\0LD_PRELOAD=/steam/overlay.so\0WINEDEBUG=+all\0WINEFSYNC=1\0", 60));
            process(4250, made.path() + QStringLiteral("/wine/tool"), QByteArray("tool\0", 5), "tool\n", QByteArray("HOME=/home/deck\0", 16));
            process(4260, bin + QStringLiteral("/wine64-preloader"), QByteArray(), "services.exe\n", "STEAM_COMPAT_DATA_PATH=" + compat.toUtf8() + QByteArray("\0", 1));
            process(4270, bin + QStringLiteral("/wine64-preloader"), QByteArray("C:\\self.exe\0", 12), "self.exe\n", QByteArray());
            QDir().mkpath(proc + QStringLiteral("/sys"));
            const QList<Program> listed = ProgramsIn(proc, 4270);
            CHECK(listed.size() == 3 && listed[0].pid == 4260 && listed[0].name == QStringLiteral("services.exe") && listed[0].wine && !listed[0].is32);
            CHECK(listed.size() == 3 && listed[1].name == QStringLiteral("tool") && !listed[1].wine && listed[1].path.endsWith(QStringLiteral("/wine/tool")));
            CHECK(listed.size() == 3 && listed[2].pid == 4242 && listed[2].name == QStringLiteral("kaitou.exe") && listed[2].wine && listed[2].is32 &&
                  listed[2].path == QStringLiteral("Z:\\home\\deck\\Games\\Kaitou\\kaitou.exe"));
            // Their windows on the display (x11_windows.h): the game's by the Windows name its
            // window carries, though inside Steam's container its process number is the tool's
            // here; the tool's by its number; a window no program is named by is nobody's. A
            // program keeps the window in front.
            {
                QList<Program> with = listed;
                GiveWindows(with, {{QStringLiteral("怪盗"), QStringLiteral("kaitou.exe"), 4250},
                                   {QStringLiteral("Kaitou settings"), QStringLiteral("KAITOU.EXE"), 4242},
                                   {QStringLiteral("Tool"), QStringLiteral("tool"), 4250},
                                   {QStringLiteral("Somebody's"), QStringLiteral("other.exe"), 4260},
                                   {QStringLiteral("Nobody's"), QStringLiteral("xterm"), 0}});
                CHECK(with.size() == 3 && with[2].window == QStringLiteral("怪盗") && with[1].window == QStringLiteral("Tool") && with[0].window.isEmpty());
                // Two of one name: the window goes to the process it names.
                QList<Program> two = listed;
                two.append(two[2]);
                two[3].pid = 4200;
                GiveWindows(two, {{QStringLiteral("怪盗"), QStringLiteral("kaitou.exe"), 4200}});
                CHECK(two[2].window.isEmpty() && two[3].window == QStringLiteral("怪盗"));
            }
            // The app Steam started the game as: from Steam's launcher above it, however many
            // processes stand between; none for a program Steam did not start.
            {
                const auto above = [&](int pid, int parent, const QByteArray& name, const QByteArray& cmdline) {
                    const QString folder = proc + QLatin1Char('/') + QString::number(pid);
                    QDir().mkpath(folder);
                    Write(folder + QStringLiteral("/stat"), QByteArray::number(pid) + " (" + name + ") S " + QByteArray::number(parent) + " 1 1 0 -1");
                    if (!cmdline.isEmpty()) {
                        Write(folder + QStringLiteral("/cmdline"), cmdline);
                    }
                };
                above(4242, 4100, "kaitou.exe", QByteArray());
                above(4100, 4000, "pv-bwrap (x) y", QByteArray("bwrap\0--args\0", 13));
                above(4000, 900, "reaper", QByteArray("/home/deck/.local/share/Steam/ubuntu12_32/reaper\0SteamLaunch\0AppId=3123456789\0--\0proton\0", 88));
                above(4250, 900, "tool", QByteArray());
                above(900, 1, "steam", QByteArray("steam\0", 6));
                CHECK(SteamAppOf(4242, proc) == 3123456789u && SteamAppOf(4000, proc) == 3123456789u);
                CHECK(SteamAppOf(4250, proc) == 0 && SteamAppOf(9999, proc) == 0 && SteamAppOf(0, proc) == 0);
                // A game started under Steam (Furoshiki in Game Mode): Proton names its windows
                // "steam_app_<app>", given to the Wine program of that number started as that app,
                // never to one of another app or none.
                QList<Program> steam = listed;
                GiveWindows(steam, {{QStringLiteral("Services"), QStringLiteral("steam_app_3123456789"), 4260},
                                    {QStringLiteral("Other app"), QStringLiteral("steam_app_1"), 4242},
                                    {QStringLiteral("怪盗"), QStringLiteral("steam_app_3123456789"), 4242}},
                            proc);
                CHECK(steam.size() == 3 && steam[2].window == QStringLiteral("怪盗") && steam[0].window.isEmpty());
            }
            const auto game = WineOf(4242, proc);
            CHECK(game && game->name == QStringLiteral("kaitou.exe") && game->loader == bin + QStringLiteral("/wine64") && game->prefix == compat + QStringLiteral("/pfx") &&
                  game->environment.contains(QStringLiteral("WINEFSYNC=1")));
            CHECK(!WineOf(4250, proc) && !WineOf(9999, proc) && !WineOf(0, proc));
            const auto service = WineOf(4260, proc);
            CHECK(service && service->name == QStringLiteral("services.exe") && service->prefix == compat + QStringLiteral("/pfx"));
            // The engine beside it: Windows' frida-inject by the game's Wine, the game by its name,
            // the script by Wine's name for the file, the game's environment less what is its own.
            if (game && service) {
                const WineStart start = InjectUnderWine(*game, 4242, QStringLiteral("/opt/hooks/frida-inject.exe"), QStringLiteral("/home/deck/run/kaitou.js"), QString());
                CHECK(start.command == QStringList({bin + QStringLiteral("/wine64"), QStringLiteral("/opt/hooks/frida-inject.exe"), QStringLiteral("-n"), QStringLiteral("kaitou.exe"), QStringLiteral("-s"),
                                                    QStringLiteral("Z:\\home\\deck\\run\\kaitou.js"), QStringLiteral("-R"), QStringLiteral("qjs")}));
                CHECK(start.environment.contains(QStringLiteral("WINEFSYNC=1")) && start.environment.contains(QStringLiteral("WINEDEBUG=-all")) && !start.environment.contains(QStringLiteral("WINEDEBUG=+all")) &&
                      start.environment.contains(QStringLiteral("FUROSHIKI_GAME_PID=4242")) && start.environment.filter(QStringLiteral("LD_PRELOAD")).isEmpty() &&
                      start.environment.filter(QStringLiteral("WINEPREFIX=")).size() == 1);
                CHECK(InjectUnderWine(*game, 4242, QStringLiteral("i.exe"), QStringLiteral("/s.js"), QStringLiteral("/opt/enter.sh")).command.mid(0, 2) == QStringList({QStringLiteral("/opt/enter.sh"), bin + QStringLiteral("/wine64")}));
                CHECK(InjectUnderWine(*service, 4260, QStringLiteral("i.exe"), QStringLiteral("/s.js"), QString()).environment.contains(QStringLiteral("WINEPREFIX=") + compat + QStringLiteral("/pfx")));
            }
#if defined(__linux__)
            // A hook's processes left running are found by the game's mark and ended; another
            // game's are left alone.
            {
                const auto marked = [](qint64 game) {
                    auto* sleeper = new QProcess;
                    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
                    environment.insert(QStringLiteral("FUROSHIKI_GAME_PID"), QString::number(game));
                    sleeper->setProcessEnvironment(environment);
                    sleeper->start(QStringLiteral("sleep"), {QStringLiteral("30")});
                    sleeper->waitForStarted(3000);
                    return sleeper;
                };
                QProcess* ours = marked(987654321);
                QProcess* other = marked(987654322);
                CHECK(EndMarkedHooks(987654321) == 1);
                CHECK(ours->waitForFinished(3000));
                CHECK(other->state() == QProcess::Running);
                CHECK(EndMarkedHooks(987654321) == 0);
                CHECK(EndMarkedHooks(987654322) == 1);
                CHECK(other->waitForFinished(3000));
                delete ours;
                delete other;
            }
#endif
            // Wine 10+ layout (e.g. GE-Proton 11): the game process runs from
            // lib/wine/<arch>-unix, the launcher is bin/wine three directories up, and the
            // process environment contains Wine-internal variables that must be filtered out.
            {
                const QString proc11 = made.path() + QStringLiteral("/wine11/proc"), files = made.path() + QStringLiteral("/wine11/GE-Proton11/files");
                QDir().mkpath(files + QStringLiteral("/lib/wine/i386-unix"));
                QDir().mkpath(files + QStringLiteral("/bin"));
                Write(files + QStringLiteral("/lib/wine/i386-unix/wine64-preloader"), QByteArray("\x7f" "ELF\x02\x01", 6));
                Write(files + QStringLiteral("/lib/wine/i386-unix/wine"), "x");
                Write(files + QStringLiteral("/bin/wine"), "x");
                const QString folder = proc11 + QStringLiteral("/5151");
                QDir().mkpath(folder);
                Write(folder + QStringLiteral("/cmdline"), QByteArray("C:\\Games\\Yuki's\\yuki.exe\0\0\0", 27));
                Write(folder + QStringLiteral("/comm"), "yuki.exe\n");
                Write(folder + QStringLiteral("/environ"), QByteArray("WINEPREFIX=/p\0WINESERVERSOCKET=7\0WINELOADERNOEXEC=1\0WINEPRELOADRESERVE=110000-68000000\0WINEESYNC=1\0", 99));
                QFile::link(files + QStringLiteral("/lib/wine/i386-unix/wine64-preloader"), folder + QStringLiteral("/exe"));
                const auto newer = WineOf(5151, proc11);
                CHECK(newer && newer->name == QStringLiteral("yuki.exe") && newer->loader == files + QStringLiteral("/bin/wine") && newer->prefix == QStringLiteral("/p"));
                if (newer) {
                    const WineStart start = InjectUnderWine(*newer, 5151, QStringLiteral("/opt/it's/frida-inject.exe"), QStringLiteral("/run/wine-5151.js"), QString(), QStringLiteral("/usr/bin/script"));
                    CHECK(start.environment == QStringList({QStringLiteral("WINEPREFIX=/p"), QStringLiteral("WINEESYNC=1"), QStringLiteral("WINEDEBUG=-all"), QStringLiteral("FUROSHIKI_GAME_PID=5151")}));
                    // With a terminal: script(1) runs the whole command as one line of a shell.
                    CHECK(start.command.size() == 4 && start.command[0] == QStringLiteral("/usr/bin/script") && start.command[1] == QStringLiteral("-qec") && start.command[3] == QStringLiteral("/dev/null"));
                    CHECK(start.command.value(2) == QStringLiteral("stty cols 32000 rows 50 2>/dev/null; exec '%1/bin/wine' '/opt/it'\\''s/frida-inject.exe' '-n' 'yuki.exe' '-s' 'Z:\\run\\wine-5151.js' '-R' 'qjs'").arg(files));
                }
            }
        }

        // An engine run against a process: a stand-in that writes what Textractor's CLI writes
        // (a shell's printf of UTF-16LE), read into threads and lines by the runner.
        const QString standin = made.path() + QStringLiteral("/textractor-standin.sh");
        const QString recorded = U(u8"[0:0:FFFFFFFFFFFFFFFF:FFFFFFFFFFFFFFFF:FFFFFFFFFFFFFFFF:Console:HB0@0] Textractor: pipe connected\n"
                                   u8"[2:1A2B:10:4012A0:0:GetGlyphOutlineA:HB4@0] 警警部部\n"
                                   u8"[3:1A2B:20:7FF6001B2A:0:KiriKiri:HQN-C*0@1B2F40:kaitou.exe] 警部はまだ、何も知らない。\n");
        Write(made.path() + QStringLiteral("/recorded.bin"), QByteArray(reinterpret_cast<const char*>(recorded.utf16()), recorded.size() * 2));
        Write(standin, QStringLiteral("#!/bin/sh\nhead -c 28 > '%1/asked.bin'\ncat '%1/recorded.bin'\nsleep 0.4\n").arg(made.path()).toUtf8());
        QFile::setPermissions(standin, QFile::permissions(standin) | QFileDevice::ExeOwner);
        qputenv("READER_HOME_TEXTRACTOR_CLI", ("/bin/sh|" + standin).toUtf8());
        Runner runner;
        QStringList lines;
        QString ended;
        QObject::connect(&runner, &Runner::Line, [&](const Thread& thread, const QString& text) { lines.append(thread.name + QLatin1Char('=') + text); });
        QObject::connect(&runner, &Runner::Ended, [&](const QString& why) { ended = why; });
        Plan plan;
        plan.engine = Engine::Textractor;
        plan.pid = 6699;
        plan.shared = made.path();
        CHECK(runner.Start(plan, error) && runner.Running());
        QElapsedTimer waited;
        waited.start();
        while (ended.isEmpty() && waited.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        CHECK(lines == QStringList({QStringLiteral("GetGlyphOutlineA=") + U(u8"警警部部"), QStringLiteral("KiriKiri=") + U(u8"警部はまだ、何も知らない。")}));
        CHECK(runner.Threads().size() == 2 && runner.Said().contains(QStringLiteral("Textractor: pipe connected")) && ended == QStringLiteral("the game closed") && !runner.Running());
        QFile asked(made.path() + QStringLiteral("/asked.bin"));
        CHECK(asked.open(QIODevice::ReadOnly) && asked.readAll() == TextractorCommands(6699, {}));
        qunsetenv("READER_HOME_TEXTRACTOR_CLI");
        // A game that no hook gets into is tried less and less often.
        CHECK(HookAgainAfterMs(1) == 1500 && HookAgainAfterMs(2) == 3000 && HookAgainAfterMs(3) == 6000 && HookAgainAfterMs(7) == 60000 && HookAgainAfterMs(1000) == 60000);
        // An engine that takes its time to end, or will not: letting go of the game holds nothing
        // up, a second engine for the same game waits for the first to be gone, and the event loop
        // goes on turning meanwhile.
        {
            const QString marks = made.path() + QStringLiteral("/marks.txt"), slow = made.path() + QStringLiteral("/slow-standin.sh");
            Write(slow, QStringLiteral("#!/bin/sh\ntrap '' TERM\necho \"start $$\" >> '%1'\nwhile :; do sleep 0.05; done\n").arg(marks).toUtf8());
            qputenv("READER_HOME_TEXTRACTOR_CLI", ("/bin/sh|" + slow).toUtf8());
            const auto started = [&] {
                QFile file(marks);
                return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts) : QStringList();
            };
            const auto turn = [](int ms, const std::function<bool()>& until) {
                QElapsedTimer passed;
                passed.start();
                while (!until() && passed.elapsed() < ms) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
                }
                return until();
            };
            plan.pid = 6700;
            ended.clear();
            CHECK(runner.Start(plan, error) && turn(3000, [&] { return started().size() == 1; }));
            qint64 longest = 0;
            QElapsedTimer beat;
            QTimer pulse;
            QObject::connect(&pulse, &QTimer::timeout, [&] {
                longest = std::max(longest, beat.restart());
            });
            beat.start();
            pulse.start(10);
            QElapsedTimer took;
            took.start();
            runner.Stop();
            const qint64 stop_ms = took.elapsed();
            CHECK(stop_ms < 100 && !runner.Running() && StillStopping() == 1);
            CHECK(runner.Start(plan, error) && runner.Running() && !runner.Attached());
            CHECK(started().size() == 1); // not beside the first
            CHECK(turn(5000, [&] { return started().size() == 2; }));
            CHECK(took.elapsed() >= 1400 && StillStopping() == 0 && ended.isEmpty());
            std::printf("a hook engine that would not end: Stop took %lld ms, the loop's longest pause was %lld ms\n", static_cast<long long>(stop_ms), static_cast<long long>(longest));
            CHECK(longest < 200);
            const qint64 first = started().value(0).section(QLatin1Char(' '), 1).toLongLong();
            CHECK(first > 0 && !Runs(first));
            // Stopped while it waits: never started.
            runner.Stop();
            CHECK(runner.Start(plan, error) && runner.Running());
            runner.Stop();
            CHECK(!runner.Running());
            // The end of the program waits for it, for as long as before.
            FinishStopped();
            CHECK(StillStopping() == 0 && started().size() == 2 && !Runs(started().value(1).section(QLatin1Char(' '), 1).toLongLong()));
            qunsetenv("READER_HOME_TEXTRACTOR_CLI");
        }
        // A game that does not answer while its window is pictured (a pipe nobody writes to stands
        // in for it): asked beside this thread, and handed to all who asked once it answers.
        {
            const QString pipe = made.path() + QStringLiteral("/hung-window");
            CHECK(QProcess::execute(QStringLiteral("mkfifo"), {pipe}) == 0);
            const Home::Windows::Entry hung{QStringLiteral("Hung"), 0, pipe};
            QObject owner;
            int answers = 0;
            QElapsedTimer took;
            took.start();
            Home::Windows::GrabAside(hung, &owner, [&](const QImage&) { ++answers; });
            Home::Windows::GrabAside(hung, &owner, [&](const QImage&) { ++answers; });
            {
                QObject gone;
                Home::Windows::GrabAside(hung, &gone, [&](const QImage&) { answers += 100; });
            }
            CHECK(took.elapsed() < 100 && Home::Windows::Grabbing(hung) && answers == 0);
            QFile answer(pipe);
            CHECK(answer.open(QIODevice::WriteOnly));
            answer.close();
            while (answers == 0 && took.elapsed() < 5000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            CHECK(answers == 2 && !Home::Windows::Grabbing(hung));
        }
        // The programs, listed beside this thread.
        {
            QObject owner;
            QElapsedTimer took;
            took.start();
            const QList<Program> here = Programs();
            const qint64 listing_us = took.nsecsElapsed() / 1000;
            int handed = 0;
            qsizetype listed = 0;
            ProgramsAside(&owner, [&](const QList<Program>& programs) { ++handed; listed = programs.size(); });
            ProgramsAside(&owner, [&](const QList<Program>&) { ++handed; });
            CHECK(handed == 0);
            took.start();
            while (handed < 2 && took.elapsed() < 5000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            CHECK(handed == 2 && (here.isEmpty() || listed > 0));
            std::printf("listing this computer's programs: %lld us\n", static_cast<long long>(listing_us));
        }
        // No engine here: said, not tried.
        plan.engine = Engine::Luna;
        CHECK(!runner.Start(plan, error) && error.contains(QStringLiteral("LunaHook")));
        plan.engine = Engine::Agent;
        plan.script = scripts[0].file;
        qputenv("READER_HOME_FRIDA_INJECT", "/no/such/frida-inject");
        if (FridaInject(made.path()).isEmpty()) {
            CHECK(!runner.Start(plan, error) && error.contains(QStringLiteral("frida-inject")));
        }
        qunsetenv("READER_HOME_FRIDA_INJECT");
        // The runner against a game under Wine, with stand-ins: a real process whose program file
        // is named as Wine's loader is and whose command line starts with a Windows path, and a
        // "wine64" beside it that writes down what it was started with and says a line.
        if (QFileInfo::exists(QStringLiteral("/bin/bash"))) {
            const QString bin = made.path() + QStringLiteral("/standin-wine/bin"), asked = made.path() + QStringLiteral("/standin-wine/asked.txt");
            QDir().mkpath(bin);
            // The shell itself under the loader's name, waiting for input that never comes.
            QFile::copy(QStringLiteral("/bin/bash"), bin + QStringLiteral("/wine64-preloader"));
            Write(bin + QStringLiteral("/wine64"), QStringLiteral("#!/bin/sh\nprintf '%s\\n' \"$@\" > '%1'\necho \"prefix=$WINEPREFIX debug=$WINEDEBUG pid=$FUROSHIKI_GAME_PID preload=$LD_PRELOAD\" >> '%1'\necho 'the engine under wine'\ncat '%1.says'\nsleep 0.3\n").arg(asked).toUtf8());
            {
                // What comes through a terminal: its own sequences round a line, and a message in
                // two parts, in ASCII alone, as the host writes them there.
                const QByteArray whole = "{\"type\":\"log\",\"level\":\"info\",\"payload\":\"joined \\u96e8\"}";
                QByteArray says;
                for (int n = 1; n <= 2; ++n) {
                    const QJsonObject part{{QStringLiteral("cmd"), QStringLiteral("furoshiki_part")}, {QStringLiteral("id"), 1}, {QStringLiteral("n"), n}, {QStringLiteral("of"), 2},
                                           {QStringLiteral("data"), QString::fromLatin1(n == 1 ? whole.left(20) : whole.mid(20))}};
                    says += "\x1b[?25l" + QJsonDocument(QJsonObject{{QStringLiteral("type"), QStringLiteral("send")}, {QStringLiteral("payload"), part}}).toJson(QJsonDocument::Compact) + "\x1b[?25h\r\n";
                }
                Write(asked + QStringLiteral(".says"), says);
            }
            QFile::setPermissions(bin + QStringLiteral("/wine64"), QFile::permissions(bin + QStringLiteral("/wine64")) | QFileDevice::ExeOwner);
            Write(made.path() + QStringLiteral("/standin-wine/frida-inject.exe"), "MZ");
            QProcess game;
            QProcessEnvironment its = QProcessEnvironment::systemEnvironment();
            its.insert(QStringLiteral("WINEPREFIX"), QStringLiteral("/made/up/pfx"));
            its.insert(QStringLiteral("LD_PRELOAD"), QStringLiteral("/no/such/overlay.so"));
            game.setProcessEnvironment(its);
            game.start(QStringLiteral("/bin/bash"), {QStringLiteral("-c"), QStringLiteral("exec -a 'Z:\\games\\WineGame.exe' '%1/wine64-preloader' -c 'read line'").arg(bin)});
            CHECK(game.waitForStarted(3000));
            QElapsedTimer becoming;
            becoming.start();
            while (!WineOf(game.processId()) && becoming.elapsed() < 3000) {
                QThread::msleep(20);
            }
            const auto found = ProgramNamed(QStringLiteral("winegame.exe"));
            CHECK(found && found->pid == game.processId() && found->wine);
            qputenv("READER_HOME_FRIDA_INJECT_EXE", (made.path() + QStringLiteral("/standin-wine/frida-inject.exe")).toUtf8());
            plan.script = scripts[1].file; // the made-up PC script, with the runtime written above
            plan.pid = game.processId();
            plan.title = QStringLiteral("wine-game");
            ended.clear();
            CHECK(runner.Start(plan, error) && runner.Running());
            waited.start();
            while (ended.isEmpty() && waited.elapsed() < 5000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            QFile was(asked);
            const QStringList with = was.open(QIODevice::ReadOnly) ? QString::fromUtf8(was.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts) : QStringList();
            const QString bundle = HooksFolder(made.path()) + QStringLiteral("/run/wine-%1.js").arg(game.processId());
            const QString script = QStringLiteral("Z:") + QString(bundle).replace(QLatin1Char('/'), QLatin1Char('\\'));
            CHECK(with.mid(0, 7) == QStringList({made.path() + QStringLiteral("/standin-wine/frida-inject.exe"), QStringLiteral("-n"), QStringLiteral("WineGame.exe"), QStringLiteral("-s"), script, QStringLiteral("-R"), QStringLiteral("qjs")}));
            CHECK(with.value(7) == QStringLiteral("prefix=/made/up/pfx debug=-all pid=%1 preload=").arg(game.processId()));
            CHECK(runner.Said().contains(QStringLiteral("the engine under wine")));
            // Through the terminal: the two parts joined into the one message they were.
            CHECK(runner.Said().contains(QString::fromUtf8("joined \xe9\x9b\xa8")));
            {
                // The bundle tells the host to write ASCII alone.
                QFile written(bundle);
                CHECK(written.open(QIODevice::ReadOnly) && written.readAll().contains("const FUROSHIKI_ASCII = true;\n"));
            }
            // And without Windows' frida-inject: said, with where to put it.
            qputenv("READER_HOME_FRIDA_INJECT_EXE", "/no/such/frida-inject.exe");
            if (FridaInjectForWine(made.path()).isEmpty()) {
                CHECK(!runner.Start(plan, error) && error.contains(QStringLiteral("Wine or Proton")) && error.contains(QStringLiteral("frida-inject.exe")));
            }
            qunsetenv("READER_HOME_FRIDA_INJECT_EXE");
            game.kill();
            game.waitForFinished(2000);
            // A title added with a removed PC game module: refused before anything is started.
            plan.script = QStringLiteral("module:wine-game");
            CHECK(!runner.Start(plan, error) && error == Agent::RemovedModule(plan.script));
        }
#endif
        CHECK(KitOf(QStringLiteral("scripts")).from.contains(QStringLiteral("0xDC00/scripts")) && KitOf(QStringLiteral("luna")).from.contains(LunaVersion) && CanFetch(QStringLiteral("scripts")));
    }

    // Games of the cores read by hook (core_hooks.h): LunaHook's table rows and an Agent script,
    // made up after the real ones' forms, converted; what does not convert is counted and said.
    {
        using namespace Home::CoreHooks;
        const QString luna = QStringLiteral(R"luna(
namespace
{
    void GAME1(TextBuffer *buffer, HookParam *hp)
    {
        StringFilter(buffer, TEXTANDLEN("%K"));
        StringFilter(buffer, TEXTANDLEN("\x81\x99")); // ☆
        StringReplacer(buffer, TEXTANDLEN("\x84\xa5"), TEXTANDLEN("\x81\x5b"));
        auto s = buffer->strAW();
        s = re::sub(s, LR"(\{(.*?)\}\[(.*?)\])", L"$1");
        buffer->fromWA(s);
    }
    void GAME2(TextBuffer *buffer, HookParam *hp)
    {
        static lru_cache<std::string> lastx(2);
        auto s = buffer->strA();
        if (lastx.touch(s))
            return buffer->clear();
        GAME1(buffer, hp);
    }
    void GAME3(TextBuffer *buffer, HookParam *hp)
    {
        auto s = buffer->strA();
        if (s.size() > 3)
        {
            s = s.substr(3);
        }
        buffer->from(s);
    }
    void HOOKFN(hook_context *context, HookParam *hp, TextBuffer *buffer, uintptr_t *split) {}
}
static const emfuncinfoX emfunctionhooks_1[] = {
    {0x8870320, {0, 3, 0, 0, GAME1, "ULJM00001"}},
    {0x8870400, {FULL_STRING, 0xd, 4, 0, GAME2, std::vector<const char *>{"ULJM00002", "ULJM00003"}}},
    {0x8870500, {0, 0, 0, HOOKFN, 0, "ULJM00004"}},
    {0x8870600, {USING_CHAR | CODEC_UTF16, 0, 0, 0, 0, "ULJM00005"}},
    {0x8870700, {0, 0, 0, 0, GAME3, "ULJM00006"}},
    {0x8870800, {0, 1, 0, 0, NewLineCharFilterA, "ULJM00007"}}, // a comment
};
)luna");
        Count count;
        const QList<Game> psp = ConvertLunaSource(QStringLiteral("ppsspp_1"), luna, &count);
        CHECK(count.entries == 6 && count.converted == 3);
        CHECK(count.why_not.value(QStringLiteral("text read by a function of its own")) == 1 && count.why_not.value(QStringLiteral("a character a call")) == 1 &&
              count.why_not.value(QStringLiteral("a filter that does more than cut, swap and replace")) == 1);
        const QList<Game> one = Find(psp, QStringLiteral("psp"), QStringLiteral("ULJM00001"));
        CHECK(one.size() == 1 && one[0].hooks.size() == 1);
        if (one.size() == 1 && one[0].hooks.size() == 1) {
            const Hook& hook = one[0].hooks[0];
            CHECK(hook.address == 0x8870320 && hook.from == QStringLiteral("r7") && hook.text == QStringLiteral("sjis") && !hook.whole);
            CHECK(hook.filters.size() == 4 && hook.filters[0] == QStringList({QStringLiteral("cut"), QStringLiteral("%K")}) &&
                  hook.filters[1] == QStringList({QStringLiteral("cutb"), QString::fromLatin1("\x81\x99")}) &&
                  hook.filters[2] == QStringList({QStringLiteral("swapb"), QString::fromLatin1("\x84\xa5"), QString::fromLatin1("\x81\x5b")}) &&
                  hook.filters[3] == QStringList({QStringLiteral("re"), QStringLiteral(R"(\{(.*?)\}\[(.*?)\])"), QStringLiteral("$1")}));
            const QString profile = Profile(one[0], QStringLiteral("ULJM00001"), QStringLiteral("あるゲーム"));
            CHECK(profile.startsWith(QStringLiteral("-- reader: title あるゲーム\n-- reader: by hook\n")) && IsDescription(profile));
            CHECK(profile.contains(QStringLiteral(R"({ "cutb", "\129\153" })")) && profile.contains(QStringLiteral("at = 0x8870320, from = \"r7\"")));
        }
        const QList<Game> two = Find(psp, QStringLiteral("psp"), QStringLiteral("ULJM00003"));
        CHECK(two.size() == 1 && two[0].ids.size() == 2 && two[0].hooks.value(0).from == QStringLiteral("r17") && two[0].hooks.value(0).add == 4 &&
              two[0].hooks.value(0).whole && two[0].hooks.value(0).text == QStringLiteral("sjis") &&
              two[0].hooks.value(0).filters.value(0) == QStringList({QStringLiteral("once"), QStringLiteral("2")}));
        CHECK(Find(psp, QStringLiteral("psp"), QStringLiteral("ULJM00007")).value(0).hooks.value(0).filters.value(0) == QStringList({QStringLiteral("cut"), QStringLiteral("\n")}));
        // The Switch: counted from the game's executable; a 32-bit game's are not converted.
        Count ns_count;
        const QList<Game> ns = ConvertLunaSource(QStringLiteral("yuzu_1"), QStringLiteral(R"(
    {0x8001B580, {FULL_STRING | CODEC_UTF8, 1, 0, 0, 0, 0x01005E5023A0A000ull, "1.0.0"}},
    {0x0021B580, {FULL_STRING | CODEC_UTF8, 1, 0, 0, 0, 0x0100000000000000ull, "1.0.0"}},
)"), &ns_count);
        CHECK(ns.size() == 1 && ns[0].ids == QStringList({QStringLiteral("01005E5023A0A000")}) && ns[0].version == QStringLiteral("1.0.0") &&
              ns[0].hooks.value(0).address == 0x17580 && ns[0].hooks.value(0).relative && ns[0].hooks.value(0).from == QStringLiteral("x1") && ns[0].hooks.value(0).wide);
        CHECK(ns_count.why_not.value(QStringLiteral("a 32-bit Switch game")) == 1);
        // The PS2: memory looked at every frame converts; a code hook does not (our PS2 cores run none).
        Count ps2_count;
        const QList<Game> ps2 = ConvertLunaSource(QStringLiteral("PCSX2_1"), QStringLiteral(R"(
    {0xAFCF80, {DIRECT_READ, 0, 0, 0, 0, "SLPM-00001"}},
    {0x14AC38, {0, PCSX2_REG_OFFSET(s4), 0, 0, 0, "SLPM-00002"}},
)"), &ps2_count);
        CHECK(ps2.size() == 1 && ps2[0].hooks.value(0).read && ps2[0].hooks.value(0).address == 0xAFCF80 &&
              Profile(ps2[0], QStringLiteral("SLPM-00001"), {}).contains(QStringLiteral("-- reader: no hooks\n")) &&
              ps2_count.why_not.value(QStringLiteral("a code hook on the PS2 (our PS2 cores run none)")) == 1);
        // An Agent script that reads and replaces, and one whose handler does more.
        Count agent_count;
        const QList<Game> agent = ConvertAgentSource(QStringLiteral("PSP_NPJH00001_Made_Up.js"), QStringLiteral(R"js(// ==UserScript==
// @name         [NPJH00001] Made Up
// @version      0.1
// @description  PPSSPP x64
// ==/UserScript==
const { setHook } = require("./libPPSSPP.js");
const mainHandler = trans.send(handler, -200);
setHook({
    0x899a510: mainHandler.bind_(null, 2, "mail"), // mail
    0x88719dc: mainHandler.bind_(null, 1, "text"),
});
function handler(regs, index, hookname) {
    let address = regs[index].value;
    let s = address.readShiftJisString();
    //console.log("x");
    let cleanedText = s.replace(/^�.*$|e_voice/g, '').replace(/\\n/g, '\n');
    return cleanedText;
}
)js"), &agent_count);
        CHECK(agent_count.converted == 1 && agent.size() == 1 && agent.value(0).hooks.size() == 2);
        if (agent.size() == 1 && agent[0].hooks.size() == 2) {
            CHECK(agent[0].ids == QStringList({QStringLiteral("NPJH00001")}) && agent[0].name == QStringLiteral("Made Up"));
            CHECK(agent[0].hooks[0].name == QStringLiteral("mail") && agent[0].hooks[0].from == QStringLiteral("r6") && agent[0].hooks[1].from == QStringLiteral("r5"));
            CHECK(agent[0].hooks[0].filters == QList<QStringList>({{QStringLiteral("re"), QStringLiteral(R"(^�.*$|e_voice)"), QString(), QString()},
                                                                    {QStringLiteral("re"), QStringLiteral(R"(\\n)"), QStringLiteral("\n"), QString()}}));
        }
        Count busy_count;
        ConvertAgentSource(QStringLiteral("PSVita_PCSG00001_Busy.js"), QStringLiteral(R"js(// @name [PCSG00001] Busy
const h = trans.send(handler);
setHook({ 0x80001000: h.bind_(null, 0) });
function handler(regs, index) {
    const s = regs[index].value.readUtf8String();
    if (s.length < 3) return null;
    return s;
}
)js"), &busy_count);
        CHECK(busy_count.converted == 0 && busy_count.why_not.size() == 1);
        // Round-trip JSON storage, lookup, installation alongside custom scripts, and hook selection.
        const QList<Game> back = FromJson(ToJson(psp + agent));
        CHECK(back.size() == psp.size() + agent.size() && Find(back, QStringLiteral("psp"), QStringLiteral("NPJH00001")).value(0).source == QStringLiteral("Agent"));
        QTemporaryDir profiles;
        QString error;
        Write(profiles.filePath(QStringLiteral("ULJM00002.lua")), "-- reader: title Ours\nreader.hook(0, function() end)\n");
        CHECK(!Install(two.value(0), QStringLiteral("ULJM00002"), {}, profiles.path(), error) && error.contains(QStringLiteral("already has a script")));
        CHECK(Install(one.value(0), QStringLiteral("ULJM00001"), {}, profiles.path(), error));
        CHECK(Choose(profiles.path(), QStringLiteral("ULJM00001"), {QStringLiteral("0x8870320")}, error));
        QFile chosen(profiles.filePath(QStringLiteral("ULJM00001.lua")));
        CHECK(chosen.open(QIODevice::ReadOnly) && chosen.readAll().contains("    only = { \"0x8870320\" },\n"));
        CHECK(!Choose(profiles.path(), QStringLiteral("ULJM00002"), {}, error));
        CHECK(Home::Hooks::KitOf(QStringLiteral("luna-tables")).from.contains(QStringLiteral("LunaHook/LunaHook/emulators")) && Home::Hooks::CanFetch(QStringLiteral("luna-tables")));
    }

    // What a controller's buttons are called, by its kind (pad_names.h): one function for every
    // place they are shown.
    {
        using namespace Home::PadNames;
        const auto of = [](Kind kind, uint16_t vendor, uint16_t product, const char* name) {
            return Of({kind, vendor, product, QString::fromUtf8(name)});
        };
        // The 8BitDo Pro 2 in X-input mode over Bluetooth says it is an Xbox One S (045E:02E0).
        const Names pro2 = of(Kind::XboxOne, 0x045E, 0x02E0, "Xbox One S Controller");
        CHECK(pro2.select == QStringLiteral("Select") && pro2.start == QStringLiteral("Start"));
        CHECK(pro2.south == QStringLiteral("A") && pro2.north == QStringLiteral("Y") && pro2.family == Xbox);
        // A real Xbox Wireless Controller over Bluetooth LE (045E:0B13): View and Menu.
        const Names xbox = of(Kind::XboxOne, 0x045E, 0x0B13, "Xbox Wireless Controller");
        CHECK(xbox.select == QStringLiteral("View") && xbox.start == QStringLiteral("Menu"));
        CHECK(xbox.l1 == QStringLiteral("LB") && xbox.r2 == QStringLiteral("RT"));
        // Named Xbox, of no type SDL knows: View and Menu; an 8BitDo name never.
        CHECK(of(Kind::Unknown, 0x1234, 0x5678, "Some Xbox pad").select == QStringLiteral("View"));
        CHECK(of(Kind::XboxOne, 0x045E, 0x0B13, "8BitDo Pro 2 (Xbox mode)").select == QStringLiteral("Select"));
        CHECK(of(Kind::Unknown, 0x2DC8, 0x6006, "8BitDo SN30 Pro").select == QStringLiteral("Select"));
        // An 8BitDo pad in Switch mode has the Nintendo names.
        const Names switch_mode = of(Kind::SwitchPro, 0x057E, 0x2009, "8BitDo Pro 2");
        CHECK(switch_mode.family == Nintendo && switch_mode.select == QStringLiteral("−") && switch_mode.south == QStringLiteral("B"));
        // Xbox 360 pads and pads of no known kind: Select and Start.
        CHECK(of(Kind::Xbox360, 0x045E, 0x028E, "Xbox 360 Controller").select == QStringLiteral("Select"));
        CHECK(of(Kind::Unknown, 0, 0, "").select == QStringLiteral("Select") && of(Kind::Unknown, 0, 0, "").start == QStringLiteral("Start"));
        // PlayStation: Share and Options, Create on a PS5's; the shapes by place.
        const Names ds4 = of(Kind::PS4, 0x054C, 0x09CC, "PS4 Controller");
        CHECK(ds4.select == QStringLiteral("Share") && ds4.start == QStringLiteral("Options") && ds4.south == QStringLiteral("×"));
        CHECK(ds4.east == QStringLiteral("○") && ds4.west == QStringLiteral("□") && ds4.north == QStringLiteral("△") && ds4.l2 == QStringLiteral("L2"));
        CHECK(of(Kind::PS5, 0x054C, 0x0CE6, "DualSense Wireless Controller").select == QStringLiteral("Create"));
        // Switch: − and +, B at the bottom and A on the right (SDL's buttons by place).
        const Names pro = of(Kind::SwitchPro, 0x057E, 0x2009, "Nintendo Switch Pro Controller");
        CHECK(pro.select == QStringLiteral("−") && pro.start == QStringLiteral("+"));
        CHECK(pro.south == QStringLiteral("B") && pro.east == QStringLiteral("A") && pro.west == QStringLiteral("Y") && pro.north == QStringLiteral("X"));
        CHECK(pro.l2 == QStringLiteral("ZL"));
        // Label by the controller map's ids.
        CHECK(Label(pro2, QStringLiteral("select")) == QStringLiteral("Select") && Label(ds4, QStringLiteral("north")) == QStringLiteral("△"));
        CHECK(Label(pro2, QStringLiteral("grip1")).isEmpty());
        // A layout set up changes the face letters only: the 8BitDo with Nintendo letters keeps
        // Select, Start and LB; south is still where it was and is now called B.
        const Names printed = WithLayout(pro2, Nintendo);
        CHECK(printed.family == Nintendo && printed.south == QStringLiteral("B") && printed.east == QStringLiteral("A"));
        CHECK(printed.north == QStringLiteral("X") && printed.west == QStringLiteral("Y"));
        CHECK(printed.select == QStringLiteral("Select") && printed.l1 == QStringLiteral("LB"));
        const Names shapes = WithLayout(pro2, PlayStation);
        CHECK(shapes.south == QStringLiteral("×") && shapes.north == QStringLiteral("△") && shapes.select == QStringLiteral("Select"));
        CHECK(WithLayout(pro2, -1) == pro2);
        // The setup's one press: south is the Xbox layout, east the Nintendo one; kept by name.
        CHECK(LayoutFromPress(QStringLiteral("south")) == Xbox && LayoutFromPress(QStringLiteral("east")) == Nintendo);
        CHECK(LayoutFromPress(QStringLiteral("west")) == -1 && LayoutFromPress(QStringLiteral("north")) == -1);
        for (const int family : {Xbox, Nintendo, PlayStation}) {
            CHECK(LayoutOf(LayoutKey(family)) == family);
        }
        CHECK(LayoutOf(QStringLiteral("other")) == -1 && LayoutKey(7).isEmpty());
        // The setup's answer, and confirm and back by this controller's letters: always the
        // bottom and the right button, named as printed (the 8BitDo with Nintendo letters: B, A).
        CHECK(LayoutAnswer(Nintendo) == QStringLiteral("A is on the right: Nintendo letters"));
        CHECK(LayoutAnswer(Xbox) == QStringLiteral("A is at the bottom: Xbox letters"));
        CHECK(ConfirmName(printed) == QStringLiteral("B") && BackName(printed) == QStringLiteral("A"));
        CHECK(ConfirmName(pro2) == QStringLiteral("A") && BackName(pro2) == QStringLiteral("B"));
        CHECK(ConfirmName(shapes) == QStringLiteral("×") && BackName(shapes) == QStringLiteral("○"));
        // The Check step's table: what each place is on each console, as the cores take it.
        const QList<ConsoleFaces> faces = FacesOnConsoles();
#ifdef HOME_PUBLIC
        const int lettered = 2; // no row for the Switch, which a published build does not play
        CHECK(std::none_of(faces.begin(), faces.end(), [](const ConsoleFaces& row) { return row.console == QStringLiteral("Switch"); }));
#else
        const int lettered = 3;
#endif
        CHECK(faces.size() == 2 + lettered);
        CHECK(faces.value(0).south == QStringLiteral("Confirm") && faces.value(0).east == QStringLiteral("Back"));
        CHECK(faces.value(1).console.startsWith(QStringLiteral("PS1")) && faces.value(1).south == QStringLiteral("×") &&
              faces.value(1).east == QStringLiteral("○") && faces.value(1).west == QStringLiteral("□") && faces.value(1).north == QStringLiteral("△"));
        for (int i = 2; i < 2 + lettered; ++i) { // Switch, 3DS and DS, Dreamcast: the bottom button is their A
            CHECK(faces.value(i).south == QStringLiteral("A") && faces.value(i).east == QStringLiteral("B") &&
                  faces.value(i).west == QStringLiteral("X") && faces.value(i).north == QStringLiteral("Y"));
        }
        CHECK(ConsoleFaceName(QStringLiteral("3ds"), QStringLiteral("south")) == QStringLiteral("A"));
        CHECK(ConsoleFaceName(QStringLiteral("switch"), QStringLiteral("east")) == QStringLiteral("B"));
        CHECK(ConsoleFaceName(QStringLiteral("ps2"), QStringLiteral("north")) == QStringLiteral("△"));
        CHECK(ConsoleFaceName(QStringLiteral("ps2"), QStringLiteral("l1")).isEmpty() && ConsoleFaceName(QString(), QStringLiteral("south")).isEmpty());
        // Over a game that shows the console's marks: every button the console has, by place, the
        // rest the controller's own; a PC game keeps the controller's.
        const Names on_ps2 = OverGame(pro2, QStringLiteral("ps2"), {});
        CHECK(on_ps2.south == QStringLiteral("×") && on_ps2.north == QStringLiteral("△") && on_ps2.l2 == QStringLiteral("L2") && on_ps2.family == Xbox);
        const Names on_ds = OverGame(ds4, QStringLiteral("nds"), {});
        CHECK(on_ds.south == QStringLiteral("A") && on_ds.start == QStringLiteral("Start") && on_ds.r3 == QStringLiteral("R3"));
        CHECK(OverGame(pro2, QStringLiteral("system4"), {}) == pro2 && OverGame(pro2, QString(), {}) == pro2);
        CHECK(OverGame(pro2, QStringLiteral("ps2"), {{"south", "east"}, {"east", "south"}}).east == QStringLiteral("×"));
        // The pages' feet by family alone.
        CHECK(OfFamily(PlayStation).l1 == QStringLiteral("L1") && OfFamily(Nintendo).r1 == QStringLiteral("R"));
        SetCurrent(ds4);
        CHECK(Current() == ds4);
        SetCurrent(OfFamily(Xbox));
    }

    // Bluetooth address extraction from Windows instance IDs and HID device paths
    // (pad_bluetooth.h), covering 8BitDo Pro 2, SN30 Pro, and Xbox Wireless controller formats.
    {
        using namespace Home::PadBluetooth;
        const QString hid_child = QStringLiteral(
            "BTHENUM\\{00001124-0000-1000-8000-00805F9B34FB}_VID&0002045E_PID&02E0\\9&243DBE1C&0&E417D85A6799_C00000000");
        CHECK(AddressIn(hid_child) == QStringLiteral("E417D85A6799"));
        CHECK(IsBluetooth(hid_child));
        CHECK(AddressIn(QStringLiteral("BTHENUM\\DEV_E417D85A6799\\8&2A1B3C4D&0&BLUETOOTHDEVICE_E417D85A6799")) == QStringLiteral("E417D85A6799"));
        CHECK(AddressIn(QStringLiteral("BTHENUM\\DEV_E417D84CFE76\\x")) == QStringLiteral("E417D84CFE76"));
        const QString ble = QStringLiteral("BTHLEDEVICE\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&02045E_PID&0B13_REV&0509_0C3526235A50\\9&1&0");
        CHECK(AddressIn(ble) == QStringLiteral("0C3526235A50"));
        CHECK(AddressIn(QStringLiteral("BTHLE\\DEV_0C3526235A50\\7&ABC&0&0C3526235A50")) == QStringLiteral("0C3526235A50"));
        // HID device paths, in small letters as Windows writes them.
        const QString path = QStringLiteral(
            "\\\\?\\HID#{00001124-0000-1000-8000-00805f9b34fb}_VID&0002045e_PID&02e0#9&243dbe1c&0&e417d85a6799_c00000000#{4d1e55b2-f16f-11cf-88cb-001111000030}");
        CHECK(AddressIn(path) == QStringLiteral("E417D85A6799") && IsBluetooth(path));
        CHECK(AddressIn(QStringLiteral(
                  "\\\\?\\HID#{00001812-0000-1000-8000-00805f9b34fb}_Dev_VID&02045e_PID&0b13_REV&0509_0c3526235a50&Col01#a&1&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}")) ==
              QStringLiteral("0C3526235A50"));
        // No address: XInput's name, a USB pad, the classic HID device's own id (its parent has it).
        CHECK(AddressIn(QStringLiteral("XInput#0")).isEmpty());
        CHECK(AddressIn(QStringLiteral("\\\\?\\HID#VID_045E&PID_028E&IG_00#7&2f0e3c45&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}")).isEmpty());
        CHECK(!IsBluetooth(QStringLiteral("USB\\VID_045E&PID_028E\\0001")));
        CHECK(AddressIn(QStringLiteral("HID\\{00001124-0000-1000-8000-00805F9B34FB}_VID&0002045E_PID&02E0\\A&1B2C3D4E&0&0000")).isEmpty());
        uint16_t vendor = 0, product = 0;
        CHECK(VendorProductIn(hid_child, vendor, product) && vendor == 0x045E && product == 0x02E0);
        CHECK(VendorProductIn(ble, vendor, product) && vendor == 0x045E && product == 0x0B13);
        CHECK(VendorProductIn(QStringLiteral("USB\\VID_2DC8&PID_6006\\1"), vendor, product) && vendor == 0x2DC8 && product == 0x6006);
        CHECK(!VendorProductIn(QStringLiteral("XInput#0"), vendor, product));
        CHECK(InstanceIdOfPath(path) ==
              QStringLiteral("HID\\{00001124-0000-1000-8000-00805f9b34fb}_VID&0002045e_PID&02e0\\9&243dbe1c&0&e417d85a6799_c00000000"));
        CHECK(InstanceIdOfPath(QStringLiteral("XInput#0")) == QStringLiteral("XInput#0"));
#if !defined(_WIN32)
        CHECK(Find(path, 0x045E, 0x02E0).address.isEmpty()); // only Windows looks
#endif
    }

    // The menu text sizes: small text grows, never past what is large enough, and headings stay.
    {
        CHECK(Home::MenuText::Px(11) == 11 && Home::MenuText::Px(30) == 30);
        Home::MenuText::chosen = 2;
        CHECK(std::fabs(Home::MenuText::Px(10) - 13) < 1e-9);
        CHECK(Home::MenuText::Px(18) == Home::MenuText::Enough && Home::MenuText::Px(20) == 20 && Home::MenuText::Px(30) == 30);
        Home::MenuText::chosen = 0;
    }

    // The goal soroban's numbers (goal_abacus.h).
    {
        using namespace GoalAbacus;
        CHECK((Digits(Daily, 12500) == std::array<int, 3>{1, 2, 5}));
        CHECK((Digits(Daily, 0) == std::array<int, 3>{0, 0, 0}));
        CHECK((Digits(Daily, 50000) == std::array<int, 3>{5, 0, 0}));
        CHECK((Digits(Yearly, 5000000) == std::array<int, 3>{0, 5, 0}));
        CHECK((Digits(Yearly, 30000000) == std::array<int, 3>{3, 0, 0}));
        CHECK((Digits(Yearly, 12300000) == std::array<int, 3>{1, 2, 3}));
        CHECK(Place(Daily, 0) == 10000 && Place(Daily, 1) == 1000 && Place(Daily, 2) == 500);
        CHECK(Place(Yearly, 0) == 10000000 && Place(Yearly, 1) == 1000000 && Place(Yearly, 2) == 100000);
        CHECK(Stepped(Daily, 12500, 2, 1) == 13000); // the half carries into the ones
        CHECK(Stepped(Daily, 9000, 1, 1) == 10000);  // and the ones into the tens
        CHECK(Stepped(Daily, 0, 1, -1) == 0);        // off is the lowest
        CHECK(Stepped(Daily, 48000, 0, 1) == 50000); // and the most the highest
        CHECK(Stepped(Yearly, 29900000, 2, 1) == 30000000);
        CHECK(Stepped(Yearly, 30000000, 2, 1) == 30000000);
        CHECK(WithDigit(Daily, 12500, 1, 7) == 17500);
        CHECK(WithDigit(Daily, 12500, 2, 0) == 12000);
        CHECK(WithDigit(Daily, 42500, 0, 5) == 50000); // 52,500 is past the most
        CHECK(WithDigit(Yearly, 5000000, 0, 9) == 30000000); // the first rod has three beads
        CHECK(WithDigit(Yearly, 5000000, 2, 4) == 5400000);
        CHECK(Snap(Daily, 12740) == 12500 && Snap(Daily, 12750) == 13000 && Snap(Daily, 99999) == 50000);
        CHECK(Round(Daily, 12500, 1) == 15000 && Round(Daily, 12500, -1) == 10000);
        CHECK(Round(Daily, 50000, 1) == 50000 && Round(Daily, 0, -1) == 0);
        CHECK(Round(Yearly, 5000000, 1) == 8000000 && Round(Yearly, 5000000, -1) == 3000000);
        // Every goal the beads can show comes back from its own digits.
        for (int goal = 0; goal <= Daily.most; goal += Daily.step) {
            const auto d = Digits(Daily, goal);
            CHECK(WithDigit(Daily, WithDigit(Daily, WithDigit(Daily, 0, 0, d[0]), 1, d[1]), 2, d[2]) == goal);
        }
        for (int goal = 0; goal <= Yearly.most; goal += Yearly.step) {
            const auto d = Digits(Yearly, goal);
            CHECK(WithDigit(Yearly, WithDigit(Yearly, WithDigit(Yearly, 0, 0, d[0]), 1, d[1]), 2, d[2]) == goal);
        }
    }

    {
        // The public box art collections (art_fetch.cpp, CollectionCovers): their addresses by a
        // game's ID only, never by a guess; a 3DS file's product code; GameTDB's eShop card.
        using namespace Home::Art;
        CHECK(CollectionCovers(QStringLiteral("PlayStation 2"), QStringLiteral("SLPM-66302"), {}, {}, {}) ==
              QStringList{QStringLiteral("https://raw.githubusercontent.com/xlenore/ps2-covers/main/covers/default/SLPM-66302.jpg")});
        CHECK(CollectionCovers(QStringLiteral("PlayStation"), QStringLiteral("SLPS-01645"), {}, {}, {}).value(0) ==
              QStringLiteral("https://raw.githubusercontent.com/xlenore/psx-covers/main/covers/default/SLPS-01645.jpg"));
        CHECK(CollectionCovers(QStringLiteral("PlayStation"), QStringLiteral("../SLPS-01645"), {}, {}, {}).isEmpty());
        const QStringList ds = CollectionCovers(QStringLiteral("Nintendo DS"), QStringLiteral("BSKJ"), {}, {}, {});
        CHECK(ds.value(0) == QStringLiteral("https://art.gametdb.com/ds/coverHQ/JA/BSKJ.jpg"));
        CHECK(ds.value(1) == QStringLiteral("https://art.gametdb.com/ds/coverM/JA/BSKJ.jpg"));
        CHECK(CollectionCovers(QStringLiteral("Nintendo DS"), QStringLiteral("AAAE"), {}, {}, {}).value(0).contains(QStringLiteral("/US/AAAE.jpg")));
        CHECK(CollectionCovers(QStringLiteral("Nintendo Switch"), QStringLiteral("0100F160092D2000"), {}, {}, {}).isEmpty());
        CHECK(CollectionCovers(QStringLiteral("Nintendo Switch"), QStringLiteral("0100F160092D2000"), {}, QStringLiteral("AMNPA"), {}).value(0) ==
              QStringLiteral("https://art.gametdb.com/switch/coverHQ/JA/AMNPA.jpg"));
        CHECK(CollectionCovers(QStringLiteral("Nintendo Switch"), QStringLiteral("x"), {}, QStringLiteral("../../a"), {}).isEmpty());
        // A PSP disc's name in libretro's thumbnails, from its serial (shared/art/catalogues.json).
        CHECK(CollectionCovers(QStringLiteral("PlayStation Portable"), QStringLiteral("ULJM05821"), {}, {}, {}).value(0) ==
              QStringLiteral("https://raw.githubusercontent.com/libretro-thumbnails/Sony_-_PlayStation_Portable/master/Named_Boxarts/"
                             "Chaos%3BHead%20Love%20Chu-Chu%21%20%28Japan%29.png"));
        // Without a Japanese picture, another region's; a game on two discs by the serial they share.
        CHECK(CollectionCovers(QStringLiteral("PlayStation Portable"), QStringLiteral("ULJM05170"), {}, {}, {}).value(0).endsWith(
            QStringLiteral("/Legend%20of%20Heroes%2C%20The%20-%20Trails%20in%20the%20Sky%20%28USA%29.png")));
        CHECK(!CollectionCovers(QStringLiteral("PlayStation Portable"), QStringLiteral("ULJM05278"), {}, {}, {}).isEmpty());
        CHECK(CollectionCovers(QStringLiteral("Dreamcast"), QStringLiteral("T35401M"), QStringLiteral("/games/July.chd"), {}, {}) ==
              (QStringList{QStringLiteral("https://raw.githubusercontent.com/libretro-thumbnails/Sega_-_Dreamcast/master/Named_Boxarts/July%20%28Japan%29.png"),
                           QStringLiteral("https://raw.githubusercontent.com/libretro-thumbnails/Sega_-_Dreamcast/master/Named_Boxarts/July.png")}));
        // A 3DS game: its name's GameTDB ID where the file says nothing.
        CHECK(CollectionCovers(QStringLiteral("Nintendo 3DS"), QStringLiteral("0004000000088A00"), {}, {}, {QStringLiteral("Shin Megami Tensei IV")})
                  .value(0) == QStringLiteral("https://art.gametdb.com/3ds/coverHQ/JA/AMXJ.jpg"));
        // A 3DS game by its title ID alone (a file the code cannot be read from, a short name):
        // its GameTDB ID from the eShop's lists.
        CHECK(CollectionCovers(QStringLiteral("Nintendo 3DS"), QStringLiteral("0004000000033400"), QStringLiteral("/games/Ocarina of Time 3D.z3ds"), {},
                               {QStringLiteral("Ocarina of Time 3D")})
                  .contains(QStringLiteral("https://art.gametdb.com/3ds/coverM/JA/AQEJ.jpg")));

        // A cartridge's file (NCSD, its first partition one 0x200 unit in) and a CIA's (its first
        // content after the header, at 0x2040), each with its product code.
        QByteArray cartridge(0x400, '\0');
        cartridge.replace(0x100, 4, "NCSD");
        cartridge[0x120] = 1;
        cartridge.replace(0x200 + 0x100, 4, "NCCH");
        cartridge.replace(0x200 + 0x150, 10, "CTR-P-AVSJ");
        Write(folder.filePath(QStringLiteral("game.3ds")), cartridge);
        CHECK(ProductCode3ds(folder.filePath(QStringLiteral("game.3ds"))) == QStringLiteral("AVSJ"));
        QByteArray cia(0x2040 + 0x200, '\0');
        cia[0] = 0x20;
        cia[1] = 0x20;
        cia.replace(0x2040 + 0x100, 4, "NCCH");
        cia.replace(0x2040 + 0x150, 10, "CTR-N-JB7J");
        Write(folder.filePath(QStringLiteral("game.cia")), cia);
        CHECK(ProductCode3ds(folder.filePath(QStringLiteral("game.cia"))) == QStringLiteral("JB7J"));
        CHECK(ProductCode3ds(folder.filePath(QStringLiteral("apps/broken.json"))).isEmpty());
        CHECK(ProductCode3ds(QString()).isEmpty());
        CHECK(CollectionCovers(QStringLiteral("Nintendo 3DS"), QStringLiteral("0004000000078B00"), folder.filePath(QStringLiteral("game.3ds")), {}, {})
                  .value(0) == QStringLiteral("https://art.gametdb.com/3ds/coverHQ/JA/AVSJ.jpg"));

        QImage card(120, 200, QImage::Format_RGB32);
        card.fill(QColor(230, 0, 18));
        CHECK(EshopCard(card));
        card.fill(Qt::white);
        CHECK(!EshopCard(card));
    }

    {
        // The other Furoshikis' reading from the save sync service, into the statistics folder.
        QTemporaryDir folder;
        const QByteArray answer = R"({"devices": [
            {"id": "aaaa1111bbbb2222", "app": "reader-home", "device": "JT", "platform": "windows", "sent": 5,
             "games": {"G1": "Game one"}, "days": [{"day": "2026-11-30", "game": "G1", "chars": 100, "active_ms": 60000, "lines": 4}]},
            {"id": "cccc3333dddd4444", "app": "furoshi-reader", "device": "Fold", "platform": "android", "sent": 6,
             "games": {"G2": "Game two"}, "days": [{"day": "2026-11-29", "game": "G2", "chars": 40, "active_ms": 1000}]},
            {"id": "eeee5555ffff6666", "app": "ppsspp-reader", "device": "Thor", "days": [{"day": "2026-11-29", "game": "G3", "chars": 9}]},
            {"id": "1111222233334444", "app": "reader-home", "device": "steamdeck", "days": [{"day": "2026-11-30", "game": "G1", "chars": 7}]},
            {"id": "../escape", "app": "reader-home", "days": []}
        ]})";
        CHECK(Home::SharedStats::TakeFromService(folder.path(), answer, QStringLiteral("1111222233334444")) == 2);
        CHECK(QFile::exists(folder.filePath(QStringLiteral("service-aaaa1111bbbb2222.json"))));
        CHECK(QFile::exists(folder.filePath(QStringLiteral("service-cccc3333dddd4444.json"))));
        CHECK(QDir(folder.path()).entryList({QStringLiteral("*.json")}, QDir::Files).size() == 2);
        // Nothing changed: nothing written.
        CHECK(Home::SharedStats::TakeFromService(folder.path(), answer, QStringLiteral("1111222233334444")) == 0);
        Home::Library library;
        CHECK(Home::SharedStats::AddOthers(library, folder.path()) == 2);
        CHECK(library.chars == 140);
        CHECK(library.days.size() == 2);

        // Each device once: a synced folder brings back this device's own service file, a
        // conflict copy, and the JT's own file beside its service file.
        QFile::copy(folder.filePath(QStringLiteral("service-cccc3333dddd4444.json")),
                    folder.filePath(QStringLiteral("service-cccc3333dddd4444.sync-conflict-20261130-1.json")));
        Write(folder.filePath(QStringLiteral("service-1111222233334444.json")),
              R"({"format": "furoshiki.stats", "version": 1, "device": "service-1111222233334444", "install": "1111222233334444",
                 "days": [{"day": "2026-11-30", "game": "G1", "chars": 7}]})");
        Write(folder.filePath(QStringLiteral("jt-device.json")),
              R"({"format": "furoshiki.stats", "version": 1, "device": "jt-device", "install": "aaaa1111bbbb2222",
                 "days": [{"day": "2026-11-30", "game": "G1", "chars": 100, "active_ms": 60000}]})");
        Home::SharedStats::SetOwnInstall(QStringLiteral("1111222233334444"));
        Home::Library once;
        CHECK(Home::SharedStats::AddOthers(once, folder.path()) == 2);
        CHECK(once.chars == 140);
    }

    {
        // Share log (what it hides and shortens is tested in shared/logs/tests).
        CHECK(Home::LogReport::HideHome(QStringLiteral("C:\\Users\\Mei\\AppData and C:/Users/Mei/Games"), QStringLiteral("C:/Users/Mei")) ==
              QStringLiteral("~\\AppData and ~/Games"));
        CHECK(Home::LogReport::HideHome(QStringLiteral("/srv/games"), QStringLiteral("/")) == QStringLiteral("/srv/games"));
        // The displays: the window's is marked where there are several, and a display's own
        // resolution is said only where another one is in use.
        CHECK(Home::LogReport::DisplayLines({{QSize(2560, 1440), QSize(2560, 1440), 1.5, 164.96, true}}) ==
              QStringLiteral("Display 1: 2560x1440 at 150%, 165 Hz\n"));
        CHECK(Home::LogReport::DisplayLines({{QSize(1920, 1080), QSize(3840, 2160), 1, 60, true}, {QSize(1280, 800), {}, 1.25, 0, false}}) ==
              QStringLiteral("Display 1: 1920x1080 at 100%, 60 Hz, its own resolution is 3840x2160, with the window\n"
                             "Display 2: 1280x800 at 125%\n"));
    }

    {
        // The settings as one file. Every place has a secret of each kind; none may be in the file.
        using namespace Home::SettingsFile;
        QTemporaryDir from, to;
        const auto places = [](const QTemporaryDir& folder, QSettings& program) {
            return Places{&program, folder.filePath(QStringLiteral("own.ini")), folder.filePath(QStringLiteral("shared.ini")),
                          folder.filePath(QStringLiteral("play.json")), folder.filePath(QStringLiteral("shared.json")),
                          [](const QString& key) { return key == QStringLiteral("reader_menu_button"); }};
        };
        QSettings program(from.filePath(QStringLiteral("program.ini")), QSettings::IniFormat);
        const Places here = places(from, program);
        const QStringList hidden{QStringLiteral("hiddenvalue1"), QStringLiteral("hiddenvalue2"), QStringLiteral("hiddenvalue3"),
                                 QStringLiteral("hiddenvalue4"), QStringLiteral("hiddenvalue5"), QStringLiteral("hiddenvalue6"),
                                 QStringLiteral("hiddenvalue7"), QStringLiteral("hiddenvalue8"), QStringLiteral("hiddenvalue9")};
        for (const char* key : {"art/ss_user", "art/ss_password", "art/ss_dev_id", "art/ss_dev_password", "tracker/url", "services/ocr",
                                "savesync/token", "look/api_key", "library/found_folders", "dictionaries/last_folder"}) {
            program.setValue(QString::fromLatin1(key), hidden[0]);
        }
        program.setValue(QStringLiteral("look/theme"), QStringLiteral("kon"));
        program.setValue(QStringLiteral("shelf/show_stats"), true);
        program.setValue(QStringLiteral("shelf/layout"), 3);
        program.setValue(QStringLiteral("look/icon"), QStringLiteral("/home/mei/hiddenvalue2.png"));
        program.setValue(QStringLiteral("shelf/theme"), QStringLiteral("has knownsecret in it"));
        program.sync();
        {
            QSettings own(here.reader, QSettings::IniFormat), shared(here.reader_shared, QSettings::IniFormat);
            own.setValue(QStringLiteral("reader_menu_button"), 7);
            own.setValue(QStringLiteral("reader_stats_install"), hidden[2]);
            for (const char* key : {"reader_ankiconnect_key", "reader_ankiconnect_url", "reader_savesync_code", "reader_savesync_server",
                                    "reader_savesync_device", "reader_explain_command", "reader_word_audio_sources", "reader_word_audio_local"}) {
                shared.setValue(QString::fromLatin1(key), hidden[3]);
            }
            shared.setValue(QStringLiteral("reader_anki_deck"), QStringLiteral("採掘"));
            shared.setValue(QStringLiteral("reader_anki_address_field"), QStringLiteral("MiscInfo"));
            shared.setValue(QStringLiteral("reader_popup_scale"), 1.25);
        }
        Write(here.play, R"({"format": 1, "old_apps_read": true, "folders": {"ps1": ["/srv/hiddenvalue5"]},
            "all": {"sound.volume": "80", "achievements.user": "hiddenvalue6", "achievements.token": "hiddenvalue7", "saves.folder": "D:\\hiddenvalue8"},
            "consoles": {"ps1": {"picture.resolution": "3"}}, "games": {"ps1": {"SLPS-01645": {"ps1.true_color": "1"}}}})");
        Write(here.shared, R"({"steam": {"sensitivity": 0.7, "haptics": false, "name": "hiddenvalue9"}, "token": "hiddenvalue9"})");

        const QJsonObject file = Read(here, {"knownsecret"});
        const QByteArray text = Text(file);
        for (const QString& value : hidden) {
            CHECK(!text.contains(value.toUtf8()));
        }
        CHECK(!text.contains("knownsecret"));
        QString error;
        CHECK(Parse(text, error) == file);
        CHECK(file.value(QStringLiteral("reading")).toObject().value(QStringLiteral("reader_anki_address_field")).toString() == QStringLiteral("MiscInfo"));

        // Put in place on another computer: its own secrets and folders stay, and a setting that the
        // file does not have goes back to its default. Twice is the same as once.
        QSettings other(to.filePath(QStringLiteral("program.ini")), QSettings::IniFormat);
        const Places there = places(to, other);
        other.setValue(QStringLiteral("art/ss_password"), QStringLiteral("theirs"));
        other.setValue(QStringLiteral("look/motion"), false);
        other.sync();
        {
            QSettings shared(there.reader_shared, QSettings::IniFormat);
            shared.setValue(QStringLiteral("reader_ankiconnect_key"), QStringLiteral("theirs"));
            shared.setValue(QStringLiteral("reader_popup_theme"), QStringLiteral("kon"));
        }
        Write(there.play, R"({"format": 1, "folders": {"ps2": ["/games"]}, "all": {"achievements.token": "theirs", "sound.mute": "1"},
            "consoles": {"psp": {"picture.resolution": "2"}}})");
        for (int n = 0; n < 2; ++n) {
            CHECK(Apply(file, there));
            CHECK(other.value(QStringLiteral("look/theme")).toString() == QStringLiteral("kon"));
            CHECK(other.value(QStringLiteral("shelf/show_stats")).toBool());
            CHECK(other.value(QStringLiteral("shelf/layout")).toInt() == 3);
            CHECK(!other.contains(QStringLiteral("look/motion")));
            CHECK(other.value(QStringLiteral("art/ss_password")).toString() == QStringLiteral("theirs"));
            const QSettings own(there.reader, QSettings::IniFormat), shared(there.reader_shared, QSettings::IniFormat);
            CHECK(own.value(QStringLiteral("reader_menu_button")).toInt() == 7);
            CHECK(!shared.contains(QStringLiteral("reader_menu_button")));
            CHECK(shared.value(QStringLiteral("reader_anki_deck")).toString() == QStringLiteral("採掘"));
            CHECK(shared.value(QStringLiteral("reader_popup_scale")).toDouble() == 1.25);
            CHECK(shared.value(QStringLiteral("reader_ankiconnect_key")).toString() == QStringLiteral("theirs"));
            CHECK(!shared.contains(QStringLiteral("reader_popup_theme")));
            const Home::PlaySettings play(there.play);
            CHECK(play.Raw(QStringLiteral("sound.volume")) == QStringLiteral("80"));
            CHECK(play.Raw(QStringLiteral("sound.mute")).isEmpty());
            CHECK(play.Raw(QStringLiteral("achievements.token")) == QStringLiteral("theirs"));
            CHECK(play.Raw(QStringLiteral("picture.resolution"), QStringLiteral("ps1")) == QStringLiteral("3"));
            CHECK(play.Raw(QStringLiteral("picture.resolution"), QStringLiteral("psp")).isEmpty());
            CHECK(play.Raw(QStringLiteral("ps1.true_color"), QStringLiteral("ps1"), QStringLiteral("SLPS-01645")) == QStringLiteral("1"));
            CHECK(play.Folders(QStringLiteral("ps2")) == QStringList{QStringLiteral("/games")});
        }
        CHECK(Read(there, {}) == file);

        // A file made by somebody else cannot set what an exported one never has.
        const QJsonObject foreign = Parse(R"({"furoshiki_settings": 1, "program": {"tracker/url": "http://x", "look/theme": "kon"},
            "reading": {"reader_explain_command": "rm"}, "play": {"folders": {"all": ["/"]}, "all": {"saves.folder": "/tmp/x"}}})", error);
        CHECK(foreign.value(QStringLiteral("program")).toObject().size() == 1);
        CHECK(foreign.value(QStringLiteral("reading")).toObject().isEmpty());
        CHECK(foreign.value(QStringLiteral("play")).toObject().isEmpty());
        CHECK(Parse(R"({"format": 1})", error).isEmpty() && !error.isEmpty());
        CHECK(Parse(R"({"furoshiki_settings": 2})", error).isEmpty() && error.contains(QStringLiteral("newer")));

        // A damaged settings.json stops it before anything is written.
        Write(there.play, "{ damaged");
        other.setValue(QStringLiteral("look/theme"), QStringLiteral("other"));
        CHECK(!Apply(file, there));
        CHECK(other.value(QStringLiteral("look/theme")).toString() == QStringLiteral("other"));

        // The settings before an import are kept, each time under a name of its own.
        const QString first = LeaveForNextStart(to.path(), file, foreign), second = LeaveForNextStart(to.path(), file, foreign);
        CHECK(!first.isEmpty() && !second.isEmpty() && first != second);
        CHECK(QFileInfo::exists(first) && QFileInfo::exists(Waiting(to.path())));
    }

    {
        // The dictionaries' setup as a file: written by title in the lookup order, read back against
        // another device's dictionaries (some missing, some the file does not name).
        const auto entry = [](qint64 id, const char* title, bool on) {
            Home::DictionaryEntry e;
            e.id = id;
            e.title = QString::fromUtf8(title);
            e.enabled = on;
            e.terms = 10;
            return e;
        };
        QList<Home::DictionaryEntry> here{entry(1, "Jitendex", true), entry(2, "明鏡国語辞典", true), entry(3, "Grammar", false),
                                          entry(4, "Names of a game", true)};
        here[1].kind_chosen = true;
        here[1].kind = QStringLiteral("word");
        here[1].fold = QStringLiteral("folded");
        here[1].category_chosen = true;
        here[1].category = QStringLiteral("monolingual");
        here[2].own_name = QStringLiteral("文法");
        here[2].own_css = QStringLiteral(".x{}");
        here[0].category_chosen = true; // chosen as no category
        here[3].names = true;
        const QByteArray file = Home::DictionarySetup::Write(here, QStringLiteral("2026-12-05T00:00:00Z"));
        const QJsonObject root = QJsonDocument::fromJson(file).object();
        const QJsonArray written = root.value(QStringLiteral("dictionaries")).toArray();
        CHECK(written.size() == 3); // the names dictionary left out
        CHECK(written[0].toObject().value(QStringLiteral("category")).toString() == QStringLiteral("none"));
        CHECK(!written[0].toObject().contains(QStringLiteral("type")));
        CHECK(written[1].toObject().value(QStringLiteral("type")).toString() == QStringLiteral("word"));
        CHECK(written[2].toObject().value(QStringLiteral("enabled")).toBool(true) == false);

        // Another device: the order the other way, one more of its own after Grammar, Jitendex missing.
        QList<Home::DictionaryEntry> there{entry(20, "Grammar", true), entry(21, "Own one", true), entry(22, "明鏡国語辞典", false),
                                           entry(23, "Names of a game", true)};
        there[3].names = true;
        const Home::DictionarySetup::Plan plan = Home::DictionarySetup::Read(file, there);
        CHECK(plan.error.isEmpty());
        CHECK(plan.order == (QList<qint64>{22, 20, 21})); // the file's order, the own one after Grammar, names out
        CHECK(plan.missing == QStringList{QStringLiteral("Jitendex")});
        CHECK(plan.left == 1);
        CHECK(plan.settings.size() == 2);
        for (const auto& one : plan.settings) {
            if (one.id == 22) {
                CHECK(one.enabled && one.kind == QStringLiteral("word") && one.fold == QStringLiteral("folded") &&
                      one.category == QStringLiteral("monolingual") && one.name.isEmpty());
            } else {
                CHECK(!one.enabled && one.kind.isEmpty() && one.name == QStringLiteral("文法") && one.css == QStringLiteral(".x{}") &&
                      one.category.isEmpty());
            }
        }
        // A dictionary before every one the file names stays at the top.
        const Home::DictionarySetup::Plan first = Home::DictionarySetup::Read(file, {entry(30, "Own one", true), entry(31, "Grammar", true)});
        CHECK(first.order == (QList<qint64>{30, 31}));
        CHECK(!Home::DictionarySetup::Read("{}", there).error.isEmpty());
        CHECK(!Home::DictionarySetup::Read(file, {entry(40, "Other", true)}).error.isEmpty());
    }

    {
        // Jiten's badge: the band is the whole part of the difficulty, as Jiten's site names it.
        CHECK(Home::Jiten::BandName(0.4) == QStringLiteral("Beginner"));
        CHECK(Home::Jiten::BandName(1.99) == QStringLiteral("Easy"));
        CHECK(Home::Jiten::BandName(2.0) == QStringLiteral("Average"));
        CHECK(Home::Jiten::BandName(3.54) == QStringLiteral("Hard"));
        CHECK(Home::Jiten::BandName(4.2) == QStringLiteral("Expert"));
        CHECK(Home::Jiten::BandName(5.0) == QStringLiteral("Insane"));
        CHECK(Home::Jiten::BandName(7.0) == QStringLiteral("Insane"));
        CHECK(Home::Jiten::BadgeText(2.9) == QStringLiteral("Average 2.9"));
        CHECK(Home::Jiten::BadgeText(1.96) == QStringLiteral("Easy 2.0")); // as the site rounds it: 1.96 is Easy (2.0/5)
        CHECK(Home::Jiten::WordsText(1266355) == QStringLiteral("1,266,355 words"));
        CHECK(Home::Jiten::BandColour(1.2) != Home::Jiten::BandColour(3.2));
        // A record's figures count only with its deck; one looked for and not found says so.
        const auto of = [](const char* json) { return Home::Jiten::Of(QJsonDocument::fromJson(json).object()); };
#ifndef HOME_PUBLIC
        const Home::Jiten::Figures known = of(R"({"jiten": 283, "jiten_figures": {"difficulty": 2.9, "words": 281963}})");
        CHECK(known.Known() && known.difficulty == 2.9 && known.words == 281963 && !known.none);
        CHECK(!of(R"({"jiten_figures": {"difficulty": 2.9, "words": 281963}})").Known());
        CHECK(!of(R"({"jiten": 283})").Known());
        CHECK(of(R"({"jiten_none": "Not on Jiten"})").none);
        CHECK(!of(R"({})").none && !of(R"({})").Known());
        // Every title record of a game: a deck chosen and its figures fetched, or why there is none.
        const QDir records(QStringLiteral(HOME_SOURCE_DIR "/../titles"));
        int with_figures = 0, games = 0;
        for (const QString& file : records.entryList({QStringLiteral("*.json")}, QDir::Files)) {
            QFile data(records.filePath(file));
            CHECK(data.open(QIODevice::ReadOnly));
            const QJsonObject record = QJsonDocument::fromJson(data.readAll()).object();
            const Home::Jiten::Figures figures = Home::Jiten::Of(record);
            const bool deck = record.value(QStringLiteral("jiten")).toInteger() != 0;
            if (deck && !figures.Known()) {
                std::printf("FAILED %s: a Jiten deck without its figures (tools/titles.py jiten fetch)\n", qPrintable(file));
                ++failures;
            }
            if (figures.Known() && (figures.difficulty > 5 || figures.words < 1000)) {
                std::printf("FAILED %s: Jiten figures that cannot be right\n", qPrintable(file));
                ++failures;
            }
            if (!record.value(QStringLiteral("ids")).toArray().isEmpty()) {
                ++games;
                if (!deck && !figures.none) {
                    std::printf("FAILED %s: not looked up on Jiten (tools/titles.py jiten find)\n", qPrintable(file));
                    ++failures;
                }
            }
            with_figures += figures.Known() ? 1 : 0;
        }
        CHECK(games > 50 && with_figures > 50);
#else
        // Public builds omit Jiten figures altogether.
        CHECK(!of(R"({"jiten": 283, "jiten_figures": {"difficulty": 2.9, "words": 281963}})").Known());
        CHECK(!of(R"({"jiten_none": "Not on Jiten"})").none);
#endif
    }

#ifndef _WIN32
    {
        // A PC title started from the library (pc_launch.h), on Linux through Proton. Nothing is
        // run: the plan is only looked at.
        QTemporaryDir pc;
        const QString home = pc.filePath(QStringLiteral("home"));
        const QString shared = pc.filePath(QStringLiteral("shared"));
        QDir().mkpath(home + QStringLiteral("/Games/Rance/Data"));
        Write(home + QStringLiteral("/Games/Rance/Rance01.exe"), "MZ");
        QDir().mkpath(home + QStringLiteral("/Games/Big/pfx/drive_c"));
        Write(home + QStringLiteral("/Games/Big/pfx/drive_c/Other.exe"), "MZ");
        CHECK(Home::PcLaunch::LocalPath(QStringLiteral("Z:\\home\\a\\b.exe")) == QStringLiteral("/home/a/b.exe"));
        CHECK(Home::PcLaunch::LocalPath(QStringLiteral("C:\\b.exe")) == QStringLiteral("C:\\b.exe"));
        const QStringList folders = Home::PcLaunch::UsualFolders(home);
        CHECK(folders.first() == home + QStringLiteral("/Games"));
        // Found by name in any case, a known path first, never inside a Wine prefix.
        const QString found = Home::PcLaunch::FindProgram(QStringLiteral("rance01.EXE"), {}, folders);
        CHECK(found == home + QStringLiteral("/Games/Rance/Rance01.exe"));
        CHECK(Home::PcLaunch::FindProgram(QStringLiteral("Other.exe"), {}, folders).isEmpty());
        CHECK(Home::PcLaunch::FindProgram(QStringLiteral("x.exe"), found, folders) == found);
        CHECK(Home::PcLaunch::FindProgram(QStringLiteral("rance01.exe"), {}, folders, 0).isEmpty());
        // The running program's file from what Wine has mapped.
        const QString proc = pc.filePath(QStringLiteral("proc"));
        QDir().mkpath(proc + QStringLiteral("/42"));
        Write(proc + QStringLiteral("/42/maps"),
              "7f00-7f10 r--p 00000000 00:00 0\n"
              "00400000-00401000 r--p 00000000 08:01 1234 /usr/lib/wine/x86_64-windows/ntdll.dll\n"
              "00401000-00402000 r-xp 00000000 08:01 99 " + found.toUtf8() + "\n");
        CHECK(Home::PcLaunch::RunningFile(42, QStringLiteral("RANCE01.exe"), proc) == found);
        CHECK(Home::PcLaunch::RunningFile(42, QStringLiteral("none.exe"), proc).isEmpty());
        CHECK(Home::PcLaunch::RunningFile(43, QStringLiteral("Rance01.exe"), proc).isEmpty());
        // No Proton: no plan, and why.
        qunsetenv("FUROSHIKI_PROTON");
        QString error;
        QProcessEnvironment from;
        from.insert(QStringLiteral("HOME"), home);
        from.insert(QStringLiteral("LD_LIBRARY_PATH"), QStringLiteral("/opt/furoshiki/lib"));
        from.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("xcb"));
        from.insert(QStringLiteral("READER_OVERLAY_UNMANAGED"), QStringLiteral("1"));
        from.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
        from.insert(QStringLiteral("SteamAppId"), QStringLiteral("123"));
        CHECK(!Home::PcLaunch::PlanFor(found, shared, home, from, error) && error.contains(QStringLiteral("Proton")));
        // The newest Proton first: the shared folder's, then Steam's tools, by number.
        for (const QString& folder : {Home::PcLaunch::ProtonFolder(shared) + QStringLiteral("/GE-Proton9-2"),
                                      home + QStringLiteral("/.local/share/Steam/compatibilitytools.d/GE-Proton10-3"),
                                      home + QStringLiteral("/.local/share/Steam/compatibilitytools.d/GE-Proton11-16"),
                                      home + QStringLiteral("/.local/share/Steam/compatibilitytools.d/LegacyRuntime"),
                                      home + QStringLiteral("/.local/share/Steam/steamapps/common/Proton 9.0")}) {
            QDir().mkpath(folder);
            if (!folder.endsWith(QStringLiteral("LegacyRuntime"))) {
                Write(folder + QStringLiteral("/proton"), "#!/bin/sh\n");
            }
        }
        const QStringList protons = Home::PcLaunch::Protons(shared, home);
        CHECK(protons.size() == 4);
        CHECK(protons.value(0).endsWith(QStringLiteral("/proton/GE-Proton9-2/proton")));
        CHECK(protons.value(1).endsWith(QStringLiteral("GE-Proton11-16/proton")));
        CHECK(protons.value(2).endsWith(QStringLiteral("GE-Proton10-3/proton")));
        CHECK(protons.value(3).endsWith(QStringLiteral("Proton 9.0/proton")));
        const auto plan = Home::PcLaunch::PlanFor(found, shared, home, from, error);
        CHECK(plan.has_value());
        if (plan) {
            CHECK(plan->program == protons.first());
            CHECK(plan->arguments == QStringList({QStringLiteral("run"), found}));
            CHECK(plan->folder == home + QStringLiteral("/Games/Rance"));
            CHECK(plan->with == QStringLiteral("GE-Proton9-2"));
            const QProcessEnvironment& env = plan->environment;
            CHECK(!env.contains(QStringLiteral("LD_LIBRARY_PATH")) && !env.contains(QStringLiteral("QT_QPA_PLATFORM")) &&
                  !env.contains(QStringLiteral("READER_OVERLAY_UNMANAGED")) && !env.contains(QStringLiteral("LC_ALL")));
            CHECK(env.value(QStringLiteral("SteamAppId")) == QStringLiteral("123"));
            CHECK(env.value(QStringLiteral("LANG")) == QStringLiteral("ja_JP.UTF-8"));
            CHECK(env.value(QStringLiteral("STEAM_COMPAT_DATA_PATH")) == Home::PcLaunch::PrefixFolder(shared));
            CHECK(env.value(QStringLiteral("STEAM_COMPAT_CLIENT_INSTALL_PATH")) == home + QStringLiteral("/.local/share/Steam"));
            CHECK(QFileInfo(Home::PcLaunch::PrefixFolder(shared)).isDir());
        }
        CHECK(!Home::PcLaunch::PlanFor(home + QStringLiteral("/none.exe"), shared, home, from, error));
    }
#endif

    {
        // The tea check (tea_check.h): strongest in the upper left corner and gone at the far one;
        // still without motion; every tile shows its back for its share of a round, and a turn
        // starts and ends with the tile at its full width.
        using namespace Home;
        CHECK(Tea::Fade(0, 0) == 1 && Tea::Fade(1, 1) == 0 && Tea::Fade(0.2, 0.2) > Tea::Fade(0.4, 0.2));
        // The colours: individual flavours look up by key and stay fixed across time; "tea" cycles
        // through all six flavours in order, back to the first after the last, with no jump.
        const auto same = [](const Tea::Colour& a, const Tea::Colour& b) { return a.red == b.red && a.green == b.green && a.blue == b.blue; };
        CHECK(Tea::Flavours.size() == 6);
        for (const char* key : {"sencha", "genmaicha", "hojicha", "vermilion", "sakura", "indigo"}) {
            const Tea::Flavour* found = Tea::Find(key);
            CHECK(found != nullptr);
            Tea::Flavour resolved{};
            CHECK(Tea::Resolve(key, 123.0, &resolved));
            if (found) {
                CHECK(same(resolved.front, found->front) && same(resolved.back, found->back));
            }
        }
        Tea::Flavour unused{};
        CHECK(Tea::Find("dots") == nullptr && !Tea::Resolve("dots", 0, &unused) && !Tea::Resolve("off", 0, &unused));
        CHECK(same(Tea::Now(-1).front, Tea::Flavours[0].front) && same(Tea::Now(0).back, Tea::Flavours[0].back));
        for (std::size_t i = 0; i < Tea::Flavours.size(); ++i) {
            CHECK(same(Tea::Now(static_cast<double>(i) * Tea::Steep).front, Tea::Flavours[i].front));
            CHECK(same(Tea::Now(static_cast<double>(i) * Tea::Steep).back, Tea::Flavours[i].back));
        }
        CHECK(same(Tea::Now(static_cast<double>(Tea::Flavours.size()) * Tea::Steep).front, Tea::Flavours[0].front));
        CHECK(Tea::Resolve("tea", Tea::Steep, &unused) && same(unused.front, Tea::Flavours[1].front));
        for (int i = 1; i <= static_cast<int>(Tea::Flavours.size() * Tea::Steep * 2); ++i) { // half a second at a time
            const Tea::Colour a = Tea::Now((i - 1) / 2.0).front, b = Tea::Now(i / 2.0).front;
            CHECK(std::abs(a.red - b.red) <= 2 && std::abs(a.green - b.green) <= 2 && std::abs(a.blue - b.blue) <= 2);
        }
        CHECK(Tea::At(3, 5, -1).width == 1 && !Tea::At(3, 5, -1).back);
        CHECK(Tea::Behind(20, 0) < 0.5 && Tea::Behind(300, 0) == 1 && Tea::Behind(300, 1) < 0.5);
        int back = 0, jumps = 0;
        Tea::Face before = Tea::At(2, 4, 0);
        for (int i = 1; i <= 48000; ++i) { // one round, a millisecond at a time
            const Tea::Face now = Tea::At(2, 4, i / 1000.0);
            back += now.back ? 1 : 0;
            jumps += std::fabs(now.width - before.width) > 0.02 || (now.back != before.back && now.width > 0.05) ? 1 : 0;
            before = now;
        }
        CHECK(jumps == 0);
        CHECK(std::fabs(back / 48000.0 - Tea::Away) < 0.01);
        CHECK(Tea::Shown(Tea::Flavours[0].front, true, false).green == 0xad && Tea::Shown(Tea::Flavours[0].front, false, false).green == 121);
        CHECK(Tea::Shown(Tea::Flavours[0].back, true, true).green == 0xe3 && Tea::Shown(Tea::Flavours[0].back, false, true).green == 136);
    }
    {
        // The shelf's time step (shelf_time.h): a move takes the same time however long a frame
        // takes to draw. A glide of 85 ms (a change of tab) is run at three frame lengths.
        const auto length = [](double frame) { // seconds until the page is 98 parts in 100 there
            double at = 0, time = 0;
            bool moved = false;
            for (int i = 0; i < 1000 && at < 0.98; ++i) {
                const double dt = Home::ShelfTimeStep(frame, moved, frame * 1000);
                at += (1 - at) * (1 - std::exp(-dt / 0.085));
                time += frame;
                moved = true;
            }
            return time;
        };
        CHECK(length(1.0 / 60) > 0.25 && length(1.0 / 60) < 0.40);
        CHECK(length(0.045) < 0.45);
        CHECK(length(0.100) < 0.45); // slow frames still finish the glide promptly
        CHECK(length(0.300) <= 0.60); // two frames
        // After standing still: one frame on, as long as a frame takes here, whatever time passed.
        CHECK(std::fabs(Home::ShelfTimeStep(30.0, false, 6) - 1.0 / 60) < 1e-9);
        CHECK(std::fabs(Home::ShelfTimeStep(30.0, false, 60) - 0.060) < 1e-9);
        CHECK(std::fabs(Home::ShelfTimeStep(0.033, false, 6) - 0.033) < 1e-9);
        // In a move: the time that passed, a quarter of a second at most.
        CHECK(std::fabs(Home::ShelfTimeStep(0.120, true, 6) - 0.120) < 1e-9);
        CHECK(std::fabs(Home::ShelfTimeStep(5.0, true, 6) - 0.25) < 1e-9);
    }

    {
        // Dictionary update index parsing: HTML HTTP 200 is not a valid answer; numeric revisions work.
        const auto html = Home::DictionarySetup::ParseUpdateIndex(
            QByteArrayLiteral("<html><body>Sign in</body></html>"), QStringLiteral("1"), QStringLiteral("https://example.org/a.zip"));
        CHECK(!html.valid_json && !html.has_update);
        const auto numeric = Home::DictionarySetup::ParseUpdateIndex(
            QByteArrayLiteral(R"({"title":"Dict","revision":2,"downloadUrl":"https://example.org/new.zip"})"),
            QStringLiteral("1"), QStringLiteral("https://example.org/old.zip"));
        CHECK(numeric.valid_json && numeric.has_update && numeric.revision == QStringLiteral("2") &&
              numeric.download == QStringLiteral("https://example.org/new.zip"));
        const auto same = Home::DictionarySetup::ParseUpdateIndex(
            QByteArrayLiteral(R"({"title":"Dict","revision":2})"), QStringLiteral("2"), QStringLiteral("https://example.org/old.zip"));
        CHECK(same.valid_json && !same.has_update);
        const auto bad_url = Home::DictionarySetup::ParseUpdateIndex(
            QByteArrayLiteral(R"({"title":"Dict","revision":"3","downloadUrl":"file:///etc/passwd"})"),
            QStringLiteral("2"), QStringLiteral("https://example.org/old.zip"));
        CHECK(bad_url.valid_json && !bad_url.has_update);
        const auto no_rev = Home::DictionarySetup::ParseUpdateIndex(
            QByteArrayLiteral(R"({"error":"rate limited"})"),
            QStringLiteral("1"), QStringLiteral("https://example.org/old.zip"));
        CHECK(!no_rev.valid_json && !no_rev.has_update);
        // Update check summary wording matches Android and never says up to date when any failed.
        CHECK(Home::DictionarySetup::UpdateCheckSummary({}, 0) == QStringLiteral("All dictionaries are up to date"));
        CHECK(Home::DictionarySetup::UpdateCheckSummary({}, 1) == QStringLiteral("Couldn't check 1 dictionary for updates"));
        CHECK(Home::DictionarySetup::UpdateCheckSummary({}, 3) == QStringLiteral("Couldn't check 3 dictionaries for updates"));
        CHECK(Home::DictionarySetup::UpdateCheckSummary({QStringLiteral("Jitendex")}, 0) ==
              QStringLiteral("Update available for Jitendex"));
        CHECK(Home::DictionarySetup::UpdateCheckSummary({QStringLiteral("Jitendex")}, 1) ==
              QStringLiteral("Update available for Jitendex · Couldn't check 1 dictionary for updates"));
        CHECK(Home::DictionarySetup::UpdateCheckSummary(
                  {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("D")}, 2) ==
              QStringLiteral("Updates available for 4 dictionaries · Couldn't check 2 dictionaries for updates"));
        // Import summary reports when already-installed dictionaries learned update addresses.
        CHECK(Home::DictionarySetup::ImportSummary({0, 1, false, {}, {}, 0, 1, 1, 0, false}) ==
              QStringLiteral("1 already installed · 1 can now be checked for updates"));
        CHECK(Home::DictionarySetup::ImportSummary({1, 3, false, {}, QStringLiteral("New"), 10, 2, 2, 0, false}) ==
              QStringLiteral("Imported 1 dictionary · 2 already installed · 2 can now be checked for updates"));
        CHECK(Home::DictionarySetup::ImportSummary({0, 1, false, {}, {}, 0, 1, 0, 0, false}) ==
              QStringLiteral("1 already installed"));

        // Semantic revision comparison: older date/numeric revisions must not offer a downgrade.
        const auto check_rev = [](const char* current, const char* candidate) {
            const QByteArray body = QStringLiteral(R"({"title":"Dict","revision":"%1","downloadUrl":"https://example.org/d.zip"})")
                                        .arg(QString::fromUtf8(candidate))
                                        .toUtf8();
            return Home::DictionarySetup::ParseUpdateIndex(body, QString::fromUtf8(current), QStringLiteral("https://example.org/d.zip")).has_update;
        };
        CHECK(check_rev("2026-11-05", "2026-12-05"));
        CHECK(!check_rev("2026-12-05", "2026-11-05"));
        CHECK(check_rev("2026.11.01.0", "2026.12.01.0"));
        CHECK(!check_rev("2026.12.01.0", "2026.11.01.0"));
        CHECK(check_rev("1.2", "1.10"));
        CHECK(!check_rev("1.10", "1.2"));
        CHECK(check_rev("2", "10"));
        CHECK(!check_rev("10", "2"));
        CHECK(check_rev("v1.2", "v1.10"));
        CHECK(!check_rev("v1.10", "v1.2"));
        CHECK(check_rev("2026-12-05", "20261206"));
        CHECK(!check_rev("2026-12-05", "20250101"));
        CHECK(!check_rev("2026-12-05", "2026-12-05.0"));
        CHECK(check_rev("2026-12-05", "2026-12-05.1"));
        // Opaque revisions (e.g. git hashes) fall back to string inequality.
        CHECK(check_rev("abc1234", "def5678"));
        CHECK(check_rev("abc1234", "abc0123"));
        CHECK(!check_rev("abc1234", "abc1234"));
        // Desktop update preview lines list each dictionary with its old and new revisions.
        const QStringList preview = Home::DictionarySetup::UpdatePreviewLines({
            {QStringLiteral("Jitendex"), QStringLiteral("2026-11-05"), QStringLiteral("2026-12-05")},
            {QStringLiteral("KANJIDIC"), QString(), QStringLiteral("2026-12-01")},
        });
        CHECK(preview == QStringList({QStringLiteral("Jitendex: 2026-11-05 → 2026-12-05"),
                                      QStringLiteral("KANJIDIC: 2026-12-01")}));
    }

    {
        // The PSP scripts of a game on two discs that are one program built twice (D.C.I&II
        // P.S.P., Grisaia no Kajitsu): each pair is the same after the lines that name the disc.
        const QDir psp(QStringLiteral(HOME_SOURCE_DIR "/../ppsspp/assets/reader/profiles"));
        const auto body = [&psp](const char* name) {
            QFile file(psp.filePath(QString::fromLatin1(name)));
            if (!file.open(QIODevice::ReadOnly)) {
                return QByteArray();
            }
            const QByteArray all = file.readAll();
            const qsizetype at = all.indexOf("-- The two discs are one program");
            return at > 0 ? all.mid(at) : QByteArray();
        };
        CHECK(!body("ULJM05718.lua").isEmpty() && body("ULJM05718.lua") == body("ULJM05719.lua"));
        CHECK(!body("ULJM06232.lua").isEmpty() && body("ULJM06232.lua") == body("ULJM06233.lua"));
    }

    // The built-in OCR engine (ocr_local.h, ocr_engines.h): the list built in, and with
    // READER_OCR_ENGINE_DIR naming a folder with meikiocr, a game's picture read through the
    // client as a service's lines come, from the lower third, once it stands still.
    {
        namespace Lines = Home::Lines;
        const auto Q = [](const char8_t* text) { return QString::fromUtf8(reinterpret_cast<const char*>(text)); };
        const QList<Home::OcrEngines::Engine> engines = Home::OcrEngines::List();
        const Home::OcrEngines::Engine* meiki = Home::OcrEngines::Find(engines, Home::OcrEngines::MeikiOcr);
        CHECK(meiki != nullptr && meiki->files.size() == 4 && meiki->Size() > 50'000'000);
        for (const Home::OcrEngines::File& file : meiki ? meiki->files : QList<Home::OcrEngines::File>()) {
            CHECK(file.sha256.size() == 64 && file.url.startsWith(QStringLiteral("https://")));
        }
        // VOCR6 is an engine of its own: its spotter and reader from its release, and the same
        // ONNX Runtime as meikiocr's (copied from meikiocr's folder where that is downloaded).
        const Home::OcrEngines::Engine* vocr = Home::OcrEngines::Find(engines, Home::OcrEngines::Vocr);
        CHECK(vocr != nullptr && vocr->needs.isEmpty() && engines.first().id == Home::OcrEngines::MeikiOcr);
        for (const char* name : {"VOCR6.2_L_fast.onnx", "textspot8_exact.onnx"}) {
            CHECK(vocr != nullptr && std::any_of(vocr->files.begin(), vocr->files.end(), [name](const Home::OcrEngines::File& file) {
                      return file.name == QLatin1String(name) && file.sha256.size() == 64 &&
                             file.url.startsWith(QStringLiteral("https://github.com/bee-san/vita-vn-ocr/releases/"));
                  }));
        }
        CHECK(vocr != nullptr && meiki != nullptr && std::any_of(vocr->files.begin(), vocr->files.end(), [meiki](const Home::OcrEngines::File& file) {
                  return !file.member.isEmpty() && std::any_of(meiki->files.begin(), meiki->files.end(), [&](const Home::OcrEngines::File& same) {
                             return same.name == file.name && same.url == file.url && same.sha256 == file.sha256;
                         });
              }));
        // Never chosen: meikiocr, or VOCR6 where only VOCR6 is downloaded.
        CHECK(Home::OcrEngines::Chosen(Lines::BuiltInScreenAi) == Home::OcrEngines::ScreenAi);
        CHECK(Home::OcrEngines::Chosen(QString()) == (Home::OcrEngines::Installed(Home::OcrEngines::Vocr) && !Home::OcrEngines::Installed(Home::OcrEngines::MeikiOcr)
                                                          ? Home::OcrEngines::Vocr
                                                          : Home::OcrEngines::MeikiOcr));
        QString clip;
        for (QDir dir(QCoreApplication::applicationDirPath()); clip.isEmpty();) {
            if (QFileInfo::exists(dir.filePath(QStringLiteral("home/publish/media/lookup-remember11.gif")))) {
                clip = dir.filePath(QStringLiteral("home/publish/media/lookup-remember11.gif"));
            } else if (!dir.cdUp()) {
                break;
            }
        }
        if (!qEnvironmentVariableIsEmpty("READER_OCR_ENGINE_DIR") && !clip.isEmpty()) {
            CHECK(Home::OcrEngines::Installed(Home::OcrEngines::MeikiOcr) && Home::LocalOcr::Ready());
            const QImage frame(clip);
            Home::OcrClient client;
            Lines::OcrSettings settings;
            settings.where = Lines::OcrBuiltIn;
            settings.builtin_engine = Lines::BuiltInMeikiOcr;
            Home::LocalOcr::UseReader(settings.builtin_engine);
            client.Set(Lines::InUse(settings, QString()));
            CHECK(client.BuiltIn());
            QList<Home::OcrClient::Read> lines;
            bool chosen = false;
            QObject::connect(&client, &Home::OcrClient::Chosen, [&](bool ok, const QString&) { chosen = ok; });
            QObject::connect(&client, &Home::OcrClient::Line, [&](const Home::OcrClient::Read& read, const QList<qint64>&) { lines.append(read); });
            client.Choose(QStringLiteral("Remember11"), Lines::LowerThird);
            client.Follow();
            QElapsedTimer waited;
            waited.start();
            while (waited.elapsed() < 6000 && lines.isEmpty()) {
                client.Push(frame);
                QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
                QThread::msleep(100);
            }
            CHECK(chosen);
            CHECK(lines.size() == 1);
            if (!lines.isEmpty()) {
                std::printf("built-in OCR read %s in %lld ms\n", qPrintable(lines[0].text), static_cast<long long>(waited.elapsed()));
                CHECK(lines[0].text == Q(u8"私は視線をそらし、彼の肩越しへと目を向けた。"));
                CHECK(lines[0].boxes.size() == lines[0].text.toStdU32String().size());
                CHECK(!lines[0].boxes.isEmpty() && lines[0].boxes[0].top() > 0.6 && lines[0].boxes[0].left() < lines[0].boxes.last().left());
            }
            // The same picture again is no new line.
            for (int i = 0; i < 10; ++i) {
                client.Push(frame);
                QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
                QThread::msleep(100);
            }
            CHECK(lines.size() == 1);
            // An area read on request alone: its key reads it and not the dialogue, which stays read.
            {
                const QRectF upper(Lines::LowerThird.x(), Lines::LowerThird.y(), Lines::LowerThird.width() / 2, Lines::LowerThird.height());
                client.Choose(QStringLiteral("Remember11"), QRectF(0, 0, 0.2, 0.1), {{upper, true}});
                client.Push(frame);
                QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
                bool answered = false, found = false;
                client.ReadAsked([&](bool ok, const QString&) { answered = true, found = ok; });
                for (int i = 0; i < 100 && !answered; ++i) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
                    QThread::msleep(50);
                }
                CHECK(answered && found && lines.size() == 2 && lines.last().apart);
                CHECK(lines.last().text.startsWith(Q(u8"私は")) && lines.last().text.size() < lines[0].text.size());
                // Without one the key reads the areas that are read by themselves.
                client.Choose(QStringLiteral("Remember11"), Lines::LowerThird);
                answered = false;
                client.ReadAsked([&](bool ok, const QString&) { answered = true, found = ok; });
                for (int i = 0; i < 100 && !answered; ++i) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
                    QThread::msleep(50);
                }
                CHECK(answered && found && lines.size() == 3 && !lines.last().apart && lines.last().text == lines[0].text);
            }
            // The wizard's test read.
            QString tested;
            QObject::connect(&client, &Home::OcrClient::Tested, [&](bool ok, const QString& text) { tested = ok ? text : QStringLiteral("!") + text; });
            client.Test(Lines::LowerThird);
            for (int i = 0; i < 50 && tested.isEmpty(); ++i) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
                QThread::msleep(50);
            }
            CHECK(tested == Q(u8"私は視線をそらし、彼の肩越しへと目を向けた。"));

            // With VOCR6 chosen (READER_OCR_VOCR_DIR naming a folder with it), the same line read by it.
            if (!qEnvironmentVariableIsEmpty("READER_OCR_VOCR_DIR")) {
                CHECK(Home::OcrEngines::Installed(Home::OcrEngines::Vocr));
                settings.builtin_engine = Lines::BuiltInVocr;
                client.Set(Lines::InUse(settings, QString()));
                QString vocr_read;
                QObject::connect(&client, &Home::OcrClient::Tested, [&](bool ok, const QString& text) { vocr_read = ok ? text : QStringLiteral("!") + text; });
                client.Choose(QStringLiteral("Remember11"), Lines::LowerThird);
                client.Push(frame);
                QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
                client.Test(Lines::LowerThird);
                for (int i = 0; i < 60 && vocr_read.isEmpty(); ++i) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
                    QThread::msleep(50);
                }
                std::printf("built-in OCR with VOCR6 read %s\n", qPrintable(vocr_read));
                CHECK(vocr_read == Q(u8"私は視線をそらし、彼の肩越しへと目を向けた。"));
                Home::LocalOcr::UseReader(QString());
            }
        }
    }

    // When the Steam Controller is looked for (steam_pad.h).
    {
        Home::SteamLooks looks;
        for (int i = 0; i < Home::SteamLooks::Tries; ++i) {
            CHECK(looks.More() && looks.Take());
            looks.Took(false, true, false);
        }
        CHECK(!looks.More() && !looks.Take()); // none here: not looked for again
        looks.InFront();
        CHECK(!looks.Take()); // nor when the window comes to the front
        looks.Connected();
        CHECK(looks.More() && looks.Take());
        looks.Took(true, true, false);
        for (int i = 0; i < 10; ++i) {
            CHECK(looks.Take()); // found: looked for all the while
            looks.Took(false, true, true);
        }
        // Steam runs: looked again when the window comes to the front, and all the while where
        // a controller was found before.
        Home::SteamLooks refused;
        while (refused.Take()) {
            refused.Took(false, false, false);
        }
        refused.InFront();
        CHECK(refused.Take());
        refused.Took(false, false, true);
        CHECK(refused.More() && refused.Take());
    }

    // The mouse pointer hidden by a controller's button (pointer_hiding.h).
    {
        Home::PointerHiding pointer;
        pointer.Look(QPoint(5, 5), true);
        CHECK(!pointer.Hidden());
        pointer.Hide(QPoint(100, 100));
        CHECK(pointer.Hidden());
        pointer.Look(QPoint(104, 98), false); // a nudge of the desk
        CHECK(pointer.Hidden());
        pointer.Hide(QPoint(104, 98)); // another button: still measured from where it was hidden
        pointer.Look(QPoint(107, 100), false);
        CHECK(!pointer.Hidden());
        pointer.Hide(QPoint(107, 100));
        pointer.Look(QPoint(107, 100), true); // a click where it lies
        CHECK(!pointer.Hidden());
    }

    // The right button is the game's own in NScripter games alone (play_settings.h).
    CHECK(Home::RightButtonIsGames(QStringLiteral("nscripter")));
    CHECK(Home::RightButtonIsGames(QStringLiteral("siglus")));
    CHECK(!Home::RightButtonIsGames(QStringLiteral("system4")));
    CHECK(!Home::RightButtonIsGames(QStringLiteral("ps2")));

    // PC engine face-button mouse click (pc_face_click.h).
    {
        Home::PcFaceClick click;
        CHECK(!click.Active());
        CHECK(std::abs(click.X() - 0.5f) < 0.01f);
        CHECK(std::abs(click.Y() - 0.5f) < 0.01f);
        // Default position must not map to (0, 0) in libretro's signed pointer space so OpenBGI
        // updates its pointer position on the very first click.
        const int lr_x = static_cast<int>((click.X() * 2.0f - 1.0f) * 0x7FFF);
        const int lr_y = static_cast<int>((click.Y() * 2.0f - 1.0f) * 0x7FFF);
        CHECK(lr_x != 0 || lr_y != 0);

        // Quick tap: stays pressed for MinHoldMs so games polling once a frame do not miss it.
        const auto down = click.Update(true, 100);
        CHECK(down.has_value() && *down == Home::PcFaceClick::LeftPressed);
        CHECK(click.Active());
        CHECK(!click.Update(false, 120).has_value());
        CHECK(click.Active());
        CHECK(!click.Update(false, 179).has_value());
        CHECK(click.Active());
        const auto up = click.Update(false, 180);
        CHECK(up.has_value() && *up == 0u);
        CHECK(!click.Active());

        // Long hold: stays pressed while held, releases immediately once let go past MinHoldMs.
        CHECK(click.Update(true, 1000).value_or(0) == Home::PcFaceClick::LeftPressed);
        CHECK(!click.Update(true, 1500).has_value());
        CHECK(click.Active());
        const auto long_up = click.Update(false, 1600);
        CHECK(long_up.has_value() && *long_up == 0u);
        CHECK(!click.Active());

        // Mouse movement updates click position and keeps left pressed while a face click is active.
        CHECK(click.OnPointer(0.25f, 0.75f, 0) == 0u);
        CHECK(std::abs(click.X() - 0.25f) < 0.0001f);
        CHECK(std::abs(click.Y() - 0.75f) < 0.0001f);
        CHECK(click.Update(true, 2000).value_or(0) == Home::PcFaceClick::LeftPressed);
        CHECK(click.OnPointer(0.3f, 0.7f, 0) == Home::PcFaceClick::LeftPressed);
        // Real mouse button held too: ending face click leaves the real mouse button pressed.
        CHECK(click.OnPointer(0.3f, 0.7f, Home::PcFaceClick::LeftPressed) == Home::PcFaceClick::LeftPressed);
        const auto kept_real = click.Update(false, 2200);
        CHECK(kept_real.has_value() && *kept_real == Home::PcFaceClick::LeftPressed);
        CHECK(!click.Active());

        // Immediate release (e.g. menu opened while held) and Reset.
        CHECK(click.OnPointer(0.4f, 0.6f, 0) == 0u);
        CHECK(click.Update(true, 3000).value_or(0) == Home::PcFaceClick::LeftPressed);
        const auto forced = click.Release();
        CHECK(forced.has_value() && *forced == 0u);
        CHECK(!click.Active());
        CHECK(!click.Release().has_value());
        click.Reset();
        CHECK(std::abs(click.X() - Home::PcFaceClick::DefaultX) < 0.0001f);
        CHECK(std::abs(click.Y() - Home::PcFaceClick::DefaultY) < 0.0001f);
    }

    {
        // The silence of a gap: the whole of a short one, no more than the history of a long one,
        // and time goes on from its end in either case.
        constexpr unsigned long long Rate = 48000, Most = Rate * 90;
        unsigned long long pushed = 1000;
        CHECK(Home::FillGap(pushed, 1000 + Rate / 10, Most) == Rate / 10 && pushed == 1000 + Rate / 10);
        CHECK(Home::FillGap(pushed, 5, Most) == 0 && pushed == 1000 + Rate / 10);
        const unsigned long long due = pushed + Rate * 8 * 3600;
        CHECK(Home::FillGap(pushed, due, Most) == Most && pushed == due);
    }
    {
        // Started again: without what is done once, and with the process that is ending, of which
        // there is one however often this happens.
        const QStringList again = Home::Restart::Arguments(
            {QStringLiteral("--window"), QStringLiteral("--play"), QStringLiteral("game.iso"), QStringLiteral("--after"), QStringLiteral("12")}, 345);
        CHECK(again == QStringList({QStringLiteral("--window"), QStringLiteral("--after"), QStringLiteral("345")}));
        CHECK(Home::Restart::Arguments({QStringLiteral("furoshiki"), QStringLiteral("furoshiki://scene/0123456789abcdef")}, 7) ==
              Home::Restart::Arguments({QStringLiteral("furoshiki")}, 7));
        CHECK(Home::Restart::Arguments({}, 7) == QStringList({QStringLiteral("--after"), QStringLiteral("7")}));
    }
    {
        // A folder put in another's place, and the one before kept where that fails.
        QTemporaryDir place;
        const QString to = place.filePath(QStringLiteral("scripts")), from = place.filePath(QStringLiteral("work"));
        const auto make = [](const QString& at, const QByteArray& text) {
            QDir().mkpath(at);
            Write(at + QStringLiteral("/list.txt"), text);
        };
        const auto said = [&] {
            QFile file(to + QStringLiteral("/list.txt"));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        make(from, "one");
        CHECK(Home::Hooks::ReplaceFolder(from, to) && said() == "one");
        make(from, "two");
        CHECK(Home::Hooks::ReplaceFolder(from, to) && said() == "two" && !QFileInfo::exists(to + QStringLiteral(".old")));
        CHECK(!Home::Hooks::ReplaceFolder(from, to) && said() == "two"); // nothing came: the second step fails
        // Cut off between its two steps the last time: the old folder is the only copy.
        CHECK(QDir().rename(to, to + QStringLiteral(".old")));
        CHECK(!Home::Hooks::ReplaceFolder(from, to) && said() == "two");
    }
    {
        // What was played goes with a game whose file is another now.
        QTemporaryDir kept;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, kept.path());
        QCoreApplication::setOrganizationName(QStringLiteral("furoshiki-tests"));
        const QString before = QStringLiteral("/games/old.iso"), now = QStringLiteral("/games/new.chd");
        Home::AddPlayTime(before, 5000);
        Home::AddPlayTime(now, 700);
        Home::MovePlayed(before, now);
        CHECK(Home::PlayTime(now) == 5700 && Home::PlayTime(before) == 0);
        Home::MovePlayed(now, now);
        CHECK(Home::PlayTime(now) == 5700);
    }
#ifdef __linux__
    {
        // An engine's download: cancelled it says so, leaves no folder and no file open; a disk that
        // takes no more is a failure with its own words.
        QTemporaryDir home;
        const QByteArray was = qgetenv("READER_OCR_ENGINE_DIR");
        const QString folder = home.filePath(QStringLiteral("engine"));
        qputenv("READER_OCR_ENGINE_DIR", folder.toUtf8());
        QTcpServer server;
        CHECK(server.listen(QHostAddress::LocalHost, 0));
        constexpr int Size = 400000;
        bool whole = false;
        QObject::connect(&server, &QTcpServer::newConnection, [&] {
            QTcpSocket* socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, [&, socket] {
                socket->readAll();
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(Size) + "\r\n\r\n");
                socket->write(QByteArray(whole ? Size : Size / 4, 'x'));
            });
        });
        Home::OcrEngines::Engine engine;
        engine.id = QStringLiteral("meikiocr");
        engine.name = QStringLiteral("meikiocr");
        Home::OcrEngines::File file;
        file.name = QStringLiteral("model.bin");
        file.url = QStringLiteral("http://127.0.0.1:%1/model.bin").arg(server.serverPort());
        file.sha256 = QString::fromLatin1(QCryptographicHash::hash(QByteArray(Size, 'x'), QCryptographicHash::Sha256).toHex());
        file.size = Size;
        engine.files.append(file);
        const auto open_in = [](const QString& where) {
            int count = 0;
            for (const QString& one : QDir(QStringLiteral("/proc/self/fd")).entryList(QDir::Files | QDir::System)) {
                count += QFile::symLinkTarget(QStringLiteral("/proc/self/fd/") + one).startsWith(where) ? 1 : 0;
            }
            return count;
        };
        const auto wait = [](const std::function<bool()>& until) {
            QElapsedTimer timer;
            timer.start();
            while (!until() && timer.elapsed() < 5000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            return until();
        };
        CHECK(Home::OcrEngines::Folder(engine.id) == folder);
        {
            Home::OcrEngines::Download download(engine);
            int ended = 0;
            bool ok = true;
            QString why = QStringLiteral("nothing");
            QObject::connect(&download, &Home::OcrEngines::Download::Finished, [&](bool ok_, const QString& why_) {
                ++ended;
                ok = ok_;
                why = why_;
            });
            const auto begun = [&] { return QFileInfo(folder + QStringLiteral(".part/model.bin")).size() > 0; };
            download.Start();
            CHECK(wait(begun) && open_in(folder) == 1);
            download.Cancel();
            CHECK(ended == 1 && !ok && why.isEmpty() && open_in(folder) == 0 && !QFileInfo::exists(folder + QStringLiteral(".part")));
            // The program quits part way.
            auto quitting = std::make_unique<Home::OcrEngines::Download>(engine);
            quitting->Start();
            CHECK(wait(begun));
            quitting.reset();
            CHECK(open_in(folder) == 0 && !QFileInfo::exists(folder + QStringLiteral(".part")));
            // No room for all of it.
            whole = true;
            ended = 0;
            rlimit before{};
            getrlimit(RLIMIT_FSIZE, &before);
            const auto handler = std::signal(SIGXFSZ, SIG_IGN);
            const rlimit little{Size / 2, before.rlim_max};
            setrlimit(RLIMIT_FSIZE, &little);
            download.Start();
            CHECK(wait([&] { return ended > 0; }));
            setrlimit(RLIMIT_FSIZE, &before);
            std::signal(SIGXFSZ, handler);
            CHECK(!ok && why.contains(QStringLiteral("free space")) && !QFileInfo::exists(folder + QStringLiteral(".part")));
            ended = 0;
            download.Start();
            CHECK(wait([&] { return ended > 0; }) && ok && QFileInfo(folder + QStringLiteral("/model.bin")).size() == Size);
        }
        was.isNull() ? qunsetenv("READER_OCR_ENGINE_DIR") : qputenv("READER_OCR_ENGINE_DIR", was);
    }
#endif

    {
        // Edition launcher tabs: explicit "tabs" list, and fallback to "music" when "tabs" is omitted.
        const QJsonObject with_tabs{
            {QStringLiteral("name"), QStringLiteral("Furoshiki Home")},
            {QStringLiteral("music"),
             QJsonObject{{QStringLiteral("label"), QStringLiteral("KYOKU")},
                         {QStringLiteral("command"), QJsonArray{QStringLiteral("/bin/kyoku")}}}},
            {QStringLiteral("tabs"),
             QJsonArray{
                 QJsonObject{{QStringLiteral("label"), QStringLiteral("KYOKU")},
                             {QStringLiteral("button"), QStringLiteral("Open Kyoku")},
                             {QStringLiteral("command"), QJsonArray{QStringLiteral("/bin/kyoku")}}},
                 QJsonObject{{QStringLiteral("label"), QStringLiteral("STEAM")},
                             {QStringLiteral("button"), QStringLiteral("Open Steam Big Picture")},
                             {QStringLiteral("command"), QJsonArray{QStringLiteral("/bin/steam")}}},
             }},
        };
        const Home::Edition parsed = Home::ParseEdition(with_tabs);
        CHECK(parsed.present && parsed.tabs.size() == 2);
        CHECK(parsed.tabs[0].label == QStringLiteral("KYOKU") && parsed.tabs[0].button == QStringLiteral("Open Kyoku"));
        CHECK(parsed.tabs[1].label == QStringLiteral("STEAM") && parsed.tabs[1].button == QStringLiteral("Open Steam Big Picture"));
        CHECK((parsed.tabs[1].command == QStringList{QStringLiteral("/bin/steam")}));

        const QJsonObject music_only{
            {QStringLiteral("music"),
             QJsonObject{{QStringLiteral("label"), QStringLiteral("KYOKU")},
                         {QStringLiteral("command"), QJsonArray{QStringLiteral("/bin/kyoku")}}}},
        };
        const Home::Edition fallback = Home::ParseEdition(music_only);
        CHECK(fallback.tabs.size() == 1 && fallback.tabs[0].label == QStringLiteral("KYOKU"));
    }

    std::printf(failures == 0 ? "All tests passed\n" : "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
