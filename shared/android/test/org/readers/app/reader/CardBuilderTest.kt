// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.readers.app.reader.anki.CardBuilder
import org.readers.app.reader.anki.CardContext
import org.readers.app.reader.dict.Frequency
import org.readers.app.reader.dict.LookupResult
import org.readers.app.reader.dict.PitchAccent
import org.readers.app.reader.dict.TermEntry
import org.readers.app.reader.model.RubySpan
import org.readers.app.reader.model.TextLine
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class CardBuilderTest {
    private val line = TextLine(
        sequence = 1, frame = 1, audioPosition = 100, channel = "dialogue", speaker = "タロウ",
        text = "ここの道を\n見張れ <now>", ruby = listOf(RubySpan(3, 1, "みち"), RubySpan(6, 2, "みは")),
        sourceId = "s", meta = emptyMap(), timestamp = 1
    )

    private fun entry(dictionary: String, glossary: String, tags: String = "v5") = TermEntry(
        dictionaryId = 1, dictionary = dictionary, priority = 0, expression = "見張る",
        reading = "みはる", definitionTags = tags, rules = "v5", score = 1, glossaryJson = glossary,
        sequence = 1, termTags = ""
    )

    private val word = LookupResult(
        expression = "見張る", reading = "みはる", matchedText = "見張れ", reasons = listOf("imperative"),
        entries = listOf(
            entry("JMdict", """["to keep watch","to stand guard"]"""),
            entry("大辞林", """["注意して番をする。"]""", tags = "")
        ),
        frequencies = listOf(Frequency("JPDB", "4200", 4200.0, true), Frequency("BCCWJ", "9000", 9000.0, true)),
        pitches = listOf(PitchAccent("NHK", "みはる", listOf(2, 0)))
    )

    private val context = CardContext(
        line = line, gameTitle = "真・女神転生IV", word = word, wordRange = 6..8,
        screenshotName = "shot 1.jpg", audioName = "clip.m4a"
    )

    private fun fill(template: String, c: CardContext = context) =
        CardBuilder.build(mapOf("F" to template), c).getValue("F")

    @Test
    fun aFieldsStyleIsPutAroundItsText() {
        fun styled(template: String, style: String) = CardBuilder.build(mapOf("F" to template), context, mapOf("F" to style)).getValue("F")
        assertEquals("ここの道を<b>見張れ</b> &lt;now&gt;", styled("{sentence}", ""))
        assertEquals("ここの道を<i><u>見張れ</u></i> &lt;now&gt;", styled("{sentence}", "word=italic,underline"))
        assertEquals("<b>ここの道を見張れ &lt;now&gt;</b>", styled("{sentence}", "word= field=bold"))
        assertEquals("[sound:clip.m4a]", styled("{audio}", "field=bold"))
        assertEquals("", styled("{translation}", "field=yellow"))
    }

    @Test
    fun theChosenDefinitionsComeFirst() {
        val four = word.copy(entries = listOf(
            entry("A", """["one"]"""), entry("A", """["two"]"""), entry("B", """["three"]"""), entry("C", """["four"]""")
        ))
        val setup = context.copy(dictionaryCategories = mapOf("A" to "bilingual", "B" to "exclude", "C" to "monolingual"))
        fun one(marker: String, chosen: List<Int>) =
            fill(marker, setup.copy(word = CardBuilder.pick(four, chosen))).replace(Regex("<[^>]*>"), "").replace(Regex("\\([^)]*\\) ?"), "")
        assertEquals("onetwo", one("{glossary-first}", emptyList()))
        assertEquals("", one("{popup-selection-text}", emptyList()))
        assertEquals("three", one("{glossary-first}", listOf(2)))
        assertEquals("three", one("{popup-selection-text}", listOf(2)))
        assertEquals("threeonetwofour", one("{glossary}", listOf(2)))
        assertEquals("three", one("{monolingual-definition-fallback}", listOf(2)))
        assertEquals("four", one("{monolingual-definition}", listOf(2)))
        assertEquals("two", one("{bilingual-definition}", listOf(1)))
    }

    @Test
    fun clozePartsThePitchGraphOneFrequencyListAndKanji() {
        assertEquals("ここの道を|見張れ| &lt;now&gt;", fill("{cloze-prefix}|{cloze-body}|{cloze-suffix}"))
        assertEquals(
            "ここの道を見張れ &lt;now&gt;||",
            fill("{cloze-prefix}|{cloze-body}|{cloze-suffix}", context.copy(word = null, wordRange = null))
        )
        assertEquals("9000", fill("{single-frequency-bccwj}"))
        assertEquals("", fill("{single-frequency-none}"))
        assertEquals("single-frequency-jpdb-v2", CardBuilder.singleFrequencyMarker("JPDB v2"))
        assertEquals("見張", fill("{kanji}"))
        assertEquals("JMdict", fill("{dictionary}"))
        assertTrue(fill("{glossary-brief}").contains("<li data-dictionary=\"JMdict\">"))
        assertTrue(fill("{glossary-no-dictionary}").contains("<i>(v5)</i>"))
        // The same pictures as the desktop's (CardBuilder::PitchGraph).
        assertEquals(2, CardBuilder.moraCount("きょう"))
        val graph = CardBuilder.pitchGraph("たべる", 2)
        assertTrue(graph.contains("points=\"10,21 32,7 54,21 76,21\""))
        assertTrue(graph.contains("currentColor"))
        assertTrue(CardBuilder.pitchGraph("さくら", 0).contains("points=\"10,21 32,7 54,7 76,7\""))
        assertTrue(CardBuilder.pitchGraph("ねこ", 1).contains("points=\"10,7 32,21 54,21\""))
        assertEquals("", CardBuilder.pitchGraph("", 1))
        assertEquals(2, Regex("<svg").findAll(fill("{pitch-graph}")).count())
    }

    @Test
    fun pitchPatternsByName() {
        // The name of one drop, as Yomitan names it.
        assertEquals("heiban", CardBuilder.pitchCategory("さくら", 0, false))
        assertEquals("atamadaka", CardBuilder.pitchCategory("ねこ", 1, false))
        assertEquals("nakadaka", CardBuilder.pitchCategory("たまご", 2, false))
        assertEquals("odaka", CardBuilder.pitchCategory("おとこ", 3, false))
        // きょ is one mora: 今日 (きょう, 2 morae) with a drop after the second is odaka.
        assertEquals("odaka", CardBuilder.pitchCategory("きょう", 2, false))
        // っ and ー are a mora each: がっこう has four.
        assertEquals("nakadaka", CardBuilder.pitchCategory("がっこう", 3, false))
        assertEquals("kifuku", CardBuilder.pitchCategory("たべる", 2, true))
        assertEquals("heiban", CardBuilder.pitchCategory("あける", 0, true))
        assertEquals("", CardBuilder.pitchCategory("ねこ", -1, false))

        // On a card: each pattern once, with a comma and no space; a verb by its entries' word class.
        assertEquals("kifuku,heiban", fill("{pitch-categories}"))
        assertEquals("kifuku,heiban", fill("{pitch-accent-categories}"))
        fun classed(rules: String, tags: String) =
            context.copy(word = word.copy(entries = word.entries.map { it.copy(rules = rules, definitionTags = tags) }))
        assertEquals("nakadaka,heiban", fill("{pitch-categories}", classed("", "")))
        // A noun that takes する is named as a noun.
        assertEquals("nakadaka,heiban", fill("{pitch-categories}", classed("vs", "n vs")))
        assertEquals("", fill("{pitch-categories}", context.copy(word = null)))
        assertEquals("{pitch-categories}", CardBuilder.suggestMapping(listOf("PitchCategories")).getValue("PitchCategories"))
    }

    @Test
    fun oneDictionarysDefinitions() {
        assertEquals("single-glossary-jmdict-english", CardBuilder.singleGlossaryMarker("JMdict (English)"))
        assertEquals("single-glossary-jitendexorg-2025-06-01", CardBuilder.singleGlossaryMarker("Jitendex.org [2025-06-01]"))
        assertEquals("single-glossary-明鏡国語辞典-第三版", CardBuilder.singleGlossaryMarker("明鏡国語辞典　第三版"))
        assertEquals("", CardBuilder.singleGlossaryMarker("()"))
        val offered = CardBuilder.singleGlossaryMarkers(listOf("Dict A", "Dict B", "dict_a"))
        assertEquals(listOf("single-glossary-dict-a", "single-glossary-dict-b"), offered.map { it.first })

        val first = fill("{single-glossary-jmdict}")
        assertTrue(first.contains("to keep watch"))
        assertTrue(first.contains("<i>(v5, JMdict)</i>"))
        assertFalse(first.contains("番をする"))
        // A title with Japanese in it is a marker too.
        val second = fill("a {single-glossary-大辞林} b")
        assertTrue(second.startsWith("a <div"))
        assertTrue(second.endsWith("</div> b"))
        assertTrue(second.contains("注意して番をする。"))
        assertFalse(second.contains("to keep watch"))
        // Without the dictionary's name, and without anything before the definitions.
        assertTrue(fill("{single-glossary-jmdict-no-dictionary}").contains("<i>(v5)</i> "))
        val brief = fill("{single-glossary-jmdict-brief}")
        assertTrue(brief.contains("to keep watch"))
        assertFalse(brief.contains("<i>("))
        // A dictionary that has nothing for this word leaves the field empty.
        assertEquals("xy", fill("x{single-glossary-dict-c}y"))
        assertTrue("audio" in CardBuilder.markersIn(listOf("{single-glossary-明鏡国語辞典-第三版}{audio}")))
    }

    @Test
    fun tagsWithGameConsoleAndSpeaker() {
        val card = context.copy(gameTitle = "Test & Game", console = NativeLogic.consoleName("ps2"), line = line.copy(speaker = "成歩堂"))
        val tags = listOf("furoshiki", "{source}", "{console}", "by::{speaker}", "furoshiki")
        assertEquals(listOf("furoshiki", "Test_&_Game", "PlayStation_2", "by::成歩堂"), CardBuilder.tags(tags, card))
        // A marker with nothing for this card: its tag is left out.
        assertEquals(listOf("furoshiki", "Test_&_Game"), CardBuilder.tags(tags, card.copy(console = "", line = line.copy(speaker = ""))))
        assertEquals("PlayStation 2", fill("{console}", card))
    }

    @Test
    fun definitionsByCategory() {
        // Categories default from dictionary titles (JMdict, 大辞林); setting "none" overrides auto-detection.
        assertTrue(fill("{monolingual-definition}").contains("番をする"))
        assertTrue(fill("{bilingual-definition}").contains("to keep watch"))
        val neither = context.copy(dictionaryCategories = mapOf("JMdict" to "none", "大辞林" to "none"))
        assertEquals("xy", fill("x{monolingual-definition}{bilingual-definition-fallback}y", neither))
        assertEquals("bilingual", org.readers.app.reader.dict.DictionaryCategories.ofTitle("Jitendex.org [2025-06-01]"))
        assertEquals("monolingual", org.readers.app.reader.dict.DictionaryCategories.ofTitle("明鏡国語辞典　第三版"))
        assertEquals(null, org.readers.app.reader.dict.DictionaryCategories.ofTitle("JMnedict"))
        assertEquals(null, org.readers.app.reader.dict.DictionaryCategories.ofTitle("旺文社漢字典 第四版"))
        val first = word.entries[0].dictionary
        val second = word.entries[1].dictionary
        val both = context.copy(dictionaryCategories = mapOf(first to "bilingual", second to "monolingual"))
        assertTrue(fill("{monolingual-definition}", both).contains("番をする"))
        assertFalse(fill("{monolingual-definition}", both).contains("to keep watch"))
        assertTrue(fill("{bilingual-definition}", both).contains("to keep watch"))
        assertFalse(fill("{bilingual-definition}", both).contains("番をする"))
        assertTrue(fill("{bilingual-definition-no-dictionary}", both).contains("<i>(v5)</i> "))
        assertFalse(fill("{bilingual-definition-brief}", both).contains("<i>("))
        // The alternate category is only used by "-fallback" markers.
        val one = context.copy(dictionaryCategories = mapOf(first to "bilingual", second to "none"))
        assertEquals("", fill("{monolingual-definition}", one))
        assertTrue(fill("{monolingual-definition-fallback}", one).contains("to keep watch"))
        assertFalse(fill("{monolingual-definition-fallback-brief}", one).contains("<i>("))
        // Dictionaries marked "exclude" are omitted from general glossary markers but still available via single-glossary markers.
        val off = context.copy(dictionaryCategories = mapOf(first to "exclude"))
        assertFalse(fill("{glossary}", off).contains("to keep watch"))
        assertTrue(fill("{glossary}", off).contains("番をする"))
        assertTrue(fill("{glossary-first}", off).contains("番をする"))
        assertFalse(fill("{glossary-plain}", off).contains("to keep watch"))
        assertTrue(fill("{single-glossary-jmdict}", off).contains("to keep watch"))
    }

    @Test
    fun definitionsFromNamesDictionaries() {
        // Empty when no names dictionary is present.
        assertEquals("", fill("{name-glossary}"))
        // Names dictionaries are matched by title (JMnedict), explicit kind override, or scoped game-dictionary flag.
        fun named(second: TermEntry) = context.copy(word = word.copy(entries = listOf(word.entries[0], second)))
        val byTitle = named(word.entries[1].copy(dictionary = "JMnedict"))
        assertTrue(fill("{name-glossary}", byTitle).contains("番をする"))
        assertFalse(fill("{name-glossary}", byTitle).contains("to keep watch"))
        val chosen = byTitle.copy(dictionaryKinds = mapOf("JMnedict" to "word", "JMdict" to "name"))
        assertTrue(fill("{name-glossary}", chosen).contains("to keep watch"))
        assertFalse(fill("{name-glossary}", chosen).contains("番をする"))
        val scoped = named(word.entries[1].copy(scoped = true))
        assertTrue(fill("{name-glossary}", scoped).contains("番をする"))
        assertTrue(fill("{glossary}", scoped).contains("番をする"))
    }

    @Test
    fun theLinesBefore() {
        assertEquals("|", fill("{context}|{previous-sentence}"))
        val after = context.copy(before = listOf("一つ目", "二つ<目>\nの行"))
        assertEquals("一つ目<br>二つ&lt;目&gt;の行", fill("{context}", after))
        assertEquals("二つ&lt;目&gt;の行", fill("{previous-sentence}", after))
    }

    @Test
    fun theLinesEnglishIsThereOnlyIfItHasOne() {
        val subtitle = context.copy(line = line.copy(meta = mapOf("translation" to "Keep <watch>.")))
        assertEquals("Keep &lt;watch&gt;.", fill("{translation}", subtitle))
        assertEquals("", fill("{translation}"))
        assertEquals("{translation}", CardBuilder.suggestMapping(listOf("englishSentence")).getValue("englishSentence"))
    }

    @Test
    fun wordMarkers() {
        assertEquals("見張る", fill("{expression}"))
        assertEquals("みはる", fill("{reading}"))
        assertEquals("見張[みは]る", fill("{furigana}"))
        assertEquals("<ruby>見張<rt>みは</rt></ruby>る", fill("{furigana-html}"))
        assertEquals("見張れ", fill("{matched-text}"))
        assertEquals("imperative", fill("{inflection}"))
        assertEquals("v5", fill("{part-of-speech}"))
        assertEquals("JPDB: 4200<br>BCCWJ: 9000", fill("{frequencies}"))
        assertEquals("5727", fill("{frequency-rank}")) // harmonic mean of 4200 and 9000
        assertEquals("2, 0", fill("{pitch-positions}"))
    }

    @Test
    fun sentenceMarkersEscapeTheGameText() {
        assertEquals("ここの道を<b>見張れ</b> &lt;now&gt;", fill("{sentence}"))
        assertEquals("ここの道を見張れ &lt;now&gt;", fill("{sentence-plain}"))
        // Anki's furigana filter starts a base after a space or a tag: the game's break before 見張 becomes the space.
        assertEquals("ここの 道[みち]を 見張[みは]れ &lt;now&gt;", fill("{sentence-furigana}"))
        assertEquals(
            "ここの<ruby>道<rt>みち</rt></ruby>を<ruby>見張<rt>みは</rt></ruby>れ &lt;now&gt;",
            fill("{sentence-furigana-html}")
        )
        assertEquals("タロウ", fill("{speaker}"))
        assertEquals("真・女神転生IV", fill("{source}"))
        // The game's page, as {url} is the page's address in Yomitan; nothing without a game.
        assertEquals("", fill("{url}"))
        val addressed = context.copy(gameUrl = "https://ec.nintendo.com/apps/uljm05000/JP")
        assertEquals("https://ec.nintendo.com/apps/uljm05000/JP", fill("{url}", addressed))
        assertEquals(
            "<a href=\"https://ec.nintendo.com/apps/uljm05000/JP\">真・女神転生IV</a>",
            fill("<a href=\"{url}\">{source}</a>", addressed)
        )
    }

    @Test
    fun mediaMarkers() {
        assertEquals("<img src=\"shot 1.jpg\">", fill("{screenshot}"))
        assertEquals("[sound:clip.m4a]", fill("{audio}"))
        val bare = context.copy(screenshotName = null, audioName = null)
        assertEquals("", fill("{screenshot}", bare))
        assertEquals("", fill("{audio}", bare))
    }

    @Test
    fun glossaryListsEveryDictionaryInYomitanStructure() {
        assertEquals(
            "<div style=\"text-align: left;\" class=\"yomitan-glossary\"><ol>" +
                "<li data-dictionary=\"JMdict\"><i>(v5, JMdict)</i> " +
                "<ul><li>to keep watch</li><li>to stand guard</li></ul></li>" +
                "<li data-dictionary=\"大辞林\"><i>(大辞林)</i> 注意して番をする。</li>" +
                "</ol></div>",
            fill("{glossary}")
        )
        val first = fill("{glossary-first}")
        assertTrue(first.contains("JMdict"))
        assertFalse(first.contains("大辞林"))
        assertEquals("to keep watch; to stand guard<br>注意して番をする。", fill("{glossary-plain}"))
    }

    @Test
    fun templatesMixMarkersAndTextAndKeepUnknownMarkersVisible() {
        assertEquals("見張る【みはる】", fill("{expression}【{reading}】"))
        assertEquals("{expresion}", fill("{expresion}"))
        assertEquals("plain text", fill("plain text"))
    }

    @Test
    fun onASentenceCardTheLineStandsInForTheWord() {
        val sentenceOnly = CardContext(line = line, gameTitle = "G")
        // A note type made for words has the word as its first field, and Anki takes no note
        // whose first field is empty.
        assertEquals("ここの道を見張れ &lt;now&gt;", fill("{expression}", sentenceOnly))
        assertEquals(fill("{sentence-furigana}", sentenceOnly), fill("{furigana}", sentenceOnly))
        assertEquals(fill("{sentence-furigana-html}", sentenceOnly), fill("{furigana-html}", sentenceOnly))
        assertEquals("", fill("{reading}", sentenceOnly))
        assertEquals("", fill("{glossary}", sentenceOnly))
        assertEquals("ここの道を見張れ &lt;now&gt;", fill("{sentence}", sentenceOnly))
    }

    @Test
    fun detectsWhichMediaAreNeeded() {
        val templates = listOf("{expression}", "{sentence}<br>{screenshot}", "")
        assertTrue(CardBuilder.needsScreenshot(templates))
        assertFalse(CardBuilder.needsAudio(templates))
        assertEquals(setOf("expression", "sentence", "screenshot"), CardBuilder.markersIn(templates))
    }

    @Test
    fun suggestsTemplatesForCommonNoteTypes() {
        val fields = listOf(
            "Expression", "ExpressionFurigana", "ExpressionReading", "ExpressionAudio", "MainDefinition",
            "Sentence", "SentenceFurigana", "SentenceAudio", "Picture", "FreqSort", "PitchPosition",
            "MiscInfo", "Hint"
        )
        val suggestion = CardBuilder.suggestMapping(fields)
        assertEquals(fields, suggestion.keys.toList())
        assertEquals("{expression}", suggestion["Expression"])
        assertEquals("{furigana}", suggestion["ExpressionFurigana"])
        assertEquals("{reading}", suggestion["ExpressionReading"])
        assertEquals("{word-audio}", suggestion["ExpressionAudio"]) // the word as somebody says it
        assertEquals("{glossary}", suggestion["MainDefinition"])
        assertEquals("{sentence}", suggestion["Sentence"])
        assertEquals("{sentence-furigana}", suggestion["SentenceFurigana"])
        assertEquals("{audio}", suggestion["SentenceAudio"])
        assertEquals("{screenshot}", suggestion["Picture"])
        assertEquals("{frequency-rank}", suggestion["FreqSort"])
        assertEquals("{pitch-positions}", suggestion["PitchPosition"])
        assertEquals("{source}", suggestion["MiscInfo"])
        assertEquals("", suggestion["Hint"])
    }

    @Test
    fun mappingRoundTripsThroughStorage() {
        val mapping = linkedMapOf("Expression" to "{expression}", "Notes" to "from \"{source}\"")
        assertEquals(mapping, CardBuilder.parseMapping(CardBuilder.mappingToJson(mapping)))
        assertTrue(CardBuilder.parseMapping("").isEmpty())
        assertTrue(CardBuilder.parseMapping("not json").isEmpty())
    }

    @Test
    fun everyAdvertisedMarkerIsImplemented() {
        for ((marker, _) in CardBuilder.MARKERS) {
            assertFalse("{$marker} is listed but not handled", fill("{$marker}") == "{$marker}")
        }
    }

    @Test
    fun supplementaryPlaneKanjiPreservedInKanjiMarker() {
        val shika = "\uD842\uDF9F" // U+20B9F (𠮟), Joyo kanji in CJK Extension B
        val card = context.copy(word = word.copy(expression = "${shika}る$shika"))
        assertEquals(shika, fill("{kanji}", card))
    }

    @Test
    fun kebabCaseNormalisesUnicodeSpacesLikeDesktop() {
        assertEquals("single-glossary-jmdict-english", CardBuilder.singleGlossaryMarker("JMdict\u00A0English"))
    }

    @Test
    fun translationConvertsNewlinesToBreaksLikeDesktop() {
        val multi = context.copy(line = line.copy(meta = mapOf("translation" to "line 1\nline 2")))
        assertEquals("line 1<br>line 2", fill("{translation}", multi))
    }

    @Test
    fun scopedNamesDictionaryNotAutoClassifiedAsBilingual() {
        val scopedEntry = entry("名前 · Some English Game", """["Name"]""").copy(scoped = true)
        val card = context.copy(word = word.copy(entries = listOf(scopedEntry)))
        assertEquals("", fill("{bilingual-definition}", card))
    }

    @Test
    fun updateFieldsKeepsCombinedAudioAndSkipsPureWordAudio() {
        assertTrue(CardBuilder.shouldFindExisting(org.readers.app.reader.anki.Duplicates.ALLOW, true))
        assertFalse(CardBuilder.shouldFindExisting(org.readers.app.reader.anki.Duplicates.ALLOW, false))
        assertTrue(CardBuilder.shouldFindExisting(org.readers.app.reader.anki.Duplicates.REFUSE_IN_DECK, false))

        val templates = mapOf(
            "Expression" to "{expression}",
            "Sentence" to "{sentence}",
            "Audio" to "{audio}{word-audio}",
            "WordAudio" to "{word-audio}",
            "WrappedWordAudio" to "<span>{word-audio}</span>",
            "Picture" to "{screenshot}"
        )
        val updated = CardBuilder.updateFields(templates, context.copy(audioName = "clip.m4a", screenshotName = null, wordAudioName = null), "Expression")
        assertFalse(updated.containsKey("Expression"))
        assertTrue(updated.containsKey("Sentence"))
        assertEquals("[sound:clip.m4a]", updated["Audio"])
        assertFalse(updated.containsKey("WordAudio"))
        assertFalse(updated.containsKey("WrappedWordAudio"))
        assertFalse(updated.containsKey("Picture"))

        // With a pronunciation fetched for the update, the field for it alone is still left as it is.
        val fetched = CardBuilder.updateFields(
            templates,
            context.copy(audioName = "clip.m4a", screenshotName = null, wordAudioName = "reader_word_fedcba9876543210.mp3"),
            "Expression"
        )
        assertEquals("[sound:clip.m4a][sound:reader_word_fedcba9876543210.mp3]", fetched["Audio"])
        assertFalse(fetched.containsKey("WordAudio"))
        assertFalse(fetched.containsKey("WrappedWordAudio"))

        val noAudio = CardBuilder.updateFields(templates, context.copy(audioName = null, screenshotName = null, wordAudioName = null), "Expression")
        assertFalse(noAudio.containsKey("Audio"))
    }

    @Test
    fun updatingAFieldWithTheClipAndThePronunciationKeepsThePronunciation() {
        val templates = mapOf("Expression" to "{expression}", "Audio" to "{audio}{word-audio}")
        val card = context.copy(audioName = "flycast_reader_1765500000000.m4a", screenshotName = null, wordAudioName = null)

        // The note plays an older clip and the word's recording: the new clip replaces the old
        // one and the recording stays, also under the name Anki gave it.
        var held = mapOf("Audio" to "[sound:flycast_reader_1700000000000.m4a][sound:reader_word_0123456789abcdef.mp3]")
        assertEquals("reader_word_0123456789abcdef.mp3", CardBuilder.keptWordAudio(templates, held))
        assertEquals(
            "[sound:flycast_reader_1765500000000.m4a][sound:reader_word_0123456789abcdef.mp3]",
            CardBuilder.updateFields(templates, card, "Expression", held)["Audio"]
        )
        held = mapOf("Audio" to "[sound:reader_home_1700000000000.ogg][sound:reader_word_0123456789abcdef_1.mp3]")
        assertEquals(
            "[sound:flycast_reader_1765500000000.m4a][sound:reader_word_0123456789abcdef_1.mp3]",
            CardBuilder.updateFields(templates, card, "Expression", held)["Audio"]
        )

        // A recording fetched for this update is the one written.
        assertEquals(
            "[sound:flycast_reader_1765500000000.m4a][sound:reader_word_fedcba9876543210.mp3]",
            CardBuilder.updateFields(templates, card.copy(wordAudioName = "reader_word_fedcba9876543210.mp3"), "Expression", held)["Audio"]
        )

        // A sound that is neither a line clip of the app nor its recording may be a
        // pronunciation from elsewhere: the field is left as it is.
        held = mapOf("Audio" to "[sound:flycast_reader_1700000000000.m4a][sound:forvo_neko.mp3]")
        assertEquals(null, CardBuilder.keptWordAudio(templates, held))
        assertFalse(CardBuilder.updateFields(templates, card, "Expression", held).containsKey("Audio"))

        // Only a line clip, or nothing: the new clip is written.
        held = mapOf("Audio" to "[sound:flycast_reader_1700000000000_ab12.m4a]")
        assertEquals("[sound:flycast_reader_1765500000000.m4a]", CardBuilder.updateFields(templates, card, "Expression", held)["Audio"])
        assertEquals("[sound:flycast_reader_1765500000000.m4a]", CardBuilder.updateFields(templates, card, "Expression")["Audio"])
    }

    @Test
    fun theWordAudioMarkerIsNamedWithoutAProvider() {
        assertEquals("Word pronunciation", CardBuilder.MARKERS.first { it.first == "word-audio" }.second)
    }
    @Test
    fun templatesOfPopularNoteTypes() {
        val lapis = listOf(
            "Expression", "ExpressionFurigana", "ExpressionReading", "ExpressionAudio", "SelectionText",
            "MainDefinition", "DefinitionPicture", "Sentence", "SentenceFurigana", "SentenceAudio", "Picture",
            "Glossary", "Hint", "IsWordAndSentenceCard", "IsClickCard", "IsSentenceCard", "IsAudioCard",
            "PitchPosition", "PitchCategories", "Frequency", "FreqSort", "MiscInfo"
        )
        assertEquals("Lapis", CardBuilder.knownNoteType(lapis))
        val made = CardBuilder.suggestMapping(lapis)
        assertEquals(lapis, made.keys.toList())
        assertEquals("", made["SelectionText"])
        assertEquals("", made["SentenceFurigana"])
        assertEquals("{glossary-first}", made["MainDefinition"])
        assertEquals("{word-audio}", made["ExpressionAudio"])
        assertEquals("{frequency-harmonic-rank}", made["FreqSort"])
        val kiku = lapis + listOf("RelatedExpression", "SentenceTranslation")
        assertEquals("Kiku", CardBuilder.knownNoteType(kiku))
        assertEquals("{translation}", CardBuilder.suggestMapping(kiku)["SentenceTranslation"])
        assertEquals("Senren", CardBuilder.knownNoteType(listOf("word", "definition", "selectionText", "dictionaryPreference")))
        assertEquals("JPMN", CardBuilder.knownNoteType(listOf("Word", "PrimaryDefinition", "WordReadingHiragana", "PAPositions")))
        assertEquals(null, CardBuilder.knownNoteType(listOf("Expression", "Sentence")))
    }

    @Test
    fun yomitanNamesForMarkers() {
        assertEquals(fill("{furigana}"), fill("{furigana-plain}"))
        assertEquals(fill("{sentence-furigana}"), fill("{sentence-furigana-plain}"))
        assertEquals(fill("{source}"), fill("{document-title}"))
        assertEquals("", fill("{popup-selection-text}"))
        assertEquals(
            "<ol><li><span class=\"pronunciation-downstep-notation\" data-downstep-position=\"2\">[2]</span></li>" +
                "<li><span class=\"pronunciation-downstep-notation\" data-downstep-position=\"0\">[0]</span></li></ol>",
            fill("{pitch-accent-positions}")
        )
        assertEquals(fill("{frequency-rank}"), fill("{frequency-harmonic-rank}"))
        assertEquals("9999999", fill("{frequency-harmonic-rank}", context.copy(word = null, wordRange = null)))
    }
    @Test
    fun yomitanAudioInAFieldForTheWord() {
        val made = CardBuilder.yomitanWordAudio(mapOf(
            "ExpressionAudio" to "{audio}", "Word Audio" to " {audio} ", "Audio" to "{audio}",
            "SentenceAudio" to "{audio}", "VocabAudio" to "{audio}{word-audio}"
        ))
        assertEquals("{word-audio}", made["ExpressionAudio"])
        assertEquals("{word-audio}", made["Word Audio"])
        assertEquals("{audio}", made["Audio"])
        assertEquals("{audio}", made["SentenceAudio"])
        assertEquals("{audio}{word-audio}", made["VocabAudio"])
    }

    @Test
    fun escapesAnkiClozeSyntaxInSubstitutedValuesOnly() {
        val word = context.word!!.copy(
            entries = listOf(context.word!!.entries.first().copy(glossaryJson = """["If A, then {{c1::B}} and {{C2::C}}"]"""))
        )
        val clozeContext = context.copy(word = word)
        val glossary = fill("{glossary}", clozeContext)
        assertTrue(glossary.contains("&#123;&#123;c1::B}}"))
        assertTrue(glossary.contains("&#123;&#123;C2::C}}"))
        assertFalse(glossary.contains("{{c1::"))

        val templated = fill("{{c1::{cloze-body}}}", clozeContext)
        assertTrue(templated.startsWith("{{c1::"))
    }

    /** The cases of shared/testdata/dictionary_titles.json. */
    @Test
    fun theDictionaryAMarkerMeans() {
        val cases = TestData.read("dictionary_titles").getJSONArray("named")
        for (i in 0 until cases.length()) {
            val case = cases.getJSONArray(i)
            val names = case.getJSONArray(1).let { list -> Array(list.length()) { list.getString(it) } }
            assertEquals(case.toString(), case.getString(2), names.getOrNull(NativeLogic.namedDictionary(case.getString(0), names)).orEmpty())
        }
    }

    @Test
    fun aMarkerStaysWithADictionaryWhoseTitleHasItsDate() {
        val updated = context.copy(word = word.copy(
            entries = listOf(entry("Jitendex.org [2026-11-23]", """["to keep watch"]"""), entry("JMdict", """["other"]""")),
            frequencies = listOf(Frequency("Freq [2026-11-23]", "9000", 9000.0, true))
        ))
        for (suffix in listOf("", "-brief", "-no-dictionary")) {
            val said = fill("{single-glossary-jitendexorg-2026-10-23$suffix}", updated)
            assertTrue(suffix + said, "to keep watch" in said && "other" !in said)
        }
        assertEquals("9000", fill("{single-frequency-freq-2026-10-23}", updated))
        assertEquals("", fill("{single-glossary-jmdict-english-2026-10-23}", updated))
        // Both are installed, and the one meant has nothing for this word.
        val both = updated.copy(dictionaryTitles = listOf("Jitendex.org [2026-10-23]", "Jitendex.org [2026-11-23]", "Freq [2026-11-23]"))
        assertEquals("", fill("{single-glossary-jitendexorg-2026-10-23}", both))
        assertEquals("9000", fill("{single-frequency-freq-2026-10-23}", both))
    }
}
