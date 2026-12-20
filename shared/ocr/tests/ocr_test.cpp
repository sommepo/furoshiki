// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The shared OCR layer's tests: the cleaner and the change detector with made-up lines and
// pictures; meikiocr itself on a frame of home/publish/media/lookup-remember11.gif where
// READER_OCR_ENGINE_DIR names the engine's folder (as Furoshiki for Android's MeikiOcrTest).

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>

#include "area_pad.h"
#include "google_lens.h"
#include "meiki_ocr.h"
#include "proto_wire.h"
#include "screen_ai.h"
#include "ocr_text.h"
#include "ocr_watch.h"
#include "textspot.h"
#include "vocr_ocr.h"
#include "vocr_reader.h"

namespace {

int failures = 0;

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAILED: %s\n", what.c_str());
    }
}

Ocr::Line LineOf(const std::u32string& text, int left, int top, int size, bool upright = false) {
    Ocr::Line line;
    line.upright = upright;
    for (size_t i = 0; i < text.size(); ++i) {
        const int at = static_cast<int>(i) * size;
        line.glyphs.push_back(upright ? Ocr::Glyph{text[i], left, top + at, left + size, top + at + size, 0.9f}
                                      : Ocr::Glyph{text[i], left + at, top, left + at + size, top + size, 0.9f});
    }
    return line;
}

void TestText() {
    Check(Ocr::SameText(U"今日はいい天気ですね本当に", U"今日はいい天気ですね本当に"), "the same text");
    Check(Ocr::SameText(U"今日はいい天気ですね本当に", U"今日はいい天気ですわ本当に"), "one character apart in thirteen");
    Check(!Ocr::SameText(U"はい", U"いい"), "short texts must be the same");
    Check(!Ocr::SameText(U"今日はいい天気ですね本当に", U"明日は悪い天気ですわ本当に"), "three apart");
    Check(Ocr::StrayAfterEnd(U"行こう。4"), "a digit after a stop");
    Check(Ocr::StrayAfterEnd(U"行こう。ー"), "a long-vowel mark after a stop");
    Check(!Ocr::StrayAfterEnd(U"行こう。」"), "a quote's end after a stop");
    Check(!Ocr::StrayAfterEnd(U"行こう。次"), "a word after a stop");
    Check(Ocr::AfterLastEnd(U"行こう。のこ") == 2, "two after the last end");
    Check(Ocr::AfterLastEnd(U"行こう。」") == 0, "a closing quote is text");
    Check(Ocr::SourceId("") == "ocr:cbf29ce484222325", "FNV-1a of nothing");

    // A row with its furigana over it and a mark after it, and a row of Latin letters.
    std::vector<Ocr::Line> lines{
        LineOf(U"しせん", 140, 70, 10),       // furigana over 視線
        LineOf(U"私は視線をそらした。", 100, 82, 20),
        LineOf(U"▼", 310, 82, 20),           // the mark after the text, a line of its own
        LineOf(U"SAVE LOAD", 100, 200, 20),
    };
    const Ocr::Text text = Ocr::Clean(lines, 640, 360);
    Check(text.Joined() == U"私は視線をそらした。", "furigana, the mark and Latin letters dropped: " + Ocr::Utf8(text.Joined()));
    Check(text.Boxes().size() == text.Joined().size(), "a box a character");
    if (!text.Boxes().empty()) {
        Check(std::abs(text.Boxes()[0][0] - 100.0f / 640.0f) < 1e-6f, "boxes are 0-1 of the picture");
    }

    // Upright columns are read from the right.
    std::vector<Ocr::Line> columns{LineOf(U"二行目", 100, 20, 20, true), LineOf(U"一行目", 140, 20, 20, true)};
    Check(Ocr::Clean(columns, 300, 300).Joined() == U"一行目二行目", "columns from the right");
    Check(Ocr::Utf32(Ocr::Utf8(U"視線𠮟a")) == U"視線𠮟a", "UTF-8 there and back");
}

