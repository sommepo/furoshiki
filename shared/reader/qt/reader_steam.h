// SPDX-FileCopyrightText: Flycast Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Plays reports of Valve's Steam Controller (2026) that the development channel sends, as if a
// controller had sent them (reader/desktop/steam_bridge has what they mean):
//  - a gamepad made inside the program with SDL's "virtual joystick";
//  - the right pad as the mouse pointer (a trackball) with a click when pressed, the left
//    pad as the wheel with the right mouse button when pressed.
// A real controller is read by home/src/steam_pad.cpp, and its grips by reader_pad.

#include <memory>
#include <QByteArray>
#include <QObject>
#include <QString>

namespace ReaderUi {

class SteamControllerBridge : public QObject {
    Q_OBJECT

public:
    explicit SteamControllerBridge(QObject* parent = nullptr);
    ~SteamControllerBridge() override;

    /// As if a controller had sent this report (for the development channel).
    bool InjectReport(const QByteArray& report);
    /// What it is doing, in a sentence (for the development channel and the log).
    [[nodiscard]] QString Describe() const;

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace ReaderUi
