// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import org.json.JSONArray
import org.json.JSONObject
import org.readers.app.reader.NativeLogic

/**
 * What a frequency entry says. The rule is shared (reader/lookup/frequency.h). Dividing a line into
 * words reads thousands of entries, so the usual forms are read here without a call into it, and
 * must come out the same (testdata/frequencies.json).
 */
internal class FrequencyData private constructor(val reading: String, val number: Double?, val display: String) {
    /** Reads the usual forms. `null` from [read] when the text is not one of them. */
    private class Reader(private val text: String) {
        private var at = 0
        private var reading = ""
        private var number: Double? = null
        private var display = ""

        fun read(): FrequencyData? {
            if (!value(top = true)) return null
            space()
            return if (at == text.length) FrequencyData(reading, number, display) else null
        }

        private fun space() {
            while (at < text.length && (text[at] == ' ' || text[at] == '\n' || text[at] == '\t' || text[at] == '\r')) at++
        }

        private fun take(c: Char): Boolean {
            space()
            if (at >= text.length || text[at] != c) return false
            at++
            return true
        }

        private fun string(): String? {
            if (!take('"')) return null
            val end = text.indexOf('"', at)
            if (end < 0) return null
            val out = text.substring(at, end)
            if (out.indexOf('\\') >= 0) return null
            at = end + 1
            return out
        }

        private fun number(): Double? {
            space()
            val first = at
            while (at < text.length && (text[at] in '0'..'9' || text[at] == '.' || text[at] == '-')) at++
            return text.substring(first, at).toDoubleOrNull()
        }

        /** A number, a string or an object; [top]: it may be an object with a reading. */
        private fun value(top: Boolean): Boolean {
            space()
            if (at >= text.length) return false
            if (text[at] == '"') {
                display = string() ?: return false
                // Only what is plainly a number, or plainly none, is decided here.
                if (display.isNotEmpty() && display.all { it in '0'..'9' }) number = display.toDouble()
                else if (display.any { it in '0'..'9' }) return false
                return true
            }
            if (text[at] != '{') {
                number = number() ?: return false
                display = whole(number) ?: return false
                return true
            }
            at++
            var ownValue = false
            var frequency = false
            do {
                val key = string() ?: return false
                if (!take(':')) return false
                when {
                    key == "reading" && top -> reading = string() ?: return false
                    key == "frequency" && top && !ownValue && !frequency -> {
                        frequency = true
                        if (!value(top = false)) return false
                    }
                    key == "value" && !frequency -> {
                        ownValue = true
                        number = number() ?: return false
                    }
                    key == "displayValue" && !frequency -> {
                        ownValue = true
                        display = string() ?: return false
                    }
                    else -> return false
                }
            } while (take(','))
            if (!take('}')) return false
            // A reading without a frequency means nothing here.
            if (top && !frequency && reading.isNotEmpty()) return false
            if (!frequency && display.isEmpty() && number != null) display = whole(number) ?: return false
            return true
        }
    }

    companion object {
        /** `null` when there is no figure in [data]. */
        fun of(data: String): FrequencyData? = (quick(data) ?: general(data))?.takeIf { it.display.isNotEmpty() }

        internal fun quick(data: String): FrequencyData? = Reader(data).read()

        internal fun general(data: String): FrequencyData? =
            NativeLogic.readFrequency(data)?.let { FrequencyData(it[0], it[1].toDoubleOrNull(), it[2]) }

        /** Any JSON value; `null` when it is not one. */
        fun parse(json: String): Any? {
            val trimmed = json.trim()
            return try {
                when {
                    trimmed.startsWith("{") -> JSONObject(trimmed)
                    trimmed.startsWith("[") -> JSONArray(trimmed)
                    trimmed.startsWith("\"") -> JSONArray("[$trimmed]").get(0)
                    else -> trimmed.toDoubleOrNull()
                }
            } catch (_: Exception) {
                null
            }
        }

        /** A whole number as text; `null` for any other. */
        private fun whole(value: Double?): String? =
            value?.takeIf { it == Math.floor(it) && Math.abs(it) < 9.0e15 }?.toLong()?.toString()
    }
}
