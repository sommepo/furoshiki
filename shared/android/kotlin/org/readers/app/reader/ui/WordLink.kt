// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import org.readers.app.reader.PresentedLine

/**
 * One word looked up, on two displays: the word looked up on one is marked on the other too, in the
 * game's picture above and in the line below, and only the display it was looked up on has the
 * popup. The overlays of the displays join as [Side]s. Main thread throughout.
 */
object WordLink {
    interface Side {
        /** The other display looked [range] of [line] up: marks it here; null takes the mark away. */
        fun linked(line: PresentedLine, range: IntRange?)

        /** A lookup began on the other display: a popup open here goes. */
        fun lookedUpElsewhere()
    }

    private val sides = ArrayList<Side>()

    /** The side whose lookup is shown; its marks are the ones that count. */
    private var owner: Side? = null

    fun join(side: Side) {
        if (side !in sides) sides += side
    }

    fun leave(side: Side) {
        sides -= side
        if (owner === side) owner = null
    }

    private fun mark(from: Side, line: PresentedLine, range: IntRange?) {
        if (range != null && owner !== from) {
            // The word of the display that had it before is let go of first: what that popup
            // takes back as it closes is no longer passed on.
            owner = from
            for (side in sides) if (side !== from) side.lookedUpElsewhere()
        }
        if (owner !== from) return
        for (side in sides) if (side !== from) side.linked(line, range)
    }

    /** [target] for a lookup made on [from]: what it marks, the other display marks. */
    fun target(from: Side, line: PresentedLine, target: LookupLayer.Target): LookupLayer.Target = object : LookupLayer.Target {
        override fun setHighlight(range: IntRange?) {
            target.setHighlight(range)
            mark(from, line, range)
        }
    }
}
