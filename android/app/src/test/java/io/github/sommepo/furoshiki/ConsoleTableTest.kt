// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.Console
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The table of consoles the reader plays: the form of each console's game IDs, the buttons the
 * reader presses for the player, and what holds before a game has chosen a console.
 */
class ConsoleTableTest {
    @After
    fun tearDown() = Console.use("psp") // the table's choice when no game runs

    /** A real ID of each console, and one of another console that must not pass as its own. */
    private val ids = listOf(
        Triple("psp", "ULJM05718", "SLPM-65550"),
        Triple("dc", "HDR-0072", "0004000000088A00"),
        Triple("3ds", "0004000000088A00", "ULJM05718"),
        Triple("nds", "AWIJ", "SLPS-01794"),
        Triple("ps1", "SLPS-01794", "ULJM05718"),
        Triple("ps2", "SLPM-65550", "PCSG00488"),
        Triple("psvita", "PCSG00488", "SLPM-65550"),
        Triple("pc98", "YUNO_1A2B3C4D", "SLPM-65550"),
    )

    @Test
    fun eachConsoleKnowsTheFormOfItsGameIds() {
        for ((key, own, other) in ids) {
            Console.use(key)
            assertEquals(key, Console.KEY)
            assertTrue("$own is a $key ID", Console.GAME_ID.matches(own))
            assertFalse("$other is not a $key ID", Console.GAME_ID.matches(other))
            // The example a user sees for a script's file name is an ID of that console.
            assertTrue(key, Console.GAME_ID.matches(Console.SCRIPT_EXAMPLE.removeSuffix(".lua")))
        }
    }

    @Test
    fun theButtonsTheReaderPressesAreDistinctOnEveryConsole() {
        for ((key, _, _) in ids) {
            Console.use(key)
            val pressed = listOf(
                Console.BUTTON_YES, Console.BUTTON_NO,
                Console.BUTTON_UP, Console.BUTTON_DOWN, Console.BUTTON_LEFT, Console.BUTTON_RIGHT,
            )
            assertEquals("$key: confirm, cancel and the d-pad are six buttons", 6, pressed.toSet().size)
            // Going on to the next line is the confirm button, whatever an old setting said.
            assertEquals(key, Console.BUTTON_YES, Console.advanceButton(null))
            assertEquals(key, Console.BUTTON_YES, Console.advanceButton("-1"))
            // Every button on the screen has a place and a number.
            for (name in Console.TOUCH_ALL) assertTrue("$key: $name", name in Console.TOUCH_BUTTONS)
            for (name in Console.TOUCH_LEFT + Console.TOUCH_FACE) assertTrue("$key: $name", name in Console.TOUCH_ALL)
        }
    }

    @Test
    fun aKeyNoConsoleHasIsThePsp() {
        Console.use("no-such-console")
        assertEquals("psp", Console.KEY)
    }
}
