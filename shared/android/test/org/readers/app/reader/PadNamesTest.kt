// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.view.KeyEvent
import androidx.preference.PreferenceManager
import androidx.test.core.app.ApplicationProvider
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.ui.PadNames
import org.readers.app.reader.ui.PopupKeys
import org.robolectric.RobolectricTestRunner

@RunWith(RobolectricTestRunner::class)
class PadNamesTest {
    private val context = ApplicationProvider.getApplicationContext<android.content.Context>()

    @Before
    fun setUp() {
        PreferenceManager.getDefaultSharedPreferences(context).edit().clear().commit()
        PopupKeys.buttons = emptyMap()
        PadNames.use(PadNames.XBOX)
    }

    @After
    fun tearDown() {
        PopupKeys.buttons = emptyMap()
        PadNames.use(PadNames.XBOX)
    }

    @Test
    fun aControllersKindIsItsMakers() {
        assertEquals(PadNames.PLAYSTATION, PadNames.familyOf(0x054c, "Wireless Controller"))
        assertEquals(PadNames.NINTENDO, PadNames.familyOf(0x057e, "Pro Controller"))
        assertEquals(PadNames.XBOX, PadNames.familyOf(0x045e, "Xbox Wireless Controller"))
        assertEquals(PadNames.XBOX, PadNames.familyOf(0x2dc8, "8BitDo Ultimate"))
        assertEquals(PadNames.NINTENDO, PadNames.familyOf(0x057e, "8BitDo Pro 2"))
        assertEquals(PadNames.PLAYSTATION, PadNames.familyOf(0x0f0d, "DualSense Edge clone"))
        // Anything else has the Xbox letters, as on the desktop.
        assertEquals(PadNames.XBOX, PadNames.familyOf(0x1234, "Gamepad"))
    }

    @Test
    fun thePopupsMarksAreTheControllersOwn() {
        val xbox = PadNames.popupKeys(PadNames.current(context), reading = false)
        assertEquals("Y", xbox.getString("add"))
        assertEquals("X", xbox.getString("addAudio"))
        assertEquals("B", xbox.getString("more"))
        assertEquals("LB", xbox.getString("left"))
        assertEquals("RB", xbox.getString("right"))

        PadNames.use(PadNames.PLAYSTATION)
        val playStation = PadNames.popupKeys(PadNames.current(context), reading = true)
        assertEquals("△", playStation.getString("add"))
        assertEquals("□", playStation.getString("addAudio"))
        assertEquals("○", playStation.getString("more"))
        // In lookup mode the tabs are on L2 and R2.
        assertEquals("L2", playStation.getString("left"))
        assertEquals("R2", playStation.getString("right"))

        // The Switch's letters by place: X on top, Y on the left, A on the right.
        PadNames.use(PadNames.NINTENDO)
        val nintendo = PadNames.popupKeys(PadNames.current(context), reading = false)
        assertEquals("X", nintendo.getString("add"))
        assertEquals("Y", nintendo.getString("addAudio"))
        assertEquals("A", nintendo.getString("more"))
        assertEquals("L", nintendo.getString("left"))
    }

    @Test
    fun aLayoutChosenInSettingsWins() {
        PadNames.use(PadNames.PLAYSTATION)
        PreferenceManager.getDefaultSharedPreferences(context).edit().putString(PadNames.KEY_LAYOUT, "xbox").commit()
        assertEquals("Y", PadNames.popupKeys(PadNames.current(context), reading = false).getString("add"))
        PreferenceManager.getDefaultSharedPreferences(context).edit().putString(PadNames.KEY_LAYOUT, "auto").commit()
        assertEquals("△", PadNames.popupKeys(PadNames.current(context), reading = false).getString("add"))
    }

    @Test
    fun aButtonMapMovesTheMarksWithTheActions() {
        // The card without audio taken by the right button, "more" by the top one.
        PopupKeys.buttons = mapOf(
            KeyEvent.KEYCODE_BUTTON_B to "north", KeyEvent.KEYCODE_BUTTON_Y to "east",
            KeyEvent.KEYCODE_BUTTON_A to "south", KeyEvent.KEYCODE_BUTTON_X to "west",
        )
        val keys = PadNames.popupKeys(PadNames.current(context), reading = false)
        assertEquals("B", keys.getString("add"))
        assertEquals("Y", keys.getString("more"))
        assertEquals("X", keys.getString("addAudio"))
    }
}
