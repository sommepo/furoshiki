// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.anki

import org.readers.app.reader.dict.DictionaryCategories
import org.readers.app.reader.dict.DictionaryKinds
import org.readers.app.reader.dict.DictionaryLookup
import org.readers.app.reader.dict.GlossaryRenderer
import org.readers.app.reader.dict.JapaneseText
import org.readers.app.reader.dict.LookupResult
import org.readers.app.reader.dict.TermEntry
import org.readers.app.reader.model.TextLine
import org.json.JSONObject

/** Everything a card can be made from. Only [line] is always present. */
data class CardContext(
    val line: TextLine,
    val gameTitle: String,
    /** The looked-up word, or null for a card of the sentence alone. */
    val word: LookupResult? = null,
    /** UTF-16 range of the word within the line's text. */
    val wordRange: IntRange? = null,
    /** Stored media file names, once the files are in Anki. */
    val screenshotName: String? = null,
    val audioName: String? = null,
    /** The word as somebody says it ([org.readers.app.reader.mining.WordAudio]), once it is in Anki. */
    val wordAudioName: String? = null,
    /** The game's page ([SourceAddress.of]); empty when the game is not known. */
    val gameUrl: String = "",
    /** The console the game is for ("PlayStation 2"), for {console}; empty where nobody said. */
    val console: String = "",
    /** The lines read just before this one, oldest first, for {context} and {previous-sentence}. */
    val before: List<String> = emptyList(),
    /**
     * The kinds the user gave dictionaries, by title (ReaderSettings.dictionaryKinds), for
     * {name-glossary}: without them a dictionary's title decides ([DictionaryKinds.of]).
     */
    val dictionaryKinds: Map<String, String> = emptyMap(),
    /**
     * What the user said each dictionary is on cards, by title (ReaderSettings.dictionaryCategories):
     * "monolingual" and "bilingual" for {monolingual-definition} and {bilingual-definition},
     * "exclude" for a dictionary whose definitions go on no card (but for its own {single-glossary-...}),
     * "none" for none; a dictionary that is not in it is what its title says ([DictionaryCategories.of]).
     */
    val dictionaryCategories: Map<String, String> = emptyMap()
)

/**
 * Fills note fields from templates such as "{expression}" or "{sentence}<br>{screenshot}".
 * A template may mix markers and ordinary text; an unknown marker is left as written so a typo
 * is visible on the card rather than silently empty.
 */
object CardBuilder {
    /** Markers offered in the field mapping screen, with what they produce. */
    val MARKERS: List<Pair<String, String>> = listOf(
        "expression" to "Word in dictionary form (the line, on a sentence card)",
        "reading" to "Reading in kana",
        "furigana" to "Word with reading: 食[た]べる",
        "furigana-html" to "Word with reading as ruby HTML",
        "glossary" to "Definitions from every dictionary",
        "glossary-first" to "Definitions from the first dictionary",
        "glossary-plain" to "Definitions as plain text",
        "glossary-brief" to "Definitions without tags or dictionary names",
        "glossary-no-dictionary" to "Definitions with tags, without dictionary names",
        "dictionary" to "The first dictionary that has the word",
        "name-glossary" to "Definitions from names dictionaries",
        "monolingual-definition" to "Definitions from the first dictionary set to Monolingual",
        "bilingual-definition" to "Definitions from the first dictionary set to Bilingual",
        "monolingual-definition-fallback" to "Monolingual, or Bilingual when the word has none",
        "bilingual-definition-fallback" to "Bilingual, or Monolingual when the word has none",
        "sentence" to "The line, with the word in bold",
        "sentence-plain" to "The line as plain text",
        "cloze-prefix" to "The line before the word",
        "cloze-body" to "The word as written in the line",
        "cloze-suffix" to "The line after the word",
        "sentence-furigana" to "The line with the game's furigana: 君[きみ]",
        "translation" to "The line's English, where it has one (a subtitle's)",
        "sentence-furigana-html" to "The line with the game's furigana as ruby HTML",
        "context" to "The lines read just before this one",
        "previous-sentence" to "The one line before this one",
        "screenshot" to "Picture of the game screen",
        "audio" to "Game audio of the line",
        "word-audio" to "The word spoken (JapanesePod101)",
        "speaker" to "Who is speaking",
        "source" to "Game title",
        "console" to "The console the game is for",
        "url" to "The game's page, as a web address",
        "frequencies" to "Frequency list entries",
        "frequency-rank" to "One frequency rank for sorting",
        "pitch-positions" to "Pitch accent positions",
        "pitch-categories" to "Pitch accent patterns: heiban, atamadaka, nakadaka, odaka, kifuku",
        "pitch-graph" to "Pitch accent drawn as a graph, in the card's text colour",
        "kanji" to "The kanji of the word",
        "part-of-speech" to "Word class tags",
        "inflection" to "How the word was inflected in the line",
        "matched-text" to "The word as written in the line"
    )

