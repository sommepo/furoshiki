// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "backlog/picture_scroll.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <optional>
#include <set>
#include "anki/card_text.h"
#include "text/font_subset.h"
#include "text/unicode.h"

namespace PictureScroll {

namespace {

// Every length goes by the window's height, so that a column is as many characters long in any window.
// A picture fades out above the place of most games' text boxes, and its darkest parts (on light
// paper its lightest) are the paper's own.
constexpr std::string_view Style = R"css(
* { box-sizing: border-box; }
html {
  writing-mode: vertical-rl; background: var(--paper); color: var(--ink); overflow-y: hidden;
  font: 400 2.75vh/2.05 "Scroll", "Yu Mincho", "Hiragino Mincho ProN", "Noto Serif JP", "Noto Serif CJK JP", serif;
  letter-spacing: .045em; line-break: strict; hanging-punctuation: allow-end; -webkit-text-size-adjust: 100%;
  scrollbar-color: color-mix(in srgb, var(--dim) 50%, transparent) var(--paper);
}
body { margin: 0; height: 100vh; padding: 0 0 0 24vh; }
header { height: 100vh; padding: 17vh 0 0; margin: 0 16vh 0 13vh; }
h1 { margin: 0; max-height: 74vh; font-size: 6.4vh; font-weight: 400; line-height: 1.35; letter-spacing: .1em; text-wrap: balance; word-break: keep-all; overflow-wrap: anywhere; }
h1.long { font-size: 5vh; line-height: 1.55; }
header time { display: block; padding-top: 25vh; margin-right: 2.4vh; font-size: 2vh; line-height: 1.6; letter-spacing: .16em; color: var(--dim); }
.line { position: relative; height: 90vh; margin: 0 0 0 1.35vh; padding: 26vh 0 0; }
.line p { margin: 0; text-wrap: pretty; }
.turn { margin-right: 1.9vh; }
.who { position: absolute; top: 8.5vh; right: 0; height: 16vh; font-size: .78em; line-height: calc(2.05em / .78); letter-spacing: .08em; color: var(--dim); }
.long { line-height: 1.5; font-size: .7em; }
.voiced { cursor: pointer; }
.voiced .who::after, .voiced:not(:has(.who))::before {
  content: ""; display: inline-block; width: .42em; height: .42em; margin-top: .7em; border: 1px solid currentColor; border-radius: 50%;
}
.voiced:not(:has(.who))::before { position: absolute; top: 23vh; right: .82em; margin: 0; font-size: .78em; color: var(--dim); }
.voiced:hover .who, .voiced:focus-visible .who { color: var(--ink); }
.voiced.playing p, .voiced.playing .who, .voiced.playing::before { color: var(--lit); }
.voiced.playing .who::after, .voiced.playing::before { background: currentColor; }
.line:focus { outline: 0; }
.line:focus-visible { outline: 1px solid var(--dim); outline-offset: -3vh .4vh; }
rt { font-size: .48em; line-height: 1; letter-spacing: .04em; color: var(--lit); user-select: none; }
.choice { padding-top: 31vh; }
.choice p { font-size: .9em; color: var(--dim); }
.up { text-combine-upright: all; }
figure { position: relative; z-index: -1; width: max-content; height: 100vh; margin: 0 -9vh 0 -13vh; mix-blend-mode: var(--blend); }
figure img {
  display: block; width: auto; height: 100vh; --across: transparent, rgb(0 0 0 / .06) 4%, rgb(0 0 0 / .22) 8%, rgb(0 0 0 / .48) 13%, rgb(0 0 0 / .76) 18%, rgb(0 0 0 / .94) 24%, #000 30%;
  --down: #000 36%, rgb(0 0 0 / .92) 42%, rgb(0 0 0 / .7) 48%, rgb(0 0 0 / .36) 54%, rgb(0 0 0 / .1) 60%, transparent 65%;
  -webkit-mask: linear-gradient(to right, var(--across)), linear-gradient(to left, var(--across)), linear-gradient(to bottom, var(--down));
  -webkit-mask-composite: source-in; mask: linear-gradient(to right, var(--across)), linear-gradient(to left, var(--across)), linear-gradient(to bottom, var(--down));
  mask-composite: intersect;
}
)css";

// A wheel and the keys go along the scroll; a voiced line plays when it is pressed, and stops when it
// is pressed again.
constexpr std::string_view Script = R"js(
const voice = new Audio(); let on = null;
const stop = () => { voice.pause(); if (on) on.classList.remove("playing"); on = null; };
const press = (line) => {
  const again = line === on; stop(); if (again) return;
  on = line; line.classList.add("playing");
  voice.src = "data:audio/ogg;base64," + document.getElementById("v" + line.dataset.voice).textContent;
  voice.play().catch(stop);
};
voice.addEventListener("ended", stop);
document.addEventListener("click", (event) => {
  const line = event.target.closest(".voiced"); if (line && getSelection().isCollapsed) press(line);
});
const calm = matchMedia("(prefers-reduced-motion: reduce)");
const go = (left) => scrollBy({ left, behavior: calm.matches ? "instant" : "smooth" });
document.addEventListener("keydown", (event) => {
  const line = event.target.closest && event.target.closest(".voiced"), page = innerWidth * .8, all = document.documentElement.scrollWidth;
  if (line && (event.key === "Enter" || event.key === " ")) press(line);
  else if (event.key === " " || event.key === "PageDown") go(event.shiftKey ? page : -page);
  else if (event.key === "PageUp") go(page);
  else if (event.key === "Home") go(all);
  else if (event.key === "End") go(-all);
  else return;
  event.preventDefault();
});
addEventListener("wheel", (event) => {
  if (event.ctrlKey || Math.abs(event.deltaX) >= Math.abs(event.deltaY)) return;
  event.preventDefault(); scrollBy({ left: -event.deltaY * (event.deltaMode ? 40 : 1.5), behavior: "instant" });
}, { passive: false });
)js";

