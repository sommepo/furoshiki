// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <utility>
#include <QByteArray>
#include <QList>
#include <QString>

namespace Home {

/// Writes `data` as `name` in the Downloads folder (else the Desktop, else the home folder) and
/// returns its path, or nothing where it could not be written whole. A file of that name that is
/// already there is kept: the new one gets a number.
[[nodiscard]] QString SaveToDownloads(const QString& name, const QByteArray& data);
/// The same for files that belong together: each `name` with its own ending, and all of them with
/// the same number. Returns the first one's path; none of them is left where one could not be written.
[[nodiscard]] QString SaveToDownloads(const QString& name, const QList<std::pair<QString, QByteArray>>& files);

/// The same in `folder`, which is made where there is none.
[[nodiscard]] QString SaveIn(const QString& folder, const QString& name, const QList<std::pair<QString, QByteArray>>& files);

} // namespace Home
