// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <optional>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QRectF>
#include <QString>
#include <QStringList>
#include "reader/core/console.h"
#include "reader/desktop/stats.h"
#include "reader/desktop/text_line.h"

namespace ReaderApp {

/// A line after it was counted and stored in the backlog.
struct PresentedLine {
    TextLine line;
    LineAccounting accounting;
    qint64 backlog_id{-1};
    /// For several lines joined into one (Join): the oldest's backlog id, else -1.
    qint64 first_backlog_id{-1};
    /// The game's ID for a line out of the backlog; empty for one of the game being read.
    QString game;
    /// For several lines joined into one (Join): their backlog ids, oldest first.
    QList<qint64> joined;

    /**
     * Several lines as one, for a card of an exchange: `lines` oldest first. The text is each
     * line's on a row of its own with the readings kept in place, the speaker the lines' own
     * when they share one, the audio begins where the oldest's did, and the backlog id is the
     * newest's (its picture, and where its audio ends). Nothing for an empty list.
     */
    [[nodiscard]] static std::optional<PresentedLine> Join(const QList<PresentedLine>& lines);
    /// Whether the lines `ids` follow each other in `read`, the lines of this run in the order they
    /// came, with no other line between: only then is one stretch of audio theirs.
    [[nodiscard]] static bool FollowEachOther(const QList<qint64>& ids, const QList<PresentedLine>& read);
};

/**
 * Where the text of a line is in the game's picture, as reported by the game's profile. This
 * is what makes the game's own text something the player can point at.
 */
struct ScreenLayout {
    /// The console's screen, which is what a layout is on unless it says otherwise, and a second
    /// screen's width where the console has one (reader/core/console.h). Asked each time: in a
    /// program that plays several consoles (Reader Home) they are said at run time.
    static float DefaultWidth() { return Reader::ConsoleTraits::ScreenWidth; }
    static float DefaultHeight() { return Reader::ConsoleTraits::ScreenHeight; }
    static float LowerWidth() { return Reader::ConsoleTraits::LowerScreenWidth; }

    /// The TextLine::window this belongs to.
    QString window;
    /// The TextLine::sequence of the line this was reported for.
    qint64 sequence{};
    /// The text is no longer on screen; the other fields are empty.
    bool closed{};
    /// Which of the console's screens the text is on: 0 the (upper) one, 1 the lower one of a
    /// console that has two.
    int screen{};
    /// The size of the picture (of that screen) in the units of the rectangles: a game lays its
    /// screen out in units of its own (often 1280x720 or 1920x1080), whatever it is drawn at.
    float space_width{DefaultWidth()};
    float space_height{DefaultHeight()};
    /// The text box as a whole, when the profile knows it.
    std::optional<QRectF> box;
    /// One entry per Unicode code point of the line's text: the cell the character occupies,
    /// or nothing where nothing is drawn (a line break, a character not yet typed out).
    QList<std::optional<QRectF>> cells;

    /// Parses the engine's layout JSON. Nothing when it is not a layout.
    [[nodiscard]] static std::optional<ScreenLayout> FromJson(const QByteArray& json);
};

/// A line together with where its text is in the game's picture right now.
struct ScreenText {
    PresentedLine presented;
    ScreenLayout layout;
};

/**
 * Keeps track of which lines are on screen and where. A line and the layout reported for it
 * arrive separately and in either order (the line passes through the session's worker first),
 * so whichever comes first waits for the other. One thread only.
 */
class ScreenTexts {
public:
    /// The lines whose text the game is showing, with where each character is, in the order
    /// their windows first showed text.
    [[nodiscard]] QList<ScreenText> OnScreen() const;
    /// Where `presented` is on screen, or nothing when its text is not shown (any more).
    [[nodiscard]] std::optional<ScreenText> PlacementOf(const PresentedLine& presented) const;

