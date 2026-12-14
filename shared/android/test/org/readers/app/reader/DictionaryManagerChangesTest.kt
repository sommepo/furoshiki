// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.readers.app.reader.dict.DictionaryInfo
import org.readers.app.reader.dict.DictionaryKinds
import org.readers.app.reader.ui.DictionaryManagerActivity

/**
 * The Dictionaries screen's rules for Undo and for a change the library did not keep
 * (DictionaryManagerActivity's companion): no screen is needed for them.
 */
@RunWith(RobolectricTestRunner::class)
class DictionaryManagerChangesTest {
    private fun info(id: Long, enabled: Boolean = true) =
        DictionaryInfo(id, "Dictionary $id", "", "", "", "", 0, enabled, 0, 0, emptyList(), 0)

    @Test
    fun undoPutsBackOnlyTheCategoriesItsMoveChanged() {
        // A row dragged from words into grammar: its category becomes grammar.
        val before = DictionaryKinds.with(mapOf("Names A" to DictionaryKinds.NAME), "", null)
        val afterDrag = DictionaryKinds.with(DictionaryKinds.parse(before), "Moved", DictionaryKinds.GRAMMAR)
        val forUndo = DictionaryManagerActivity.kindsChanged(before, afterDrag)
        assertEquals(mapOf<String, String?>("Moved" to null), forUndo)
        // Then another dictionary's category is changed by hand.
        val later = DictionaryKinds.with(DictionaryKinds.parse(afterDrag), "Other", DictionaryKinds.KANJI)
        // Undo: the dragged row is automatic again, the other change and the older one stay.
        val undone = DictionaryKinds.parse(DictionaryManagerActivity.kindsRestored(later, forUndo))
        assertEquals(mapOf("Names A" to DictionaryKinds.NAME, "Other" to DictionaryKinds.KANJI), undone)
        // Redo puts the dragged row's category back.
        val forRedo = forUndo.keys.associateWith { DictionaryKinds.parse(later)[it] }
        val redone = DictionaryKinds.parse(
            DictionaryManagerActivity.kindsRestored(DictionaryManagerActivity.kindsRestored(later, forUndo), forRedo),
        )
        assertEquals(DictionaryKinds.parse(later), redone)
        // A move within a section changes no category: undo has none to put back.
        assertTrue(DictionaryManagerActivity.kindsChanged(later, later).isEmpty())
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
