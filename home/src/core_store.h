// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The desktop's part of installing a core: its zip looked at and unpacked with QuaZip, its
// checksum, and the free space. The list of cores and what happens in the cores folder are the
// shared rules (shared/cores/core_index.h, core_folder.h). No network and no windows here: the
// Cores page (core_shelf.h) downloads, and calls these in a thread of its own.

#include <QList>
#include <QString>
#include "cores/core_folder.h"
#include "cores/core_index.h"

namespace Home::Cores {

/// This build's platform as the list names it: "windows-x64" or "linux-x64".
inline const std::string Platform =
#ifdef _WIN32
    "windows-x64";
#else
    "linux-x64";
#endif

/// The SHA-256 of a file, lower-case hex; empty when it cannot be read.
[[nodiscard]] QString Sha256Of(const QString& file);

/// Reads the core.json in a core's zip without unpacking it. False, with `error` for the user,
/// when there is none.
[[nodiscard]] bool PeekZip(const QString& zip, ::Cores::PackedCore& core, QString& error);

/// Free bytes where `folder` is (or would be made); -1 when not known.
[[nodiscard]] qint64 FreeSpace(const QString& folder);

/// A core's licence files: COPYING.txt and everything under licenses/, for Settings › About.
struct LicenceFile {
    QString core;  ///< The core's id
    QString title; ///< "PCSX2: COPYING.txt"
    QString path;
};
[[nodiscard]] QList<LicenceFile> LicenceFiles(const QString& cores);

} // namespace Home::Cores