    // Android's regex engine rejects a bare closing brace that the desktop JVM lets through.
    // A marker's name is lower-case letters and hyphens; a dictionary's own marker
    // ({single-glossary-...}) also has the letters and digits of its title.
    private val MARKER = Regex("\\{([a-z\\-]+|single-(?:glossary|frequency)-[^\\{\\}\\s]+)\\}")

    private const val SINGLE = "single-glossary-"
    private const val SINGLE_FREQUENCY = "single-frequency-"

    /** The marker for one frequency list's figure alone ("single-frequency-jpdb"), named as [singleGlossaryMarker]. */
    fun singleFrequencyMarker(dictionary: String): String =
        kebabCase(dictionary).let { if (it.isEmpty()) "" else SINGLE_FREQUENCY + it }

    /** How many morae [reading] has: every kana but a small one after another. */
    fun moraCount(reading: String): Int {
        var morae = 0
        for (character in reading) if (morae == 0 || character !in SMALL_KANA) morae++
        return morae
    }

    /**
     * A pitch pattern as a small picture: a dot a mora, high or low, joined by a line, and a
     * hollow dot for what follows the word. It is drawn in the text's own colour (currentColor)
     * and as tall as a line and a half, so it suits a light card and a dark one, where a
     * picture made for one ground is lost on the other. Empty for a reading with no kana or a
     * [position] that is none. The same picture on the desktop (CardBuilder::PitchGraph).
     */
    fun pitchGraph(reading: String, position: Int): String {
        val morae = moraCount(reading)
        if (morae == 0 || position < 0) return ""
        fun high(index: Int) = when {
            position == 0 -> index > 0
            position == 1 -> index == 0
            else -> index in 1 until position
        }
        val step = 22
        val width = (morae + 1) * step + 10
        fun x(index: Int) = 10 + index * step
        fun y(index: Int) = if (high(index)) 7 else 21
        val points = (0..morae).joinToString(" ") { "${x(it)},${y(it)}" }
        val dots = (0 until morae).joinToString("") { "<circle cx=\"${x(it)}\" cy=\"${y(it)}\" r=\"3.2\" fill=\"currentColor\"/>" }
        return "<svg xmlns=\"http://www.w3.org/2000/svg\" class=\"pitch-graph\" viewBox=\"0 0 $width 28\" " +
            "style=\"height:1.5em;vertical-align:middle\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"1.6\">" +
            "<polyline points=\"$points\"/>$dots<circle cx=\"${x(morae)}\" cy=\"${y(morae)}\" r=\"3.2\"/></svg>"
    }

    /** A dictionary's title as its marker has it ([singleGlossaryMarker]). */
    private fun kebabCase(text: String): String = text
        .replace(Regex("[\\p{Z}\\s_]"), "-")
        .replace(Regex("[^\\p{L}\\p{N}\\-]"), "")
        .replace(Regex("-{2,}"), "-")
        .replace(Regex("^-|-$"), "")
        .lowercase()

    /**
     * The marker for one dictionary's definitions alone, named as Yomitan names it:
     * "single-glossary-" and the title in lower case, spaces and underscores as hyphens,
     * everything but letters, digits and hyphens left out ("JMdict (English)" →
     * "single-glossary-jmdict-english"). With "-brief" after it the definitions have no tags or
     * dictionary name before them, with "-no-dictionary" the tags alone. Empty for a title with
     * no letter or digit.
     */
    fun singleGlossaryMarker(dictionary: String): String =
        kebabCase(dictionary).let { if (it.isEmpty()) "" else SINGLE + it }

