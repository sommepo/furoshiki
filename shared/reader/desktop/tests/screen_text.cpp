// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include "reader/desktop/screen_text.h"
#include "reader/desktop/tests/test_util.h"

using namespace ReaderApp;

namespace {

PresentedLine Presented(const QString& text, qint64 sequence, qint64 backlog_id,
                        const QString& window = QStringLiteral("main")) {
    PresentedLine presented;
    presented.line.text = text;
    presented.line.sequence = sequence;
    presented.line.window = window;
    presented.backlog_id = backlog_id;
    return presented;
}

/// Two rows of three characters, 40 units wide and tall, in a 1280x720 picture.
ScreenLayout TwoRows(qint64 sequence) {
    ScreenLayout layout;
    layout.window = QStringLiteral("main");
    layout.sequence = sequence;
    // A picture of 1280x720 units, whatever the console's own size is.
    layout.space_width = 1280.0f;
    layout.space_height = 720.0f;
    layout.box = QRectF(80, 480, 1120, 200);
    for (int i = 0; i < 3; ++i) {
        layout.cells.append(QRectF(100 + i * 40, 500, 40, 40));
    }
    layout.cells.append(std::nullopt); // the line break
    for (int i = 0; i < 3; ++i) {
        layout.cells.append(QRectF(100 + i * 40, 560, 40, 40));
    }
    return layout;
}

} // namespace

TEST_CASE("ScreenLayout: the engine's layout is parsed", "[reader][screen]") {
    const auto layout = ScreenLayout::FromJson(
        R"({"window":"main","seq":4,"space":[1920,1080],"box":[10,20,300,40],
            "glyphs":[[1,2,3,4],null,[5,6,7,-1],[1,2,3]]})");
    REQUIRE(layout.has_value());
    REQUIRE(layout->window == QStringLiteral("main"));
    REQUIRE(layout->sequence == 4);
    REQUIRE(layout->space_width == 1920.0f);
    REQUIRE(layout->space_height == 1080.0f);
    REQUIRE(layout->box == QRectF(10, 20, 300, 40));
    REQUIRE(layout->cells.size() == 4);
    REQUIRE(layout->cells.at(0) == QRectF(1, 2, 3, 4));
    REQUIRE_FALSE(layout->cells.at(1).has_value());
    REQUIRE_FALSE(layout->cells.at(2).has_value());
    REQUIRE_FALSE(layout->cells.at(3).has_value());

    const auto closed = ScreenLayout::FromJson(R"({"window":"main","seq":5,"closed":true})");
    REQUIRE(closed.has_value());
    REQUIRE(closed->closed);
    REQUIRE_FALSE(ScreenLayout::FromJson(R"({"seq":5,"glyphs":[]})").has_value());
    REQUIRE_FALSE(ScreenLayout::FromJson(R"({"window":"main","seq":5})").has_value());
    // No size given: the console's own.
    REQUIRE(ScreenLayout::FromJson(R"({"window":"w","seq":1,"glyphs":[]})")->space_width ==
            ScreenLayout::DefaultWidth());
    // A console with a second, lower screen: a layout says when it is on that one.
    const auto lower = ScreenLayout::FromJson(R"({"window":"w","seq":1,"screen":1,"glyphs":[]})");
    if (ScreenLayout::LowerWidth() > 0) {
        REQUIRE(lower->screen == 1);
        REQUIRE(lower->space_width == ScreenLayout::LowerWidth());
        REQUIRE(lower->space_height == ScreenLayout::DefaultHeight());
    } else {
        REQUIRE(lower->screen == 0);
        REQUIRE(lower->space_width == ScreenLayout::DefaultWidth());
    }
}