std::string Base64(std::string_view bytes) {
    static constexpr std::string_view signs = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t at = 0; at < bytes.size(); at += 3) {
        const auto byte = [&](std::size_t i) { return at + i < bytes.size() ? static_cast<unsigned char>(bytes[at + i]) : 0u; };
        const unsigned three = byte(0) << 16 | byte(1) << 8 | byte(2);
        out += signs[three >> 18];
        out += signs[three >> 12 & 63];
        out += at + 1 < bytes.size() ? signs[three >> 6 & 63] : '=';
        out += at + 2 < bytes.size() ? signs[three & 63] : '=';
    }
    return out;
}

std::size_t InBase64(std::size_t bytes) {
    return (bytes + 2) / 3 * 4;
}

std::string_view PictureType(std::string_view bytes) {
    if (bytes.starts_with("\x89PNG")) {
        return "image/png";
    }
    if (bytes.starts_with("\xFF\xD8")) {
        return "image/jpeg";
    }
    if (bytes.starts_with("RIFF")) {
        return "image/webp";
    }
    return bytes.size() > 12 && bytes.substr(4, 4) == "ftyp" ? "image/avif" : std::string_view{};
}

bool IsColour(const std::string& colour) {
    return colour.size() == 7 && colour[0] == '#' && colour.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos;
}

/// Of an IsColour.
bool IsDark(const std::string& colour) {
    const auto part = [&](std::size_t at) { return std::stoi(colour.substr(at, 2), nullptr, 16); };
    return part(1) * 299 + part(3) * 587 + part(5) * 114 < 128 * 1000;
}

bool IsBreak(char16_t unit) {
    return unit == u'\n' || unit == u'\r';
}

bool IsLatin(char16_t unit) {
    return (unit >= u'0' && unit <= u'9') || (unit >= u'A' && unit <= u'Z') || (unit >= u'a' && unit <= u'z') ||
           (unit >= 0x00C0 && unit <= 0x024F);
}

bool IsMark(char16_t unit) {
    return unit == u'!' || unit == u'?';
}

/// 来る is read otherwise in most of its forms: by what follows 来 in the line. Empty where that says nothing.
std::string ComeReading(char16_t next) {
    if (std::u16string_view(u"るれ").find(next) != std::u16string_view::npos) {
        return "く";
    }
    if (std::u16string_view(u"たてまちそ").find(next) != std::u16string_view::npos) {
        return "き";
    }
    return std::u16string_view(u"なよいらさず").find(next) != std::u16string_view::npos ? "こ" : "";
}