    /** Those markers for [dictionaries] (titles), with what they produce, for the mapping screen. */
    fun singleGlossaryMarkers(dictionaries: Collection<String>): List<Pair<String, String>> =
        dictionaries.mapNotNull { title ->
            singleGlossaryMarker(title).takeIf { it.isNotEmpty() }?.let { it to "Definitions from $title alone" }
        }.distinctBy { it.first }

    private val SMALL_KANA = "ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ"

    /**
     * The name of a pitch pattern, as Yomitan names it: [position] is the mora after which the
     * pitch drops (0: it does not). "heiban" for 0; for a verb or an i-adjective any drop is
     * "kifuku"; else "atamadaka" (after the first mora), "odaka" (after the last) or "nakadaka"
     * (between). Empty for a position that is none.
     */
    fun pitchCategory(reading: String, position: Int, verbOrAdjective: Boolean): String {
        if (position == 0) return "heiban"
        if (position < 0) return ""
        if (verbOrAdjective) return "kifuku"
        if (position == 1) return "atamadaka"
        return if (position >= moraCount(reading)) "odaka" else "nakadaka"
    }

    /**
     * Whether the word is a verb or an i-adjective, as Yomitan decides it for a pitch pattern's
     * name: by its entries' word classes; a noun that takes する (勉強) is not one.
     */
    private fun isVerbOrAdjective(word: LookupResult): Boolean {
        var verbOrAdjective = false
        var suru = false
        var noun = false
        for (entry in word.entries) {
            for (rule in entry.rules.split(' ').filter { it.isNotBlank() }) {
                when {
                    rule.startsWith("v1") || rule.startsWith("v5") || rule == "vk" || rule == "vz" ||
                        rule.startsWith("adj-i") -> verbOrAdjective = true
                    rule.startsWith("vs") -> { verbOrAdjective = true; suru = true }
                    rule == "n" -> noun = true
                }
            }
            noun = noun || "n" in entry.definitionTags.split(' ')
        }
        return verbOrAdjective && !(suru && noun)
    }

    /** Markers used anywhere in [templates]. */
    fun markersIn(templates: Collection<String>): Set<String> =
        templates.flatMap { t -> MARKER.findAll(t).map { it.groupValues[1] } }.toSet()

    fun needsScreenshot(templates: Collection<String>) = "screenshot" in markersIn(templates)

    fun needsAudio(templates: Collection<String>) = "audio" in markersIn(templates)

    fun needsWordAudio(templates: Collection<String>) = "word-audio" in markersIn(templates)

    /** Fields that are for the word's own sound, by the names popular note types give them. */
    private val WORD_AUDIO_FIELDS =
        setOf("wordaudio", "expressionaudio", "vocabaudio", "termaudio", "audio", "vocabularyaudio")

    private fun plainName(field: String) = field.lowercase().replace(Regex("[\\s_\\-]"), "")

    /**
     * [mapping] with {word-audio} in the fields that are for the word's sound and have nothing
     * in them: a mapping made before that marker existed left them empty.
     */
    fun offerWordAudio(mapping: Map<String, String>): Map<String, String> =
        mapping.mapValues { (field, template) ->
            if (template.isBlank() && plainName(field) in WORD_AUDIO_FIELDS) "{word-audio}" else template
        }

    /** Field values for [templates] (field name to template). */
    /**
     * A card's tags from the setup's words: a word may hold {source} (the game's title),
     * {console} or {speaker}, which this card's own stand in for, with "_" where they have a
     * space (an Anki tag has none). A word whose marker has nothing for this card is left out,
     * and no tag is said twice. The desktop has the same (CardBuilder::Tags).
     */
    fun tags(tags: List<String>, context: CardContext): List<String> {
        val stand = listOf("{source}" to context.gameTitle, "{console}" to context.console, "{speaker}" to context.line.speaker)
        val out = ArrayList<String>()
        for (word in tags) {
            var tag = word
            var empty = false
            for ((marker, value) in stand) {
                if (!tag.contains(marker)) continue
                val said = value.trim().replace(Regex("[\\s\u3000]+"), "_")
                empty = empty || said.isEmpty()
                tag = tag.replace(marker, said)
            }
            if (!empty && tag.isNotEmpty() && tag !in out) out.add(tag)
        }
        return out
    }

