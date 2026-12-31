// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What a reading session is saved as, in Furoshiki's own folder: reading logs and condensed
// audio. The logs open in the browser from an address of this computer: a browser's add-ons
// may not read a page that is opened as a file.

#include <QByteArray>
#include <QString>

namespace Home::SavedPages {

[[nodiscard]] QString LogFolder();
[[nodiscard]] QString AudioFolder();
/// Opens it in the system's file manager. Says what to tell where it could not be, else empty.
[[nodiscard]] QString OpenAudioFolder();

/// The colours of the list of logs, each as "#rrggbb".
struct Colours {
    QString paper, ink, dim, accent;
};

/// The whole answer to a browser's `request` (up to its empty line). Only the list at `/key/` and
/// the logs of `folder` that are in it are there; a request that names another host or another
/// key, or asks for anything but a page, is refused. Reads files.
[[nodiscard]] QByteArray Answer(const QByteArray& request, const QString& key, quint16 port, const QString& folder, const Colours& colours);

/// Opens the list of logs in the browser. The pages are served on this computer only, from the
/// first call until the program ends. False when they could not be. Main thread.
bool OpenLogs(const Colours& colours);

} // namespace Home::SavedPages