struct Reading {
    std::size_t first{}, end{};
    std::string text;
};

/// The readings of a line's looked-up words, over the kanji that they are for, in the form the word
/// has there: 食べた of 食べる, たべる has た over 食.
std::vector<Reading> Readings(const std::u16string& text, const std::vector<Word>& words) {
    std::vector<Reading> out;
    for (const Word& word : words) {
        if (word.first < 0 || word.last < word.first || static_cast<std::size_t>(word.last) >= text.size() || word.reading.empty()) {
            continue;
        }
        std::size_t at = static_cast<std::size_t>(word.first);
        const std::size_t end = static_cast<std::size_t>(word.last) + 1;
        std::vector<Reading> mine;
        for (const Anki::Furigana& part : Anki::DistributeFurigana(word.expression, word.reading)) {
            const std::size_t first = at;
            const std::u16string wanted = Text::ToUtf16(part.text);
            std::size_t have = 0;
            for (; at < end && have < wanted.size() && (IsBreak(text[at]) || text[at] == wanted[have]); ++at) {
                have += IsBreak(text[at]) ? 0 : 1;
            }
            if (have < wanted.size()) {
                break;
            }
            if (part.reading) {
                std::string reading = *part.reading;
                if (part.text == "来" && word.expression.ends_with("来る")) {
                    reading = ComeReading(at < end ? text[at] : u'\0');
                }
                if (!reading.empty()) {
                    mine.push_back({first, at, reading});
                }
            }
        }
        for (Reading& reading : mine) {
            const bool taken = std::any_of(out.begin(), out.end(), [&](const Reading& one) { return one.first < reading.end && reading.first < one.end; });
            if (!taken) {
                out.push_back(std::move(reading));
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const Reading& a, const Reading& b) { return a.first < b.first; });
    return out;
}

/// `text` from `at` to `end` as HTML: the game's line breaks gone (or, with `rows`, kept), one or two
/// digits and !? upright.
std::string Upright(const std::u16string& text, std::size_t at, std::size_t end, bool rows = false) {
    std::string out;
    std::u16string plain;
    const auto flush = [&] {
        out += Anki::EscapeHtml(Text::ToUtf8(plain));
        plain.clear();
    };
    while (at < end) {
        if (IsBreak(text[at])) {
            const char16_t before = at > 0 ? text[at - 1] : u'\0', after = at + 1 < text.size() ? text[at + 1] : u'\0';
            if (rows && text[at] == u'\n') {
                flush();
                out += "<br>";
            } else if (IsLatin(before) && IsLatin(after)) {
                plain += u' ';
            }
            ++at;
            continue;
        }
        const auto run = [&](auto&& of) {
            std::size_t stop = at;
            while (stop < end && of(text[stop])) {
                ++stop;
            }
            return stop - at;
        };
        const std::size_t latin = run(IsLatin), digits = run([](char16_t unit) { return unit >= u'0' && unit <= u'9'; }), marks = run(IsMark);
        if ((digits > 0 && digits <= 2 && digits == latin) || (marks > 0 && marks <= 2)) {
            flush();
            const std::size_t count = std::max(digits, marks);
            out += "<span class=\"up\">" + Text::ToUtf8(text.substr(at, count)) + "</span>";
            at += count;
            continue;
        }
        const std::size_t count = std::max<std::size_t>({latin, marks, 1});
        plain += text.substr(at, count);
        at += count;
    }
    flush();
    return out;
}

std::string Words(const Line& line) {
    std::string out;
    std::size_t at = 0;
    for (const Reading& reading : Readings(line.text, line.words)) {
        out += Upright(line.text, at, reading.first, line.choice);
        out += "<ruby>" + Upright(line.text, reading.first, reading.end) + "<rt>" + Anki::EscapeHtml(reading.text) + "</rt></ruby>";
        at = reading.end;
    }
    return out + Upright(line.text, at, line.text.size(), line.choice); // an answer to a row
}

/// Each line once. A game that knows its lines says which one is there again (a save loaded, a menu
/// closed over it); without that, only the same words soon after are taken for it. What the second
/// time has and the first had not (a looked-up word, the voice) goes to the first.
std::vector<Line> Once(std::vector<Line> lines) {
    constexpr std::size_t Near = 30, ShortWords = 6;
    std::vector<Line> out;
    for (Line& line : lines) {
        if (Text::Trimmed(Text::ToUtf8(line.text)).empty()) {
            continue;
        }
        std::size_t distance = 0;
        const auto same = std::find_if(out.rbegin(), out.rend(), [&](const Line& one) {
            ++distance;
            if (one.text != line.text || one.speaker != line.speaker || one.choice != line.choice) {
                return false;
            }
            return line.source.empty() || one.source.empty() ? distance == 1 || (distance <= Near && line.text.size() >= ShortWords)
                                                             : one.source == line.source;
        });
        if (same == out.rend()) {
            out.push_back(std::move(line));
            continue;
        }
        same->words.insert(same->words.end(), std::make_move_iterator(line.words.begin()), std::make_move_iterator(line.words.end()));
        if (same->voice.empty()) {
            same->voice = std::move(line.voice);
        }
    }
    return out;
}

/// Voices and then pictures left out from the oldest on, until the rest fits.
void Fit(std::vector<Line>& lines, std::size_t most) {
    std::size_t size = 0;
    for (const Line& line : lines) {
        size += InBase64(line.voice.size()) + InBase64(line.picture.size());
    }
    for (std::string Line::*part : {&Line::voice, &Line::picture}) {
        for (Line& line : lines) {
            if (size <= most) {
                return;
            }
            size -= InBase64((line.*part).size());
            (line.*part).clear();
        }
    }
}

void AddCharacters(std::set<char32_t>& out, std::string_view text) {
    for (std::size_t at = 0; at < text.size();) {
        out.insert(Text::Next(text, at));
    }
}

std::string Number(int value) {
    static constexpr std::array<std::string_view, 10> digits{"", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
    const auto tens = static_cast<std::size_t>(std::clamp(value, 0, 99) / 10), ones = static_cast<std::size_t>(std::clamp(value, 0, 99) % 10);
    return std::string(tens > 1 ? digits[tens] : std::string_view{}) + (tens > 0 ? "十" : "") + std::string(digits[ones]);
}

} // namespace

std::string InKanji(const Date& date) {
    static constexpr std::array<std::string_view, 10> digits{"〇", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
    std::string out;
    for (const char digit : std::to_string(std::max(date.year, 0))) {
        out += digits[static_cast<std::size_t>(digit - '0')];
    }
    return out + "年" + Number(date.month) + "月" + Number(date.day) + "日";
}

bool OtherScene(std::string_view rgb, std::string_view before) {
    constexpr int Different = 15; // of 255, on the average of the three colours: a dark room is another scene than the lit one
    constexpr unsigned char Black = 24;
    constexpr std::size_t Size = static_cast<std::size_t>(Side) * Side * 3;
    if (rgb.size() != Size) {
        return false;
    }
    const auto [least, most] = std::minmax_element(rgb.begin(), rgb.end(), [](char a, char b) { return static_cast<unsigned char>(a) < static_cast<unsigned char>(b); });
    if (static_cast<unsigned char>(*most) - static_cast<unsigned char>(*least) < 16) {
        return false; // the picture is black between two scenes, or white
    }
    std::size_t bright = 0;
    for (std::size_t at = 0; at < Size; at += 3) {
        bright += std::any_of(rgb.begin() + static_cast<std::ptrdiff_t>(at), rgb.begin() + static_cast<std::ptrdiff_t>(at) + 3,
                              [](char one) { return static_cast<unsigned char>(one) > Black; });
    }
    if (bright * 8 < Size / 3) {
        return false; // next to nothing on black
    }
    if (before.size() != Size) {
        return true;
    }
    std::size_t changed = 0;
    for (std::size_t at = 0; at < Size; at += 3) {
        int difference = 0;
        for (std::size_t i = at; i < at + 3; ++i) {
            difference += std::abs(static_cast<unsigned char>(rgb[i]) - static_cast<unsigned char>(before[i]));
        }
        changed += difference > Different * 3 ? 1 : 0;
    }
    return changed * 20 > static_cast<std::size_t>(Side) * Side * 11;
}

Colours PaperColours() {
    return {"#f4f1ea", "#22242a", "#6a6c74", "#2b5a9e"};
}

Colours DarkColours() {
    return {"#16181d", "#dcdad4", "#8f9199", "#8fb4e8"};
}

std::string Html(std::string_view title, const Date& date, const Colours& colours, std::vector<Line> lines, std::string_view font,
                 std::size_t most_bytes) {
    lines = Once(std::move(lines));
    Fit(lines, most_bytes);

    constexpr std::size_t LongTitle = 14;
    const std::u16string name = Text::ToUtf16(title);
    std::string body = "<header><h1" + std::string(name.size() > LongTitle ? " class=\"long\"" : "") + ">" + Upright(name, 0, name.size()) + "</h1><time>" + InKanji(date) + "</time></header>\n";
    std::string voices;
    std::set<char32_t> characters;
    AddCharacters(characters, title);
    AddCharacters(characters, InKanji(date));
    const Line* last = nullptr;
    int voice = 0;
    for (const Line& line : lines) {
        if (const std::string_view type = PictureType(line.picture); !type.empty()) {
            body += "<figure><img alt=\"\" decoding=\"async\" src=\"data:" + std::string(type) + ";base64," + Base64(line.picture) + "\"></figure>\n";
            last = nullptr;
        }
        AddCharacters(characters, line.speaker);
        AddCharacters(characters, Text::ToUtf8(line.text));
        for (const Word& word : line.words) {
            AddCharacters(characters, word.reading);
        }
        const bool turn = last == nullptr || last->speaker != line.speaker || last->choice != line.choice;
        body += "<div class=\"line";
        body += turn ? " turn" : "";
        body += line.choice ? " choice" : "";
        if (!line.voice.empty()) {
            body += " voiced\" role=\"button\" tabindex=\"0\" data-voice=\"" + std::to_string(++voice);
            voices += "<script type=\"text/plain\" id=\"v" + std::to_string(voice) + "\">" + Base64(line.voice) + "</script>\n";
        }
        body += "\">";
        if (!line.speaker.empty() && (turn || !line.voice.empty())) {
            // The name again on a voiced line: the mark that it can be heard stands under it.
            const std::u16string who = Text::ToUtf16(line.speaker);
            body += std::string("<span class=\"who") + (who.size() > 6 ? " long" : "") + "\">" + Upright(who, 0, who.size()) + "</span>";
        }
        body += "<p>" + Words(line) + "</p></div>\n";
        last = &line;
    }

    const auto colour = [](const std::string& wanted, const std::string& otherwise) { return IsColour(wanted) ? wanted : otherwise; };
    std::string out = "<!DOCTYPE html>\n<html lang=\"ja\">\n<head>\n<meta charset=\"utf-8\">\n"
                      "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; img-src data:; media-src data:; font-src data:; "
                      "style-src 'unsafe-inline'; script-src 'unsafe-inline'\">\n"
                      "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>" +
                      Anki::EscapeHtml(title) + "</title>\n<style>\n";
    if (const std::string small = font.empty() ? std::string() : Text::FontSubset(font, characters); !small.empty()) {
        out += "@font-face { font-family: \"Scroll\"; src: url(data:font/ttf;base64," + Base64(small) + ") format(\"truetype\"); }\n";
    }
    const Colours usual = PaperColours();
    const std::string paper = colour(colours.paper, usual.paper);
    out += ":root { --paper: " + paper + "; --ink: " + colour(colours.ink, usual.ink) + "; --dim: " +
           colour(colours.dim, usual.dim) + "; --lit: color-mix(in srgb, " + colour(colours.accent, usual.accent) + " 50%, var(--ink)); --blend: " +
           (IsDark(paper) ? "lighten" : "multiply") + "; }";
    out += Style;
    out += "</style>\n</head>\n<body>\n" + body + voices + "<script>" + std::string(Script) + "</script>\n</body>\n</html>\n";
    return out;
}

} // namespace PictureScroll
