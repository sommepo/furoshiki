// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.steam

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Test

/** The Steam Controller's rows are the desktop's: the same names, ranges and steps. */
class SteamSettingsTest {
    @Test
    fun theRowsAreTheDesktops() {
        val desktop = File("../../home/src/home_window.cpp").readText()
        for (row in SteamSettings.ROWS) {
            // {"Trackpad speed", "", "sensitivity", 0.2, 3.0, 0.1, 1.0, ...
            val line = Regex("""\{"([^"]+)", "", "${row.key}", ([0-9.]+), ([0-9.]+), ([0-9.]+), ([0-9.]+),""")
                .find(desktop) ?: throw AssertionError("The desktop has no row ${row.key}")
            val (label, low, high, step, default) = line.destructured
            val displayLabel = Regex("""\{"${Regex.escape(label)}", "([^"]+)"\}""")
                .find(desktop)?.groupValues?.get(1) ?: label
            assertEquals(row.key, displayLabel, row.label)
            assertEquals(row.key, low.toDouble(), row.low, 0.0)
            assertEquals(row.key, high.toDouble(), row.high, 0.0)
            assertEquals(row.key, step.toDouble(), row.step, 0.0)
            assertEquals(row.key, default.toDouble(), row.default, 0.0)
        }
    }
}
