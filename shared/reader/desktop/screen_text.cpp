// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include "reader/desktop/screen_text.h"

namespace ReaderApp {

namespace {

std::optional<QRectF> CellFrom(const QJsonValue& value) {
    if (!value.isArray()) {
        return std::nullopt;
    }
    const QJsonArray array = value.toArray();
    if (array.size() < 4) {
        return std::nullopt;
    }
    double values[4];
    for (int i = 0; i < 4; ++i) {
        if (!array.at(i).isDouble()) {
            return std::nullopt;
        }
        values[i] = array.at(i).toDouble();
        if (!std::isfinite(values[i])) {
            return std::nullopt;
        }
    }
    if (values[2] < 0 || values[3] < 0) {
        return std::nullopt;
    }
    return QRectF(values[0], values[1], values[2], values[3]);
}

/// The part of `rect` inside `bounds` (possibly empty).
QRectF ClampedTo(const QRectF& rect, const QRectF& bounds) {
    const qreal left = std::clamp(rect.left(), bounds.left(), bounds.right());
    const qreal top = std::clamp(rect.top(), bounds.top(), bounds.bottom());
    const qreal right = std::clamp(rect.right(), bounds.left(), bounds.right());
    const qreal bottom = std::clamp(rect.bottom(), bounds.top(), bounds.bottom());
    return QRectF(QPointF(left, top), QPointF(right, bottom));
}

/// The smallest rectangle around both, also when one of them has no area.
QRectF Union(const QRectF& a, const QRectF& b) {
    return QRectF(QPointF(std::min(a.left(), b.left()), std::min(a.top(), b.top())),
                  QPointF(std::max(a.right(), b.right()), std::max(a.bottom(), b.bottom())));
}

bool Contains(const QRectF& rect, const QPointF& point) {
    return point.x() >= rect.left() && point.x() < rect.right() && point.y() >= rect.top() &&
           point.y() < rect.bottom();
}

/// Room for a pointer left of a row's first and right of its last character, in cells.
constexpr qreal EndRoom = 0.6;
/// Room above the first row (furigana) and below the last, in row heights.
constexpr qreal RoomAbove = 0.6;
constexpr qreal RoomBelow = 0.35;

} // namespace

std::optional<PresentedLine> PresentedLine::Join(const QList<PresentedLine>& lines) {
    if (lines.isEmpty()) {
        return std::nullopt;
    }
    if (lines.size() == 1) {
        return lines.first();
    }
    PresentedLine out = lines.last();
    out.first_backlog_id = lines.first().backlog_id;
    out.joined.clear();
    out.line.audio_position = lines.first().line.audio_position;
    out.line.text.clear();
    out.line.ruby.clear();
    bool one_speaker = true;
    int code_points = 0;
    for (const PresentedLine& each : lines) {
        out.joined.append(each.backlog_id);
        if (!out.line.text.isEmpty()) {
            out.line.text += u'\n';
            ++code_points;
        }
        for (RubySpan span : each.line.ruby) {
            span.start += code_points;
            out.line.ruby.append(span);
        }
        out.line.text += each.line.text;
        code_points += static_cast<int>(each.line.text.toUcs4().size());
        one_speaker = one_speaker && each.line.speaker == lines.first().line.speaker;
    }
    if (!one_speaker) {
        out.line.speaker.clear();
    }
    return out;
}

bool PresentedLine::FollowEachOther(const QList<qint64>& ids, const QList<PresentedLine>& read) {
    qsizetype matched = 0;
    for (const PresentedLine& each : read) {
        if (matched == ids.size()) {
            break;
        }
        if (each.backlog_id == ids.at(matched)) {
            ++matched;
        } else if (matched > 0 && each.backlog_id != ids.at(matched - 1)) {
            return false;
        }
    }
    return matched == ids.size();
}

std::optional<ScreenLayout> ScreenLayout::FromJson(const QByteArray& json) {
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        return std::nullopt;
    }
    const QJsonObject root = document.object();
    ScreenLayout layout;
    layout.window = root.value(QStringLiteral("window")).toString();
    if (layout.window.isEmpty()) {
        return std::nullopt;
    }
    layout.sequence = root.value(QStringLiteral("seq")).toInteger();
    if (root.value(QStringLiteral("closed")).toBool()) {
        layout.closed = true;
        return layout;
    }
    if (!root.value(QStringLiteral("glyphs")).isArray()) {
        return std::nullopt;
    }
    for (const QJsonValue& glyph : root.value(QStringLiteral("glyphs")).toArray()) {
        layout.cells.append(CellFrom(glyph));
    }
    const QJsonArray space = root.value(QStringLiteral("space")).toArray();
    const auto size = [&space](int index, float fallback) {
        const double value = space.at(index).toDouble(0);
        return std::isfinite(value) && value >= 1.0 ? static_cast<float>(value) : fallback;
    };
    layout.screen = LowerWidth() > 0 && root.value(QStringLiteral("screen")).toInt() == 1 ? 1 : 0;
    layout.space_width = size(0, layout.screen == 1 ? LowerWidth() : DefaultWidth());
    layout.space_height = size(1, DefaultHeight());
    layout.box = CellFrom(root.value(QStringLiteral("box")));
    return layout;
}