    /** The console of [key] as the desktop's cores name it, for {console}. */
    fun consoleName(key: String?): String = when (key) {
        "psp" -> "PlayStation Portable"
        "dc" -> "Dreamcast"
        "ps1" -> "PlayStation"
        "ps2" -> "PlayStation 2"
        "3ds" -> "Nintendo 3DS"
        "nds" -> "Nintendo DS"
        "psvita", "vita" -> "PlayStation Vita"
        "switch" -> "Nintendo Switch"
        else -> ""
    }

    fun build(templates: Map<String, String>, context: CardContext): Map<String, String> =
        templates.mapValues { (_, template) ->
            MARKER.replace(template) { match -> value(match.groupValues[1], context) ?: match.value }
        }

    /** True when the miner must look for existing notes before adding. */
    fun shouldFindExisting(duplicates: Duplicates, updateExisting: Boolean): Boolean =
        duplicates != Duplicates.ALLOW || updateExisting

    /**
     * Fields to write when updating an existing note: never [keyField], never blank values, and
     * never fields whose template contains only `{word-audio}` when word audio was not fetched.
     * Combined fields such as `{audio}{word-audio}` stay whenever they render non-blank.
     */
    fun updateFields(templates: Map<String, String>, context: CardContext, keyField: String): Map<String, String> =
        build(templates, context).filter { (name, value) ->
            val markers = markersIn(listOf(templates[name].orEmpty()))
            val onlyWordAudio = context.wordAudioName.isNullOrEmpty() && markers.size == 1 && "word-audio" in markers
            name != keyField && value.isNotBlank() && !onlyWordAudio
        }

