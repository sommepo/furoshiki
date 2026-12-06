// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Application
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.webkit.WebView
import android.widget.Toast
import io.github.sommepo.furoshiki.reader.ReaderNative
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.dict.SharedDictionaries
import kotlin.concurrent.thread

/** Process-level initialization run before the first screen is created. */
class FuroshikiApp : Application() {
    override fun onCreate() {
        super.onCreate()
        // Use the app-level Anki tag prefix instead of the active core key (e.g. "ppsspp-reader").
        ReaderSettings.ankiTagsDefault = "furoshiki {source}"
        if (getProcessName().endsWith(":game")) {
            // The main process also uses WebView, and Android requires separate WebView data
            // directories per process. The dictionary popup runs in a WebView here.
            WebView.setDataDirectorySuffix("game")
            // Load the native library before any ReaderNative calls. Non-game screens in this
            // process (such as the companion) call ReaderNative before touching GameNative, which
            // otherwise throws UnsatisfiedLinkError in builds without save sync.
            GameNative.ensureLoaded()
            SharedDictionaries.plainFolder = { Places.dictionaryFolder(it) }
            AppSetup.seed(this)
            thread(name = "AppSetup") { AppSetup.anki(this) }
        }
    }

}
