// SPDX-FileCopyrightText: Flycast Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The controller's buttons that no game uses, for the reader: the four grip buttons on the
// back of a Steam Controller (2026) and its "..." button. They are read here, beside the
// emulator and without its knowing: the emulator maps what a console's controller has, and
// these are not among it, so nothing has to be kept from the game.
//
// Where they come from:
//  - Linux: any controller the system offers whose buttons include the "extra" ones
//    (BTN_TRIGGER_HAPPY1 to 5). That is what the Steam Controller bridge on a Batocera box
//    turns the grips into (sc_bridge.py), and what the kernel calls an Elite pad's paddles.
//  - Linux, the Steam Deck: its controller's own reports (hidraw), read beside Steam, which
//    holds the controller and gives games no grips (its gamepad is an Xbox one). L4, L5, R4
//    and R5 are grips 1 to 4. Nothing is written to the controller.
//  - Windows: the Steam Controller's own reports, read from the device beside whatever else
//    reads it (Steam, or nobody). Nothing is written to the controller.
//
// The same file is in every reader fork.

#include <cstddef>
#include <memory>
#include <QObject>

namespace ReaderUi {

class ReaderPad : public QObject {
    Q_OBJECT

public:
    /// How many buttons there are: the grips are 1 to 4, the "..." button is 5.
    static constexpr int Buttons = 5;

    explicit ReaderPad(QObject* parent = nullptr);
    ~ReaderPad() override;

    /// As if the button had been pressed (for the development channel and for tests).
    void Inject(int button);
    /// The Steam Deck's grips held in one of its controller's reports, as bits (grip 1 is bit
    /// 0): L4, L5, R4, R5 are grips 1 to 4. 0 for any other report. A report as hidraw gives it:
    /// a version (2 bytes), its type (9: the controller's state), its length, a counter
    /// (4 bytes), then 64 bits of buttons (as SDL's SDL_hidapi_steamdeck.c and the kernel's
    /// hid-steam read them).
    static int DeckGrips(const unsigned char* report, std::size_t size) {
        if (size < 16 || report[2] != 0x09) {
            return 0;
        }
        int grips = 0;
        grips |= (report[13] & 0x02) != 0 ? 1 : 0; // L4
        grips |= (report[9] & 0x80) != 0 ? 2 : 0;  // L5
        grips |= (report[13] & 0x04) != 0 ? 4 : 0; // R4
        grips |= (report[10] & 0x01) != 0 ? 8 : 0; // R5
        return grips;
    }
    /// How many controllers with such buttons are being listened to.
    [[nodiscard]] int Sources() const;

signals:
    /// Button 1 to 5 went down.
    void Pressed(int button);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace ReaderUi