QList<ScreenText> ScreenTexts::OnScreen() const {
    QList<ScreenText> out;
    for (const QString& window : shown_order) {
        out.append(shown.value(window));
    }
    return out;
}

std::optional<ScreenText> ScreenTexts::PlacementOf(const PresentedLine& presented) const {
    const auto found = shown.constFind(presented.line.window);
    if (found == shown.constEnd() || found->presented.backlog_id != presented.backlog_id) {
        return std::nullopt;
    }
    return *found;
}

bool ScreenTexts::AdoptLine(const PresentedLine& presented) {
    const QString window = presented.line.window;
    if (window.isEmpty()) {
        return false;
    }
    lines.insert(window, presented);
    // A placement shown so far was for the text this one replaces.
    bool changed = shown.remove(window) > 0;
    shown_order.removeAll(window);
    const auto early = waiting.constFind(window);
    if (early != waiting.constEnd() && early->sequence <= presented.line.sequence) {
        const ScreenLayout layout = *early;
        waiting.remove(window);
        if (layout.sequence == presented.line.sequence) {
            shown.insert(window, ScreenText{presented, layout});
            shown_order.append(window);
            changed = true;
        }
    }
    return changed;
}

bool ScreenTexts::ApplyLayout(const ScreenLayout& layout) {
    const QString window = layout.window;
    if (layout.closed) {
        waiting.remove(window);
        shown_order.removeAll(window);
        return shown.remove(window) > 0;
    }
    const auto line = lines.constFind(window);
    if (line != lines.constEnd() && line->line.sequence == layout.sequence) {
        if (!shown.contains(window)) {
            shown_order.append(window);
        }
        shown.insert(window, ScreenText{*line, layout});
        return true;
    }
    if (line == lines.constEnd() || line->line.sequence < layout.sequence) {
        // Its line is still on the way.
        waiting.insert(window, layout);
        return false;
    }
    // For text that has been replaced since.
    return false;
}

bool ScreenTexts::Clear() {
    lines.clear();
    waiting.clear();
    const bool changed = !shown.isEmpty();
    shown.clear();
    shown_order.clear();
    return changed;
}

static std::function<void(float&, float&)>& Bend() {
    static std::function<void(float&, float&)> bend;
    return bend;
}

