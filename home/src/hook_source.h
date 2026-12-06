// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A title read by a hook Furoshiki starts itself (docs/hooks.md; docs/furoshiki-3.md, 9): a
// reading source as line_source.h is, whose lines come from an engine run against the game's
// process (hook_runner.h). The title remembers its engine, its script or hook codes, its
// program's name and the threads that are its dialogue (line_titles.h). While it is read the
// program is looked for; when it runs it is hooked, and hooked again when it was closed and
// started anew. The chosen threads' lines go through the lines' rules (line_feed.h), each
// thread by itself, and then the way a core's lines go.

#include <QHash>
#include <QTimer>
#include "hook_runner.h"
#include "line_feed.h"
#include "line_titles.h"
#include "reader/qt/reader_session.h"

namespace Home {

class HookSource : public ReaderUi::ReadingSource {
    Q_OBJECT

public:
    explicit HookSource(QObject* parent = nullptr);

    [[nodiscard]] About Describe() const override;

    bool Start(const Lines::Title& title, const QString& shared, QString& error);
    void Stop();
    [[nodiscard]] bool Running() const {
        return running;
    }
    [[nodiscard]] const QString& GameId() const {
        return title.id;
    }
    /// The title it reads, as it was started with.
    [[nodiscard]] const Lines::Title& Of() const {
        return title;
    }
    [[nodiscard]] const QString& Title() const {
        return title.title;
    }
    /// "TEXT HOOK · AGENT", for the strip's head.
    [[nodiscard]] QString Label() const;
    /// Concise status string for logs and tests (e.g. "waiting for game.exe", "hooked · game.exe", or an error).
    [[nodiscard]] QString Status() const;
    /// Human-readable status sentence for display in the UI.
    [[nodiscard]] QString Said() const;
    [[nodiscard]] const Hooks::Runner& Engine() const {
        return runner;
    }
    /// Whether Furoshiki's popup over the game has the controller (Hooks::Runner::SetPadHeld).
    void SetPadHeld(bool held) {
        runner.SetPadHeld(held);
    }
    /// How many lines were handed to the reader.
    [[nodiscard]] qint64 Handed() const {
        return sequence;
    }
    /// Whether this title's lines come with their places (a game module of ../pc/, the dev
    /// line's): its layer over the game, no strip and no OCR.
    [[nodiscard]] bool Placing() const {
        return placing;
    }
    /// The places of the line handed over last, a box a code point, 0-1 of the game's own view.
    [[nodiscard]] const QList<QRectF>& Boxes() const {
        return boxes;
    }
    /// The game's own view, in its pixels, that the boxes are of.
    [[nodiscard]] QSize View() const {
        return view;
    }
    /// Whether that line is on the game's screen now.
    [[nodiscard]] bool OnScreen() const {
        return on_screen;
    }

signals:
    void StatusChanged();
    /// The line handed over last came onto the screen or left it.
    void ScreenChanged();

private:
    void Look();
    void Arrived(const Hooks::Thread& thread, const QString& text);
    void ArrivedPlaced(const Hooks::Event& event);
    void HandOver(const QString& thread_key, const Lines::Feed::Out& out);
    void SettleAll();
    [[nodiscard]] bool Chosen(const Hooks::Thread& thread) const;

    Hooks::Runner runner;
    Lines::Title title;
    QString shared;
    QHash<QString, Lines::Feed> feeds;
    QHash<QString, qint64> pending_audio; ///< AudioTap position when each thread's pending line began
    QHash<QString, qint64> handed_audio;  ///< AudioTap position of each thread's last handed line
    QTimer settle, look;
    QString waiting; ///< Why it is not hooked now
    bool running{};
    qint64 sequence{};
    bool placing{}, on_screen{};
    QList<QRectF> boxes;
    QSize view;
    QString placed_last;    ///< The text of the placed line handed over last, for a page that grows
    qint64 placed_audio{-1}; ///< AudioTap position when the current placed page began
};

} // namespace Home