void TestWatch() {
    std::vector<uint32_t> pixels(200 * 100, 0xFF000000u);
    Ocr::Picture picture{200, 100, pixels.data(), 0};
    Ocr::Watch watch(350, 0.006f, 0.004f, 4000);
    auto look = [&] { return Ocr::Signature::Of(picture, 0, 0, 1, 1); };
    Check(watch.See(look(), 0) == Ocr::Watch::Verdict::Wait, "a first look waits to settle");
    Check(watch.See(look(), 400) == Ocr::Watch::Verdict::Read, "still for 350 ms: read");
    Check(watch.See(look(), 500) == Ocr::Watch::Verdict::Wait, "as it was read: nothing");
    for (int x = 0; x < 100; ++x) {
        for (int y = 0; y < 50; ++y) {
            pixels[static_cast<size_t>(y * 200 + x)] = 0xFFFFFFFFu;
        }
    }
    Check(watch.See(look(), 600) == Ocr::Watch::Verdict::Changed, "a change is told once");
    Check(watch.See(look(), 700) == Ocr::Watch::Verdict::Wait, "then waits");
    Check(watch.See(look(), 960) == Ocr::Watch::Verdict::Read, "and reads once still");

    // Outlined white text with a black border on a mid-bright background (same average luma as the
    // background) must still trigger a change when drawn or replaced.
    std::vector<uint32_t> mid(320 * 120, 0xFF28B4D2u); // cyan ~140 luma
    Ocr::Picture cyan{320, 120, mid.data(), 0};
    Ocr::Watch outlined(350, 0.006f, 0.004f, 4000);
    auto look_cyan = [&] { return Ocr::Signature::Of(cyan, 0, 0, 1, 1); };
    Check(outlined.See(look_cyan(), 0) == Ocr::Watch::Verdict::Wait, "outlined: waits initially");
    Check(outlined.See(look_cyan(), 400) == Ocr::Watch::Verdict::Read, "outlined: reads background");
    // Draw alternating black and white pixels (average luma ~128, close to 140) across a text band.
    for (int y = 30; y < 50; ++y) {
        for (int x = 20; x < 220; ++x) {
            mid[static_cast<size_t>(y * 320 + x)] = ((x + y) & 1) ? 0xFFFFFFFFu : 0xFF000000u;
        }
    }
    Check(outlined.See(look_cyan(), 600) == Ocr::Watch::Verdict::Changed, "outlined: detects text whose mean matches background");
    Check(outlined.See(look_cyan(), 1000) == Ocr::Watch::Verdict::Read, "outlined: reads after settling");
}

QImage Frame() {
    QString clip;
    for (QDir dir = QDir::current();; ) {
        if (QFileInfo::exists(dir.filePath(QStringLiteral("home/publish/media/lookup-remember11.gif")))) {
            clip = dir.filePath(QStringLiteral("home/publish/media/lookup-remember11.gif"));
            break;
        }
        if (QFileInfo::exists(dir.filePath(QStringLiteral("publish/media/lookup-remember11.gif")))) {
            clip = dir.filePath(QStringLiteral("publish/media/lookup-remember11.gif"));
            break;
        }
        if (!dir.cdUp()) {
            break;
        }
    }
    QImageReader reader(clip);
    return reader.read().convertToFormat(QImage::Format_RGB32);
}

