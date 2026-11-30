// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.view.KeyEvent
import androidx.test.core.app.ApplicationProvider
import io.github.sommepo.furoshiki.reader.ReaderSettings
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** Volume buttons advance text: off by default, and while on a press goes on once. */
@RunWith(RobolectricTestRunner::class)
class VolumeKeysTest {
    @Test
    fun offByDefaultAndSwitchedByTheQuickMenu() {
        val settings = ReaderSettings(ApplicationProvider.getApplicationContext())
        assertFalse(settings.volumeAdvance)
        settings.volumeAdvance = true
        assertTrue(ReaderSettings(ApplicationProvider.getApplicationContext()).volumeAdvance)
        settings.volumeAdvance = false
    }

    @Test
    fun offTheVolumeIsTheSystems() {
        assertFalse(VolumeKeys.takes(KeyEvent.KEYCODE_VOLUME_UP, on = false))
        assertFalse(VolumeKeys.takes(KeyEvent.KEYCODE_VOLUME_DOWN, on = false))
        assertTrue(VolumeKeys.takes(KeyEvent.KEYCODE_VOLUME_UP, on = true))
        assertTrue(VolumeKeys.takes(KeyEvent.KEYCODE_VOLUME_DOWN, on = true))
        // Other keys are never taken here.
        assertFalse(VolumeKeys.takes(KeyEvent.KEYCODE_BUTTON_A, on = true))
        assertFalse(VolumeKeys.takes(KeyEvent.KEYCODE_VOLUME_MUTE, on = true))
    }

    @Test
    fun aPressGoesOnOnceOrClosesThePopup() {
        assertEquals(VolumeKeys.Act.ADVANCE, VolumeKeys.act(KeyEvent.ACTION_DOWN, 0, popupOpen = false))
        assertEquals(VolumeKeys.Act.CLOSE_POPUP, VolumeKeys.act(KeyEvent.ACTION_DOWN, 0, popupOpen = true))
        // Held: the key repeats, and nothing more happens. The release does nothing either.
        assertEquals(VolumeKeys.Act.NONE, VolumeKeys.act(KeyEvent.ACTION_DOWN, 3, popupOpen = false))
        assertEquals(VolumeKeys.Act.NONE, VolumeKeys.act(KeyEvent.ACTION_UP, 0, popupOpen = false))
    }
}
