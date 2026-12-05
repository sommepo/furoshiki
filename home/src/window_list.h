// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The windows open on this computer, and a picture of one (docs/furoshiki-3.md, "A window read
// by OCR"): what the wizard shows to choose from, and what is sent to the OCR helper four times
// a second while a title is read from its window.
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
/// Its picture as it is now (its inside, without the frame); null when it cannot be had
/// (closed, minimized).
[[nodiscard]] QImage Grab(const Entry& window);
/// The window's picture as the screen shows it, handed to `done` on this thread a moment later
/// (null where none could be had). Where Grab sees only black (a game that draws through Vulkan
/// on Linux), it is taken by the compositor: gamescopectl under gamescope, Spectacle on KDE's
/// desktop. One at a time: whoever asks while one is being taken is handed that one.
void GrabLater(const Entry& window, QObject* owner, std::function<void(const QImage&)> done);
/// Where its picture is on the screen, in Qt's own coordinates; empty where that is not known
/// (a stand-in, unless READER_HOME_FAKE_WINDOW_PLACE says "x,y,w,h"; a window gone or hidden).
[[nodiscard]] QRect Place(const Entry& window);
/// The program's own window, for the stand-in list: its title, and how it is pictured.
void SetOwn(const QString& title, std::function<QImage()> grab);

} // namespace Home::Windows