    private fun value(marker: String, c: CardContext): String? {
        val word = c.word
        return when (marker) {
            // A card of the sentence alone has no word. The line stands in for it, so that a
            // note type made for words (whose first field is the word) still gets a note.
            "expression" -> word?.expression ?: JapaneseText.escapeHtml(c.line.text).replace("\n", "<br>")

            "reading" -> word?.let { it.reading.ifEmpty { it.expression } } ?: ""

            "furigana" -> word?.let { JapaneseText.ankiFurigana(it.expression, it.reading) }
                ?: JapaneseText.escapeHtml(c.line.toAnkiFurigana()).replace("\n", "<br>")

            "furigana-html" -> word?.let { JapaneseText.rubyHtml(it.expression, it.reading) }
                ?: c.line.toRubyHtml()

            "glossary" -> word?.let { glossary(cardEntries(it, c), firstOnly = false) } ?: ""

            "glossary-first" -> word?.let { glossary(cardEntries(it, c), firstOnly = true) } ?: ""

            "glossary-plain" -> word?.let { cardEntries(it, c) }?.joinToString("\n") { entry ->
                GlossaryRenderer.toPlainText(entry.glossaryJson)
            }?.let(JapaneseText::escapeHtml)?.replace("\n", "<br>") ?: ""

            "sentence" -> sentenceHtml(c.line.text, c.wordRange)

            "sentence-plain" -> JapaneseText.escapeHtml(c.line.text).replace("\n", "<br>")

            "translation" -> JapaneseText.escapeHtml(c.line.meta["translation"].orEmpty()).replace("\n", "<br>")

            "context" -> c.before.joinToString("<br>") { JapaneseText.escapeHtml(it).replace("\n", "<br>") }

            "previous-sentence" ->
                c.before.lastOrNull()?.let { JapaneseText.escapeHtml(it).replace("\n", "<br>") } ?: ""

            "sentence-furigana" ->
                JapaneseText.escapeHtml(c.line.toAnkiFurigana()).replace("\n", "<br>")

            "sentence-furigana-html" -> c.line.toRubyHtml()

            "screenshot" -> c.screenshotName?.let { "<img src=\"${JapaneseText.escapeHtml(it)}\">" } ?: ""

            "audio" -> c.audioName?.let { "[sound:$it]" } ?: ""

            "word-audio" -> c.wordAudioName?.let { "[sound:$it]" } ?: ""

            "speaker" -> JapaneseText.escapeHtml(c.line.speaker)

            "source" -> JapaneseText.escapeHtml(c.gameTitle)

            "console" -> JapaneseText.escapeHtml(c.console)

            "url" -> JapaneseText.escapeHtml(c.gameUrl)

            "frequencies" -> word?.frequencies?.joinToString("<br>") {
                JapaneseText.escapeHtml("${it.dictionary}: ${it.display}")
            } ?: ""

            "frequency-rank" ->
                word?.let { DictionaryLookup.harmonicRank(it.frequencies)?.toString() } ?: ""

            "pitch-positions" -> word?.pitches?.flatMap { it.positions }?.distinct()
                ?.joinToString(", ") ?: ""

            "pitch-categories", "pitch-accent-categories" -> word?.let { found ->
                val verbOrAdjective = isVerbOrAdjective(found)
                found.pitches.flatMap { pitch ->
                    val reading = pitch.reading.ifEmpty { found.reading.ifEmpty { found.expression } }
                    pitch.positions.map { pitchCategory(reading, it, verbOrAdjective) }
                }.filter { it.isNotEmpty() }.distinct()
                    .joinToString(",") // no space, as Yomitan writes them: note types split at the comma
            } ?: ""

            "pitch-graph" -> word?.let { found ->
                found.pitches.flatMap { pitch ->
                    val reading = pitch.reading.ifEmpty { found.reading.ifEmpty { found.expression } }
                    pitch.positions.map { pitchGraph(reading, it) }
                }.filter { it.isNotEmpty() }.distinct().joinToString(" ")
            } ?: ""

            "kanji" -> word?.expression?.let { expr ->
                val seen = LinkedHashSet<Int>()
                val out = StringBuilder()
                var i = 0
                while (i < expr.length) {
                    val cp = expr.codePointAt(i)
                    if (JapaneseText.isKanji(cp) && seen.add(cp)) out.appendCodePoint(cp)
                    i += Character.charCount(cp)
                }
                out.toString()
            } ?: ""

            "dictionary" -> word?.let { cardEntries(it, c).firstOrNull()?.dictionary }?.let(JapaneseText::escapeHtml) ?: ""

            "glossary-brief" -> word?.let { glossary(cardEntries(it, c), Label.BRIEF) } ?: ""

            "glossary-no-dictionary" -> word?.let { glossary(cardEntries(it, c), Label.NO_DICTIONARY) } ?: ""

            "cloze-prefix" -> clozePart(c, 0)

            "cloze-body" -> clozePart(c, 1)

            "cloze-suffix" -> clozePart(c, 2)

            "name-glossary" -> word?.let { found ->
                glossary(cardEntries(found, c).filter { DictionaryKinds.of(it, c.dictionaryKinds) == DictionaryKinds.NAME })
            } ?: ""

            "part-of-speech" -> word?.entries?.flatMap { it.definitionTags.split(' ') }
                ?.filter { it.isNotBlank() }?.distinct()?.joinToString(", ")
                ?.let(JapaneseText::escapeHtml) ?: ""

            "inflection" -> word?.reasons?.joinToString(" « ")?.let(JapaneseText::escapeHtml) ?: ""

            "matched-text" -> word?.matchedText?.let(JapaneseText::escapeHtml) ?: ""

            else -> when {
                marker.startsWith(SINGLE) -> word?.let { singleGlossary(it, marker.removePrefix(SINGLE)) } ?: ""
                marker.startsWith(SINGLE_FREQUENCY) -> word?.frequencies
                    ?.firstOrNull { kebabCase(it.dictionary) == marker.removePrefix(SINGLE_FREQUENCY) }
                    ?.display?.let(JapaneseText::escapeHtml) ?: ""
                else -> categoryGlossary(marker, c)
            }
        }
    }

    /** The word's entries that may go on a card: not those of a dictionary the user keeps off cards. */
    private fun cardEntries(word: LookupResult, c: CardContext): List<TermEntry> =
        word.entries.filter { DictionaryCategories.of(it.dictionary, c.dictionaryCategories) != DictionaryCategories.EXCLUDE }

