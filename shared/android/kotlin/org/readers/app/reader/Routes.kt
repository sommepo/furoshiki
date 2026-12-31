// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the ARMSX2 Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import android.widget.Toast
import org.readers.app.R
import org.json.JSONObject
import org.readers.app.reader.ui.ReaderSheet
import org.readers.app.reader.ui.SheetBuilder
import org.readers.app.reader.ui.SquareSwitch

/**
 * Progress of the game's own set by hand, for routes read in another copy of the game: what the
 * running game's script offers (reader.progress in the engine; CLANNAD's routes and lights),
 * each with a box. A box changed is written into the game's memory at once by the script; the
 * game keeps it as it keeps its own progress, which the script's note says how. The desktop
 * sibling's *Routes and progress...* window, as a list.
 */
object Routes {
    data class Item(val id: String, val label: String, val group: String, val done: Boolean)
    data class Offer(val title: String, val note: String, val items: List<Item>)

    /** What the script offers now, or null. */
    fun offer(): Offer? {
        val json = try {
            ReaderNative.progress()
        } catch (_: UnsatisfiedLinkError) {
            null // no emulator behind this (tests)
        } ?: return null
        return parse(json)
    }

    internal fun parse(json: String): Offer? = try {
        val root = JSONObject(json)
        val list = root.getJSONArray("items")
        val items = (0 until list.length()).map { i ->
            val o = list.getJSONObject(i)
            Item(o.getString("id"), o.optString("label", o.getString("id")), o.optString("group"),
                o.optBoolean("done"))
        }
        if (items.isEmpty()) null else Offer(root.optString("title"), root.optString("note"), items)
    } catch (_: Exception) {
        null
    }

    /** The list with its boxes; [onClose] when it is left. Main thread. */
    fun show(context: Context, onClose: () -> Unit = {}) {
        val offer = offer()
        if (offer == null) {
            Toast.makeText(context, R.string.reader_routes_none, Toast.LENGTH_SHORT).show()
            onClose()
            return
        }
        val sheet = ReaderSheet(SheetBuilder.hostOf(context) ?: return, offer.title.ifEmpty { context.getString(R.string.reader_routes) })
        var group = ""
        for (item in offer.items) {
            if (item.group != group) {
                group = item.group
                if (group.isNotEmpty()) sheet.caption(group)
            }
            val done = SquareSwitch(sheet.activity).apply { isChecked = item.done; isClickable = false; isFocusable = false }
            sheet.row(item.label, stay = true, widget = done) {
                val error = try {
                    ReaderNative.markProgress(item.id, !done.isChecked)
                } catch (_: UnsatisfiedLinkError) {
                    context.getString(R.string.reader_routes_no_game)
                }
                if (error == null) done.isChecked = !done.isChecked
                else Toast.makeText(context, context.getString(R.string.reader_routes_failed, error), Toast.LENGTH_LONG).show()
            }
        }
        // The note in a panel of its own, leaving the list up.
        if (offer.note.isNotEmpty()) sheet.button(context.getString(R.string.reader_routes_about), stay = true) {
            SheetBuilder(context).setMessage(offer.note).setPositiveButton(android.R.string.ok, null).show()
        }
        sheet.button(context.getString(android.R.string.ok), strong = true)
        sheet.onDismiss = onClose
        sheet.show()
    }
}