    /// `presented` is now the text of its window. True when OnScreen changed.
    bool AdoptLine(const PresentedLine& presented);
    /// A layout arrived from the game. True when OnScreen changed.
    bool ApplyLayout(const ScreenLayout& layout);
    /// Forgets everything. True when OnScreen changed.
    bool Clear();

private:
    QHash<QString, PresentedLine> lines;
    QHash<QString, ScreenLayout> waiting;
    QHash<QString, ScreenText> shown;
    QStringList shown_order;
};

/**
 * The text of one of the game's text boxes as it sits in a view: answers what is under a
 * pointer, and where a word is so that it can be marked. Coordinates are those of the view the
 * game's picture is drawn in.
 */
class PlacedText {
public:
    /// One character of the line.
    struct Glyph {
        /// Index into the line's text (UTF-16), where a lookup would start.
        int offset{};
        int row{};
        /// The cell the game drew the character in.
        QRectF drawn;
        /// What a pointer has to hit: the cell grown to meet its neighbours, the gap above its
        /// row (where the game puts furigana) and some room at the ends of a row.
        QRectF touch;
    };

    enum class HitKind {
        Outside,  ///< Not ours: the game gets the click.
        Box,      ///< In the text box, but on no character.
        Character ///< On a character: `glyph` says which.
    };
    struct Hit {
        HitKind kind{HitKind::Outside};
        const PlacedText* text{};
        const Glyph* glyph{};
    };

    QString window;
    PresentedLine presented;
    /// The text box as far as clicks go: nothing inside it reaches the game.
    QRectF box;
    QList<Glyph> characters;
    /// The rows of text with their margins: what a popup about a word should not cover.
    QRectF rows;

    [[nodiscard]] Hit HitTest(const QPointF& point) const;
    /// What is under a pointer among all the texts on the screen. A character drawn there comes
    /// before another text's margin: one text can go on in the row where another ends.
    [[nodiscard]] static Hit HitAmong(const QList<PlacedText>& texts, const QPointF& point);
    /// One rectangle per row for the characters at [first, last] of the line's text.
    [[nodiscard]] QList<QRectF> Marks(int first, int last) const;

    /**
     * Places `presented`, whose text is laid out as `layout`, where the game's picture is
     * `area`. Nothing when nothing is drawn yet.
     */
    /// The picture may be bent on its way to the screen (the glass of the CRT picture,
    /// crt.h in the reader's core): `bend` moves a place of the picture, measured 0 to 1 from its top
    /// left corner, to where it is seen. Every cell placed from then on is moved with its
    /// middle. Nothing bends until this is set.
    static void SetBend(std::function<void(float& x, float& y)> bend);

