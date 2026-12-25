// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import org.json.JSONArray
import org.json.JSONObject

/**
 * The data of a frequency entry: a number, a string, {value, displayValue}, or one of these for
 * one reading in {reading, frequency}. Dividing a line into words reads thousands of them, so the
 * usual forms are read here directly. Anything else goes to org.json, which is several times slower.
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
                number = display.toDoubleOrNull()
                return true
            }
            if (text[at] != '{') {
                number = number() ?: return false
                display = formatNumber(number!!)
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
            if (!frequency && display.isEmpty()) display = number?.let(::formatNumber) ?: ""
            return true
        }
    }

    companion object {
        /** `null` when there is no figure in [data]. */
        fun of(data: String): FrequencyData? = (quick(data) ?: general(data))?.takeIf { it.display.isNotEmpty() }

        internal fun quick(data: String): FrequencyData? = Reader(data).read()

        internal fun general(data: String): FrequencyData? {
            var value: Any? = parse(data)
            var reading = ""
            if (value is JSONObject && value.has("frequency")) {
                reading = value.optString("reading")
                value = value.opt("frequency")
            }
            return when (value) {
                is JSONObject -> {
                    val number = value.optDouble("value").takeUnless { it.isNaN() }
                    FrequencyData(reading, number, value.optString("displayValue").ifEmpty { number?.let(::formatNumber) ?: "" })
                }
                is Number -> FrequencyData(reading, value.toDouble(), formatNumber(value.toDouble()))
                is String -> FrequencyData(reading, value.toDoubleOrNull(), value)
                else -> null
            }
        }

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

        private fun formatNumber(value: Double): String =
            if (value == Math.floor(value) && !value.isInfinite()) value.toLong().toString() else value.toString()
    }
}
