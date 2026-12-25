// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

/**
 * The Dictionaries page's changes since it opened. Each step is the state before a change; undo
 * and redo exchange the present state for the one before or after it.
 */
class DictionaryHistory {
    /** The library's order, each dictionary on or off, and the settings kept by title. */
    data class State(val order: List<Long>, val enabled: Map<Long, Boolean>, val texts: DictionarySetup.Texts)

    private val past = ArrayDeque<State>()
    private val future = ArrayDeque<State>()

    val canUndo get() = past.isNotEmpty()
    val canRedo get() = future.isNotEmpty()

    /** Called before a change, with the state that it changes. What was undone can no longer be redone. */
    fun remember(now: State) {
        future.clear()
        if (past.lastOrNull() == now) return
        past.addLast(now)
        if (past.size > MOST) past.removeFirst()
    }

    /** The state before the last change that is not [now]'s already, or null. */
    fun undo(now: State): State? = step(past, future, now)

    fun redo(now: State): State? = step(future, past, now)

    private fun step(from: ArrayDeque<State>, to: ArrayDeque<State>, now: State): State? {
        while (from.isNotEmpty()) {
            val next = from.removeLast()
            if (next == now) continue
            to.addLast(now)
            return next
        }
        return null
    }

    fun clear() {
        past.clear()
        future.clear()
    }

    companion object {
        private const val MOST = 100

        /**
         * [kept]'s order for the dictionaries installed [now]: one that came since keeps its
         * place, one that is gone is left out.
         */
        fun order(kept: List<Long>, now: List<Long>): List<Long> {
            val there = now.toSet()
            val known = kept.filter { it in there }
            val names = known.toSet()
            val next = known.iterator()
            return now.map { if (it in names) next.next() else it }
        }
    }
}
