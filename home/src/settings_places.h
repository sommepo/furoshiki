// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QSettings>
#include "library.h"
#include "reader/desktop/settings.h"
#include "settings_file.h"

namespace Home::SettingsFile {

/// This program's own settings; `program` is the window's (QSettings as the program opens it).
[[nodiscard]] inline Places PlacesOf(QSettings& program) {
    const QString shared = SharedFolder();
    return {&program, shared + QStringLiteral("/program/reader/reader.ini"), shared + QStringLiteral("/reader.ini"),
            shared + QStringLiteral("/program/settings.json"), shared + QStringLiteral("/settings.json"), &ReaderApp::ReaderSettings::IsAppsOwn};
}

} // namespace Home::SettingsFile
