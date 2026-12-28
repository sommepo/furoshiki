// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** PC engine face-button mouse click: applies only to PC engine cores and holds quick taps. */
class PcFaceClickTest {
    @Test
    fun takesFaceButtonsOnlyForPcEngines() {
        for (console in listOf("system4", "bgi", "lucifen", "kirikiri", "nscripter", "catsystem2", "siglus")) {
            assertTrue(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_A))
            assertTrue(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_B))
            assertTrue(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_X))
            assertTrue(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_Y))
            assertFalse(PcFaceClick.takes(console, KeyEvent.KEYCODE_DPAD_UP))
            assertFalse(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_L1))
            assertFalse(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_START))
        }
        for (console in listOf("ps1", "ps2", "psp", "dc", "3ds", "nds", "psvita", "switch", "saturn", "pc98")) {
            assertFalse(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_A))
            assertFalse(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_B))
            assertFalse(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_X))
            assertFalse(PcFaceClick.takes(console, KeyEvent.KEYCODE_BUTTON_Y))
        }
    }

    @Test
    fun quickTapHoldsForMinimumDuration() {
        var now = 100L
        val events = ArrayList<Boolean>()
        var scheduled: Pair<Long, Runnable>? = null
        val click = PcFaceClick(
            onLeft = { events.add(it) },
            nowMs = { now },
            schedule = { delay, task -> scheduled = delay to task },
            cancel = { if (scheduled?.second === it) scheduled = null },
        )

        click.onButton(KeyEvent.KEYCODE_BUTTON_A, true)
        assertEquals(listOf(true), events)
        assertTrue(click.active)

        // Released after 20 ms: schedules remaining 60 ms instead of releasing immediately.
        now = 120L
        click.onButton(KeyEvent.KEYCODE_BUTTON_A, false)
        assertEquals(listOf(true), events)
        assertTrue(click.active)
        assertEquals(60L, scheduled?.first)

        // Timer fires: click releases.
        now = 180L
        scheduled?.second?.run()
        assertEquals(listOf(true, false), events)
        assertFalse(click.active)
    }

    @Test
    fun longHoldReleasesImmediatelyOnUp() {
        var now = 1000L
        val events = ArrayList<Boolean>()
        var scheduledCount = 0
        val click = PcFaceClick(
            onLeft = { events.add(it) },
            nowMs = { now },
            schedule = { _, _ -> scheduledCount++ },
            cancel = {},
        )

        click.onButton(KeyEvent.KEYCODE_BUTTON_X, true)
        // Duplicate down (key repeat) is ignored.
        click.onButton(KeyEvent.KEYCODE_BUTTON_X, true)
        assertEquals(listOf(true), events)

        now = 1500L
        click.onButton(KeyEvent.KEYCODE_BUTTON_X, false)
        assertEquals(listOf(true, false), events)
        assertFalse(click.active)
        assertEquals(0, scheduledCount)
    }

    @Test
    fun multipleFaceButtonsStayPressedUntilAllReleased() {
        var now = 0L
        val events = ArrayList<Boolean>()
        val click = PcFaceClick(
            onLeft = { events.add(it) },
            nowMs = { now },
            schedule = { _, _ -> },
            cancel = {},
        )

        click.onButton(KeyEvent.KEYCODE_BUTTON_A, true)
        now = 50L
        click.onButton(KeyEvent.KEYCODE_BUTTON_B, true)
        now = 200L
        click.onButton(KeyEvent.KEYCODE_BUTTON_A, false)
        assertTrue(click.active)
        assertEquals(listOf(true), events)

        now = 250L
        click.onButton(KeyEvent.KEYCODE_BUTTON_B, false)
        assertFalse(click.active)
        assertEquals(listOf(true, false), events)
    }

    @Test
    fun tapAndRelease() {
        var now = 0L
        val events = ArrayList<Boolean>()
        var scheduled: Pair<Long, Runnable>? = null
        val click = PcFaceClick(
            onLeft = { events.add(it) },
            nowMs = { now },
            schedule = { delay, task -> scheduled = delay to task },
            cancel = { if (scheduled?.second === it) scheduled = null },
        )

        click.tap()
        assertEquals(listOf(true), events)
        assertEquals(PcFaceClick.MIN_HOLD_MS, scheduled?.first)

        // Forced release (pause/menu) cancels the timer and releases immediately.
        click.release()
        assertEquals(listOf(true, false), events)
        assertFalse(click.active)
        assertEquals(null, scheduled)
    }
}
