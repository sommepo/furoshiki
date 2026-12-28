// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.anki

import org.readers.app.reader.NativeLogic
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
     * Configured dictionary kinds keyed by title (ReaderSettings.dictionaryKinds), used for
     * {name-glossary}; falls back to title heuristics ([DictionaryKinds.of]).
     */
    val dictionaryKinds: Map<String, String> = emptyMap(),
    /**
     * Configured Anki card dictionary categories keyed by title (ReaderSettings.dictionaryCategories):
     * "monolingual" and "bilingual" for {monolingual-definition} and {bilingual-definition},
     * "exclude" to omit from general glossary markers (except explicit {single-glossary-...}),
     * "none" for uncategorized; omitted titles fall back to [DictionaryCategories.of].
     */
    val dictionaryCategories: Map<String, String> = emptyMap(),
    /**
     * The titles of the dictionaries in use, for {single-glossary-NAME} and
     * {single-frequency-NAME}; empty: those the word was found in.
     */
    val dictionaryTitles: List<String> = emptyList()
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
        "word-audio" to "Word pronunciation",
        "speaker" to "Who is speaking",
        "source" to "Game title",
        "console" to "The console the game is for",
        "url" to "The game's page, as a web address",
        "frequencies" to "Frequency list entries",
        "frequency-rank" to "One frequency rank for sorting",
        "frequency-harmonic-rank" to "One frequency rank for sorting, 9999999 when no list ranks the word",
        "pitch-positions" to "Pitch accent positions",
        "pitch-accent-positions" to "Pitch accent positions as Yomitan writes them: [3]",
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
    private val ANKI_CLOZE = Regex("\\{\\{(?=[cC]\\d+::)")

    private fun escapeAnkiCloze(text: String): String = ANKI_CLOZE.replace(text, "&#123;&#123;")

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

    /**
     * [mapping] with {word-audio} in place of {audio} in the fields for the word's sound
     * (ExpressionAudio, WordAudio...) that hold {audio} alone, as Yomitan's guides set them up:
     * there {audio} is the word's pronunciation, here the line's. A field named "Audio" alone is
     * left as it is: it may be meant for the line. The desktop has the same (YomitanWordAudio).
     */
    fun yomitanWordAudio(mapping: Map<String, String>): Map<String, String> =
        mapping.mapValues { (field, template) ->
            val name = plainName(field)
            if (template.trim() == "{audio}" && name != "audio" && name in WORD_AUDIO_FIELDS) "{word-audio}" else template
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

    /** [styles]: the style of each field that has one (NativeLogic.styleField). */
    fun build(templates: Map<String, String>, context: CardContext, styles: Map<String, String> = emptyMap()): Map<String, String> =
        templates.mapValues { (name, template) ->
            val style = styles[name].orEmpty()
            val built = MARKER.replace(template) { match ->
                val marker = match.groupValues[1]
                val replacement = value(marker, context)
                when {
                    replacement == null -> match.value
                    marker == "sentence" && style.isNotEmpty() -> NativeLogic.styleWord(escapeAnkiCloze(replacement), style)
                    else -> escapeAnkiCloze(replacement)
                }
            }
            if (style.isEmpty()) built else NativeLogic.styleField(built, style)
        }

    /** True when the miner must look for existing notes before adding. */
    fun shouldFindExisting(duplicates: Duplicates, updateExisting: Boolean): Boolean =
        duplicates != Duplicates.ALLOW || updateExisting

    private val SOUND = Regex("""\[sound:([^\]]+)]""")
    private val LINE_CLIP = Regex("""^[a-z0-9_]*reader_[a-z_]*\d{10,}[^/\\]*\.(ogg|m4a)$""")

    /** A word's recording as this app names it in Anki (WordAudio.fileName), also after Anki added to the name. */
    private fun isWordRecording(name: String) = name.startsWith("reader_word_")

    /** A line's clip as the desktop and Android apps name it: the app's prefix and the time in milliseconds. */
    private fun isLineClip(name: String) = !isWordRecording(name) && LINE_CLIP.matches(name)

    private fun soundsIn(value: String): List<String> = SOUND.findAll(value).map { it.groupValues[1] }.toList()

    /**
     * The name of the word's recording that a note already plays, or null: the first sound named
     * as this app names a pronunciation in a field of [existing] (field name to what the note
     * holds) whose template has {word-audio}.
     */
    fun keptWordAudio(templates: Map<String, String>, existing: Map<String, String>): String? =
        templates.asSequence()
            .filter { "word-audio" in markersIn(listOf(it.value)) }
            .flatMap { soundsIn(existing[it.key].orEmpty()) }
            .firstOrNull { isWordRecording(it) }

    /**
     * Fields to write when updating an existing note that holds [existing]: never [keyField],
     * never blank values, and never a field whose template contains only `{word-audio}`, so that
     * a pronunciation the note already plays there is not replaced. Without a pronunciation in
     * [context], the one the note already plays is kept in a field that mixes `{word-audio}` with
     * other markers, such as `{audio}{word-audio}`; with none at all, that field is written only
     * when the note holds no sound in it other than
     * line clips of this app: any other sound may be the pronunciation, which the new value
     * would not have.
     */
    fun updateFields(
        templates: Map<String, String>,
        context: CardContext,
        keyField: String,
        existing: Map<String, String> = emptyMap()
    ): Map<String, String> {
        val with = if (context.wordAudioName.isNullOrEmpty()) {
            context.copy(wordAudioName = keptWordAudio(templates, existing))
        } else context
        return updatable(templates, build(templates, with), keyField, !with.wordAudioName.isNullOrEmpty(), existing)
    }

    /** The same rules for [fields] that are built already. */
    fun updatable(
        templates: Map<String, String>,
        fields: Map<String, String>,
        keyField: String,
        hasWordAudio: Boolean,
        existing: Map<String, String>
    ): Map<String, String> =
        fields.filter { (name, value) ->
            val markers = markersIn(listOf(templates[name].orEmpty()))
            val forWordAudio = !hasWordAudio && "word-audio" in markers
            // A field for the pronunciation alone is never written on an update, also when one
            // was fetched: what the note plays there may be a recording the user chose.
            val onlyWordAudio = markers.size == 1 && "word-audio" in markers
            val mayHoldPronunciation = forWordAudio && markers.size > 1 &&
                soundsIn(existing[name].orEmpty()).any { !isLineClip(it) }
            name != keyField && value.isNotBlank() && !onlyWordAudio && !mayHoldPronunciation
        }

    /** How a field shows a picture, and plays a sound, that Anki keeps under [name]. */
    fun pictureTag(name: String) = "<img src=\"${JapaneseText.escapeHtml(name)}\">"

    fun soundTag(name: String) = "[sound:$name]"

    /** Yomitan's names for markers that have another name here (CardBuilder::Value on the desktop). */
    private val yomitanNames = mapOf(
        "furigana-plain" to "furigana",
        "sentence-furigana-plain" to "sentence-furigana",
        "document-title" to "source",
        "pitch-accent-graphs" to "pitch-graph",
    )

    private fun value(marker: String, c: CardContext): String? {
        yomitanNames[marker]?.let { return value(it, c) }
        val word = c.word
        return when (marker) {
            // Text selected in Yomitan's popup. This popup has no selection; note types that show
            // this field in place of the main definition fall back to it when the field is empty.
            "popup-selection-text" -> word?.takeIf { it.picked > 0 }?.let { glossary(it.entries.take(it.picked)) } ?: ""

            // As Yomitan writes them: "[3]" in a span that names the position, several in a list.
            "pitch-accent-positions" -> {
                val items = word?.pitches?.flatMap { it.positions }?.distinct().orEmpty().map {
                    "<span class=\"pronunciation-downstep-notation\" data-downstep-position=\"$it\">[$it]</span>"
                }
                if (items.size < 2) items.joinToString("") else items.joinToString("</li><li>", "<ol><li>", "</li></ol>")
            }

            // As Yomitan writes it, 9999999 when no list ranks the word, so that such a word sorts last.
            "frequency-harmonic-rank" ->
                word?.let { DictionaryLookup.harmonicRank(it.frequencies)?.toString() } ?: "9999999"

            // A card of the sentence alone has no word. The line stands in for it, so that a
            // note type made for words (whose first field is the word) still gets a note.
            "expression" -> word?.expression ?: joined(JapaneseText.escapeHtml(c.line.text))

            "reading" -> word?.let { it.reading.ifEmpty { it.expression } } ?: ""

            "furigana" -> word?.let { JapaneseText.ankiFurigana(it.expression, it.reading) }
                ?: joinedFurigana(JapaneseText.escapeHtml(c.line.toAnkiFurigana()))

            "furigana-html" -> word?.let { JapaneseText.rubyHtml(it.expression, it.reading) }
                ?: c.line.toRubyHtml().replace("<br>", "")

            "glossary" -> word?.let { glossary(cardEntries(it, c), firstOnly = false) } ?: ""

            "glossary-first" -> word?.let {
                if (it.picked > 0) glossary(it.entries.take(it.picked)) else glossary(cardEntries(it, c), firstOnly = true)
            } ?: ""

            "glossary-plain" -> word?.let { cardEntries(it, c) }?.joinToString("\n") { entry ->
                GlossaryRenderer.toPlainText(entry.glossaryJson)
            }?.let(JapaneseText::escapeHtml)?.replace("\n", "<br>") ?: ""

            "sentence" -> sentenceHtml(c.line.text, c.wordRange)

            "sentence-plain" -> joined(JapaneseText.escapeHtml(c.line.text))

            "translation" -> JapaneseText.escapeHtml(c.line.meta["translation"].orEmpty()).replace("\n", "<br>")

            "context" -> c.before.joinToString("<br>") { joined(JapaneseText.escapeHtml(it)) }

            "previous-sentence" ->
                c.before.lastOrNull()?.let { joined(JapaneseText.escapeHtml(it)) } ?: ""

            "sentence-furigana" ->
                joinedFurigana(JapaneseText.escapeHtml(c.line.toAnkiFurigana()))

            "sentence-furigana-html" -> c.line.toRubyHtml().replace("<br>", "")

            "screenshot" -> c.screenshotName?.let(::pictureTag) ?: ""

            "audio" -> c.audioName?.let(::soundTag) ?: ""

            "word-audio" -> c.wordAudioName?.let(::soundTag) ?: ""

            "speaker" -> JapaneseText.escapeHtml(c.line.speaker)

            "source" -> JapaneseText.escapeHtml(c.gameTitle)

            "console" -> JapaneseText.escapeHtml(c.console)

            "url" -> JapaneseText.escapeHtml(c.gameUrl)
            "scene" -> "" // a link to a state on the computer that made the card: the desktop's alone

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
                marker.startsWith(SINGLE) -> word?.let { singleGlossary(it, marker.removePrefix(SINGLE), c.dictionaryTitles) } ?: ""
                marker.startsWith(SINGLE_FREQUENCY) -> word?.frequencies?.let { all ->
                    val name = named(marker.removePrefix(SINGLE_FREQUENCY), c.dictionaryTitles.ifEmpty { all.map { it.dictionary } })
                    all.firstOrNull { kebabCase(it.dictionary) == name }?.display?.let(JapaneseText::escapeHtml)
                } ?: ""
                else -> categoryGlossary(marker, c)
            }
        }
    }

    /** Returns lookup entries eligible for cards, excluding dictionaries marked as excluded. */
    private fun cardEntries(word: LookupResult, c: CardContext): List<TermEntry> =
        word.entries.take(word.picked) + word.entries.drop(word.picked).filter { DictionaryCategories.of(it.dictionary, c.dictionaryCategories) != DictionaryCategories.EXCLUDE }

    /**
     * [word] with the entries chosen in the popup (their numbers in its entries) first. The markers
     * of one definition ({glossary-first}, the category ones) then give those alone, and {glossary}
     * begins with them, a dictionary kept off cards included.
     */
    fun pick(word: LookupResult, chosen: Collection<Int>): LookupResult {
        val (first, rest) = word.entries.withIndex().partition { it.index in chosen }
        return word.copy(entries = (first + rest).map { it.value }, picked = first.size)
    }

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
        if (word.picked > 0 && match.groupValues[2].isNotEmpty()) return glossary(word.entries.take(word.picked), label)
        val first = firstOfCategory(word, c, category, label)
        if (first.isNotEmpty() || match.groupValues[2].isEmpty()) return first
        val other = if (category == DictionaryCategories.MONOLINGUAL) DictionaryCategories.BILINGUAL else DictionaryCategories.MONOLINGUAL
        return firstOfCategory(word, c, other, label)
    }

    /** Returns formatted definitions from the first dictionary matching [category], in configured priority order. */
    private fun firstOfCategory(word: LookupResult, c: CardContext, category: String, label: Label): String {
        val seen = HashSet<String>()
        for ((at, first) in word.entries.withIndex()) {
            if (!seen.add(first.dictionary)) continue
            if (DictionaryCategories.of(first.dictionary, c.dictionaryCategories, first.scoped) != category) continue
            // Of a dictionary with chosen entries, those alone.
            val among = if (at < word.picked) word.entries.take(word.picked) else word.entries
            val html = glossary(among.filter { it.dictionary == first.dictionary }, label)
            if (html.isNotEmpty()) return html
        }
        return ""
    }

    /**
     * {single-glossary-NAME}, {single-glossary-NAME-brief}, {single-glossary-NAME-no-dictionary}:
     * [wanted] is what follows "single-glossary-". A dictionary of that whole name comes first.
     */
    private fun singleGlossary(word: LookupResult, wanted: String, installed: List<String>): String {
        val titles = installed.ifEmpty { word.entries.map { it.dictionary } }
        for ((suffix, label) in listOf("" to Label.FULL, "-brief" to Label.BRIEF, "-no-dictionary" to Label.NO_DICTIONARY)) {
            if (!wanted.endsWith(suffix) || wanted.length == suffix.length) continue
            val name = named(wanted.removeSuffix(suffix), titles) ?: continue
            val entries = word.entries.filter { kebabCase(it.dictionary) == name }
            if (entries.isNotEmpty()) return glossary(entries, label)
        }
        return ""
    }

    /** The name in a marker's form of the one of [titles] that [wanted] means, or null. */
    private fun named(wanted: String, titles: List<String>): String? {
        val names = titles.map(::kebabCase).toTypedArray()
        return names.getOrNull(NativeLogic.namedDictionary(wanted, names))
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
        return joined(JapaneseText.escapeHtml(cut))
    }

    /** The line as HTML with [range] in bold. */
    private fun sentenceHtml(text: String, range: IntRange?): String {
        if (range == null || range.isEmpty() || range.first < 0 || range.last >= text.length) {
            return joined(JapaneseText.escapeHtml(text))
        }
        val before = JapaneseText.escapeHtml(text.substring(0, range.first))
        val inside = JapaneseText.escapeHtml(text.substring(range.first, range.last + 1))
        val after = JapaneseText.escapeHtml(text.substring(range.last + 1))
        return joined("$before<b>$inside</b>$after")
    }

    /**
     * A line of the game as one line on the card: where the game broke it to fit its text box
     * (「…』でし / たー」), the card does not. The game and the text panel keep the break.
     */
    private fun joined(text: String): String = text.replace("\r", "").replace("\n", "")

    /**
     * The same for a line in Anki's furigana form: a break just before a base with a reading
     * becomes the space Anki's furigana filter needs to know where that base begins (and hides).
     */
    private fun joinedFurigana(text: String): String = joined(BEFORE_READING.replace(text, " "))

    private val BEFORE_READING = Regex("\n(?=[^ \\[\n<]*\\[)")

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
     * Generates initial field templates for a note type by matching common field names from
     * popular Japanese mining note types. Unmatched fields are left blank for manual mapping.
     */
    /** A popular note type: its name, fields that together tell it apart, and what goes in each field. */
    private class NoteTemplate(val name: String, val marks: List<String>, val fields: Map<String, String>)

    // Kiku has Lapis's fields and two more, so it is tried first. SelectionText and
    // SentenceFurigana are left empty: these note types show them in place of the main definition
    // and of the sentence, and the sentence's furigana here has no bold word. The same table as
    // the desktop's (card_builder.cpp, NoteTemplates).
    private val lapisFields = mapOf(
        "Expression" to "{expression}",
        "ExpressionFurigana" to "{furigana}",
        "ExpressionReading" to "{reading}",
        "ExpressionAudio" to "{word-audio}",
        "MainDefinition" to "{glossary-first}",
        "Sentence" to "{sentence}",
        "SentenceAudio" to "{audio}",
        "Picture" to "{screenshot}",
        "Glossary" to "{glossary}",
        "PitchPosition" to "{pitch-accent-positions}",
        "PitchCategories" to "{pitch-categories}",
        "Frequency" to "{frequencies}",
        "FreqSort" to "{frequency-harmonic-rank}",
        "MiscInfo" to "{source}",
    )

    private val noteTemplates = listOf(
        NoteTemplate("Kiku", listOf("RelatedExpression", "MainDefinition", "IsSentenceCard"),
            lapisFields + ("SentenceTranslation" to "{translation}")),
        NoteTemplate("Lapis", listOf("ExpressionFurigana", "MainDefinition", "IsSentenceCard", "FreqSort"), lapisFields),
        NoteTemplate("Senren", listOf("dictionaryPreference", "selectionText", "definition"), mapOf(
            "word" to "{expression}",
            "reading" to "{reading}",
            "sentence" to "{sentence}",
            "sentenceTranslation" to "{translation}",
            "definition" to "{glossary-first}",
            "wordAudio" to "{word-audio}",
            "sentenceAudio" to "{audio}",
            "picture" to "{screenshot}",
            "glossary" to "{glossary}",
            "pitchPositions" to "{pitch-accent-positions}",
            "pitchCategories" to "{pitch-categories}",
            "frequencies" to "{frequencies}",
            "freqSort" to "{frequency-harmonic-rank}",
            "miscInfo" to "{source}",
        )),
        NoteTemplate("JPMN", listOf("PrimaryDefinition", "WordReadingHiragana", "PAPositions"), mapOf(
            "Key" to "{expression}",
            "Word" to "{expression}",
            "WordReading" to "{furigana}",
            "PrimaryDefinition" to "{glossary-first}",
            "Sentence" to "{sentence}",
            "Picture" to "{screenshot}",
            "WordAudio" to "{word-audio}",
            "SentenceAudio" to "{audio}",
            "PAGraphs" to "{pitch-graph}",
            "PASilence" to "[sound:_silence.wav]",
            "WordReadingHiragana" to "{reading}",
            "FrequencySort" to "{frequency-harmonic-rank}",
            "ExtraDefinitions" to "{glossary}",
        )),
    )

    private fun templateFor(fields: List<String>): NoteTemplate? = noteTemplates.firstOrNull { template ->
        template.marks.all { mark -> fields.any { it.equals(mark, ignoreCase = true) } }
    }

    /**
     * The name of a popular note type ("Lapis", "Kiku", "Senren", "JPMN") whose fields [fields] are,
     * told by fields only it has, or null. For such a note type [suggestMapping] gives the whole
     * template its guide sets up, in this app's markers.
     */
    fun knownNoteType(fields: List<String>): String? = templateFor(fields)?.name

    /** A game's own deck as it is offered: named after the game, inside the deck cards usually go to. */
    fun gameDeck(usual: String, title: String): String {
        val name = title.replace("::", ":").trim().replace(Regex("\\s+"), " ")
        return if (usual.isEmpty()) name else "$usual::$name"
    }

    /**
     * The deck a word is looked for in when a card goes to [deck]: the usual deck where that one is
     * inside it, so that a word mined in another game is still known.
     */
    fun scopeOf(deck: String, usual: String): String =
        if (usual.isNotEmpty() && deck.startsWith("$usual::")) usual else deck

    fun suggestMapping(fields: List<String>): Map<String, String> {
        templateFor(fields)?.let { known ->
            return fields.associateWith { field ->
                known.fields.entries.firstOrNull { it.key.equals(field, ignoreCase = true) }?.value ?: ""
            }
        }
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