    private val CATEGORY = Regex("^(monolingual|bilingual)-definition(-fallback)?(-brief|-no-dictionary)?$")

    /**
     * {monolingual-definition}, {bilingual-definition} and their forms: "-fallback" takes the other
     * category when the word has nothing in this one, "-brief" and "-no-dictionary" are the labels
     * of {single-glossary-...}. Null for a marker that is not one of them.
     */
    private fun categoryGlossary(marker: String, c: CardContext): String? {
        val match = CATEGORY.matchEntire(marker) ?: return null
        val word = c.word ?: return ""
        val category = match.groupValues[1]
        val label = when (match.groupValues[3]) {
            "-brief" -> Label.BRIEF
            "-no-dictionary" -> Label.NO_DICTIONARY
            else -> Label.FULL
        }
        val first = firstOfCategory(word, c, category, label)
        if (first.isNotEmpty() || match.groupValues[2].isEmpty()) return first
        val other = if (category == DictionaryCategories.MONOLINGUAL) DictionaryCategories.BILINGUAL else DictionaryCategories.MONOLINGUAL
        return firstOfCategory(word, c, other, label)
    }

    /** The definitions of the first dictionary of [category] that has any for the word, in the user's order. */
    private fun firstOfCategory(word: LookupResult, c: CardContext, category: String, label: Label): String {
        val seen = HashSet<String>()
        for (first in word.entries) {
            if (!seen.add(first.dictionary)) continue
            if (DictionaryCategories.of(first.dictionary, c.dictionaryCategories, first.scoped) != category) continue
            val html = glossary(word.entries.filter { it.dictionary == first.dictionary }, label)
            if (html.isNotEmpty()) return html
        }
        return ""
    }

    /**
     * {single-glossary-NAME}, {single-glossary-NAME-brief}, {single-glossary-NAME-no-dictionary}:
     * [wanted] is what follows "single-glossary-". A dictionary of that whole name comes first.
     */
    private fun singleGlossary(word: LookupResult, wanted: String): String {
        for ((suffix, label) in listOf("" to Label.FULL, "-brief" to Label.BRIEF, "-no-dictionary" to Label.NO_DICTIONARY)) {
            if (!wanted.endsWith(suffix) || wanted.length == suffix.length) continue
            val name = wanted.removeSuffix(suffix)
            val entries = word.entries.filter { kebabCase(it.dictionary) == name }
            if (entries.isNotEmpty()) return glossary(entries, label)
        }
        return ""
    }

    /** The line before the word (0), the word as the line has it (1), the line after it (2); a sentence card's line is all before. */
    private fun clozePart(c: CardContext, part: Int): String {
        val text = c.line.text
        val range = c.wordRange?.takeIf { !it.isEmpty() && it.first >= 0 && it.last < text.length }
        val cut = when (part) {
            0 -> if (range == null) text else text.substring(0, range.first)
            1 -> if (range == null) "" else text.substring(range.first, range.last + 1)
            else -> if (range == null) "" else text.substring(range.last + 1)
        }
        return JapaneseText.escapeHtml(cut).replace("\n", "<br>")
    }

    /** The line as HTML with [range] in bold. */
    private fun sentenceHtml(text: String, range: IntRange?): String {
        if (range == null || range.isEmpty() || range.first < 0 || range.last >= text.length) {
            return JapaneseText.escapeHtml(text).replace("\n", "<br>")
        }
        val before = JapaneseText.escapeHtml(text.substring(0, range.first))
        val inside = JapaneseText.escapeHtml(text.substring(range.first, range.last + 1))
        val after = JapaneseText.escapeHtml(text.substring(range.last + 1))
        return "$before<b>$inside</b>$after".replace("\n", "<br>")
    }

    /** What stands before an entry's definitions: its tags and dictionary, its tags, or nothing. */
    private enum class Label { FULL, NO_DICTIONARY, BRIEF }

    private fun glossary(all: List<TermEntry>, firstOnly: Boolean): String {
        val entries = if (firstOnly) {
            val first = all.firstOrNull()?.dictionary
            all.filter { it.dictionary == first }
        } else {
            all
        }
        return glossary(entries)
    }

