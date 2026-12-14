// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import androidx.preference.PreferenceManager
import androidx.test.core.app.ApplicationProvider
import android.content.Context
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/**
 * The defaults the desktop and Android share (popup 80 % solid with rounded corners, reading
 * time idle after 30 seconds, no pointer button), and that a stored value is kept.
 */
@RunWith(RobolectricTestRunner::class)
class ReaderDefaultsTest {
    private val context: Context = ApplicationProvider.getApplicationContext()
    private val preferences get() = PreferenceManager.getDefaultSharedPreferences(context)

    @Before
    fun clean() {
        preferences.edit().clear().commit()
        ReaderSettings.console = null
    }

    @Test
    fun theDefaultsAreTheDesktops() {
        val settings = ReaderSettings(context)
        assertEquals(80, settings.popupOpacity)
        assertEquals(12, settings.popupRadius)
        assertEquals(30_000L, settings.idleTimeoutMs)
        assertEquals(-1, settings.cursorButton)
    }

    @Test
    fun storedValuesAreKept() {
        preferences.edit()
            .putString(ReaderSettings.KEY_POPUP_OPACITY, "100")
            .putString(ReaderSettings.KEY_POPUP_RADIUS, "0")
            .putString(ReaderSettings.KEY_CURSOR_BUTTON, "104")
            .putInt(ReaderSettings.KEY_IDLE_SECONDS, 90)
            .commit()
        val settings = ReaderSettings(context)
        assertEquals(100, settings.popupOpacity)
        assertEquals(0, settings.popupRadius)
        assertEquals(104, settings.cursorButton)
        assertEquals(90_000L, settings.idleTimeoutMs)
    }

    @Test
    fun aStoredIdleTimeInMinutesConvertsOnce() {
        preferences.edit().putInt(ReaderSettings.KEY_IDLE_MINUTES, 2).commit()
        val settings = ReaderSettings(context)
        assertEquals(120_000L, settings.idleTimeoutMs)
        assertEquals(120, preferences.getInt(ReaderSettings.KEY_IDLE_SECONDS, 0))
        assertFalse(preferences.contains(ReaderSettings.KEY_IDLE_MINUTES))

        // Changed after the conversion: the new value stays.
        preferences.edit().putInt(ReaderSettings.KEY_IDLE_SECONDS, 45).commit()
        assertEquals(45_000L, ReaderSettings(context).idleTimeoutMs)
    }

    @Test
    fun minutesBeyondTheRangeStopAtFiveMinutes() {
        preferences.edit().putInt(ReaderSettings.KEY_IDLE_MINUTES, 20).commit()
        assertEquals(300_000L, ReaderSettings(context).idleTimeoutMs)
    }

    /** The search inflates every page for its rows' names, which must not store their defaults as choices. */
    @Test
    fun searchingTheSettingsStoresNothing() {
        val found = org.readers.app.reader.ui.ReaderSettingsActivity.find(context, "idle")
        assertEquals(listOf(ReaderSettings.KEY_IDLE_SECONDS), found.map { it.key })
        assertEquals(emptySet<String>(), preferences.all.keys)
    }
}
