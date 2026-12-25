// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Application
import android.content.res.Configuration
import android.content.res.Resources
import android.os.Build
import android.os.Handler
import android.os.LocaleList
import android.os.Looper
import android.webkit.WebView
import android.widget.Toast
import java.util.Locale
import io.github.sommepo.furoshiki.reader.ReaderNative
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.dict.SharedDictionaries
import io.github.sommepo.furoshiki.reader.mining.Miner
import io.github.sommepo.furoshiki.reader.ui.CrtSettings
import io.github.sommepo.furoshiki.reader.ui.PopupStyle
import io.github.sommepo.furoshiki.reader.ui.ReaderSettingsActivity
import kotlin.concurrent.thread

/** Process-level initialization run before the first screen is created. */
class FuroshikiApp : Application() {
    override fun onCreate() {
        super.onCreate()
        preferJapaneseForms()
        ShelfLook.install()
        ReaderSettingsActivity.popupEditor = { HomeScreen.openPage(it, HomeScreen.OPEN_POPUP_EDITOR) }
        Places.refreshCores(this)
        CrtSettings.source = { CrtLayers.values(it, CrtLayers.console, CrtLayers.game) }
        CrtMenus.install(this)
        PopupLayers.load(this)
        PopupStyle.designs = PopupLayers.files(this)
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
            val main = Handler(Looper.getMainLooper())
            GameNative.say = { text -> main.post { Toast.makeText(this, text, Toast.LENGTH_LONG).show() } }
            SharedDictionaries.plainFolder = { Places.dictionaryFolder(it) }
            AppSetup.seed(this)
            thread(name = "AppSetup") { AppSetup.anki(this) }
            Miner.placeOf = { game -> Places.ankiPlaceOf(this, game) }
            Miner.gameDecks = { Places.playSettings(this).values(PlaySetting.ANKI_DECK) }
            // Cards that wait for an Anki that answers.
            Miner.keepTrying(this)
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        // A change of the device's language resets the default locale list.
        preferJapaneseForms()
    }

    /**
     * Kanji take their Japanese forms in every view and Paint of this process, whatever the
     * device's language. Japanese and Chinese share these characters but draw some of them
     * differently, and Android picks the system font's Japanese or Chinese forms from the text's
     * locale, which defaults to the device's list. Japanese leads that list here; number and date
     * formats and the app's resources keep the device's own language.
     */
    private fun preferJapaneseForms() {
        val device = Resources.getSystem().configuration.locales
        if (device.isEmpty) return
        val first = device[0]
        val list = mutableListOf(Locale.JAPAN)
        for (i in 0 until device.size()) {
            if (device[i].language != Locale.JAPANESE.language) list += device[i]
        }
        LocaleList.setDefault(LocaleList(*list.toTypedArray()))
        Locale.setDefault(Locale.Category.FORMAT, first)
        Locale.setDefault(Locale.Category.DISPLAY, first)
    }

}
