// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>

namespace Home {

/// Unpacks a downloaded zip into the new folder `into`, which is emptied first. The whole zip is
/// refused before anything is written when an entry's path is absolute, has a drive letter or
/// "..", or lands outside `into`, when an entry is a link, or when it unpacks to more than
/// `limit` bytes. With `only` ("resources/"), just the files under that folder, without it;
/// else a zip whose files are all inside one folder is unpacked without that folder. False, with
/// `error` for the user, and `into` removed, when it fails.
[[nodiscard]] bool Unpack(const QString& zip, const QString& into, qint64 limit, QString& error, const QString& only = {});

} // namespace Home
