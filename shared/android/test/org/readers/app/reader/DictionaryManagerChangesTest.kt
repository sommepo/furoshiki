// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.readers.app.reader.dict.DictionaryHistory
import org.readers.app.reader.dict.DictionaryInfo
import org.readers.app.reader.dict.DictionarySetup
import org.readers.app.reader.ui.DictionaryManagerActivity

/**
 * The Dictionaries screen's rules for Undo and for a change the library did not keep
 * (DictionaryManagerActivity's companion): no screen is needed for them.
 */
@RunWith(RobolectricTestRunner::class)
class DictionaryManagerChangesTest {
    private fun info(id: Long, enabled: Boolean = true) =
        DictionaryInfo(id, "Dictionary $id", "", "", "", "", 0, enabled, 0, 0, emptyList(), 0)

    private fun texts(kinds: String? = null) = DictionarySetup.Texts(kinds, null, null, null, null)

    @Test
    fun undoAndRedoGoThroughEveryStep() {
        val history = DictionaryHistory()
        fun state(vararg order: Long, off: Long = 0, kinds: String? = null) =
            DictionaryHistory.State(order.toList(), order.associateWith { it != off }, texts(kinds))
        val first = state(1, 2, 3)
        val moved = state(2, 1, 3)
        val off = state(2, 1, 3, off = 3)
        val kind = state(2, 1, 3, off = 3, kinds = "One=kanji")
        assertFalse(history.canUndo)
        history.remember(first)
        history.remember(moved)
        history.remember(off)
        assertEquals(off, history.undo(kind))
        assertEquals(moved, history.undo(off))
        assertEquals(first, history.undo(moved))
        assertFalse(history.canUndo)
        assertEquals(moved, history.redo(first))
        assertEquals(off, history.redo(moved))
        // A change after an undo is a new way on: what was undone is gone.
        history.remember(off)
        assertFalse(history.canRedo)
        // A step that changed nothing is passed by.
        assertEquals(moved, history.undo(off))
    }

    @Test
    fun undoKeepsWhatWasImportedAndLeavesWhatWasDeleted() {
        // 4 came since, at the third place; 2 is gone.
        assertEquals(listOf(3L, 1L, 4L), DictionaryHistory.order(listOf(3, 2, 1), listOf(1, 3, 4)))
        assertEquals(emptyList<Long>(), DictionaryHistory.order(listOf(1, 2), emptyList()))
    }

    @Test
    fun aChangeTheLibraryDidNotKeepIsSeen() {
        val saved = listOf(info(3), info(1), info(2, enabled = false))
        // Switched off, then read back still on: not kept.
        assertFalse(DictionaryManagerActivity.switched(saved, listOf(1L, 3L), false))
        assertTrue(DictionaryManagerActivity.switched(saved, listOf(2L), false))
        assertTrue(DictionaryManagerActivity.switched(saved, listOf(1L, 99L), true)) // one deleted meanwhile is passed by
        // An order asked for and the order read back.
        assertTrue(DictionaryManagerActivity.ordered(saved, listOf(3L, 1L, 2L)))
        assertFalse(DictionaryManagerActivity.ordered(saved, listOf(1L, 2L, 3L)))
        assertTrue(DictionaryManagerActivity.ordered(saved, listOf(3L, 99L, 1L, 2L)))
    }
}