QRectF PlaceCell(const QRectF& cell, const ScreenLayout& layout, const QRectF& area) {
    const qreal scale_x = area.width() / layout.space_width;
    const qreal scale_y = area.height() / layout.space_height;
    QRectF placed(QPointF(area.left() + cell.left() * scale_x, area.top() + cell.top() * scale_y),
                  QPointF(area.left() + cell.right() * scale_x,
                          area.top() + cell.bottom() * scale_y));
    if (Bend() && area.width() > 0 && area.height() > 0) {
        const QPointF middle = placed.center();
        float x = static_cast<float>((middle.x() - area.left()) / area.width());
        float y = static_cast<float>((middle.y() - area.top()) / area.height());
        Bend()(x, y);
        placed.moveCenter(QPointF(area.left() + x * area.width(), area.top() + y * area.height()));
    }
    return placed;
}

void PlacedText::SetBend(std::function<void(float& x, float& y)> bend) {
    Bend() = std::move(bend);
}

PlacedText::Hit PlacedText::HitTest(const QPointF& point) const {
    for (const Glyph& character : characters) {
        if (Contains(character.touch, point)) {
            return Hit{HitKind::Character, this, &character};
        }
    }
    if (Contains(box, point)) {
        return Hit{HitKind::Box, this, nullptr};
    }
    return Hit{};
}

PlacedText::Hit PlacedText::HitAmong(const QList<PlacedText>& texts, const QPointF& point) {
    for (const PlacedText& text : texts) {
        for (const Glyph& character : text.characters) {
            if (Contains(character.drawn, point)) {
                return Hit{HitKind::Character, &text, &character};
            }
        }
    }
    Hit box;
    for (const PlacedText& text : texts) {
        const Hit hit = text.HitTest(point);
        if (hit.kind == HitKind::Character) {
            return hit;
        }
        if (hit.kind == HitKind::Box && box.kind == HitKind::Outside) {
            box = hit;
        }
    }
    return box;
}

QList<QRectF> PlacedText::Marks(int first, int last) const {
    QList<int> row_order;
    QHash<int, QRectF> by_row;
    for (const Glyph& character : characters) {
        if (character.offset < first || character.offset > last) {
            continue;
        }
        const auto found = by_row.find(character.row);
        if (found == by_row.end()) {
            by_row.insert(character.row, character.drawn);
            row_order.append(character.row);
        } else {
            *found = Union(*found, character.drawn);
        }
    }
    QList<QRectF> out;
    for (const int row : row_order) {
        out.append(by_row.value(row));
    }
    return out;
}