    [[nodiscard]] static std::optional<PlacedText> Place(const PresentedLine& presented,
                                                         const ScreenLayout& layout,
                                                         const QRectF& area);
};

/// A rectangle given in the units of `layout`, as drawn where the picture is `area`.
[[nodiscard]] QRectF PlaceCell(const QRectF& cell, const ScreenLayout& layout, const QRectF& area);

/**
 * Hover lookup gating while a popup is open, for a pointer at `point` outside the popup rect
 * (`popup` in matching coordinates; `word_row` is the active word's row, `hit` is the character
 * under the pointer, `popups_word` indicates whether it belongs to the popup's current word).
 * Returns true while the pointer remains over the active word, over a character whose midpoint
 * lies behind the popup, or in the narrow gap between that word's row and the popup, suppressing
 * new lookups. Any other visible word is looked up immediately. Matches PlacedText.keptByPopup on
 * Android.
 */
[[nodiscard]] bool KeptByPopup(const QPointF& point, const PlacedText::Hit& hit, bool popups_word,
                               const QRectF& popup, const QRectF& word_row);

/**
 * Reading with a controller's d-pad instead of a pointer: the words of the texts on screen, and
 * the way from one to the next. A word is what a pointer's lookup finds at its first character
 * (the dictionary's longest match), so what the d-pad marks is what the popup defines. Nothing
 * here knows of a dictionary or a window: the caller says how long the match at a character is
 * and where each word is drawn.
 */
namespace WordWalk {

/// A stretch of a line's text, by its first and last UTF-16 unit.
struct Span {
    int first{};
    int last{};
    bool operator==(const Span&) const = default;
};

/// One word on screen.
struct Word {
    /// Which of the texts on screen it is in (the caller's number).
    int text{};
    Span span;
    /// Where it is drawn (its part on the line it begins on); null while it is not drawn.
    QRectF place;
    /// A word the shoulder buttons stop at (New): not in Anki yet, and not passed over as common.
    bool unknown{};
    /// A word the d-pad passes over (Common): within the d-pad's own frequency threshold.
    bool common{};
};

enum class Way { Left, Right, Up, Down };

/**
 * The words of `text` from `from` on, in order. `match(offset, most)` is how many UTF-16 units the
 * longest word that begins at `offset` covers, 0 for none, looking at no more than `most` units (0:
 * as many as a lookup takes). A particle after a noun is a word of its own where the longest match
 * would take the start of the next word with it (ParticleAlone). The walk goes on from each word's
 * end. A character no word begins at is a word of its own (the popup says there is no entry),
 * unless there is nothing in it to read: a space, a line break, punctuation, a symbol.
 */
[[nodiscard]] QList<Span> Words(const QString& text, const std::function<int(int offset, int most)>& match,
                                int from = 0);
/**
 * True for a word the shoulder buttons stop at: one that is not in Anki (`not_in_anki`) and is
 * not passed over as common. A word is common when its `rank` in the frequency dictionaries is
 * `skip_rank` or lower (1 is the most common word). A word without a rank is never common, and
 * `skip_rank` 0 passes no word over.
 */
[[nodiscard]] bool New(bool not_in_anki, std::optional<qint64> rank, int skip_rank);
/**
 * True for a word the d-pad passes over: its `rank` in the frequency dictionaries is
 * `skip_rank` or lower, whether it is in Anki or not. A word without a rank is never common, and
 * `skip_rank` 0 passes no word over.
 */
[[nodiscard]] bool Common(std::optional<qint64> rank, int skip_rank);
/// Where the cursor waits when a line comes: its first new word (New), else its first word that
/// is not common (Common), else its first word, among those of the text `text` (every text for
/// -1). -1: no word.
[[nodiscard]] int Landing(const QList<Word>& words, int text = -1);
/**
 * The next (by 1) or previous (-1) word that is drawn and not common; when every drawn word that
 * way is common, the next drawn word, so the d-pad never stops while there is a word that way.
 * `at` where there is none.
 */
[[nodiscard]] int Step(const QList<Word>& words, int at, int by);
/// The same among the new words (New).
[[nodiscard]] int StepUnknown(const QList<Word>& words, int at, int by);
/// The drawn word nearest to `at` in the picture that way: in the nearest line that way, the
/// one closest across that is not common, else the one closest across. `at` where there is none.
[[nodiscard]] int Nearest(const QList<Word>& words, int at, Way way);
/**
 * Where the d-pad's `way` leads from `at`. Text in rows: left and right are the previous and
 * next word, up and down the nearest word of the line above or below. In columns (`vertical`)
 * the axes swap: up and down are the previous and next word, left and right the nearest column.
 */
[[nodiscard]] int Move(const QList<Word>& words, int at, Way way, bool vertical);
/// True when the cells (a text's characters in order) run down the picture more than across.
[[nodiscard]] bool Vertical(const QList<QRectF>& cells);
/**
 * `span` one character longer (`by` 1) or shorter (-1) at its end: never shorter than a
 * character, longer than `longest` units, past the text's end or over a line break.
 */
[[nodiscard]] Span Resized(const QString& text, Span span, int by, int longest);

} // namespace WordWalk

} // namespace ReaderApp