TEST_CASE("ScreenTexts: a line and its layout meet in either order", "[reader][screen]") {
    ScreenTexts texts;
    // The line first.
    REQUIRE_FALSE(texts.AdoptLine(Presented(Q(u"あいう\nえおか"), 1, 10)));
    REQUIRE(texts.OnScreen().isEmpty());
    REQUIRE(texts.ApplyLayout(TwoRows(1)));
    REQUIRE(texts.OnScreen().size() == 1);
    REQUIRE(texts.PlacementOf(Presented(Q(u"あいう\nえおか"), 1, 10)).has_value());
    REQUIRE_FALSE(texts.PlacementOf(Presented(Q(u"x"), 1, 99)).has_value());

    // The layout first: it waits for its line.
    REQUIRE_FALSE(texts.ApplyLayout(TwoRows(2)));
    REQUIRE(texts.OnScreen().first().presented.backlog_id == 10);
    REQUIRE(texts.AdoptLine(Presented(Q(u"きくけ\nこさし"), 2, 11)));
    REQUIRE(texts.OnScreen().size() == 1);
    REQUIRE(texts.OnScreen().first().presented.backlog_id == 11);

    // A new line takes the old placement away until its own layout comes.
    REQUIRE(texts.AdoptLine(Presented(Q(u"すせそ"), 3, 12)));
    REQUIRE(texts.OnScreen().isEmpty());
    // A layout for text that has been replaced since changes nothing.
    REQUIRE_FALSE(texts.ApplyLayout(TwoRows(2)));
    REQUIRE(texts.ApplyLayout(TwoRows(3)));

    ScreenLayout closed;
    closed.window = QStringLiteral("main");
    closed.closed = true;
    REQUIRE(texts.ApplyLayout(closed));
    REQUIRE(texts.OnScreen().isEmpty());
    REQUIRE_FALSE(texts.ApplyLayout(closed));

    REQUIRE_FALSE(texts.AdoptLine(Presented(Q(u"窓なし"), 4, 13, QString())));
    REQUIRE(texts.ApplyLayout(TwoRows(3)));
    REQUIRE(texts.Clear());
    REQUIRE_FALSE(texts.Clear());
}

TEST_CASE("PlacedText: a press on a choice's button is on its answer", "[reader][screen]") {
    // Two answers, 40 high, on rows at 500 and at the next row of TwoRows, three characters each.
    PresentedLine choice = Presented(Q(u"あいう\nえおか"), 1, 10);
    const auto place = [&choice] { return PlacedText::Place(choice, TwoRows(1), QRectF(0, 0, 1280, 720)); };
    REQUIRE(place()->AnswerAt(QPointF(110, 510)) == -1); // no choice
    choice.line.channel = QStringLiteral("choice");
    const auto placed = place();
    const QRectF first = placed->characters.at(0).drawn, second = placed->characters.at(3).drawn;
    REQUIRE(placed->AnswerAt(first.center()) == 0);
    REQUIRE(placed->AnswerAt(second.center()) == 1);
    // The button goes on to the right of the words, and above and below them.
    REQUIRE(placed->AnswerAt(second.center() + QPointF(300, 0)) == 1);
    REQUIRE(placed->AnswerAt(first.center() - QPointF(0, 40)) == 0);
    // Somewhere else on the screen.
    REQUIRE(placed->AnswerAt(first.center() - QPointF(0, 200)) == -1);
    REQUIRE(placed->AnswerAt(first.center() + QPointF(900, 0)) == -1);
}

TEST_CASE("PlacedText: characters are found where the picture is drawn", "[reader][screen]") {
    const PresentedLine presented = Presented(Q(u"あいう\nえおか"), 1, 10);
    // The picture at half size, 100 pixels in from the left and 50 down.
    const QRectF area(100, 50, 640, 360);
    const auto placed = PlacedText::Place(presented, TwoRows(1), area);
    REQUIRE(placed.has_value());
    REQUIRE(placed->characters.size() == 6);
    // The first character: (100,500) 40x40 in the game's units.
    REQUIRE(placed->characters.at(0).drawn == QRectF(150, 300, 20, 20));
    REQUIRE(placed->characters.at(0).offset == 0);
    REQUIRE(placed->characters.at(0).row == 0);
    // After the line break: its offset in the text is 4, its row the second.
    REQUIRE(placed->characters.at(3).offset == 4);
    REQUIRE(placed->characters.at(3).row == 1);
    // The box the profile reported, grown to hold the room around the characters.
    REQUIRE(placed->box == QRectF(138, 288, 562, 102));

    const auto on = [&placed](qreal x, qreal y) { return placed->HitTest(QPointF(x, y)); };
    REQUIRE(on(160, 310).kind == PlacedText::HitKind::Character);
    REQUIRE(on(160, 310).glyph->offset == 0);
    REQUIRE(on(195, 310).glyph->offset == 2);
    // Just above the first row is where its furigana would be: still that character.
    REQUIRE(on(160, 292).glyph->offset == 0);
    // Left of a row's first character there is room for a pointer.
    REQUIRE(on(142, 310).glyph->offset == 0);
    // The gap between the rows belongs to the lower one.
    REQUIRE(on(160, 325).glyph->offset == 4);
    REQUIRE(on(180, 340).glyph->offset == 5);
    // In the box, on no character: taken, but nothing to look up.
    REQUIRE(on(600, 310).kind == PlacedText::HitKind::Box);
    REQUIRE(on(600, 310).glyph == nullptr);
    // Outside the box: the game's.
    REQUIRE(on(600, 100).kind == PlacedText::HitKind::Outside);
    REQUIRE(on(50, 310).kind == PlacedText::HitKind::Outside);
}