void TestEngine() {
    const char* folder = std::getenv("READER_OCR_ENGINE_DIR");
    if (!folder || !*folder) {
        std::printf("meikiocr: skipped (READER_OCR_ENGINE_DIR not set)\n");
        return;
    }
    std::string error;
    auto engine = Ocr::MeikiOcr::Open(folder, &error);
    Check(engine != nullptr, "the engine opens: " + error);
    if (!engine) {
        return;
    }
    const QImage whole = Frame();
    Check(!whole.isNull(), "the clip's first frame");
    if (whole.isNull()) {
        return;
    }
    const QImage area = whole.copy(0, whole.height() * 2 / 3, whole.width(), whole.height() - whole.height() * 2 / 3);
    const Ocr::Picture picture{area.width(), area.height(), reinterpret_cast<const uint32_t*>(area.constBits()),
                               static_cast<int>(area.bytesPerLine() / 4)};
    const auto started = std::chrono::steady_clock::now();
    const std::vector<Ocr::Line> lines = engine->Read(picture, &error);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    std::printf("meikiocr on the lower third (%dx%d) in %lld ms:", area.width(), area.height(), static_cast<long long>(took));
    bool found = false;
    for (const Ocr::Line& line : lines) {
        std::printf(" [%s]", Ocr::Utf8(line.Text()).c_str());
        if (line.Text() == U"私は視線をそらし、彼の肩越しへと目を向けた。") {
            found = true;
            bool in_order = true;
            for (size_t i = 1; i < line.glyphs.size(); ++i) {
                in_order = in_order && line.glyphs[i - 1].left < line.glyphs[i].left;
            }
            Check(in_order && !line.upright, "the line's characters from left to right");
        }
    }
    std::printf("\n");
    Check(error.empty(), "no error: " + error);
    Check(found, "the line as Android's test reads it");
    const Ocr::Text cleaned = Ocr::Clean(lines, area.width(), area.height());
    std::printf("cleaned: %s\n", Ocr::Utf8(cleaned.Joined()).c_str());

    // A picture without text has no lines.
    std::vector<uint32_t> blank(320 * 120, 0xFF102040u);
    Check(engine->Read(Ocr::Picture{320, 120, blank.data(), 0}, &error).empty(), "no lines in a plain picture");

    // The whole picture: the same line among whatever else it has.
    const Ocr::Picture all{whole.width(), whole.height(), reinterpret_cast<const uint32_t*>(whole.constBits()),
                           static_cast<int>(whole.bytesPerLine() / 4)};
    bool again = false;
    for (const Ocr::Line& line : engine->Read(all, &error)) {
        again = again || line.Text() == U"私は視線をそらし、彼の肩越しへと目を向けた。";
    }
    Check(again, "the same line in the whole picture");

}

void TestVocr() {
    // VOCR6 as an engine of its own, where READER_OCR_VOCR_DIR names a folder with its models (and
    // READER_OCR_RUNTIME, or the folder, ONNX Runtime).
    const char* folder = std::getenv("READER_OCR_VOCR_DIR");
    if (!folder || !*folder) {
        std::printf("vocr: skipped (READER_OCR_VOCR_DIR not set)\n");
        return;
    }
    std::string error;
    auto engine = Ocr::Vocr::Open(folder, &error);
    Check(engine != nullptr, "VOCR6 opens: " + error);
    const QImage whole = Frame();
    if (!engine || whole.isNull()) {
        return;
    }
    const QImage area = whole.copy(0, whole.height() * 2 / 3, whole.width(), whole.height() - whole.height() * 2 / 3);
    Ocr::Picture picture{area.width(), area.height(), reinterpret_cast<const uint32_t*>(area.constBits()),
                         static_cast<int>(area.bytesPerLine() / 4)};
    picture.frame_width = whole.width();
    picture.frame_height = whole.height();
    std::vector<uint32_t> blank(320 * 120, 0xFF102040u);
    const auto vocr_started = std::chrono::steady_clock::now();
    const std::vector<Ocr::Line> read = engine->Read(picture, &error);
    const auto vocr_took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - vocr_started).count();
    std::printf("vocr on the lower third in %lld ms:", static_cast<long long>(vocr_took));
    bool vocr_found = false;
    for (const Ocr::Line& line : read) {
        std::printf(" [%s]", Ocr::Utf8(line.Text()).c_str());
        if (line.Text() == U"私は視線をそらし、彼の肩越しへと目を向けた。") {
            vocr_found = true;
            bool in_order = true;
            for (size_t i = 1; i < line.glyphs.size(); ++i) {
                in_order = in_order && line.glyphs[i - 1].left < line.glyphs[i].left && line.glyphs[i - 1].right <= line.glyphs[i].left + 1;
            }
            Check(in_order && !line.upright, "VOCR6's characters from left to right, each in its own cell");
            Check(line.glyphs.front().left >= 0 && line.glyphs.back().right <= picture.width, "VOCR6's cells inside the picture");
        }
    }
    std::printf("\n");
    Check(error.empty(), "no VOCR6 error: " + error);
    Check(vocr_found, "VOCR6 reads the line");
    Check(engine->Read(Ocr::Picture{320, 120, blank.data(), 0}, &error).empty(), "VOCR6: no lines in a plain picture");
    // The whole frame: the same line, placed where it is in the frame.
    const Ocr::Picture all{whole.width(), whole.height(), reinterpret_cast<const uint32_t*>(whole.constBits()),
                           static_cast<int>(whole.bytesPerLine() / 4)};
    bool again = false;
    for (const Ocr::Line& line : engine->Read(all, &error)) {
        if (line.Text() == U"私は視線をそらし、彼の肩越しへと目を向けた。") {
            again = line.glyphs.front().top >= whole.height() * 2 / 3 - 4;
        }
    }
    Check(again, "VOCR6: the same line in the whole frame, at its place");
}

