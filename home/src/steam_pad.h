// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Valve's Steam Controller (2026) in Furoshiki itself, without Steam: the same bridge the
// cores play (reader/desktop/steam_bridge.h), so that the pads feel here as they will in a game and a
// slider is felt the moment it moves. The right pad is the pointer, the left the wheel, the
// buttons are the menu's keys. Windows only (elsewhere this does nothing), only while Steam
// is not running, and only while Furoshiki is the window in use: a reader app that was
// started plays the controller itself.

#include <memory>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include "reader/desktop/steam_bridge.h"

namespace Home {

/// The shared settings' "steam" as the bridge's tuning (what the reader apps make of it).
[[nodiscard]] ReaderApp::SteamBridge::Tuning TuningOf(const QJsonObject& steam);

/// When Windows is asked which devices it has, to find the controller: at the start and a few
/// times after a device was connected (one that has just come may not answer yet), not over and
/// over on a computer without one. Once one was found it is looked for all the while, so that it
/// comes back by itself after it slept, went, or was Steam's.
class SteamLooks {
public:
    static constexpr int Tries = 3;
    /// A device was connected.
    void Connected() {
        left = Tries;
    }
    /// The program's window came to the front.
    void InFront() {
        if (owed) {
            owed = false;
            left = left > 0 ? left : 1;
        }
    }
    /// Whether to look now; counts the look.
    bool Take() {
        if (found || waits) {
            return true;
        }
        if (left == 0) {
            return false;
        }
        --left;
        return true;
    }
    /// What a look came to. `allowed`: Steam does not run. `known`: a controller was found on
    /// this computer before.
    void Took(bool any, bool allowed, bool known) {
        found = found || any;
        waits = !allowed && known;
        owed = !allowed;
    }
    /// Whether another look is to come without anything happening first.
    [[nodiscard]] bool More() const {
        return found || waits || left > 0;
    }

private:
    int left{Tries};
    bool found{}, waits{}, owed{};
};

class SteamPad : public QObject {
    Q_OBJECT

public:
    explicit SteamPad(QObject* parent = nullptr);
    ~SteamPad() override;

    /// Whether the controller is Furoshiki's to play now (its window is the one in use
    /// and no app it started is running).
    void SetActive(bool active);
    void SetTuning(const ReaderApp::SteamBridge::Tuning& tuning);
    /// While a game plays in this program's window: the controller's buttons and sticks are
    /// the game's (ButtonChanged, AxisChanged), not the menu's keys; its pads still move the
    /// pointer.
    void SetGameMode(bool on);
    /// Whether a Steam Controller is connected to the bridge now (Windows only; never elsewhere).
    [[nodiscard]] bool Connected() const;
    /// Whether this computer has pads for this program to play: a Steam Controller was found, now
    /// or at an earlier start (Windows), or the Steam Deck's own are played (Linux). Their
    /// settings are shown then.
    [[nodiscard]] bool Found() const;
    /// What it is doing, in a sentence (the Settings page shows it).
    [[nodiscard]] QString Describe() const;

signals:
    /// Found() has changed.
    void FoundChanged();
    /// A button of the controller as a key of the menu (Qt::Key), from the reading thread.
    void KeyPressed(int key);
    /// In game mode: a button (ReaderApp::SteamBridge::Button, SDL's order) went down or up, or
    /// an axis (SteamBridge::Axis) moved; from the reading thread.
    void ButtonChanged(int button, bool down);
    void AxisChanged(int axis, int value);
    /// One of the controller's back buttons (1 to 4 the grips, 5 the "..." button) went down or up,
    /// in game mode or not; from the reading thread.
    void BackChanged(int button, bool down);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace Home