TEST_CASE("PlacedText: a text that goes on in another's row keeps its first character", "[reader][screen]") {
    const auto layout = [](int left) {
        ScreenLayout one;
        one.space_width = 1280.0f;
        one.space_height = 720.0f;
        for (int i = 0; i < 2; ++i) {
            one.cells.append(QRectF(left + i * 40, 500, 40, 40));
        }
        return one;
    };
    const QRectF area(0, 0, 1280, 720);
    const auto first = PlacedText::Place(Presented(Q(u"あい"), 1, 10), layout(100), area);
    const auto second = PlacedText::Place(Presented(Q(u"うえ"), 2, 11), layout(180), area);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    const QList<PlacedText> both{*first, *second};
    // う is drawn where い, the end of the first text's row, has room for a pointer.
    REQUIRE(first->HitTest(QPointF(190, 520)).kind == PlacedText::HitKind::Character);
    const PlacedText::Hit hit = PlacedText::HitAmong(both, QPointF(190, 520));
    REQUIRE(hit.kind == PlacedText::HitKind::Character);
    REQUIRE(hit.text == &both.at(1));
    REQUIRE(hit.glyph->offset == 0);
    // The room is still there where nothing else is drawn.
    REQUIRE(PlacedText::HitAmong(both, QPointF(90, 520)).text == &both.at(0));
    REQUIRE(PlacedText::HitAmong(both, QPointF(270, 520)).text == &both.at(1));
    REQUIRE(PlacedText::HitAmong(both, QPointF(900, 100)).kind == PlacedText::HitKind::Outside);
}

TEST_CASE("PlacedText: a word is marked row by row", "[reader][screen]") {
    const PresentedLine presented = Presented(Q(u"あいう\nえおか"), 1, 10);
    const auto placed = PlacedText::Place(presented, TwoRows(1), QRectF(0, 0, 1280, 720));
    REQUIRE(placed.has_value());
    // い to お: the end of the first row and the start of the second.
    const QList<QRectF> marks = placed->Marks(1, 5);
    REQUIRE(marks.size() == 2);
    REQUIRE(marks.at(0) == QRectF(140, 500, 80, 40));
    REQUIRE(marks.at(1) == QRectF(100, 560, 80, 40));
    REQUIRE(placed->Marks(3, 3).isEmpty()); // the line break is drawn nowhere
}

TEST_CASE("PlacedText: nothing is placed before anything is drawn", "[reader][screen]") {
    ScreenLayout layout = TwoRows(1);
    for (auto& cell : layout.cells) {
        cell.reset();
    }
    REQUIRE_FALSE(PlacedText::Place(Presented(Q(u"あいう\nえおか"), 1, 10), layout,
                                    QRectF(0, 0, 1280, 720))
                      .has_value());
    // Text outside the basic plane takes two units of the string and one cell.
    ScreenLayout rare;
    rare.window = QStringLiteral("main");
    rare.cells = {QRectF(0, 0, 10, 10), QRectF(10, 0, 10, 10)};
    const auto placed =
        PlacedText::Place(Presented(Q(u"𠮷野"), 1, 1), rare, QRectF(0, 0, 1280, 720));
    REQUIRE(placed->characters.at(1).offset == 2);
}

