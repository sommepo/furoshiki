// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Tries text hooks on a game that OCR is reading. Each hook engine in turn is put into the
// game's program, and what it says is compared with the lines OCR read (add_check.h). An engine
// that has not said the game's text after three lines makes way for the next, and after the last
// one the search ends for that game. A hook that reads it is only reported: OCR goes on until the
// user changes over.
//
// LunaHook is downloaded first where it is missing. Nothing here can stop the reading: an engine
// that crashes or cannot get in counts as one that did not work.

#include <memory>
#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include "add_check.h"
#include "hook_fetch.h"
#include "hook_processes.h"
#include "hook_runner.h"
#include "line_titles.h"

namespace Home {

class HookTry : public QObject {
    Q_OBJECT

public:
    explicit HookTry(QObject* parent = nullptr);

    /// The engines to try with a title: LunaHook, then Textractor where it is downloaded. Without
    /// those in `tried`, and those this computer cannot use.
    [[nodiscard]] static QList<Hooks::Engine> EnginesFor(const QString& shared, const QStringList& tried);
    /// Whether hooks can be tried with a title at all: it names a program, and that is no
    /// emulator, browser or the like.
    [[nodiscard]] static bool CanTry(const Lines::Title& title);

    /// Tries hooks with `title` (its `hooks` is "try") until Stop.
    void Start(const Lines::Title& title, const QString& shared);
    void Stop();
    [[nodiscard]] bool On() const {
        return on;
    }
    /// The title with what was found out: `hooks`, `tried`, and a found hook's engine and threads.
    [[nodiscard]] const Lines::Title& Of() const {
        return title;
    }
    /// OCR read a line. `again`: the line before, now whole.
    void Read(const QString& text, bool again);
    /// "Trying LunaHook, line 2 of 3", "Downloading LunaHook, 42 of 67 MB".
    [[nodiscard]] QString Said() const;

signals:
    /// `Of` has something new to be kept: an engine was tried, a hook was found, or none is left.
    void Learned();

private:
    void Step();
    void Begin(const Hooks::Program& program);
    /// The engine in hand did not work: the next one.
    void Next(const char* why);
    void Judge();
    void Fetch();

    static constexpr qint64 AttachMs = 20000;
    Lines::Title title;
    QString shared;
    bool on{}, looking{};
    QList<Hooks::Engine> engines; ///< Those left, the one in hand first
    Hooks::Runner runner;
    std::unique_ptr<Hooks::Fetch> fetch;
    AddCheck::Judge judge;
    QTimer step, settle;
    QElapsedTimer began;
    qint64 pid{};
};

} // namespace Home
