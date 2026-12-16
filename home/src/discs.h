// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

/**
 * Groups multi-disc games into a single library entry using Redump "(Disc N)" naming within the
 * same folder. Library lists keep the first disc; all sibling discs are supplied at launch for
 * disc switching and resuming on the last played disc. Matches Furoshiki for Android (Discs.kt).
 */
namespace Home::Discs {

/// The disc's number in a file's name, or 0 for a game on one disc.
[[nodiscard]] int Number(const QString& name);
/// The path with the disc taken out of its name: alike for every disc of a game.
[[nodiscard]] QString GroupKey(const QString& path);
/// A title without its "(Disc N)".
[[nodiscard]] QString WithoutDisc(const QString& title);
/// Select a boot image from a numbered set. Never restore another title's disc.
[[nodiscard]] QStringList ForLaunch(const QStringList& files, const QString& chosen, const QString& remembered,
                                    const QHash<QString, QString>& ids, const QHash<QString, QString>& titles);
/// Every disc of the game `path` is one of, in their order, `path` among them; only `path` for
/// a game on one disc. Discs are files of the same kind beside it.
[[nodiscard]] QStringList Of(const QString& path);

} // namespace Home::Discs
