// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QString>

namespace Home {

/// Writes `data` as `name` in the Downloads folder (else the Desktop, else the home folder) and
/// returns its path, or nothing where it could not be written whole. A file of that name that is
/// already there is kept: the new one gets a number.
[[nodiscard]] QString SaveToDownloads(const QString& name, const QByteArray& data);

} // namespace Home
