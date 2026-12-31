// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include "reader/desktop/dictionary.h"
#include "reader/desktop/screen_text.h"
#include "reader/qt/host.h"
#include "reader/qt/open_line_view.h"
#include "text/told_readings.h"

namespace ReaderUi {

class ReaderController;

/**
 * "Open up the line": while its button is held the game waits, and the line on screen makes room
 * for a reading and a short meaning at each word that is new to the player. A tap keeps it open
 * until the next press. Main thread; the picture and the words are worked out on others.
 */
class OpenLineFlow : public QObject {
    Q_OBJECT

public:
    OpenLineFlow(ReaderController* controller_, const EmulatorHost* host_, QWidget* window_);
    ~OpenLineFlow() override;

    /// The action's button went down: opens the line, or closes the open one.
    void Press();
    /// It went up: closes the line, unless it was only tapped.
    void Release();
    /// For the development channel: an open line stands still at `at` of its way, from 0 to 1.
    void StandAt(qreal at);
    /// The same: the letters are set in our own type from now on, as if they could not be cut out.
    void OwnType(bool on) {
        own_type = on;
    }
    /// A line came on the screen: it opens when the button is held for it already, or was tapped just now.
    void LineCame();
    /// Another button was pressed: a tap no longer waits for a line.
    void Forget() {
        waits = held && waits;
    }
    /// The press just made came from something that says nothing of a release: it is a tap.
    void Tap() {
        held = false;
    }
    /// The letters go back and the game goes on. `at_once`: without the way back.
    void Close(bool at_once = false);

    /// From the press until the letters are back in their places.
    [[nodiscard]] bool IsActive() const {
        return state != State::Off;
    }
    /// The line is open, or about to be: the next press of anything closes it.
    [[nodiscard]] bool IsOpen() const {
        return state == State::Asking || state == State::Open;
    }
    /// Its button is down: the line closes when that is let go, and not before.
    [[nodiscard]] bool IsHeld() const {
        return held && IsOpen();
    }
    /// It has stopped the game.
    [[nodiscard]] bool IsHolding() const {
        return paused && state == State::Open;
    }
    /// Puts the letters of the open line where they are now, for whatever is pointed at.
    void Place(QList<ReaderApp::PlacedText>& placed) const;
    /// For the development channel.
    [[nodiscard]] QString Said() const;

    /// What is to be opened: a text on screen, and the character of it the player is at (an offset
    /// into its text, -1 for none). Asked at each press.
    struct Pick {
        ReaderApp::PlacedText text;
        int at{-1};
        bool box_known{};
    };
    std::function<std::optional<Pick>()> pick;

    /// The move from closed to open.
    static constexpr int MoveMs = 160;
    /// A press let go within this time is a tap.
    static constexpr int TapMs = 300;
    /// For so long a tap waits for the line that the game is typing.
    static constexpr int WaitMs = 3000;
    /// How long the game's picture is waited for.
    static constexpr int PictureMs = 250;

signals:
    /// It opened, or its letters are back: what is pointed at has moved.
    void Changed();

private:
    enum class State { Off, Asking, Open, Closing };
    /// The game's picture around the text box, taken apart on a thread.
    struct Taken {
        bool clean{};
        QImage ground;
        QImage letters;
        QRectF at;
        QColor ink;
        QColor average;
        QRectF inside;
        QList<QRectF> places;
        QPointF aside;
        QRectF framed;
    };

    void Ask();
    void OnPicture(int request, const QImage& picture, const QRectF& shows);
    void Cut(const QImage& picture, const QRectF& shows);
    void Pause();
    void Build();
    void Step();
    void Finish();
    void Start();

    ReaderController* controller;
    const EmulatorHost* host;
    QWidget* window;
    State state{State::Off};
    bool held{};
    bool own_type{};
    bool waits{}; ///< Pressed before there was a line
    QElapsedTimer pressed;
    int request{};
    qint64 line_id{-1};
    Pick chosen;
    /// The reader stopped the game for this, and starts it again.
    bool paused{};
    /// The three things a line is opened with, as they come in.
    std::optional<Taken> taken;
    bool picture_came{};
    std::optional<QList<ReaderApp::LineWord>> words;
    std::shared_ptr<const ToldReadings::Book> told;
    OpenLineView view;
    /// Which character of the line's text each letter is.
    QList<int> offsets;
    qreal progress{};
    QTimer timer;
    QElapsedTimer clock;
    qint64 stepped_ms{};
    int opened_after_ms{-1}; ///< From the press to the first frame, for the development channel
    QThreadPool worker;
    /// The readings of the game's lines so far, and the last line read for them. Used on the worker only.
    struct Heard {
        QMutex mutex;
        QString game;
        qint64 last{};
        ToldReadings::Book book;
    };
    std::shared_ptr<Heard> heard;
};

} // namespace ReaderUi