    /**
     * Definitions grouped by dictionary, in the list structure Yomitan's cards use, so existing
     * card styling for ".yomitan-glossary" keeps working.
     */
    private fun glossary(entries: List<TermEntry>, label: Label = Label.FULL): String {
        val items = buildString {
            for (entry in entries) {
                val body = GlossaryRenderer.toHtml(entry.glossaryJson, GlossaryRenderer.Mode.FULL)
                if (body.isEmpty()) continue
                append("<li data-dictionary=\"").append(JapaneseText.escapeHtml(entry.dictionary)).append("\">")
                val said = ArrayList<String>()
                if (label != Label.BRIEF) said += entry.definitionTags.split(' ').filter { it.isNotBlank() }
                if (label == Label.FULL) said += entry.dictionary
                if (said.isNotEmpty()) {
                    append("<i>(").append(JapaneseText.escapeHtml(said.joinToString(", "))).append(")</i> ")
                }
                append(body).append("</li>")
            }
        }
        if (items.isEmpty()) return ""
        return "<div style=\"text-align: left;\" class=\"yomitan-glossary\"><ol>$items</ol></div>"
    }

    // ---- Field mapping ----

    /** Parses a stored mapping: a JSON object of field name to template. */
    fun parseMapping(json: String): Map<String, String> {
        if (json.isBlank()) return emptyMap()
        return try {
            val root = JSONObject(json)
            val out = LinkedHashMap<String, String>()
            for (key in root.keys()) out[key] = root.optString(key)
            out
        } catch (_: Exception) {
            emptyMap()
        }
    }

    fun mappingToJson(mapping: Map<String, String>): String =
        JSONObject(mapping as Map<*, *>).toString()

    /**
     * Whether [mapping] puts anything on a card: at least one field with something in it. A note
     * type whose field names [suggestMapping] does not know starts with none, and a card made
     * from that would be empty: Anki setup does not save it and says what to do.
     */
    fun hasFilledField(mapping: Map<String, String>): Boolean = mapping.values.any { it.isNotBlank() }

    /**
     * A first guess at templates for a note type, from common field names used by popular
     * Japanese mining note types. Fields that match nothing stay empty for the user to fill in.
     */
    fun suggestMapping(fields: List<String>): Map<String, String> {
        val out = LinkedHashMap<String, String>()
        for (field in fields) {
            val name = field.lowercase().replace(Regex("[\\s_\\-]"), "")
            out[field] = when {
                name in setOf("expressionfurigana", "furigana", "vocabfurigana", "wordfurigana") ->
                    "{furigana}"

                name in setOf("expressionreading", "reading", "vocabreading", "wordreading", "kana", "vocabkana") ->
                    "{reading}"

                name in setOf("expression", "word", "vocab", "vocabulary", "vocabkanji", "key", "target", "term", "front") ->
                    "{expression}"

                name in setOf("sentencefurigana", "sentencereading") -> "{sentence-furigana}"

                name in setOf("sentence", "context", "example", "sentencekanji", "expressionsentence") ->
                    "{sentence}"

                name in setOf("sentenceaudio", "contextaudio") -> "{audio}"
                name in setOf("englishsentence", "sentenceenglish", "translation", "sentencetranslation",
                    "sentencemeaning") -> "{translation}"

                name in WORD_AUDIO_FIELDS -> "{word-audio}"

                name in setOf("picture", "image", "screenshot", "sentenceimage", "img") ->
                    "{screenshot}"

                name in setOf("maindefinition", "meaning", "glossary", "definition", "definitions", "vocabdef", "english", "selectiontext", "back") ->
                    "{glossary}"

                name in setOf("frequency", "frequencies", "freq") -> "{frequencies}"

                name in setOf("freqsort", "frequencysort", "freqrank") -> "{frequency-rank}"

                name in setOf("pitchposition", "pitchpositions", "pitchaccents", "pitch") ->
                    "{pitch-positions}"

                name in setOf("pitchcategories", "pitchcategory", "pitchaccentcategories") ->
                    "{pitch-categories}"

                name in setOf("source", "miscinfo", "document", "sourcemedia", "game") -> "{source}"

                name in setOf("url", "link", "sourceurl") -> "{url}"

                else -> ""
            }
        }
        return out
    }
}
