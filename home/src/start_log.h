// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QElapsedTimer>
#include <QtLogging>

namespace Home {

/// Says in the log which steps of the start took long, so that a slow start on one computer can
/// be explained from its log.
class StartLog {
public:
    StartLog() {
        clock.start();
    }
    /// Ends the step that ran since the last call.
    void Step(const char* name) {
        const qint64 took = clock.restart();
        if (took >= Slow) {
            qInfo("start: %s took %lld ms", name, static_cast<long long>(took));
        }
    }

private:
    static constexpr qint64 Slow = 100;
    QElapsedTimer clock;
};

} // namespace Home
