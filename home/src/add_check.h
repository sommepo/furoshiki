// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Decides whether a text hook reads a game, by comparing what it says with what OCR reads.
//
// While a game is added, OCR reads the whole window as the player goes through a few lines. Each
// time the text on the screen changes and stands still again, that is one line seen
// (Judge::Screen). While a game is played with OCR, each line that OCR read is one
// (Judge::Read). What a hook engine says meanwhile is kept by thread (Judge::Hook). A thread
// whose text is the text on the screen is the game's dialogue.
//
// Qt Core only: tested by reader-home-tests.

#include <QHash>
#include <QList>
#include <QPair>
#include <QRectF>
#include <QString>
#include <QStringList>

namespace Home::AddCheck {

/// The letters of a text that a hook and OCR should agree on: no spaces, marks or brackets, and
/// full-width letters and figures as the plain ones.
[[nodiscard]] QString Letters(const QString& text);
/// How alike a hook's text and the screen's are, 0 to 1: twice the letters they have in common, in
/// order, of both together. Text a hook gives twice over ("ああめめ") is at most 0.67.
[[nodiscard]] double Likeness(const QString& hook, const QString& screen);

/// A program that is certainly no game (a browser, a chat program), by its file's name. Its
/// window stands after the others and no hook is put into it.
[[nodiscard]] bool NoGame(const QString& program);
/// A window's place in the list: 0 likely a game, 1 not known, 2 no game.
[[nodiscard]] int WindowRank(const QString& title, const QString& program);
/// A window's title without a version at its end: "怪盗の夜 ver1.02" -> "怪盗の夜".
[[nodiscard]] QString NameOf(const QString& window);

/// Where a reading of the whole window has the game's dialogue, with room for a longer line: the
/// block with the most Japanese, the lower one where two are alike. An invalid rectangle where
/// there is no more than a word or two.
[[nodiscard]] QRectF TextArea(const QString& text, const QList<QRectF>& boxes);

class Judge {
public:
    /// The most lines one hook engine is tried with.
    static constexpr int Wanted = 3;
    /// Lines a thread must have said to be the dialogue. One is enough where it is long and
    /// almost the same.
    static constexpr int Enough = 2;
    /// A line of fewer letters than this says nothing about a hook ("……", a name).
    static constexpr int FewestLetters = 4;

    /// Begins again with another engine: the lines counted and what was hooked are forgotten. What
    /// stands on the screen stays, so that it is not taken for a new line.
    void Restart();
    /// How long a text must stand unchanged before it counts (ms): a game that writes its text out
    /// letter by letter is still writing before that.
    static constexpr qint64 Still = 800;
    /// OCR's reading of the whole window, with each code point's place (0-1 of the picture), at a
    /// time in ms. True when a line more was counted.
    bool Screen(const QString& text, const QList<QRectF>& boxes, qint64 at);
    /// A line that OCR read while the game is played. `again`: the last line, now read whole.
    /// False for a line too short to compare, which is not counted.
    bool Read(const QString& text, bool again);
    /// A thread of the hook engine said `text`.
    void Hook(const QString& thread, const QString& text);

    [[nodiscard]] int Lines() const {
        return static_cast<int>(lines.size());
    }
    /// The line counted last, as OCR read it.
    [[nodiscard]] QString Line() const {
        return lines.isEmpty() ? QString() : lines.last().text;
    }
    /// Whether OCR has read any Japanese in the window.
    [[nodiscard]] bool SawText() const {
        return saw;
    }
    /// The thread that said the lines on the screen; empty where none did.
    [[nodiscard]] QString Thread() const;
    /// What that thread said last.
    [[nodiscard]] QString Said(const QString& thread) const;
    /// All that thread said, in order.
    [[nodiscard]] QStringList All(const QString& thread) const;
    /// Each line on the screen that the thread said, beside its words for it: (hook, screen).
    [[nodiscard]] QList<QPair<QString, QString>> Pairs(const QString& thread) const;
    /// The Japanese text that any thread said last.
    [[nodiscard]] const QString& Latest() const {
        return latest;
    }
    /// How many different Japanese texts a thread has said.
    [[nodiscard]] int Count(const QString& thread) const;
    /// Where the lines stand, 0-1 of the picture, with room for a longer one; an invalid
    /// rectangle before a line was counted.
    [[nodiscard]] QRectF Area() const;

private:
    struct Glyph {
        uint letter{};
        QRectF place;
    };
    struct Seen {
        QString text;
        QRectF place;
        double height{}; ///< A letter's height
    };
    struct Said_ {
        QString text;
        int during{}; ///< How many lines were counted when it was said
    };
    /// The Japanese letters of a reading (`all`: every character that has a place).
    [[nodiscard]] static QList<Glyph> GlyphsOf(const QString& text, const QList<QRectF>& boxes, bool all = false);
    [[nodiscard]] static QList<Glyph> Fresh(const QList<Glyph>& before, const QList<Glyph>& now);

    QList<Glyph> standing;  ///< The settled reading the next is compared with
    QList<Glyph> previous;  ///< The reading before this one
    qint64 since{};         ///< When `previous` was first read as it is
    bool settled{};         ///< `standing` holds a reading
    bool saw{};
    QList<Seen> lines;
    QHash<QString, QList<Said_>> threads;
    QStringList order;      ///< The threads as they came
    QString latest;
};

} // namespace Home::AddCheck