std::optional<PlacedText> PlacedText::Place(const PresentedLine& presented,
                                            const ScreenLayout& layout, const QRectF& area) {
    struct Cell {
        int offset;
        QRectF drawn;
    };
    const QString& text = presented.line.text;
    QList<Cell> cells;
    int offset = 0;
    int index = 0;
    while (offset < text.size() && index < layout.cells.size()) {
        const std::optional<QRectF>& cell = layout.cells.at(index);
        if (cell && cell->width() > 0 && cell->height() > 0) {
            cells.append(Cell{offset, PlaceCell(*cell, layout, area)});
        }
        offset += CharCountAt(text, offset);
        ++index;
    }
    if (cells.isEmpty()) {
        return std::nullopt;
    }

    // Rows: characters follow each other in a row as long as they stay level.
    QList<QList<Cell>> rows;
    for (const Cell& cell : cells) {
        bool level = false;
        if (!rows.isEmpty()) {
            const QRectF& last = rows.last().last().drawn;
            level = std::abs((cell.drawn.top() + cell.drawn.bottom()) -
                             (last.top() + last.bottom())) <
                    std::min(cell.drawn.height(), last.height());
        }
        if (level) {
            rows.last().append(cell);
        } else {
            rows.append(QList<Cell>{cell});
        }
    }

    PlacedText placed;
    placed.window = layout.window;
    placed.presented = presented;
    qreal previous_bottom = 0;
    for (int row_index = 0; row_index < rows.size(); ++row_index) {
        const QList<Cell>& row = rows.at(row_index);
        qreal row_top = row.first().drawn.top();
        qreal row_bottom = row.first().drawn.bottom();
        for (const Cell& cell : row) {
            row_top = std::min(row_top, cell.drawn.top());
            row_bottom = std::max(row_bottom, cell.drawn.bottom());
        }
        const qreal row_height = row_bottom - row_top;
        // The gap above a row belongs to it: that is where its furigana is.
        const qreal top = row_index == 0 ? row_top - row_height * RoomAbove
                                         : std::min(previous_bottom, row_top);
        const qreal bottom =
            row_index == rows.size() - 1 ? row_bottom + row_height * RoomBelow : row_bottom;
        for (int i = 0; i < row.size(); ++i) {
            const QRectF& drawn = row.at(i).drawn;
            const qreal left = i == 0 ? drawn.left() - drawn.width() * EndRoom
                                      : (row.at(i - 1).drawn.right() + drawn.left()) / 2.0;
            const qreal right = i == row.size() - 1
                                    ? drawn.right() + drawn.width() * EndRoom
                                    : (drawn.right() + row.at(i + 1).drawn.left()) / 2.0;
            // Never beyond the game's picture: the borders beside it are not the game's text
            // box.
            const QRectF touch =
                ClampedTo(QRectF(QPointF(left, top), QPointF(right, bottom)), area);
            placed.characters.append(Glyph{row.at(i).offset, row_index, drawn, touch});
        }
        previous_bottom = row_bottom;
    }

    placed.rows = placed.characters.first().touch;
    for (const Glyph& character : placed.characters) {
        placed.rows = Union(placed.rows, character.touch);
    }
    QRectF box = layout.box ? PlaceCell(*layout.box, layout, area) : placed.rows;
    box = Union(box, placed.rows);
    placed.box = ClampedTo(box, area);
    return placed;
}

bool KeptByPopup(const QPointF& point, const PlacedText::Hit& hit, bool popups_word,
                 const QRectF& popup, const QRectF& word_row) {
    if (popup.isEmpty()) {
        return false;
    }
    if (hit.kind == PlacedText::HitKind::Character &&
        (popups_word || popup.contains(hit.glyph->drawn.center()))) {
        return true;
    }
    // The popup sits right above or below its word's row, a few pixels off: the pointer
    // crossing that gap (over the furigana of the word's neighbours) is going to the popup.
    QRectF gap;
    if (popup.bottom() <= word_row.top()) {
        gap = QRectF(QPointF(popup.left(), popup.bottom()), QPointF(popup.right(), word_row.top()));
    } else if (popup.top() >= word_row.bottom()) {
        gap = QRectF(QPointF(popup.left(), word_row.bottom()), QPointF(popup.right(), popup.top()));
    }
    return !gap.isNull() && point.x() >= gap.left() && point.x() <= gap.right() &&
           point.y() >= gap.top() && point.y() <= gap.bottom();
}