void TestSpotterOrder() {
    // Two lines of dialogue in one block, a name above them in another, and a vertical column
    // beside them: blocks that overlap by half across are one row, read from the left.
    using Box = Ocr::Spotter::Box;
    std::vector<Box> boxes{
        {40, 100, 300, 24, false, 9, false, 0, 0, 0},
        {40, 70, 300, 24, false, 9, false, 0, 0, 0},
        {40, 30, 80, 24, false, 9, false, 0, 1, 0},
        {500, 10, 24, 200, true, 9, false, 0, 0, 0},
    };
    Ocr::Spotter::GroupAndOrder(boxes);
    Check(boxes.size() == 4, "spotter: every box kept");
    if (boxes.size() == 4) {
        Check(boxes[0].tag == 1 && boxes[0].y == 30, "spotter: the name first");
        Check(boxes[1].y == 70 && boxes[2].y == 100 && boxes[1].block == boxes[2].block && boxes[1].block != boxes[0].block,
              "spotter: then the two dialogue lines in one block, in order");
        Check(boxes[3].x == 500 && boxes[3].vertical && boxes[3].block == 2, "spotter: the column at the right last");
    }
    int w = 0, h = 0;
    const std::vector<uint8_t> half = Ocr::Spotter::Halve({10, 20, 30, 40, 50, 60}, 3, 2, w, h);
    Check(w == 2 && h == 1 && half.size() == 2 && half[0] == 30 && half[1] == 45, "spotter: halved by the mean of 2 x 2, the last column repeated");
}

void TestDark() {
    // Dark strokes on a light ground are dark text; light strokes on a dark ground are not.
    const int w = 60, h = 20;
    std::vector<uint8_t> dark(w * h, 230), light(w * h, 20);
    for (int y = 6; y < 14; ++y) {
        for (int x = 8; x < 52; x += 3) {
            dark[static_cast<size_t>(y * w + x)] = 20;
            light[static_cast<size_t>(y * w + x)] = 235;
        }
    }
    Check(Ocr::VocrReader::Dark(dark, w, h), "dark text is dark");
    Check(!Ocr::VocrReader::Dark(light, w, h), "light text is not");
}

