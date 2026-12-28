// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Enumerate windows for the setup wizard and capture the selected window for OCR.
//
// On Windows: the visible top-level windows that have a title (EnumWindows), each pictured by
// PrintWindow, which also gives a window that lies under another. On Linux: the windows of the X
// display (x11_windows.h), which a game that Wine or Proton runs has one of; its handle is the X
// window's number. In tests, and where there are no such windows, a stand-in list (the X
// display's are left out while one is named): the program's own window (when one was named with SetOwn and a test asks for
// it with READER_HOME_OWN_WINDOW=1: it is no game, so it is not offered as one), and each picture
// file named in READER_HOME_FAKE_WINDOWS (a list as PATH is one; "Name=file" gives it a title,
// else the file's own name is its title), read again at every picture, so that a test may
// change the file as a game changes its screen.

#include <functional>
#include <QObject>
#include <QImage>
#include <QList>
#include <QRect>
#include <QString>

namespace Home::Windows {

struct Entry {
    QString title;
    /// What the system knows it by (a HWND on Windows, an X window's number on Linux); 0 for a
    /// stand-in.
    quintptr handle{};
    /// A stand-in's picture file; "own" for the program's own window.
    QString file;
};

/// The windows there are now. The program's own comes last, the others in the system's order
/// (the one in front first).
[[nodiscard]] QList<Entry> List();
/// The window of that title now: the same one if it is still there (its handle), else the
/// first of that exact title. Nothing (an empty title) when it is not open.
[[nodiscard]] Entry Find(const QString& title, quintptr handle = 0);
/// An open window as FindRenamed weighs it: its title now, and its program's file name where known.
struct Candidate {
    QString title;
    QString program;
};
/// The window saved as `saved` after its title changed (a game that shows its chapter or an in-game
/// date there), as an index of `open`, or -1. Where the game's program is known (`process`), it is
/// that program's window, the one whose title begins most like the saved one. Where it is not, it is
/// the only window whose title begins with the same name. A browser shows many pages under one
/// program, so there both must hold. `others` are the windows of other games in the library, which
/// are never taken for this one.
[[nodiscard]] int FindRenamed(const QString& saved, const QString& process, const QList<Candidate>& open, const QStringList& others = {});
/// Its picture as it is now (its inside, without the frame); null when it cannot be had
/// (closed, minimized).
[[nodiscard]] QImage Grab(const Entry& window);
/// Grab for a window that another program draws: it waits for that program, for as long as the game
/// hangs, so it is done beside the window's thread. `done` is called on this thread, with a null
/// picture when the game has not answered after five seconds. One picture of a window at a time:
/// whoever asks meanwhile is handed that one.
void GrabAside(const Entry& window, QObject* owner, std::function<void(const QImage&)> done);
/// Whether a picture of the window is being taken that way now.
[[nodiscard]] bool Grabbing(const Entry& window);
/// The window's picture as the screen shows it, handed to `done` on this thread a moment later
/// (null where none could be had). Where Grab sees only black (a game that draws through Vulkan
/// on Linux), it is taken by the compositor: gamescopectl under gamescope, Spectacle on KDE's
/// desktop. One at a time: whoever asks while one is being taken is handed that one.
void GrabLater(const Entry& window, QObject* owner, std::function<void(const QImage&)> done);
/// A window in a list to choose from, with the last picture taken of it.
struct Shot {
    Entry window;
    qint64 owner{};  ///< Its program's process, 0 where that is not known
    QImage picture;  ///< Null before one was taken, or where none can be had
    qint64 at{-1};   ///< When that was tried last (the caller's clock), -1 for never
};
/// The windows there are `now` (`owners`: each one's process), with the pictures `before` had of
/// them. A window whose handle another program or, where its program is not known, another title
/// has now is a new one: the system gives a closed window's handle out again.
[[nodiscard]] QList<Shot> CarryPictures(const QList<Shot>& before, const QList<Entry>& now, const QList<qint64>& owners);
/// Which window is to be pictured next, or -1: of those shown (`first` to before `end`) one whose
/// picture is older than `every`, the one in hand (`chosen`) first, then the oldest picture.
[[nodiscard]] int NextToPicture(const QList<Shot>& shots, int chosen, int first, int end, qint64 now, qint64 every);
/// Where its picture is on the screen, in Qt's own coordinates; empty where that is not known
/// (a stand-in, unless READER_HOME_FAKE_WINDOW_PLACE says "x,y,w,h"; a window gone or hidden).
[[nodiscard]] QRect Place(const Entry& window);
/// Brings another program's window to the front, out of the task bar too. Nothing for a stand-in.
void Raise(const Entry& window);
/// The program's own window, for the stand-in list: its title, and how it is pictured.
void SetOwn(const QString& title, std::function<QImage()> grab);

} // namespace Home::Windows
