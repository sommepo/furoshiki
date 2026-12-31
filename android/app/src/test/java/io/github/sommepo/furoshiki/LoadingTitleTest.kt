// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** The name on the second display while a game that the shelf has not listed loads. */
@RunWith(RobolectricTestRunner::class)
class LoadingTitleTest {
    private val context = ApplicationProvider.getApplicationContext<android.content.Context>()

    @Test
    fun aVitaGameIsNeverCalledEboot() {
        assertEquals("PCSG00352", HomeScreen.fileTitle("/storage/emulated/0/Games/Vita/PCSG00352/eboot.bin"))
        assertEquals("PCSG00352", HomeScreen.fileTitle("/storage/emulated/0/Games/Vita/PCSG00352/EBOOT.BIN"))
    }

    @Test
    fun anotherFileKeepsItsOwnName() {
        assertEquals("Steins Gate (Japan)", HomeScreen.fileTitle("/storage/emulated/0/Games/PSP/Steins Gate (Japan).iso"))
        assertEquals("eboot", HomeScreen.fileTitle("eboot.bin"))
    }

    @Test
    fun aGameWithATitleRecordIsCalledByIt() {
        assertEquals("CHAOS;CHILD", Covers.titleIn(context, "PCSG00555"))
        assertEquals("", Covers.titleIn(context, "PCSG99999"))
    }
}
