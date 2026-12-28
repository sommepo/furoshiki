// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/core/crt.h"
#include "reader/desktop/screen_text.h"
#include "reader/desktop/settings.h"
#include "reader/qt/reader_crt_page.h"

namespace ReaderCrtPage {

const char* const SettingsKey = "picture/crt";

void Load(const ReaderApp::ReaderSettings& settings) {
    // What is laid over the game's text follows the glass.
    static bool bound = false;
    if (!bound) {
        bound = true;
        ReaderApp::PlacedText::SetBend([](float& x, float& y) { Reader::Crt::ToScreen(x, y); });
    }
    Reader::Crt::Deserialize(settings.Value(QString::fromLatin1(SettingsKey)).toString().toStdString());
}

} // namespace ReaderCrtPage