TEST_CASE("KeptByPopup: any word not under the popup is looked up at once", "[reader][screen]") {
    // A row from x 100 to 500 at y 200 to 240, the popup about its first word 6 pixels above it.
    const QRectF row(100, 200, 400, 40);
    const QRectF popup(QPointF(90, 100), QPointF(290, 194));
    const auto on = [](const PlacedText::Glyph& glyph) {
        return PlacedText::Hit{PlacedText::HitKind::Character, nullptr, &glyph};
    };
    const PlacedText::Glyph own{0, 1, QRectF(100, 200, 40, 40), QRectF(100, 160, 40, 80)};
    const PlacedText::Glyph next{2, 1, QRectF(180, 200, 40, 40), QRectF(160, 160, 40, 80)};
    const PlacedText::Glyph under{0, 0, QRectF(100, 150, 40, 40), QRectF(100, 120, 40, 40)};
    const PlacedText::Glyph beside{9, 0, QRectF(300, 150, 40, 40), QRectF(300, 120, 40, 40)};
    const PlacedText::Glyph edge{8, 0, QRectF(275, 150, 40, 40), QRectF(275, 120, 40, 40)};
    const PlacedText::Hit box{PlacedText::HitKind::Box, nullptr, nullptr};

    // No popup: nothing holds a word back.
    REQUIRE_FALSE(KeptByPopup(QPointF(190, 220), on(next), false, QRectF(), row));
    // The popup's own word, and a word it covers, are the popup's.
    REQUIRE(KeptByPopup(QPointF(120, 220), on(own), true, popup, row));
    REQUIRE(KeptByPopup(QPointF(120, 195), on(under), false, popup, row));
    // The next word along the row, and one of the row above that the popup leaves bare, are
    // looked up at once, wherever on them the pointer is.
    REQUIRE_FALSE(KeptByPopup(QPointF(190, 220), on(next), false, popup, row));
    REQUIRE_FALSE(KeptByPopup(QPointF(310, 170), on(beside), false, popup, row));
    REQUIRE_FALSE(KeptByPopup(QPointF(300, 170), on(edge), false, popup, row)); // peeks under its edge
    // The gap between the row and the popup is the way to it, over a neighbour's furigana too;
    // beside the popup it is not.
    REQUIRE(KeptByPopup(QPointF(190, 197), on(next), false, popup, row));
    REQUIRE(KeptByPopup(QPointF(250, 196), box, false, popup, row));
    REQUIRE_FALSE(KeptByPopup(QPointF(350, 197), box, false, popup, row));
    REQUIRE_FALSE(KeptByPopup(QPointF(400, 260), box, false, popup, row));

    // Below the row the same.
    const QRectF below(QPointF(90, 246), QPointF(290, 340));
    REQUIRE(KeptByPopup(QPointF(150, 243), box, false, below, row));
    REQUIRE_FALSE(KeptByPopup(QPointF(190, 220), on(next), false, below, row));
}

TEST_CASE("PresentedLine: several lines joined into one for a card", "[reader][screen]") {
    REQUIRE(!PresentedLine::Join({}));
    PresentedLine a = Presented(Q(u"𠮷野家へ"), 1, 10);
    a.line.audio_position = 4800;
    a.line.speaker = Q(u"太郎");
    a.line.ruby = {RubySpan{0, 3, Q(u"よしのや")}};
    PresentedLine b = Presented(Q(u"行く"), 2, 11);
    b.line.audio_position = 9600;
    b.line.speaker = Q(u"太郎");
    b.line.ruby = {RubySpan{0, 1, Q(u"い")}};
    REQUIRE(PresentedLine::Join({a})->first_backlog_id == -1);
    const PresentedLine joined = *PresentedLine::Join({a, b});
    REQUIRE(joined.line.text == Q(u"𠮷野家へ\n行く"));
    REQUIRE(joined.backlog_id == 11);
    REQUIRE(joined.first_backlog_id == 10);
    REQUIRE(joined.line.audio_position == 4800);
    REQUIRE(joined.line.speaker == Q(u"太郎"));
    // Readings count code points: 𠮷 is one, the row's end another.
    REQUIRE(joined.line.ruby == QList<RubySpan>{{0, 3, Q(u"よしのや")}, {5, 1, Q(u"い")}});
    REQUIRE(joined.line.ToAnkiFurigana() == Q(u"𠮷野家[よしのや]へ\n行[い]く"));
    b.line.speaker = Q(u"花子");
    REQUIRE(PresentedLine::Join({a, b})->line.speaker.isEmpty());
}

