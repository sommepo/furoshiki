// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The player's own lines with a word, over every game: made-up lines and a made-up dictionary.

#include <cstdio>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>
#include <quazip.h>
#include <quazipfile.h>
#include "reader/desktop/earlier_search.h"
#include "reader/lookup/earlier_lines.h"

using namespace ReaderApp;

namespace {
QString Q(const char16_t* text) {
    return QString::fromUtf16(text);
}

qint64 Add(ReaderDatabase& database, const QString& game, const QString& speaker, const QString& text, qint64 ts) {
    TextLine line;
    line.channel = ChannelDialogue();
    line.speaker = speaker;
    line.text = text;
    line.timestamp = ts;
    return database.InsertLine(game, line, {});
}

struct Words {
    QTemporaryDir folder;
    DictionaryDatabase db{QStringLiteral("engine:") + folder.filePath(QStringLiteral("dictionaries"))};
    DictionaryLookup lookup{db};

    Words() {
        const QString path = folder.filePath(QStringLiteral("words.zip"));
        QuaZip zip(path);
        REQUIRE(zip.open(QuaZip::mdCreate));
        const auto put = [&zip](const QString& name, const QString& text) {
            QuaZipFile file(&zip);
            REQUIRE(file.open(QIODevice::WriteOnly, QuaZipNewInfo(name)));
            file.write(text.toUtf8());
            file.close();
        };
        put(QStringLiteral("index.json"), QStringLiteral(R"({"title":"Words","revision":"1","format":3})"));
        QStringList terms;
        for (const auto& [expression, reading, rules] :
             {std::tuple{u"人", u"ひと", u""}, {u"大人", u"おとな", u""}, {u"食べる", u"たべる", u"v1"}, {u"知る", u"しる", u"v5"}, {u"事件", u"じけん", u""}}) {
            terms.append(QStringLiteral(R"(["%1","%2","","%3",1,["x"],1,""])").arg(Q(expression), Q(reading), Q(rules)));
        }
        put(QStringLiteral("term_bank_1.json"), u'[' + terms.join(u',') + u']');
        zip.close();
        REQUIRE(DictionaryImporter{db}.Import(path).ok);
    }
};

struct Found {
    QStringList lines;
    QList<EarlierLine> all;
};

Found Find(ReaderDatabase& database, DictionaryLookup& lookup, const char16_t* expression, const char16_t* reading, const QString& shown = {},
           const std::function<bool()>& stopped = {}) {
    Found out;
    FindEarlierLines(database, lookup, {Q(expression), Q(reading), shown, {}, stopped, [&out](const EarlierLine& line) {
                                            out.all.append(line);
                                            out.lines.append(line.title + u'|' + line.speaker + u'|' + line.before + u'[' + line.word + u']' + line.after);
                                        }});
    return out;
}
} // namespace

TEST_CASE("Earlier lines: every game's, newest first, with the word marked as it stood there", "[reader][earlier]") {
    Words words;
    ReaderDatabase database(QStringLiteral(":memory:"));
    database.SetGameTitle(QStringLiteral("ONE"), Q(u"一つ目の話"));
    Add(database, QStringLiteral("ONE"), Q(u"母"), Q(u"もう食べたの？"), 1000);
    Add(database, QStringLiteral("ONE"), {}, Q(u"大人の事件だ"), 2000);
    Add(database, QStringLiteral("TWO"), Q(u"兄"), Q(u"あの人を\n知らない"), 3000);
    Add(database, QStringLiteral("TWO"), {}, Q(u"食堂は人が多い"), 4000);
    Add(database, QStringLiteral("ONE"), Q(u"母"), Q(u"もう食べ\nたの？"), 5000);
    const qint64 last = Add(database, QStringLiteral("ONE"), Q(u"妹"), Q(u"たべない"), 6000);

    // Inflected, in kana, and the scene that was read twice only once. 食堂 is another word.
    const Found eat = Find(database, words.lookup, u"食べる", u"たべる");
    CHECK(eat.lines == QStringList{Q(u"一つ目の話|妹|[たべない]"), Q(u"一つ目の話|母|もう[食べた]の？")});
    REQUIRE(!eat.all.isEmpty());
    CHECK(eat.all.first().id == last);
    CHECK(eat.all.first().timestamp == 6000);
    // Not in 大人; a game without a name goes by its ID.
    CHECK(Find(database, words.lookup, u"人", u"ひと").lines == QStringList{Q(u"TWO||食堂は[人]が多い"), Q(u"TWO|兄|あの[人]を知らない")});
    // Without the line that the popup is over.
    CHECK(Find(database, words.lookup, u"人", u"ひと", Q(u"食堂は人が多い")).lines == QStringList{Q(u"TWO|兄|あの[人]を知らない")});
    CHECK(Find(database, words.lookup, u"猫", u"ねこ").lines.isEmpty());
    // The popup was closed.
    CHECK(Find(database, words.lookup, u"人", u"ひと", {}, [] { return true; }).lines.isEmpty());
}

