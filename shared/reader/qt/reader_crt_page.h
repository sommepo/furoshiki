// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

namespace ReaderApp {
class ReaderSettings;
}

/// The CRT filter's values in the reader's settings (reader/core/crt.h has the table).
namespace ReaderCrtPage {

/// Under which the picture's values are kept in the reader's settings, as one line of text.
extern const char* const SettingsKey;

/// Hands the kept values to the renderer. At the app's start, and when the settings were
/// changed from outside the page.
void Load(const ReaderApp::ReaderSettings& settings);

} // namespace ReaderCrtPage
