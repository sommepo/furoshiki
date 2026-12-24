// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** Keys in as many rows as their words need ([KeyRows]). */
class KeyRowsTest {
    @Test
    fun oneRowWhereAllFit() = assertEquals(listOf(listOf(0, 1, 2)), KeyRows.rowsOf(listOf(100, 120, 80), 320, 10))

    @Test
    fun theFewestRowsEvenlyFilled() {
        val wants = List(9) { 100 }
        val rows = KeyRows.rowsOf(wants, 870, 10)
        assertEquals(listOf(5, 4), rows.map { it.size }) // not eight keys and then one alone
        assertEquals((0..8).toList(), rows.flatten())
    }

    @Test
    fun aKeyWiderThanAllIsAlone() {
        val rows = KeyRows.rowsOf(listOf(50, 400, 50), 300, 10)
        assertEquals((0..2).toList(), rows.flatten())
        assertTrue(rows.any { it == listOf(1) })
        assertEquals(emptyList<List<Int>>(), KeyRows.rowsOf(emptyList(), 300, 10))
    }
}
