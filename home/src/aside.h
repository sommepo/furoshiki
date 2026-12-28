// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Work that may wait for another program (its window's picture, its processes, its files), done
// beside the window's thread.

#include <functional>
#include <thread>
#include <utility>

#include <QCoreApplication>
#include <QPointer>

namespace Home {

/// Runs `work` on a thread of its own, then hands what it returns to `done` on the main thread,
/// unless `owner` is gone by then. Called on the main thread. A thread each, not a pool's: work
/// that never returns (a game that hangs while its window is pictured) then holds up nothing
/// else, and the program can still end.
template <typename Work, typename Done>
void Aside(QObject* owner, Work work, Done done) {
    std::thread([owner = QPointer<QObject>(owner), work = std::move(work), done = std::move(done)]() mutable {
        auto result = work();
        QCoreApplication* const app = QCoreApplication::instance();
        if (app == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(app, [owner = std::move(owner), done = std::move(done), result = std::move(result)]() mutable {
            if (owner) {
                done(std::move(result));
            }
        }, Qt::QueuedConnection);
    }).detach();
}

} // namespace Home
