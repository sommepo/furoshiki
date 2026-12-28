// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "add_check.h"

#include <algorithm>
#include <cmath>
#include <vector>
#include <QRegularExpression>
#include "line_clean.h"
#include <QSet>

namespace Home::AddCheck {

namespace {

bool Japanese(char32_t c) {
    return (c >= 0x3041 && c <= 0x3096) || (c >= 0x30A1 && c <= 0x30FA) || (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0x20000 && c <= 0x3FFFF) || c == 0x3005;
}

bool HasJapanese(const QString& text) {
    const auto all = text.toUcs4();
    return std::any_of(all.begin(), all.end(), [](uint c) { return Japanese(c); });
}

/// Letters in common, in order.
int Common(const QList<uint>& a, const QList<uint>& b) {
    std::vector<int> row(static_cast<size_t>(b.size()) + 1, 0);
    for (const uint c : a) {
        int corner = 0;
        for (int j = 0; j < b.size(); ++j) {
            const int above = row[static_cast<size_t>(j) + 1];
            row[static_cast<size_t>(j) + 1] = c == b[j] ? corner + 1 : std::max(above, row[static_cast<size_t>(j)]);
            corner = above;
        }
    }
    return row.back();
}

/// A changed text needs this many new letters: fewer is OCR reading one letter another way.
constexpr int FewestFresh = 3;
/// How alike a thread's text must be to the screen's to be the same line.
constexpr double Alike = 0.72;
/// One line alone is enough where it is this alike and this long.
constexpr double Certain = 0.9;
constexpr int CertainLetters = 8;
/// The longest text of a thread that is compared.
constexpr int Longest = 400;
/// The fewest Japanese letters of a block of text that is taken for the dialogue.
constexpr int FewestInArea = 6;

/// A line's place with room for three rows and for the small readings over the first, and as far
/// to the right as the text begins from the left. `tall`: a letter's height.
QRectF WithRoom(const QRectF& place, double tall) {
    const double left = std::max(0.0, place.left() - tall * 0.8);
    const double right = std::min(1.0, std::max(place.right() + tall * 0.8, 1 - left));
    const double top = std::max(0.0, place.top() - tall);
    const double bottom = std::min(1.0, std::max(place.bottom() + tall * 0.7, place.top() + tall * 5.2));
    return {left, top, right - left, bottom - top};
}

} // namespace

QString Letters(const QString& text) {
    QString out;
    for (const uint c : text.normalized(QString::NormalizationForm_KC).toUcs4()) {
        if (Japanese(c) || (c < 0x80 && QChar(static_cast<char16_t>(c)).isLetterOrNumber())) {
            out.append(QString::fromUcs4(reinterpret_cast<const char32_t*>(&c), 1));
        }
    }
    return out.toLower();
}

double Likeness(const QString& hook, const QString& screen) {
    const QList<uint> a = Letters(hook.left(Longest)).toUcs4(), b = Letters(screen.left(Longest)).toUcs4();
    return a.isEmpty() || b.isEmpty() ? 0 : 2.0 * Common(a, b) / static_cast<double>(a.size() + b.size());
}

namespace {
/// The same for a hook's text with what the game does not show taken out of it. Such a hook can be
/// used, and one that says the plain text comes before it. One that says everything twice comes
/// last, and needs a second line: it is often a hook on drawing, which says other text as well.
double LikenessCleaned(const QString& hook, const QString& screen) {
    constexpr double Tagged = 0.05, Twice = 0.2;
    static const QStringList tags{QStringLiteral("labels"), QStringLiteral("tags"), QStringLiteral("speaker"), QStringLiteral("furigana")};
    static const Lines::Cleaning marked{tags, {}}, twice{tags + QStringList{QStringLiteral("characters"), QStringLiteral("sentences")}, {}};
    double like = Likeness(hook, screen);
    for (const auto& [cleaning, less] : {std::pair(&marked, Tagged), std::pair(&twice, Twice)}) {
        if (like < 1 - less) {
            like = std::max(like, Likeness(Lines::Cleaned(*cleaning, hook), screen) - less);
        }
    }
    return like;
}
} // namespace

bool NoGame(const QString& program) {
    static const QSet<QString> names{
        QStringLiteral("chrome"), QStringLiteral("chromium"), QStringLiteral("msedge"), QStringLiteral("firefox"), QStringLiteral("brave"),
        QStringLiteral("opera"), QStringLiteral("vivaldi"), QStringLiteral("zen"), QStringLiteral("explorer"), QStringLiteral("discord"),
        QStringLiteral("slack"), QStringLiteral("telegram"), QStringLiteral("line"), QStringLiteral("ms-teams"), QStringLiteral("spotify"),
        QStringLiteral("vlc"), QStringLiteral("mpv"), QStringLiteral("steam"), QStringLiteral("steamwebhelper"), QStringLiteral("epicgameslauncher"),
        QStringLiteral("obs64"), QStringLiteral("anki"), QStringLiteral("notepad"), QStringLiteral("notepad++"), QStringLiteral("code"),
        QStringLiteral("windowsterminal"), QStringLiteral("cmd"), QStringLiteral("powershell"), QStringLiteral("pwsh"), QStringLiteral("taskmgr"),
        QStringLiteral("systemsettings"), QStringLiteral("applicationframehost"), QStringLiteral("textinputhost"), QStringLiteral("winword"),
        QStringLiteral("excel"), QStringLiteral("outlook"), QStringLiteral("olk"), QStringLiteral("onenote"), QStringLiteral("obsidian"),
        QStringLiteral("claude"), QStringLiteral("dolphin-file-manager"), QStringLiteral("konsole"), QStringLiteral("plasmashell"), QStringLiteral("nautilus")};
    QString name = program.toLower();
    if (name.endsWith(QStringLiteral(".exe"))) {
        name.chop(4);
    }
    return names.contains(name);
}

int WindowRank(const QString& title, const QString& program) {
    return NoGame(program) ? 2 : HasJapanese(title) ? 0 : 1;
}

QString NameOf(const QString& window) {
    static const QRegularExpression version(QStringLiteral("(?:^|[\\s\\-_(\\[（]+|(?<=[^\\x00-\\x7f]))(?:ver(?:sion)?\\.?\\s*|v)\\d+(?:[._]\\d+)*[a-z]?[)\\]）]?\\s*$"),
                                            QRegularExpression::CaseInsensitiveOption);
    const QString name = window.trimmed();
    const QString plain = QString(name).remove(version).trimmed();
    return plain.isEmpty() ? name : plain;
}

QRectF TextArea(const QString& text, const QList<QRectF>& boxes) {
    struct Block {
        QRectF place;
        double tall{};
        int letters{};
    };
    const QList<uint> all = text.toUcs4();
    if (all.size() != boxes.size()) {
        return {};
    }
    // The letters by height on the screen: one that is near a block belongs to it.
    QList<QRectF> letters;
    for (int i = 0; i < all.size(); ++i) {
        if (Japanese(all[i]) && boxes[i].isValid()) {
            letters.append(boxes[i]);
        }
    }
    std::sort(letters.begin(), letters.end(), [](const QRectF& a, const QRectF& b) { return a.top() < b.top(); });
    QList<Block> blocks;
    for (const QRectF& one : letters) {
        if (blocks.isEmpty() || one.top() - blocks.last().place.bottom() > blocks.last().tall * 1.2) {
            blocks.append({one, one.height(), 0});
        }
        Block& block = blocks.last();
        block.place = block.place.united(one);
        block.tall = std::max(block.tall, one.height());
        ++block.letters;
    }
    const Block* best = nullptr;
    const auto worth = [](const Block& block) { return block.letters * (0.5 + block.place.center().y()); };
    for (const Block& block : blocks) {
        if (block.letters >= FewestInArea && (best == nullptr || worth(block) >= worth(*best))) {
            best = &block;
        }
    }
    return best != nullptr ? WithRoom(best->place, best->tall) : QRectF();
}

QList<Judge::Glyph> Judge::GlyphsOf(const QString& text, const QList<QRectF>& boxes, bool every) {
    QList<Glyph> out;
    const QList<uint> all = text.toUcs4();
    if (all.size() != boxes.size()) {
        return out;
    }
    for (int i = 0; i < all.size(); ++i) {
        if ((every || Japanese(all[i])) && boxes[i].isValid()) {
            out.append({all[i], boxes[i]});
        }
    }
    return out;
}

QList<Judge::Glyph> Judge::Fresh(const QList<Glyph>& before, const QList<Glyph>& now) {
    QList<Glyph> out;
    for (const Glyph& one : now) {
        const bool stood = std::any_of(before.begin(), before.end(), [&](const Glyph& old) {
            return old.letter == one.letter && std::fabs(old.place.center().x() - one.place.center().x()) < one.place.width() * 0.6 &&
                   std::fabs(old.place.center().y() - one.place.center().y()) < one.place.height() * 0.6;
        });
        if (!stood) {
            out.append(one);
        }
    }
    return out;
}

void Judge::Restart() {
    lines.clear();
    threads.clear();
    order.clear();
    latest.clear();
}

bool Judge::Read(const QString& text, bool again) {
    if (Letters(text).size() < FewestLetters) {
        return false;
    }
    if (again && !lines.isEmpty()) {
        lines.last().text = text;
        return true;
    }
    Seen seen;
    seen.text = text;
    lines.append(seen);
    return true;
}

bool Judge::Screen(const QString& text, const QList<QRectF>& boxes, qint64 at) {
    const QList<Glyph> now = GlyphsOf(text, boxes);
    saw = saw || !now.isEmpty();
    // A text still being written, or a picture fading, is another at each reading.
    if (Fresh(previous, now).size() >= FewestFresh || Fresh(now, previous).size() >= FewestFresh) {
        previous = now;
        since = at;
        return false;
    }
    if (at - since < Still) {
        return false;
    }
    if (!settled) {
        standing = now; // what stood there before the player went on
        settled = true;
        return false;
    }
    const QList<Glyph> fresh = Fresh(standing, now);
    if (fresh.size() < FewestFresh) {
        if (now.size() + FewestFresh <= standing.size()) {
            standing = now; // text went away: the same line shown again is a new one
        }
        return false;
    }
    standing = now;
    // The rows that changed, whole: a letter that happens to stand where the same one stood
    // before belongs to the line too.
    QRectF changed;
    double tall = 0;
    for (const Glyph& one : fresh) {
        changed = changed.isNull() ? one.place : changed.united(one.place);
        tall = std::max(tall, one.place.height());
    }
    const QRectF rows(0, changed.top() - tall * 0.25, 1, changed.height() + tall * 0.5);
    Seen seen;
    seen.place = changed;
    seen.height = tall;
    for (const Glyph& one : GlyphsOf(text, boxes, true)) { // with its punctuation
        if (rows.contains(QPointF(std::clamp(one.place.center().x(), 0.0, 1.0), one.place.center().y()))) {
            seen.text.append(QString::fromUcs4(reinterpret_cast<const char32_t*>(&one.letter), 1));
            seen.place = seen.place.united(one.place);
        }
    }
    lines.append(seen);
    return true;
}

void Judge::Hook(const QString& thread, const QString& text) {
    if (!HasJapanese(text)) {
        return;
    }
    if (!threads.contains(thread)) {
        order.append(thread);
    }
    latest = text;
    QList<Said_>& said = threads[thread];
    if (said.isEmpty() || said.last().text != text) {
        said.append({text, Lines()});
    }
}

QString Judge::Thread() const {
    QString best;
    double best_score = 0;
    for (const QString& key : order) {
        const QList<Said_>& said = threads[key];
        int matched = 0;
        bool certain = false;
        double score = 0;
        for (int i = 0; i < lines.size(); ++i) {
            // Said while the line was awaited, or just after it was counted. A hook may give a
            // text box row by row, so what it said meanwhile is tried together too.
            double like = 0;
            QString together;
            for (const Said_& one : said) {
                if (one.during == i) {
                    like = std::max(like, LikenessCleaned(one.text, lines[i].text));
                    together += one.text;
                } else if (one.during == i + 1) {
                    like = std::max(like, LikenessCleaned(one.text, lines[i].text));
                }
            }
            like = std::max(like, Likeness(together, lines[i].text));
            if (like >= Alike) {
                ++matched;
                score += like;
                certain = certain || (like >= Certain && Letters(lines[i].text).size() >= CertainLetters);
            }
        }
        if (matched >= Enough || (matched == 1 && certain)) {
            // Of threads that say the same, the one that says least besides.
            score -= 0.01 * static_cast<double>(std::max<qsizetype>(0, said.size() - lines.size()));
            if (score > best_score) {
                best_score = score;
                best = key;
            }
        }
    }
    return best;
}

QString Judge::Said(const QString& thread) const {
    const QList<Said_> said = threads.value(thread);
    return said.isEmpty() ? QString() : said.last().text;
}

QStringList Judge::All(const QString& thread) const {
    QStringList out;
    for (const Said_& one : threads.value(thread)) {
        out.append(one.text);
    }
    return out;
}

QList<QPair<QString, QString>> Judge::Pairs(const QString& thread) const {
    QList<QPair<QString, QString>> out;
    for (const Seen& line : lines) {
        QString best;
        double like = 0.5; // less is another line
        for (const Said_& one : threads.value(thread)) {
            if (const double now = LikenessCleaned(one.text, line.text); now >= like) {
                like = now;
                best = one.text;
            }
        }
        if (!best.isEmpty()) {
            out.append({best, line.text});
        }
    }
    return out;
}

int Judge::Count(const QString& thread) const {
    QSet<QString> different;
    for (const Said_& one : threads.value(thread)) {
        different.insert(one.text);
    }
    return static_cast<int>(different.size());
}

QRectF Judge::Area() const {
    if (lines.isEmpty()) {
        return {};
    }
    // The last line's place, with those before it that stood at the same height: a choice or a
    // menu elsewhere is not the dialogue.
    const Seen& last = lines.last();
    QRectF place = last.place;
    double tall = last.height;
    for (const Seen& one : lines) {
        if (one.place.top() < last.place.bottom() && one.place.bottom() > last.place.top()) {
            place = place.united(one.place);
            tall = std::max(tall, one.height);
        }
    }
    return WithRoom(place, tall);
}

} // namespace Home::AddCheck