void TestAreaPad() {
    const Ocr::AreaBox start{0.08f, 0.66f, 0.84f, 0.28f};
    const auto near = [](float a, float b) { return std::fabs(a - b) < 0.002f; };
    const auto run = [](Ocr::AreaPad& pad, const Ocr::AreaPad::Input& input, int frames, Ocr::AreaBox& area) {
        bool changed = false;
        for (int i = 0; i < frames; ++i) {
            changed |= pad.Step(input, 1.0f / 60, 16.0f / 9, area);
        }
        return changed;
    };
    {
        Ocr::AreaPad pad;
        Ocr::AreaBox area = start;
        Check(!run(pad, {}, 60, area), "an area left alone stays");
        Check(!run(pad, {.move_x = 0.1f, .size_y = -0.1f}, 60, area), "a stick's rest is no push");
        Check(run(pad, {.move_y = -1}, 15, area) && near(area.x, start.x) && area.y < start.y - 0.2f && near(area.height, start.height),
              "the left stick moves the area, its size kept");
        run(pad, {.move_x = 1, .move_y = 1}, 300, area);
        Check(near(area.x, 1 - area.width) && near(area.y, 1 - area.height) && near(area.width, start.width), "it stops at the picture's edge");
    }
    {
        Ocr::AreaPad pad;
        Ocr::AreaBox area = start;
        Check(pad.Step({.pad_x = -1}, 1.0f / 60, 1, area) && near(area.x, 0.07f), "a press of the d-pad moves it a hundredth");
        Check(!run(pad, {.pad_x = -1}, 10, area), "and no more until it is held");
        run(pad, {.pad_x = -1}, 60, area);
        Check(near(area.x, 0) && near(area.width, start.width), "held, it goes on to the edge");
    }
    {
        Ocr::AreaPad pad;
        Ocr::AreaBox area = start;
        Check(run(pad, {.size_x = -1}, 30, area) && near(area.x, start.x) && area.width < start.width - 0.2f, "the right stick sizes it from its corner");
        run(pad, {.size_x = 1, .size_y = 1}, 600, area);
        Check(near(area.x, 0) && near(area.y, 0) && near(area.width, 1) && near(area.height, 1), "it grows to the whole picture");
        run(pad, {.size_x = -1, .size_y = -1}, 600, area);
        Check(near(area.width, Ocr::AreaPad::Smallest) && near(area.height, Ocr::AreaPad::Smallest), "and never to nothing");
    }
    {
        Ocr::AreaPad pad;
        Ocr::AreaBox area = start;
        pad.Step({.move_x = -1}, 5, 1, area);
        Check(area.x >= 0.019f, "a stall does not throw it across");
    }
}

} // namespace

// The answers of Screen AI and Google Lens, as their libraries and servers write them, read into
// lines with a box for each character.
void TestAnswers() {
    using Ocr::Proto::Writer;
    // Screen AI: a word of two symbols in a horizontal line, and a vertical line given as one word.
    auto rect = [](int x, int y, int w, int h) { return Writer().Varint(1, x).Varint(2, y).Varint(3, w).Varint(4, h); };
    Writer across;
    across.Message(1, Writer()
                          .Message(1, Writer().Message(1, rect(10, 20, 20, 24)).Bytes(2, "視").Float(3, 0.9f))
                          .Message(1, Writer().Message(1, rect(30, 20, 20, 24)).Bytes(2, "線").Float(3, 0.8f))
                          .Message(2, rect(10, 20, 40, 24))
                          .Bytes(3, "視線"));
    Writer down;
    down.Varint(7, 3).Message(1, Writer().Message(2, rect(200, 10, 24, 72)).Bytes(3, "肩越し").Float(15, 0.7f));
    const std::string screen_ai = Writer().Message(2, across).Message(2, down).Data();
    std::string error;
    std::vector<Ocr::Line> lines = Ocr::ScreenAi::Lines(screen_ai, 0.5, &error);
    Check(error.empty() && lines.size() == 2, "Screen AI: two lines");
    if (lines.size() == 2) {
        Check(lines[0].upright && Ocr::Utf8(lines[0].Text()) == "肩越し", "Screen AI: the vertical line first, read right to left");
        Check(lines[0].glyphs.size() == 3 && lines[0].glyphs[0].top == 20 && lines[0].glyphs[2].bottom == 164, "Screen AI: a word's box shared down its characters");
        Check(!lines[1].upright && Ocr::Utf8(lines[1].Text()) == "視線", "Screen AI: the horizontal line");
        Check(lines[1].glyphs.size() == 2 && lines[1].glyphs[1].left == 60 && lines[1].glyphs[1].right == 100, "Screen AI: symbols' boxes made large again");
    }
    Check(Ocr::ScreenAi::Lines(std::string("\xff\xff\xff"), 1, &error).empty() && !error.empty(), "Screen AI: a broken answer is said");

    // Google Lens: boxes are a word's middle and size as parts of the picture.
    auto word = [](const char* text, float cx, float cy, float w, float h) {
        return Writer().Bytes(2, text).Message(4, Writer().Message(1, Writer().Float(1, cx).Float(2, cy).Float(3, w).Float(4, h)));
    };
    Writer layout;
    layout.Message(1, Writer().Message(2, Writer().Message(1, word("私は", 0.25f, 0.5f, 0.2f, 0.1f)).Message(1, word("視線", 0.5f, 0.5f, 0.2f, 0.1f))));
    layout.Message(1, Writer().Varint(4, 2).Message(2, Writer().Message(1, word("目", 0.9f, 0.5f, 0.05f, 0.1f))));
    const std::string lens = Writer().Message(2, Writer().Message(3, Writer().Message(1, layout))).Data();
    error.clear();
    lines = Ocr::GoogleLens::Lines(lens, 1000, 200, &error);
    Check(error.empty() && lines.size() == 2, "Google Lens: two lines");
    if (lines.size() == 2) {
        Check(Ocr::Utf8(lines[0].Text()) == "私は視線" && lines[0].glyphs.size() == 4, "Google Lens: a line's words");
        Check(lines[0].glyphs[0].left == 150 && lines[0].glyphs[3].right == 600 && lines[0].glyphs[0].top == 90, "Google Lens: boxes in the picture's pixels");
        Check(lines[1].upright && Ocr::Utf8(lines[1].Text()) == "目", "Google Lens: a vertical paragraph");
    }
    const std::string request = Ocr::GoogleLens::Request("PNG", 640, 480, std::string(24, 'a'));
    Check(request.find("PNG") != std::string::npos && request.size() > 30, "Google Lens: the request holds the picture");
}