namespace WordWalk {

namespace {
/// How many UTF-16 units the character at `offset` takes.
int UnitsAt(const QString& text, int offset) {
    return text.at(offset).isHighSurrogate() && offset + 1 < text.size() ? 2 : 1;
}

/// Something to read: a letter or a digit, of any script (a kanji, a kana, the long vowel mark).
bool Readable(const QString& text, int offset) {
    if (UnitsAt(text, offset) == 2) {
        return QChar::isLetterOrNumber(QChar::surrogateToUcs4(text.at(offset), text.at(offset + 1)));
    }
    return text.at(offset).isLetterOrNumber();
}

bool Drawn(const Word& word) {
    return !word.place.isNull();
}

bool Hiragana(QChar character) {
    return character >= QChar(0x3041) && character <= QChar(0x309F);
}

/// Whether the two kana matched at `offset` are a particle and the start of the next word: 命がかかっている
/// is が and かかっている, though がか is a word too. Only after a noun's last character (a letter
/// that is no hiragana), only where the word after the particle ends at least two characters
/// further than the pair, and never for the pairs that are commonly read together there.
bool ParticleAlone(const QString& text, int offset, int length, const std::function<int(int, int)>& match) {
    static const QString particles = QStringLiteral("がはをにでともへの");
    static const QStringList together{
        QStringLiteral("には"), QStringLiteral("にも"), QStringLiteral("にて"), QStringLiteral("では"),
        QStringLiteral("でも"), QStringLiteral("です"), QStringLiteral("とは"), QStringLiteral("とも"),
        QStringLiteral("とか"), QStringLiteral("との"), QStringLiteral("のは"), QStringLiteral("のが"),
        QStringLiteral("のを"), QStringLiteral("のに"), QStringLiteral("ので"), QStringLiteral("のも"),
        QStringLiteral("への"), QStringLiteral("もの"), QStringLiteral("がち"), QStringLiteral("のみ")};
    if (length != 2 || offset < 1 || offset + 2 >= text.size() || !particles.contains(text.at(offset)) ||
        !Hiragana(text.at(offset + 1)) || Hiragana(text.at(offset - 1)) ||
        !(text.at(offset - 1).isLetter() || text.at(offset - 1).isLowSurrogate()) ||
        together.contains(text.mid(offset, 2))) {
        return false;
    }
    return match(offset + 1, 0) >= 3;
}
} // namespace

QList<Span> Words(const QString& text, const std::function<int(int offset, int most)>& match, int from) {
    QList<Span> words;
    int offset = std::max(0, from);
    while (offset < text.size()) {
        if (!Readable(text, offset)) {
            offset += UnitsAt(text, offset);
            continue;
        }
        int length = match ? match(offset, 0) : 0;
        if (match && ParticleAlone(text, offset, length, match)) {
            length = std::min(match(offset, 1), 1);
        }
        length = std::clamp(length, 0, static_cast<int>(text.size()) - offset);
        if (length <= 0) {
            length = UnitsAt(text, offset);
        }
        words.append({offset, offset + length - 1});
        offset += length;
    }
    return words;
}

bool New(bool not_in_anki, std::optional<qint64> rank, int skip_rank) {
    if (!not_in_anki) {
        return false;
    }
    return !Common(rank, skip_rank);
}

bool Common(std::optional<qint64> rank, int skip_rank) {
    return skip_rank > 0 && rank && *rank >= 1 && *rank <= skip_rank;
}

int Landing(const QList<Word>& words, int text) {
    int first = -1;
    int plain = -1;
    for (int i = 0; i < words.size(); ++i) {
        if (text >= 0 && words.at(i).text != text) {
            continue;
        }
        if (words.at(i).unknown) {
            return i;
        }
        if (first < 0) {
            first = i;
        }
        if (plain < 0 && !words.at(i).common) {
            plain = i;
        }
    }
    return plain >= 0 ? plain : first;
}

int Step(const QList<Word>& words, int at, int by) {
    int any = at;
    for (int i = at + by; by != 0 && i >= 0 && i < words.size(); i += by) {
        if (!Drawn(words.at(i))) {
            continue;
        }
        if (!words.at(i).common) {
            return i;
        }
        if (any == at) {
            any = i;
        }
    }
    return any;
}

int StepUnknown(const QList<Word>& words, int at, int by) {
    for (int i = at + by; by != 0 && i >= 0 && i < words.size(); i += by) {
        if (Drawn(words.at(i)) && words.at(i).unknown) {
            return i;
        }
    }
    return at;
}

int Nearest(const QList<Word>& words, int at, Way way) {
    if (at < 0 || at >= words.size() || !Drawn(words.at(at))) {
        return at;
    }
    const QRectF from = words.at(at).place;
    const bool across = way == Way::Left || way == Way::Right; // the way goes across the picture
    const bool back = way == Way::Left || way == Way::Up;
    // How far `to` is along the way (positive: that way), and how thick a line is there.
    const auto along = [&](const QRectF& to) {
        const qreal by = across ? to.center().x() - from.center().x() : to.center().y() - from.center().y();
        return back ? -by : by;
    };
    const qreal thick = across ? from.width() : from.height();
    // How far `to` is off to the side: nothing while the word's middle is beside it.
    const auto aside = [&](const QRectF& to) {
        const qreal middle = across ? from.center().y() : from.center().x();
        const qreal low = across ? to.top() : to.left();
        const qreal high = across ? to.bottom() : to.right();
        return middle < low ? low - middle : middle > high ? middle - high : 0.0;
    };
    qreal nearest_line = -1;
    for (int i = 0; i < words.size(); ++i) {
        const qreal far = Drawn(words.at(i)) && i != at ? along(words.at(i).place) : 0;
        if (far > thick * 0.5 && (nearest_line < 0 || far < nearest_line)) {
            nearest_line = far;
        }
    }
    if (nearest_line < 0) {
        return at;
    }
    // The closest across in that line, first among its words that are not common.
    const auto closest = [&](bool skip_common) {
        int best = at;
        qreal best_aside = 0;
        qreal best_far = 0;
        for (int i = 0; i < words.size(); ++i) {
            if (i == at || !Drawn(words.at(i)) || (skip_common && words.at(i).common)) {
                continue;
            }
            const qreal far = along(words.at(i).place);
            if (far <= thick * 0.5 || far > nearest_line + thick * 0.5) {
                continue; // not that way, or a line further on
            }
            const qreal off = aside(words.at(i).place);
            if (best == at || off < best_aside || (off == best_aside && far < best_far)) {
                best = i;
                best_aside = off;
                best_far = far;
            }
        }
        return best;
    };
    const int best = closest(true);
    return best != at ? best : closest(false);
}

int Move(const QList<Word>& words, int at, Way way, bool vertical) {
    const Way before = vertical ? Way::Up : Way::Left;
    const Way next = vertical ? Way::Down : Way::Right;
    if (way == before || way == next) {
        return Step(words, at, way == next ? 1 : -1);
    }
    return Nearest(words, at, way);
}

bool Vertical(const QList<QRectF>& cells) {
    int down = 0;
    int along = 0;
    for (qsizetype i = 1; i < cells.size(); ++i) {
        const QPointF by = cells.at(i).center() - cells.at(i - 1).center();
        // The step to the next character of a line; the jump to the next line counts for neither.
        if (std::abs(by.y()) > std::abs(by.x()) && by.y() > 0 && by.y() < cells.at(i).height() * 2) {
            ++down;
        } else if (std::abs(by.x()) > std::abs(by.y()) && by.x() > 0 && by.x() < cells.at(i).width() * 2) {
            ++along;
        }
    }
    return down > along;
}

Span Resized(const QString& text, Span span, int by, int longest) {
    if (span.first < 0 || span.first >= text.size() || span.last < span.first) {
        return span;
    }
    if (by > 0) {
        // A line break is passed over with the character after it: a word may go on on the next row.
        int next = span.last + 1;
        while (next < text.size() && (text.at(next) == QLatin1Char('\n') || text.at(next) == QLatin1Char('\r'))) {
            ++next;
        }
        if (next >= text.size()) {
            return span;
        }
        const int last = next + UnitsAt(text, next) - 1;
        return last - span.first + 1 > longest ? span : Span{span.first, last};
    }
    if (by < 0) {
        // Its last character goes: one unit, or the two of a pair.
        int last = span.last - 1;
        if (last > span.first && text.at(span.last).isLowSurrogate() && text.at(last).isHighSurrogate()) {
            --last;
        }
        if (last >= span.first && !(last == span.first && UnitsAt(text, span.first) == 2)) {
            return {span.first, last};
        }
    }
    return span;
}

} // namespace WordWalk

} // namespace ReaderApp
