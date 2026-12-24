// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Intent
import android.view.View
import androidx.test.core.app.ApplicationProvider
import io.github.sommepo.furoshiki.reader.TestSupport
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/** What the Saves screen says of saves that Android deletes with the app. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(qualifiers = "w411dp-h891dp-port-420dpi")
class SavesNoticeTest {
    @Before
    fun setUp() = TestSupport.installApplication()

    private fun screen(tab: Int, vararg inApp: String): View {
        val intent = Intent(ApplicationProvider.getApplicationContext(), SavesActivity::class.java)
            .putExtra(SavesActivity.EXTRA_TAB, tab)
        val activity = Robolectric.buildActivity(SavesActivity::class.java, intent).create().get()
        // Not resumed: resuming asks for the display, which the stand-in Android has not got.
        TestSupport.idle()
        activity.showInApp(inApp.toList())
        return activity.findViewById(android.R.id.content)
    }

    @Test
    fun savesInTheAppsOwnFolderAreWarnedAbout() {
        val root = screen(SavesActivity.GAME_SAVES, "psp", "ps2")
        val said = TestSupport.allText(root)
        assertTrue(said, said.contains("Uninstalling Furoshiki also deletes saves in its default folder."))
        assertTrue(said, said.contains("Keep saves in another folder", ignoreCase = true))
        TestSupport.snapshot(root, 1079, 2339, "phone-saves-notice")
    }

    @Test
    fun theVitasCannotBeMovedAndNothingElseIsSaidWhenAllAreOutside() {
        val vita = TestSupport.allText(screen(SavesActivity.GAME_SAVES, "psvita"))
        assertTrue(vita, vita.contains("deletes the PS Vita saves"))
        assertFalse(vita, vita.contains("another folder", ignoreCase = true))
        assertFalse(TestSupport.allText(screen(SavesActivity.GAME_SAVES)).contains("Uninstalling"))
        assertFalse(TestSupport.allText(screen(SavesActivity.STATES, "psp")).contains("Uninstalling"))
    }
}
