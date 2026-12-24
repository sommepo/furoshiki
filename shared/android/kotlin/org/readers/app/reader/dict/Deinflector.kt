// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.dict

import org.readers.app.reader.NativeLogic

/** A possible dictionary form of some text, with the inflections that were undone to reach it. */
data class Deinflection(
    val term: String,
    /** Word classes the dictionary entry must have ([WordClass] bits); 0 accepts any entry. */
    val conditions: Int,
    /** Inflection names, outermost first: 食べさせられた gives [past, passive, causative]. */
    val reasons: List<String>
)

/** Word classes as dictionaries tag them in a term's "rules" field: the bits of the C++ WordClass. */
object WordClass {
    const val V1 = 1 // ichidan verb
    const val V5 = 2 // godan verb
    const val VS = 4 // suru verb
    const val ADJ_I = 32 // i-adjective

    /** Not a dictionary class: the te-form, so that 食べている can pass through 食べて. */
    const val TE = 64

    /** Parses a term's space-separated rules ("v1 vt", "v5", "adj-i", "vs"...). */
    fun parse(rules: String): Int = if (rules.isEmpty()) 0 else NativeLogic.wordClass(rules)
}

/** A piece of an inflected word: its text, and the inflections it says, innermost first (none for the stem). */
data class InflectionPart(val text: String, val names: List<String>)

/** The shared deinflector (shared/reader/lookup/deinflector.h, which describes it). */
class Deinflector {
    /** All candidates for [source], the unchanged text first; [following] is the text after it. */
    fun deinflect(source: String, following: String = ""): List<Deinflection> {
        val flat = NativeLogic.deinflect(source, following)
        return List(flat.size / 2) { i ->
            // The conditions as one character, then the reasons, each after a separator.
            val how = flat[2 * i + 1]
            Deinflection(flat[2 * i], how[0].code, if (how.length == 1) emptyList() else how.substring(2).split('\u001F'))
        }
    }

    /**
     * [source] (the text a word was found for) cut into its stem and what each of [reasons] added,
     * in reading order; empty for a word that is not inflected.
     */
    fun partsOf(source: String, expression: String, reading: String, reasons: List<String>): List<InflectionPart> =
        if (reasons.isEmpty()) emptyList()
        else NativeLogic.inflectionParts(source, expression, reading, reasons.toTypedArray()).map {
            val said = it.split('\u001F')
            InflectionPart(said[0], said.drop(1))
        }
}
