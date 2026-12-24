// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <mutex>
#include <optional>
#include <QFile>
#include <QString>

namespace Home {

/// A savestate's picture on its way. The core answers for the state and for the picture apart, on
/// its own thread and in either order. The picture is written beside the slot's old one (`staged`)
/// and takes its place once both answers are there and the state was written.
class StatePictureFile {
public:
    StatePictureFile(QString picture_, QString staged_) : picture{std::move(picture_)}, staged{std::move(staged_)} {}

    [[nodiscard]] const QString& Staged() const {
        return staged;
    }

    /// The picture was written to Staged(), or there is none to come.
    void Grabbed() {
        const std::scoped_lock guard{lock};
        grabbed = true;
        Settle();
    }

    /// The state was written (`saved`), or the slot still holds the one its old picture shows.
    void StateDone(bool saved) {
        const std::scoped_lock guard{lock};
        if (state.has_value()) {
            return;
        }
        state = saved;
        if (saved) {
            QFile::remove(picture); // it shows another moment, also when no new one comes
        }
        Settle();
    }

private:
    void Settle() {
        if (!grabbed || !state.has_value()) {
            return;
        }
        if (!*state) {
            QFile::remove(staged);
        } else if (QFile::exists(staged)) {
            QFile::remove(picture);
            QFile::rename(staged, picture);
        }
    }

    const QString picture;
    const QString staged;
    std::mutex lock;
    bool grabbed = false;
    std::optional<bool> state;
};

} // namespace Home
