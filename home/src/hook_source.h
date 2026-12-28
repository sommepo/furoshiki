// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Attach the configured hook when the game starts and reattach after a restart.
// Filter each selected dialogue thread independently before forwarding its lines.

#include <optional>
#include <QElapsedTimer>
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
    /// The program it reads, as it was when it was hooked last.
    [[nodiscard]] const std::optional<Hooks::Program>& SeenProgram() const {
        return seen;
    }
    /// Whether Furoshiki's popup over the game has the controller (Hooks::Runner::SetPadHeld).
    void SetPadHeld(bool held) {
        runner.SetPadHeld(held);
    }
    /// What is taken out of the lines from the next one on (line_clean.h).
    void SetClean(const Lines::Cleaning& clean) {
        title.clean = clean;
    }
    /// The last lines as the hook gave them, the newest last.
    [[nodiscard]] const QStringList& Raws() const {
        return raws;
    }
    /// How many lines were handed to the reader.
    [[nodiscard]] qint64 Handed() const {
        return sequence;
    }

signals:
    void StatusChanged();

private:
    /// Looks for the program and hooks it, unless it is hooked.
    void Look();
    void Found(const std::optional<Hooks::Program>& program);
    void Arrived(const Hooks::Thread& thread, const QString& raw);
    void HandOver(const QString& thread_key, const Lines::Feed::Out& out);
    void SettleAll();
    [[nodiscard]] bool Chosen(const Hooks::Thread& thread) const;

    Hooks::Runner runner;
    Lines::Title title;
    QString shared;
    QHash<QString, Lines::Feed> feeds;
    QStringList raws;
    QHash<QString, QString> pending_speaker; ///< The name taken off each thread's pending line
    QHash<QString, qint64> pending_audio; ///< AudioTap position when each thread's pending line began
    QHash<QString, qint64> handed_audio;  ///< AudioTap position of each thread's last handed line
    QTimer settle, look;
    QString waiting; ///< Why it is not hooked now
    bool running{};
    std::optional<Hooks::Program> seen;
    bool reached{};      ///< The engine got into the process since it was started
    bool looking{};      ///< The programs are being listed
    qint64 tried{};      ///< The process hooked last, how often in a row that failed, and when
    int failures{};
    QElapsedTimer failed;
    qint64 sequence{};
};

} // namespace Home
