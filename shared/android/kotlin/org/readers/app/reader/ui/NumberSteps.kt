// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

/**
 * The values of a number setting: [low] to [high], in steps of [step]. A setting with a value of
 * its own below them ([apart]: 0 for "Default" or "Never") goes from it straight to [low], the
 * smallest number that has an effect.
 */
class NumberSteps(val low: Int, val high: Int, val step: Int, val apart: Int? = null) {
    /** The value one step from [now]. From between two steps it goes to the next one, so none is skipped. */
    fun next(now: Int, up: Boolean): Int {
        if (apart != null && now < low) return if (up) low else apart
        if (!up && apart != null && now == low) return apart
        val from = now - low
        val to = if (up) Math.floorDiv(from, step) + 1 else -Math.floorDiv(-from, step) - 1
        return (low + to * step).coerceIn(low, high)
    }

    /** The allowed value nearest to a typed [number]. */
    fun nearest(number: Long): Int {
        if (apart != null && number < low) {
            return if (number - apart <= low - number && number <= apart + (low - apart) / 2) apart else low
        }
        return number.coerceIn(low.toLong(), high.toLong()).toInt()
    }
}