TEST_CASE("PresentedLine: joined lines that follow each other have one stretch of audio", "[reader][screen]") {
    const auto line = [](qint64 id) { return Presented(Q(u"道"), 1, id); };
    const QList<PresentedLine> read{line(10), line(11), line(11), line(12), line(14)};
    REQUIRE(PresentedLine::Join({line(10), line(12)})->joined == QList<qint64>{10, 12});
    REQUIRE(PresentedLine::Join({line(10)})->joined.isEmpty());
    REQUIRE(PresentedLine::FollowEachOther({10, 11}, read));
    REQUIRE(PresentedLine::FollowEachOther({11, 12, 14}, read));
    // One left out between them, one of an earlier run, one that is not there.
    REQUIRE_FALSE(PresentedLine::FollowEachOther({10, 12}, read));
    REQUIRE_FALSE(PresentedLine::FollowEachOther({9, 10}, read));
    REQUIRE_FALSE(PresentedLine::FollowEachOther({14, 15}, read));
}

TEST_CASE("WordWalk: a word wrapped onto the next row is one word", "[reader][screen]") {
    // 住宅 drawn as 住, a line break, 宅.
    const QString text = QStringLiteral("なり……住\n宅が");
    const int at = static_cast<int>(text.indexOf(u'住'));
    // Made longer by hand, 住 takes the break and 宅 together.
    const WordWalk::Span longer = WordWalk::Resized(text, {at, at}, 1, 16);
    REQUIRE(longer.first == at);
    REQUIRE(longer.last == at + 2);
    // 宅 begun earlier takes the break and 住; without its first character it is 宅 again.
    const WordWalk::Span earlier = WordWalk::StartMoved(text, {at + 2, at + 2}, -1, 16);
    REQUIRE(earlier == WordWalk::Span{at, at + 2});
    REQUIRE(WordWalk::StartMoved(text, earlier, 1, 16) == WordWalk::Span{at + 2, at + 2});
}

TEST_CASE("WordWalk: the start of a match moved by hand", "[reader][screen]") {
    using WordWalk::Span;
    const QString text = QStringLiteral("この事件と。𠮷だ");
    REQUIRE(WordWalk::StartMoved(text, {3, 3}, -1, 16) == Span{2, 3});
    REQUIRE(WordWalk::StartMoved(text, {2, 3}, 1, 16) == Span{3, 3});
    REQUIRE(WordWalk::StartMoved(text, {3, 3}, 1, 16) == Span{3, 3}); // never empty
    REQUIRE(WordWalk::StartMoved(text, {0, 1}, -1, 16) == Span{0, 1}); // the text's start
    REQUIRE(WordWalk::StartMoved(text, {2, 3}, -1, 2) == Span{2, 3}); // the longest there is
    REQUIRE(WordWalk::StartMoved(text, {6, 7}, -1, 16) == Span{6, 7}); // not over 。
    REQUIRE(WordWalk::StartMoved(text, {4, 8}, 1, 16) == Span{6, 8}); // past it to the next character
    REQUIRE(WordWalk::StartMoved(text, {8, 8}, -1, 16) == Span{6, 8}); // a pair is one character
    REQUIRE(WordWalk::StartMoved(text, {6, 7}, 1, 16) == Span{6, 7});
}

TEST_CASE("PresentedLine::MenuId: each entry of a menu has its own, never a backlog line's", "[reader][screen]") {
    REQUIRE(PresentedLine::MenuId(Q(u"menu1")) < -1);
    REQUIRE(PresentedLine::MenuId(Q(u"menu1")) == PresentedLine::MenuId(Q(u"menu1")));
    REQUIRE(PresentedLine::MenuId(Q(u"menu1")) != PresentedLine::MenuId(Q(u"menu2")));
}
