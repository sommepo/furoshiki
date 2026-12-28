// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Cards as the program makes, checks and takes them back (ReaderUi::Miner), against a stand-in
// for AnkiConnect on this computer. It answers one request at a time, as the add-on does. No Anki
// is involved, and all settings go into a folder of the test's own.

#include <atomic>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QMutex>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include "reader/desktop/card_builder.h"
#include "reader/desktop/settings.h"
#include "reader/qt/card_sample.h"
#include "reader/qt/reader_dialogs.h"
#include "reader/qt/reader_media.h"
#include "reader/qt/reader_session.h"

namespace {

int failures = 0;

#define CHECK(what)                                                                     \
    do {                                                                                \
        if (!(what)) {                                                                  \
            ++failures;                                                                 \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #what); \
        }                                                                               \
    } while (false)

bool Until(const std::function<bool()>& done, int most = 15000) {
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

const QString Word = QStringLiteral("Word");

/// A collection of one deck behind a pretend AnkiConnect, on a thread of its own.
class StandInAnki : public QThread {
public:
    explicit StandInAnki(int at = 0) {
        server.listen(QHostAddress::LocalHost, static_cast<quint16>(at));
        port = server.serverPort();
        server.moveToThread(this);
        start();
    }
    ~StandInAnki() override {
        stop = true;
        wait();
    }
    QString Url() const {
        return QStringLiteral("http://127.0.0.1:%1").arg(port);
    }
    void Put(qint64 id, const QString& word) {
        QMutexLocker lock(&mutex);
        notes.insert(id, word);
    }
    QList<QString> Words() {
        QMutexLocker lock(&mutex);
        return notes.values();
    }
    QMap<qint64, QString> Notes() {
        QMutexLocker lock(&mutex);
        return notes;
    }
    /// The fields of the last note added.
    QJsonObject Sent() {
        QMutexLocker lock(&mutex);
        return sent;
    }
    /// How long an add takes to be answered.
    std::atomic<int> add_takes{0};
    /// The next add is carried out, but its answer never comes.
    std::atomic<bool> lose_add{false};
    /// Answers findModelsByName, which an older AnkiConnect does not know.
    std::atomic<bool> whole_types{false};
    std::atomic<int> adding{0};

protected:
    void run() override {
        while (!stop) {
            // Connections that came together are all accepted at once: the ones left first.
            if (!server.hasPendingConnections() && !server.waitForNewConnection(20)) {
                continue;
            }
            const std::unique_ptr<QTcpSocket> socket(server.nextPendingConnection());
            QByteArray request;
            while (!request.contains("\r\n\r\n") && socket->waitForReadyRead(3000)) {
                request += socket->readAll();
            }
            const qsizetype head = request.indexOf("\r\n\r\n") + 4;
            const qsizetype at = request.toLower().indexOf("content-length:");
            const qsizetype length = request.mid(at + 15, request.indexOf('\r', at) - at - 15).trimmed().toLongLong();
            while (request.size() < head + length && socket->waitForReadyRead(3000)) {
                request += socket->readAll();
            }
            silent = false;
            const QByteArray body = QJsonDocument(Answer(QJsonDocument::fromJson(request.mid(head)).object())).toJson(QJsonDocument::Compact);
            if (!silent) {
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                              QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->waitForBytesWritten(3000);
            }
            socket->disconnectFromHost();
        }
        server.close();
    }

private:
    static QJsonObject Result(const QJsonValue& value) {
        return {{QStringLiteral("result"), value}, {QStringLiteral("error"), QJsonValue()}};
    }
    QJsonObject Answer(const QJsonObject& request) {
        const QString action = request.value(QStringLiteral("action")).toString();
        const QJsonObject params = request.value(QStringLiteral("params")).toObject();
        if (action == QStringLiteral("version")) {
            return Result(6);
        }
        if (action == QStringLiteral("modelFieldNames")) {
            return Result(QJsonArray{Word, QStringLiteral("Sentence")});
        }
        if (action == QStringLiteral("findModelsByName")) {
            if (!whole_types) {
                return {{QStringLiteral("result"), QJsonValue()}, {QStringLiteral("error"), QStringLiteral("unsupported action")}};
            }
            const auto type = [](const QString& name) {
                return QJsonObject{{QStringLiteral("name"), name}, {QStringLiteral("qfmt"), QStringLiteral("{{Word}}")}, {QStringLiteral("afmt"), QStringLiteral("{{Sentence}}")}};
            };
            return Result(QJsonArray{QJsonObject{{QStringLiteral("tmpls"), QJsonArray{type(QStringLiteral("Recognition")), type(QStringLiteral("Listening"))}}}});
        }
        if (action == QStringLiteral("modelTemplates")) {
            const QJsonObject sides{{QStringLiteral("Front"), QStringLiteral("{{Word}}")}, {QStringLiteral("Back"), QStringLiteral("{{FrontSide}}{{Sentence}}")}};
            return Result(QJsonObject{{QStringLiteral("Card 10"), sides}, {QStringLiteral("Card 1"), sides}, {QStringLiteral("Card 2"), sides}});
        }
        if (action == QStringLiteral("modelStyling")) {
            return Result(QJsonObject{{QStringLiteral("css"), QStringLiteral(".card { color: teal; }")}});
        }
        if (action == QStringLiteral("multi")) {
            QJsonArray out;
            for (const QJsonValue& one : params.value(QStringLiteral("actions")).toArray()) {
                out.append(Answer(one.toObject()));
            }
            return Result(out);
        }
        if (action == QStringLiteral("addNote")) {
            ++adding;
            QThread::msleep(static_cast<unsigned long>(add_takes.load()));
            silent = lose_add.exchange(false);
        }
        QMutexLocker lock(&mutex);
        if (action == QStringLiteral("addNote")) {
            const qint64 id = next++;
            sent = params.value(QStringLiteral("note")).toObject().value(QStringLiteral("fields")).toObject();
            notes.insert(id, params.value(QStringLiteral("note")).toObject().value(QStringLiteral("fields")).toObject().value(Word).toString());
            return Result(id);
        }
        if (action == QStringLiteral("deleteNotes")) {
            for (const QJsonValue& id : params.value(QStringLiteral("notes")).toArray()) {
                notes.remove(id.toInteger());
            }
            return Result(QJsonValue());
        }
        if (action == QStringLiteral("notesInfo")) {
            QJsonArray out;
            for (const QJsonValue& id : params.value(QStringLiteral("notes")).toArray()) {
                const auto note = notes.constFind(id.toInteger());
                out.append(note == notes.constEnd()
                               ? QJsonObject{}
                               : QJsonObject{{QStringLiteral("noteId"), id.toInteger()},
                                             {QStringLiteral("fields"),
                                              QJsonObject{{Word, QJsonObject{{QStringLiteral("value"), *note}, {QStringLiteral("order"), 0}}}}}});
            }
            return Result(out);
        }
        if (action == QStringLiteral("findNotes")) {
            // Anki compares a field as it is stored, markup included.
            const QString query = params.value(QStringLiteral("query")).toString();
            const qsizetype from = query.indexOf(QStringLiteral("\"Word:")) + 6;
            QString value = query.mid(from, query.indexOf(u'"', from) - from);
            const bool any = value == QStringLiteral("_*");
            value.remove(u'\\');
            QJsonArray out;
            for (auto it = notes.constBegin(); it != notes.constEnd(); ++it) {
                if (any || *it == value) {
                    out.append(it.key());
                }
            }
            return Result(out);
        }
        return {{QStringLiteral("result"), QJsonValue()}, {QStringLiteral("error"), QStringLiteral("unsupported action")}};
    }

    QTcpServer server;
    int port{};
    bool silent{};
    std::atomic<bool> stop{false};
    QMutex mutex;
    QMap<qint64, QString> notes;
    QJsonObject sent;
    qint64 next{1000};
};

void SetUp(const QString& addresses) {
    using Settings = ReaderApp::ReaderSettings;
    Settings& settings = ReaderUi::ReaderSession::Instance().Settings();
    settings.SetValue(Settings::KeyAnkiTransport, QStringLiteral("ankiconnect"));
    settings.SetValue(Settings::KeyAnkiConnectUrl, addresses);
    settings.SetValue(Settings::KeyAnkiDeck, QStringLiteral("日本語::Vocab"));
    settings.SetValue(Settings::KeyAnkiModel, QStringLiteral("Vocabulary"));
    settings.SetValue(Settings::KeyAnkiKeyField, Settings::KeyFieldValue(QStringLiteral("Vocabulary"), Word));
    settings.SetValue(Settings::KeyAnkiFields,
                      ReaderApp::CardBuilder::MappingToJson({{Word, QStringLiteral("{expression}")}, {QStringLiteral("Sentence"), QStringLiteral("{sentence}")}}));
    ReaderUi::Miner::Forget();
}

ReaderApp::PresentedLine Line(const QString& text) {
    ReaderApp::PresentedLine line;
    line.line.text = text;
    return line;
}

ReaderApp::LookupResult Found(const QString& word) {
    ReaderApp::LookupResult result;
    result.expression = word;
    result.matched_text = word;
    return result;
}

using Outcome = ReaderUi::Miner::Outcome;

/// Asks `miner` for a card about `word`; the outcome comes later.
std::shared_ptr<std::optional<Outcome>> Begin(ReaderUi::Miner& miner, const QString& word) {
    auto ended = std::make_shared<std::optional<Outcome>>();
    miner.Mine(Line(word + QStringLiteral("がいる。")), Found(word), 0, static_cast<int>(word.size()) - 1, {},
               [ended](const Outcome& outcome) { *ended = outcome; });
    return ended;
}

Outcome Add(ReaderUi::Miner& miner, const QString& word) {
    const auto ended = Begin(miner, word);
    CHECK(Until([&] { return ended->has_value(); }));
    return ended->value_or(Outcome{});
}

struct Undone {
    bool undone{};
    QString failure;
};
std::shared_ptr<std::optional<Undone>> BeginUndo(ReaderUi::Miner& miner) {
    auto ended = std::make_shared<std::optional<Undone>>();
    miner.Undo([ended](bool undone, const QString& failure) { *ended = Undone{undone, failure}; });
    return ended;
}
Undone Undo(ReaderUi::Miner& miner) {
    const auto ended = BeginUndo(miner);
    CHECK(Until([&] { return ended->has_value(); }, 40000));
    return ended->value_or(Undone{});
}

/// The notes a check with Anki gives for `word`; nothing when Anki was not reached.
std::optional<QList<qint64>> Check(ReaderUi::Miner& miner, const QString& word) {
    std::optional<ReaderUi::Miner::Confirmed> said;
    miner.Confirm(Line(word), {Found(word)}, 0, [&](const ReaderUi::Miner::Confirmed& confirmed) { said = confirmed; });
    CHECK(Until([&] { return said.has_value(); }, 40000));
    return said && said->reached ? said->notes.value(0) : std::nullopt;
}

using Kind = Outcome::Kind;

/// Cards go to the first address that answers. So must the question what Anki has.
void TestSecondAddress() {
    StandInAnki anki;
    int closed = 0;
    {
        QTcpServer taken;
        taken.listen(QHostAddress::LocalHost, 0);
        closed = taken.serverPort();
    }
    SetUp(QStringLiteral("http://127.0.0.1:%1 %2").arg(closed).arg(anki.Url()));
    anki.Put(1, QStringLiteral("犬"));
    ReaderUi::Miner miner;
    // Before any card was made too.
    CHECK(Check(miner, QStringLiteral("犬")) == QList<qint64>{1});
    CHECK(Add(miner, QStringLiteral("猫")).kind == Kind::Added);
    CHECK(Check(miner, QStringLiteral("猫")) == QList<qint64>{1000});
    // The copy of the deck is made from there as well, and answers without Anki.
    CHECK(Until([&] {
        return miner.KnownNow(Line(QStringLiteral("犬")), Found(QStringLiteral("犬")), 0, 0).answer == ReaderApp::AnkiIndex::Answer::Present;
    }));
}

/// A word written in bold in Anki is the same word. The search by Anki itself does not find it.
void TestMarkup() {
    StandInAnki anki;
    SetUp(anki.Url());
    anki.Put(1, QStringLiteral("<b>犬</b>"));
    ReaderUi::Miner miner;
    const auto known = [&] {
        return miner.KnownNow(Line(QStringLiteral("犬")), Found(QStringLiteral("犬")), 0, 0).answer;
    };
    CHECK(Until([&] { return known() == ReaderApp::AnkiIndex::Answer::Present; }));
    CHECK(Check(miner, QStringLiteral("犬")) == QList<qint64>{1});
    CHECK(known() == ReaderApp::AnkiIndex::Answer::Present);
}

/// The game, the backlog and a text strip each have a miner of their own. The last card is the
/// last one asked for in any of them, also while it is still on its way.
void TestUndoAnywhere() {
    StandInAnki anki;
    SetUp(anki.Url());
    ReaderUi::Miner game;
    ReaderUi::Miner backlog;
    CHECK(Add(game, QStringLiteral("犬")).kind == Kind::Added);
    anki.add_takes = 700;
    const auto cat = Begin(backlog, QStringLiteral("猫"));
    CHECK(Undo(game).undone);
    CHECK(Until([&] { return cat->has_value(); }));
    CHECK(anki.Words() == QList<QString>{QStringLiteral("犬")});
    // Once: the card before it stays.
    CHECK(!Undo(game).undone);
    CHECK(anki.Words() == QList<QString>{QStringLiteral("犬")});

    // A card asked for after the undo is not the one that was meant.
    const auto bird = Begin(backlog, QStringLiteral("鳥"));
    const auto undone = BeginUndo(game);
    const auto fish = Begin(game, QStringLiteral("魚"));
    CHECK(Until([&] { return undone->has_value() && bird->has_value() && fish->has_value(); }));
    CHECK(anki.Words() == (QList<QString>{QStringLiteral("犬"), QStringLiteral("魚")}));
}

/// Undo takes out the note this program added, and no other.
void TestUndoOnlyOurs() {
    StandInAnki anki;
    SetUp(anki.Url());
    ReaderUi::Miner miner;
    CHECK(Add(miner, QStringLiteral("犬")).kind == Kind::Added);
    // The note was given another word in Anki since.
    anki.Put(1000, QStringLiteral("狼"));
    const Undone changed = Undo(miner);
    CHECK(!changed.undone);
    CHECK(!changed.failure.isEmpty());
    CHECK(anki.Words() == QList<QString>{QStringLiteral("狼")});
    // A word that Anki had already adds nothing, and leaves nothing of it to take back.
    anki.Put(5, QStringLiteral("鳥"));
    CHECK(Add(miner, QStringLiteral("鳥")).kind == Kind::Exists);
    CHECK(!Undo(miner).undone);
    CHECK(anki.Notes().contains(5));
}

/// Anki took a card that had waited, and its answer was lost. The note found for it later is
/// left alone: which one it is was worked out, not told.
void TestUndoLostAnswer() {
    int port = 0;
    {
        QTcpServer taken;
        taken.listen(QHostAddress::LocalHost, 0);
        port = taken.serverPort();
    }
    SetUp(QStringLiteral("http://127.0.0.1:%1").arg(port));
    ReaderUi::Miner miner;
    CHECK(Add(miner, QStringLiteral("犬")).kind == Kind::Queued);
    StandInAnki anki(port);
    anki.Put(5, QStringLiteral("鳥"));
    anki.lose_add = true;
    CHECK(Add(miner, QStringLiteral("鳥")).kind == Kind::Exists);
    CHECK(ReaderUi::Miner::Waiting() == 1);
    CHECK(Add(miner, QStringLiteral("鳥")).kind == Kind::Exists);
    CHECK(ReaderUi::Miner::Waiting() == 0);
    CHECK(anki.adding == 1);
    CHECK(!Undo(miner).undone);
    CHECK(anki.Notes().size() == 2);
}

/// A card that still waits for Anki is taken out of the queue.
void TestUndoWaiting() {
    SetUp(QStringLiteral("http://127.0.0.1:1"));
    ReaderUi::Miner game;
    ReaderUi::Miner backlog;
    CHECK(Add(game, QStringLiteral("犬")).kind == Kind::Queued);
    CHECK(Undo(backlog).undone);
    CHECK(ReaderUi::Miner::Waiting() == 0);
}

/// The styles of Anki setup reach the note; the field Anki tells notes apart by stays plain.
void TestStyles() {
    StandInAnki anki;
    SetUp(anki.Url());
    ReaderUi::Miner miner;
    CHECK(Add(miner, QStringLiteral("犬")).kind == Kind::Added);
    CHECK(anki.Sent().value(QStringLiteral("Sentence")).toString() == QStringLiteral("<b>犬</b>がいる。"));
    auto& settings = ReaderUi::ReaderSession::Instance().Settings();
    settings.SetValue(ReaderApp::ReaderSettings::KeyAnkiFieldStyles,
                      ReaderApp::CardBuilder::MappingToJson({{Word, QStringLiteral("field=italic")},
                                                             {QStringLiteral("Sentence"), QStringLiteral("word=underline field=italic")}}));
    CHECK(Add(miner, QStringLiteral("猫")).kind == Kind::Added);
    CHECK(anki.Sent().value(Word).toString() == QStringLiteral("猫"));
    CHECK(anki.Sent().value(QStringLiteral("Sentence")).toString() == QStringLiteral("<i><u>猫</u>がいる。</i>"));
    settings.SetValue(ReaderApp::ReaderSettings::KeyAnkiFieldStyles, QString());
}

/// The line that the preview shows, and the note type's templates. Anki is only read.
void TestPreview() {
    auto& session = ReaderUi::ReaderSession::Instance();
    const ReaderUi::CardSample own = ReaderUi::FindCardSample();
    CHECK(own.line == -1);
    CHECK(own.card.word && own.card.line.text.mid(own.card.word_first, own.card.word_last - own.card.word_first + 1) == own.card.word->expression);
    const QMap<QString, QString> made =
        ReaderApp::CardBuilder::Build({{Word, QStringLiteral("{expression}")}, {QStringLiteral("Sentence"), QStringLiteral("{sentence}")}}, own.card);
    CHECK(made.value(QStringLiteral("Sentence")) == QStringLiteral("明日は雨が<b>降る</b>らしい。"));

    ReaderApp::TextLine line;
    line.text = QStringLiteral("この線は辞書がなければ選ばれない。");
    const qint64 first = session.Database().InsertLine(QStringLiteral("A"), line, {});
    line.text = QStringLiteral("別のゲームの線です。");
    const qint64 second = session.Database().InsertLine(QStringLiteral("B"), line, {});
    const auto ids = [](const QList<ReaderApp::BacklogEntry>& lines) {
        QList<qint64> out;
        for (const auto& entry : lines) {
            out.append(entry.id);
        }
        return out;
    };
    CHECK((ids(session.Database().LatestLines(9)) == QList<qint64>{second, first}));
    CHECK((ids(session.Database().LatestLines(9, second)) == QList<qint64>{first}));
    CHECK(ReaderUi::FindCardSample().line == -1); // no dictionary: no word

    StandInAnki anki;
    ReaderApp::AnkiConnectClient client(anki.Url());
    const QList<Anki::CardType> types = client.CardTypes(QStringLiteral("Vocabulary"));
    CHECK(types.size() == 3 && types.at(1).name == "Card 2" && types.at(2).name == "Card 10");
    CHECK(types.size() == 3 && types.at(0).front == "{{Word}}" && types.at(0).back == "{{FrontSide}}{{Sentence}}");
    anki.whole_types = true;
    const QList<Anki::CardType> ordered = client.CardTypes(QStringLiteral("Vocabulary"));
    CHECK(ordered.size() == 2 && ordered.at(0).name == "Recognition" && ordered.at(1).name == "Listening" && ordered.at(0).back == "{{Sentence}}");
    CHECK(client.Styling(QStringLiteral("Vocabulary")) == QStringLiteral(".card { color: teal; }"));
}

/// {scene}: asked for once a card, for the line on the screen alone, and given up with the card.
void TestScene() {
    auto& session = ReaderUi::ReaderSession::Instance();
    auto& settings = session.Settings();
    StandInAnki anki;
    SetUp(anki.Url());
    ReaderUi::Miner miner;
    ReaderApp::TextLine line;
    line.text = QStringLiteral("画面に出ている一行。");
    session.Start(QStringLiteral("TEST-00001"), QStringLiteral("Test"));
    session.PostLine(line);
    CHECK(Until([&] { return session.Current().has_value(); }));
    if (!session.Current()) {
        return;
    }
    const ReaderApp::PresentedLine on_screen = *session.Current();
    const auto add = [&miner](const ReaderApp::PresentedLine& of, const QString& word) {
        std::optional<Outcome> ended;
        miner.Mine(of, Found(word), 0, 1, {}, [&ended](const Outcome& outcome) { ended = outcome; });
        CHECK(Until([&] { return ended.has_value(); }));
        return ended.value_or(Outcome{}).kind;
    };
    int asked = 0;
    QStringList dropped;
    ReaderUi::ScenesOfCards() = {[&asked](const QString&) { return QStringLiteral("furoshiki://scene/%1").arg(++asked, 16, 16, QLatin1Char('0')); },
                                 [&dropped](const QString& link) { dropped.append(link); }};
    const auto sent = [&anki] { return anki.Sent().value(QStringLiteral("Sentence")).toString(); };
    // No field takes it: nothing is kept.
    CHECK(add(on_screen, QStringLiteral("猫")) == Kind::Added);
    CHECK(asked == 0);
    settings.SetValue(ReaderApp::ReaderSettings::KeyAnkiFields,
                      ReaderApp::CardBuilder::MappingToJson({{Word, QStringLiteral("{expression}")}, {QStringLiteral("Sentence"), QStringLiteral("{scene}")}}));
    miner.Forget();
    CHECK(add(on_screen, QStringLiteral("犬")) == Kind::Added);
    CHECK(asked == 1 && dropped.isEmpty());
    CHECK(sent() == QStringLiteral("<a href=\"furoshiki://scene/0000000000000001\">Open scene</a>"));
    // Anki has the word: no card, so no scene.
    CHECK(add(on_screen, QStringLiteral("犬")) == Kind::Exists);
    CHECK(asked == dropped.size() + 1);
    // A line from the backlog: the game is elsewhere by now.
    const int before = asked;
    CHECK(add(Line(QStringLiteral("前の行。")), QStringLiteral("魚")) == Kind::Added);
    CHECK(asked == before && sent().isEmpty());
    // Nothing that keeps scenes: the marker gives nothing.
    ReaderUi::ScenesOfCards() = {};
    CHECK(add(on_screen, QStringLiteral("鳥")) == Kind::Added);
    CHECK(sent().isEmpty());
    session.Stop();
}

} // namespace

int main(int argc, char** argv) {
    QTemporaryDir folder;
    for (const char* name : {"READER_HOME_DIR", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"}) {
        const QString path = folder.filePath(QString::fromLatin1(name).toLower());
        QDir().mkpath(path);
        qputenv(name, path.toUtf8());
    }
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QApplication app(argc, argv);
    std::puts(qPrintable(QStringLiteral("cards: settings in %1").arg(ReaderUi::ReaderSession::DataDirectory())));
    if (!ReaderUi::ReaderSession::DataDirectory().startsWith(folder.path())) {
        std::fputs("cards: the data folder is not the test's own\n", stderr);
        return 2;
    }
    const std::pair<const char*, void (*)()> tests[] = {
        {"second address", TestSecondAddress},
        {"markup", TestMarkup},
        {"undo anywhere", TestUndoAnywhere},
        {"undo only ours", TestUndoOnlyOurs},
        {"undo after a lost answer", TestUndoLostAnswer},
        {"undo a card that waits", TestUndoWaiting},
        {"field styles", TestStyles},
        {"card preview", TestPreview},
        {"scene", TestScene},
    };
    for (const auto& [name, test] : tests) {
        const int before = failures;
        test();
        std::printf("cards: %s: %s\n", name, failures == before ? "ok" : "FAILED");
        std::fflush(stdout);
    }
    return failures > 0 ? 1 : 0;
}