/// `--vocr FILE...`: each picture's lines as VOCR6 reads the whole of it, one a line: the text and
/// the box its characters cover (x0 y0 x1 y1), to compare with vita-vn-ocr's own pipeline.
int PrintVocr(int argc, char** argv) {
    const char* folder = std::getenv("READER_OCR_VOCR_DIR");
    std::string error;
    auto engine = folder ? Ocr::Vocr::Open(folder, &error) : nullptr;
    if (!engine) {
        std::fprintf(stderr, "VOCR6 does not open (READER_OCR_VOCR_DIR): %s\n", error.c_str());
        return 1;
    }
    for (int i = 2; i < argc; ++i) {
        const QImage image = QImage(QString::fromLocal8Bit(argv[i])).convertToFormat(QImage::Format_RGB32);
        std::printf("== %s\n", argv[i]);
        const Ocr::Picture picture{image.width(), image.height(), reinterpret_cast<const uint32_t*>(image.constBits()),
                                   static_cast<int>(image.bytesPerLine() / 4)};
        for (const Ocr::Line& line : engine->Read(picture, &error)) {
            int x0 = INT32_MAX, y0 = INT32_MAX, x1 = 0, y1 = 0;
            for (const Ocr::Glyph& g : line.glyphs) {
                x0 = std::min(x0, g.left), y0 = std::min(y0, g.top), x1 = std::max(x1, g.right), y1 = std::max(y1, g.bottom);
            }
            std::printf("%d %d %d %d %s\n", x0, y0, x1, y1, Ocr::Utf8(line.Text()).c_str());
        }
        if (!error.empty()) {
            std::printf("error: %s\n", error.c_str());
        }
    }
    return 0;
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--vocr") {
        return PrintVocr(argc, argv);
    }
    TestText();
    TestWatch();
    TestAreaPad();
    TestDark();
    TestAnswers();
    TestEngine();
    TestVocr();
    TestSpotterOrder();
    if (failures) {
        std::fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    std::printf("reader-ocr-tests: all passed\n");
    return 0;
}