TEST_CASE("Earlier lines: pages go back to the first line, over IDs that are gone", "[reader][earlier]") {
    ReaderDatabase database(QStringLiteral(":memory:"));
    CHECK(database.LinesWithAny({Q(u"人")}, -1, 10).next == -1);
    qint64 first = 0;
    for (int i = 0; i < 25; ++i) {
        const qint64 id = Add(database, QStringLiteral("ONE"), {}, i % 2 == 0 ? Q(u"人") : Q(u"100%"), i);
        first = first == 0 ? id : first;
    }
    CHECK(database.LinesWithAny({}, -1, 10).lines.isEmpty());
    int pages = 0;
    QList<qint64> ids;
    for (qint64 before = -1; pages == 0 || before >= 0; ++pages) {
        const ReaderDatabase::LinesPage page = database.LinesWithAny({Q(u"人"), Q(u"無い")}, before, 10);
        for (const BacklogEntry& entry : page.lines) {
            CHECK((ids.isEmpty() || entry.id < ids.last()));
            ids.append(entry.id);
        }
        before = page.next;
    }
    CHECK(pages == 3);
    CHECK(ids.size() == 13);
    CHECK(ids.last() == first);
    // A sign of LIKE's is only a sign here.
    CHECK(database.LinesWithAny({QStringLiteral("0%")}, -1, 100).lines.size() == 12);
}

TEST_CASE("Earlier lines: timing over 200,000 lines", "[.bench]") {
    // READER_BENCH_LIBRARY: a dictionaries folder (use a copy). READER_BENCH_DB: where the made-up
    // lines go, kept for the next run.
    const QString library = qEnvironmentVariable("READER_BENCH_LIBRARY");
    const QString path = qEnvironmentVariable("READER_BENCH_DB");
    if (library.isEmpty() || path.isEmpty()) {
        SKIP("READER_BENCH_LIBRARY and READER_BENCH_DB are not set");
    }
    constexpr int Lines = 200000;
    const bool there = QFile::exists(path);
    if (!there) {
        // Written as InsertLine's own rows, in one transaction.
        { ReaderDatabase made(path); }
        SqliteDb raw;
        raw.Open(path);
        const QStringList who{Q(u"大人"), Q(u"先生"), Q(u"父親"), Q(u"友達"), Q(u"子供たち"), Q(u"あの男"), Q(u"妹"), Q(u"警察"), Q(u"老人"), Q(u"彼女")};
        const QStringList where{Q(u"学校の廊下で"), Q(u"駅前の店で"), Q(u"古い家の中で"), Q(u"海の近くで"), Q(u"病院の屋上で"), Q(u"暗い部屋で"), Q(u"図書館の奥で")};
        const QStringList what{Q(u"昨日のことを話していた。"), Q(u"何も言わずに立っていた。"), Q(u"手紙を読み終えたところだった。"), Q(u"雨が止むのを待っているらしい。"),
                               Q(u"急に笑い出したので驚いた。"), Q(u"鍵を探しているように見えた。"), Q(u"もう帰ろうと言った。"), Q(u"窓の外を見たまま動かない。"),
                               Q(u"誰かを呼ぶ声が聞こえた気がする。")};
        SqliteDb::Transaction transaction(raw);
        SqliteDb::Statement insert(raw, "INSERT INTO lines(game, session_id, ts, channel, speaker, text, ruby, source_id, meta, chars, reread) "
                                        "VALUES(?, 1, ?, 'dialogue', ?, ?, '[]', ?, '{}', 30, 0)");
        for (int i = 0; i < Lines; ++i) {
            QString text = who.at(i % 10) + Q(u"は") + where.at(i / 3 % 7) + what.at(i / 7 % 9) + Q(u"第") + QString::number(i) + Q(u"の話。");
            if (i == 3 || i == 90000 || i == 199000) {
                text = Q(u"なんだか憂鬱な朝だ。") + text;
            }
            insert.Reset();
            insert.Bind(1, QStringLiteral("GAME%1").arg(i / 20000)).Bind(2, static_cast<qint64>(i) * 1000).Bind(3, Q(u"語り手")).Bind(4, text)
                .Bind(5, QString::number(i)).Run();
        }
        transaction.Commit();
    }
    std::printf("%d lines, %.0f MB%s\n", Lines, static_cast<double>(QFile(path).size()) / 1048576.0, there ? ", made before" : "");
    ReaderDatabase database(path);
    DictionaryDatabase db{QStringLiteral("engine:") + library};
    DictionaryLookup lookup{db};
    const auto time = [&](const char* name, const char16_t* expression, const char16_t* reading) {
        QElapsedTimer timer;
        timer.start();
        double first = -1;
        int found = 0;
        const qint64 read = FindEarlierLines(database, lookup, {Q(expression), Q(reading), {}, {}, {}, [&](const EarlierLine&) {
                                                                    first = first < 0 ? static_cast<double>(timer.nsecsElapsed()) / 1e6 : first;
                                                                    ++found;
                                                                }});
        std::printf("%-44s %d lines, the first after %7.1f ms, all after %7.1f ms, %lld looked through\n", name, found, first,
                    static_cast<double>(timer.nsecsElapsed()) / 1e6, static_cast<long long>(read));
    };
    time("warm-up", u"事件", u"じけん");
    for (int round = 0; round < 2; ++round) {
        time("a word in every line (話, in the newest)", u"話", u"はなし");
        time("a rare word, three times in all (憂鬱)", u"憂鬱", u"ゆううつ");
        time("a word in none (蜃気楼)", u"蜃気楼", u"しんきろう");
        time("in none, a common stem (居留守)", u"居留守", u"いるす");
        time("in none, its kanji in a third (人)", u"人", u"ひと");
    }
    QElapsedTimer timer;
    double longest = 0;
    for (qint64 before = -1;;) {
        timer.start();
        const auto page = database.LinesWithAny({Q(u"蜃気楼")}, before, ReaderLookup::EarlierLines::PageLines);
        longest = std::max(longest, static_cast<double>(timer.nsecsElapsed()) / 1e6);
        if (page.next < 0) {
            break;
        }
        before = page.next;
    }
    std::printf("the longest page, which others may wait for: %.1f ms\n", longest);
}
