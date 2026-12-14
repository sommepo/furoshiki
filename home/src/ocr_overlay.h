// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The reader's layer over another program's window (docs/furoshiki-3.md, "A window read by
// OCR"): where the OCR helper says where each character of the line is, the game's own text is
// what is pointed at, as in a game a core plays. A window of its own exactly over the game's
// picture, see-through, always on top, and it takes no clicks or keys: they are the game's.
// So the pointer is asked for, not listened to: the character under it is looked up at once
// with the reader's own lookup (ReaderUi::LookupFlow), the word marked by a rule in the accent.
// Nothing else is drawn: the game draws its text.

#include <memory>
#include <QColor>
#include <QImage>
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include "reader/desktop/screen_text.h"

namespace ReaderUi {
class LookupFlow;
}

namespace Home {

class OcrOverlay : public QWidget {
    Q_OBJECT

public:
    explicit OcrOverlay(QWidget* parent = nullptr);
    ~OcrOverlay() override;

    void SetAccent(const QColor& colour);
    /// The line on the screen and where each of its characters is (one a code point, 0-1 of
    /// the window's picture).
    void SetLine(const ReaderApp::PresentedLine& presented, const QList<QRectF>& boxes);
    /// Where the window's picture is on the screen, and whether the line stands in it now:
    /// shown only with both.
    void SetPlace(const QRect& place, bool on_screen);
    /// The window the layer lies over (Windows::Entry's handle), and the app Steam started its
    /// program as (0 when it did not). Under gamescope the layer and its popup are marked as
    /// that window's each time they are shown (x11_windows.h, ShowOver), or gamescope would not
    /// draw them over it.
    void SetGame(quintptr window, quint32 steam_app);
    [[nodiscard]] quintptr Game() const {
        return game;
    }
    [[nodiscard]] const ReaderApp::PresentedLine& Line() const {
        return line;
    }
    /// Kept hidden whatever its place says (the companion's Layer switch), or shown again where
    /// the next SetPlace puts it.
    void SetHidden(bool hidden);
    [[nodiscard]] bool Hidden() const {
        return hidden;
    }
    /// Whether the popup is up over the game.
    [[nodiscard]] bool PopupShown();
    /// Temporarily hides (true) or restores (false) the popup and word highlight without closing
    /// the popup. Used when capturing a card screenshot under gamescope, which otherwise includes
    /// overlay windows in the capture. The overlay window itself stays active.
    void OutOfSight(bool away);
    /// Under gamescope, returns a clean screenshot of the game window captured for the current
    /// line while the popup was closed (null if not yet captured). Used for card images so the
    /// popup does not need to blink out of sight during capture. Captured by TakeClean once the
    /// line has been visible for a second with the popup closed.
    [[nodiscard]] QImage CleanPicture() const {
        return clean_line == line.backlog_id ? clean : QImage();
    }
    [[nodiscard]] ReaderUi::LookupFlow& Lookups() {
        return *lookups;
    }
    /// Looks up the word at `offset` (UTF-16) of the line: what the pointer over that character
    /// does. False when that character has no place.
    bool LookUpAt(int offset, bool quiet = false);
    /// The middle of the character at `offset` on the screen, or a null point where it has no place.
    [[nodiscard]] QPoint PointOf(int offset) const;
    /// The character under a point of the screen: its offset in the line, or -1.
    [[nodiscard]] int OffsetAt(const QPoint& global) const;
    /// What the layer holds, for a test to read in the log: its place, where the first placed
    /// character's middle is on the screen, the pointer and the character under it, the popup.
    [[nodiscard]] QString Describe() const;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void Hover();
    /// The clean picture of the line shown, taken now; the popup waits until it is.
    void TakeClean();
    /// Under gamescope: marks the layer and the popup, once each is on the display. The popup is
    /// marked again as the pointer comes onto it and leaves it: on it, it takes the pointer (its
    /// buttons, its scrolling) and the keyboard; elsewhere the keys are the game's.
    void JoinGame();
    /// Where the character at `offset` is drawn, in this window; empty when it has no place.
    [[nodiscard]] QRectF BoxOf(int offset) const;
    /// The blur behind a see-through popup, as over a core's game (ReaderController::
    /// UpdateBackdrop): the game's window pictured once the popup shows and again for each line
    /// (Windows::GrabLater: by the compositor where the window's own picture is black), blurred,
    /// and the part the popup stands on handed to it.
    void UpdateBackdrop();

    QColor accent{0xff, 0x4d, 0x2e};
    ReaderApp::PresentedLine line;
    QList<QRectF> boxes;
    QList<int> box_of; ///< For each UTF-16 unit of the text, its code point's box
    int mark_first{-1}, mark_last{-1};
    int hovered{-1};
    QTimer pointer;
    bool hidden{};
    bool away{};       ///< Out of sight for a picture (OutOfSight)
    bool away_popup{}; ///< The popup was up when it went
    QImage clean;           ///< CleanPicture
    qint64 clean_line{-1};  ///< The line it is of
    bool picturing{};       ///< TakeClean's picture is being taken: no popup meanwhile
    QElapsedTimer line_up;  ///< Since the line came
    quintptr game{};
    quint32 game_app{};
    bool joins{};            ///< The display is gamescope's and the layer draws with X11
    quintptr layer_joined{}; ///< The layer's window that is marked since it was last shown (Qt may make it anew)
    quintptr popup_joined{}; ///< The popup's window that is marked since it was last shown
    bool popup_over{};       ///< It is marked as gamescope's override window (the pointer is on it)
    std::unique_ptr<ReaderUi::LookupFlow> lookups;
    QImage backdrop;          ///< The game's window, small and blurred; null until pictured
    QRect backdrop_at;        ///< Where the popup stood when it was last handed its part
    bool backdrop_wanted{};   ///< A picture is due (the popup came up, or a new line)
    bool backdrop_asking{};
};

} // namespace Home
