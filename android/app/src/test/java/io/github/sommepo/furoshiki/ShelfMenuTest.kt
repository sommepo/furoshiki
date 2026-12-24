// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Activity
import android.app.Dialog
import android.graphics.Bitmap
import android.graphics.Canvas
import android.view.KeyEvent
import android.view.View
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import org.robolectric.shadows.ShadowLooper

/** The one menu over a game ([ShelfMenu]): a controller's keys and a finger both work it. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(qualifiers = "w768dp-h432dp-400dpi")
class ShelfMenuTest {
    private val activity: Activity get() = Robolectric.buildActivity(Activity::class.java).setup().get()

    private fun press(dialog: Dialog, code: Int) {
        dialog.dispatchKeyEvent(KeyEvent(KeyEvent.ACTION_DOWN, code))
        dialog.dispatchKeyEvent(KeyEvent(KeyEvent.ACTION_UP, code))
        ShadowLooper.idleMainLooper()
    }

    private fun picture(dialog: Dialog, name: String) {
        val dir = System.getenv("READER_PREVIEW_DIR") ?: return
        val root = dialog.findViewById<android.view.ViewGroup>(android.R.id.content).getChildAt(0)
        root.measure(View.MeasureSpec.makeMeasureSpec(activity.resources.displayMetrics.widthPixels, View.MeasureSpec.EXACTLY), View.MeasureSpec.makeMeasureSpec(activity.resources.displayMetrics.heightPixels, View.MeasureSpec.EXACTLY))
        root.layout(0, 0, root.measuredWidth, root.measuredHeight)
        val bitmap = Bitmap.createBitmap(root.measuredWidth, root.measuredHeight, Bitmap.Config.ARGB_8888)
        root.draw(Canvas(bitmap))
        File(dir).mkdirs()
        File(dir, "$name.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    @Test
    fun theDpadWalksTheRowsAndADoesTheOneInHand() {
        val done = ArrayList<String>()
        var closed = 0
        val dialog = ShelfMenu(activity).title("Game menu")
            .row("Resume") { done += "resume" }
            .row("Quick menu") { done += "quick" }
            .row("Save state", "2026/11/19 22:14") { done += "save" }
            .row("Quit game") { done += "quit" }
            .onClosed { picked -> closed++; picked?.invoke() }
            .show()
        picture(dialog, "menu-game")
        press(dialog, KeyEvent.KEYCODE_DPAD_DOWN)
        press(dialog, KeyEvent.KEYCODE_DPAD_DOWN)
        press(dialog, KeyEvent.KEYCODE_DPAD_UP)
        press(dialog, KeyEvent.KEYCODE_BUTTON_A)
        assertEquals(listOf("quick"), done)
        assertEquals(1, closed)
        assertFalse(dialog.isShowing)
    }

    @Test
    fun bShutsItAndNothingIsDone() {
        val done = ArrayList<String>()
        var closed = 0
        // "Quit game?": Cancel is the row in hand, so A there quits nothing either.
        val dialog = ShelfMenu(activity).title("Quit game?").message("Unsaved progress will be lost")
            .row("Quit") { done += "quit" }
            .row("Cancel") { done += "cancel" }
            .onClosed { picked -> closed++; picked?.invoke() }
            .show(at = 1)
        picture(dialog, "menu-quit")
        press(dialog, KeyEvent.KEYCODE_BUTTON_B)
        assertTrue(done.isEmpty())
        assertEquals(1, closed)
        val again = ShelfMenu(activity).title("Quit game?").row("Quit") { done += "quit" }.row("Cancel") { done += "cancel" }.show(at = 1)
        press(again, KeyEvent.KEYCODE_BUTTON_A)
        assertEquals(listOf("cancel"), done)
    }

    /** The button that opened the menu, or one held as it opened, is let go over it. */
    @Test
    fun aButtonHeldSinceBeforeTheMenuDoesNothing() {
        val done = ArrayList<String>()
        val dialog = ShelfMenu(activity).title("Game menu").row("Resume") { done += "resume" }.row("Quit game") { done += "quit" }.show()
        for (code in listOf(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B)) {
            dialog.dispatchKeyEvent(KeyEvent(KeyEvent.ACTION_UP, code))
            // Held on: Android repeats the press to the window in front.
            dialog.dispatchKeyEvent(KeyEvent(0, 0, KeyEvent.ACTION_DOWN, code, 3))
            dialog.dispatchKeyEvent(KeyEvent(KeyEvent.ACTION_UP, code))
            ShadowLooper.idleMainLooper()
        }
        assertTrue(dialog.isShowing)
        assertTrue(done.isEmpty())
        press(dialog, KeyEvent.KEYCODE_BUTTON_A)
        assertEquals(listOf("resume"), done)
    }

    @Test
    fun aSwitchRowStaysAndSaysItsValue() {
        var on = false
        val dialog = ShelfMenu(activity).title("Patches")
            .keep("Widescreen", { if (on) "On" else "Off" }) { on = !on }
            .row("Save") {}
            .show()
        press(dialog, KeyEvent.KEYCODE_BUTTON_A)
        assertTrue(on)
        assertTrue(dialog.isShowing)
        picture(dialog, "menu-patches")
        press(dialog, KeyEvent.KEYCODE_BUTTON_A)
        assertFalse(on)
    }

    @Test
    fun aThemesFileIsReadAsItsColours() {
        val paper = ShelfLook.read("paper", """{"ground":"#e8e3d6","raised":"#dcd6c6","ink":"#121212","muted":"#6d6a61","accent":"#1f3a8a","rule":"rgba(18,18,18,0.3)"}""")
        assertEquals(0xFFE8E3D6.toInt(), paper.ground)
        assertEquals(0xFF1F3A8A.toInt(), paper.accent)
        assertEquals(76, android.graphics.Color.alpha(paper.rule))
        assertTrue(paper.light)
        // A file that cannot be read is Kon.
        assertEquals(ShelfLook.KON.ground, ShelfLook.read("x", "not json").ground)
        assertFalse(ShelfLook.KON.light)
    }

    @Test
    @Config(qualifiers = "w851dp-h393dp-land-440dpi")
    fun aLongMenuOnALowScreenHasTwoColumns() {
        val done = ArrayList<String>()
        val menu = ShelfMenu(activity).title("Game menu")
        for (i in 0 until 17) menu.row("Row $i", if (i % 5 == 0) "On" else "") { done += "$i" }
        val dialog = menu.onClosed { it?.invoke() }.show()
        picture(dialog, "menu-long")
        press(dialog, KeyEvent.KEYCODE_DPAD_LEFT) // already in the first column
        press(dialog, KeyEvent.KEYCODE_DPAD_DOWN)
        press(dialog, KeyEvent.KEYCODE_DPAD_RIGHT)
        press(dialog, KeyEvent.KEYCODE_BUTTON_A)
        assertEquals(listOf("10"), done) // nine rows in the first column, the second of the other
    }
}
