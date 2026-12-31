// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.File

/**
 * The rules this app shares with the desktop program, written once in plain C++ (shared/logic.cmake)
 * and called through shared/android/native/logic_jni.cpp. Each function is described in the C++
 * header named above it.
 *
 * They are in a library of their own, libreader_logic.so. Any process of the app may load it: it
 * keeps no state of its own and has nothing to do with the emulators. The JVM tests run the same
 * C++ built for the computer (reader.gradle), whose file is named by a system property.
 */
object NativeLogic {
    init {
        val built = System.getProperty("reader.logic.library")
        if (built == null) {
            System.loadLibrary("reader_logic")
        } else {
            // One JVM runs tests in several class loaders, and a library file belongs to the first
            // loader that takes it: each loader has a copy of its own.
            val copy = File.createTempFile("reader_logic", ".so")
            File(built).copyTo(copy, overwrite = true)
            System.load(copy.path)
            copy.delete()
        }
    }

    // saves/psp_stick.h

    /** The PSP folder (SAVEDATA is in it) of the memory stick at [stick]: the stick itself where it is named PSP. */
    @JvmStatic external fun pspFolder(stick: String): String
    /** Where the file [relative] of the stick [from] goes in the stick [to]; null for one the core does not read. */
    @JvmStatic external fun pspCopyPath(from: String, to: String, relative: String): String?
    /** How many saves it added, replaced and left as older, and how many could not be copied. */
    @JvmStatic external fun repairPspStick(stick: String): IntArray

    // controllers/game_marks.h

    /**
     * The marks over a game of [console] for the controller's buttons at [places], whose own marks are
     * [own]. [moved]: the console's buttons put elsewhere, each followed by the input that presses it.
     */
    @JvmStatic external fun marksInGame(console: String, places: Array<String>, own: Array<String>, moved: Array<String>): Array<String>
    /** The console a setup shows as its example, by whether the controller has the PlayStation's marks. */
    @JvmStatic external fun marksExample(playStation: Boolean): String

    // guides/vn_guide.h: a guide's and a route's files cross as their text, and so does the place kept.

    @JvmStatic external fun guideBase(): String
    @JvmStatic external fun guideSlug(list: String, vndb: String): String
    @JvmStatic external fun guidePath(slug: String): String
    @JvmStatic external fun guideRoutePath(slug: String, route: String): String
    @JvmStatic external fun guidePage(slug: String): String
    /** The guide's title and edition, then each route's ID, title and the routes to play first; null: no finished guide. */
    @JvmStatic external fun guideRead(guide: String): Array<String>?
    /** Each step's text and note. */
    @JvmStatic external fun guideSteps(route: String): Array<String>
    @JvmStatic external fun guideRouteIn(place: String, guide: String): String
    @JvmStatic external fun guideWithRoute(place: String, id: String): String
    @JvmStatic external fun guideDone(place: String, id: String, route: String): Int
    @JvmStatic external fun guideWithDone(place: String, id: String, route: String, done: Int): String

    // library/discs.h

    /** 0 for a game on one disc. */
    @JvmStatic external fun discNumber(name: String): Int
    @JvmStatic external fun withoutDisc(title: String): String
    @JvmStatic external fun discGroupKey(path: String): String

    /** The files as games: for each, the positions of its files in [paths], by disc. [records] has each file's title record or "". */
    @JvmStatic external fun joinDiscs(paths: Array<String>, records: Array<String>): Array<IntArray>

    // library/console_rules.h

    /** Empty where the ID does not say. */
    @JvmStatic external fun consoleOfId(id: String): String
    @JvmStatic external fun takesCrt(console: String): Boolean

    /**
     * The console of the game [id] and its ID as listed: from the lists ([consoles] and [ids], one
     * of each a game, the list believed most first), else what the ID says.
     */
    @JvmStatic external fun placeOfGame(id: String, consoles: Array<String>, ids: Array<String>): Array<String>

    /** The name of a console or PC engine for {console}, or empty. */
    @JvmStatic external fun consoleName(console: String): String
    /**
     * The look of a console's drawn spine (library/spine_styles.h), or null: the width in thousandths
     * of the height, spine, title, head band, its text, the band's share in thousandths, the divider
     * under it, foot, its text, and 1 where the serial is printed. Colours are ARGB.
     */
    @JvmStatic external fun spineStyle(console: String): IntArray?
    /** The name in a drawn spine's head band. */
    @JvmStatic external fun spineName(console: String): String

    // library/missing_games.h

    /**
     * Of the published scripts' games (the first four, one of each a game), the positions of those
     * not in the library, one for each game. The last three are the games in it.
     */
    @JvmStatic external fun missingGames(
        places: Array<String>, ids: Array<String>, titles: Array<String>, records: Array<String>,
        heldPlaces: Array<String>, heldIds: Array<String>, heldRecords: Array<String>,
    ): IntArray

    // popup_rules/popup_custom.h: a style's stylesheet and what was changed on it, "" for what was not

    /** What the popup's editor offers, as JSON (OfferedJson). */
    @JvmStatic external fun popupOffered(css: String, font: String, ground: String, text: String, highlight: String): String
    /** The stylesheet of the changes; empty without any. */
    @JvmStatic external fun popupCustomCss(css: String, font: String, ground: String, text: String, highlight: String): String
    @JvmStatic external fun popupTextFits(css: String, ground: String, text: String): Boolean

    // text/pitch.h

    /** The mora of [reading] after which the pitch falls, 0 for none, as a dictionary wrote it; -1 where it cannot be said in one number. */
    @JvmStatic external fun pitchPosition(written: String, reading: String): Int

    // anki/decks.h

    /** Of the decks [set] for consoles and games, those that a search in the [usual] one leaves out, each once. */
    @JvmStatic external fun otherDecks(usual: String, set: Array<String>): Array<String>

    // anki/field_style.h: a field's style, "" for the default

    /** Whether a field with this template has text to style: not an empty one, or one of a sound or a picture alone. */
    @JvmStatic external fun takesStyle(fieldTemplate: String): Boolean
    /** Whether [mark] (bold, italic, underline, yellow, green, blue or pink) is on for the looked-up word, or for the whole field. */
    @JvmStatic external fun hasFieldMark(style: String, word: Boolean, mark: String): Boolean
    /** The style with [mark] turned over. */
    @JvmStatic external fun toggleFieldMark(style: String, word: Boolean, mark: String): String
    /** The CSS colour of the highlight [name]: rgba(r, g, b, a). */
    @JvmStatic external fun highlightColour(name: String): String
    /** The value of {sentence} with its word as the style has it. */
    @JvmStatic external fun styleWord(sentence: String, style: String): String
    /** A field's whole value as the style has it. */
    @JvmStatic external fun styleField(value: String, style: String): String

    // anki/card_template.h: [fields] holds each field's name and value in turn

    /** One side of a card as a page that loads nothing and runs nothing. */
    @JvmStatic external fun cardPage(front: String, back: String, name: String, css: String, fields: Array<String>, backSide: Boolean): String
    /** The fields with what goes in each, as a page. */
    @JvmStatic external fun fieldsPage(fields: Array<String>): String
    @JvmStatic external fun cardHasScript(front: String, back: String): Boolean

    // anki/refusals.h

    /** What Anki's refusal [said] is about: a digit (0 other, 1 deck, 2 note type, 3 first field empty), then the name. */
    @JvmStatic external fun ankiRefusal(said: String, deck: String, noteType: String): String

    // reader/lookup/dictionary_titles.h

    /** The position in [names] of the dictionary that a marker's [wanted] means, or -1. */
    @JvmStatic external fun namedDictionary(wanted: String, names: Array<String>): Int

    /** The kind of dictionary a [title] is for: "grammar", "name", "kanji", or empty for words. */
    @JvmStatic external fun kindOfTitle(title: String): String

    /** "bilingual" or "monolingual" by a dictionary's [title], or empty. */
    @JvmStatic external fun categoryOfTitle(title: String): String

    // stats/reading_time.h

    /**
     * The reading time in ms of each line of one game, given by time: when each came, its
     * characters and its session. [lookups] are the moments words were looked up. With a session
     * in [only] (-1: every one), the others' lines come back as -1.
     */
    @JvmStatic external fun readingCredits(
        times: LongArray, characters: IntArray, sessions: LongArray, lookups: LongArray, idle: Long, only: Long
    ): LongArray
    /** How long in ms a line of [characters] new characters still counts as being read, by the idle timeout. */
    @JvmStatic external fun lineLimit(characters: Int, idle: Long): Long

    // stats/reading_history.h

    /** How long deleted reading is kept, to be put back. */
    @JvmStatic external fun keepDeletedMs(): Long
    /** Whether [characters] in [activeMs] is faster than anyone reads. */
    @JvmStatic external fun isTooFast(characters: Long, activeMs: Long): Boolean
    /** The columns of the graph of recorded reading: the months of both days and between, twelve at least, or the days of [month] unless it is empty. */
    @JvmStatic external fun graphColumns(firstDay: String, lastDay: String, month: String): Array<String>
    /** The top of the graph's axis for its highest value. */
    @JvmStatic external fun graphTop(most: Long): Long
    /** How many of a column's [rows] dots are lit. */
    @JvmStatic external fun graphDots(value: Long, top: Long, rows: Int): Int
    /**
     * The rows of a list of records by their [keys] (a day, or a game with [alwaysGrouped]): each is
     * its kind (0 a group, 1 a session, 2 another device), 1 when it stands under the group before
     * it, then the records' places.
     */
    @JvmStatic external fun historyRows(keys: Array<String>, others: BooleanArray, alwaysGrouped: Boolean): Array<IntArray>

    // library/scan_rules.h

    /** Empty for a console whose games only its core can find. */
    @JvmStatic external fun gameTypes(console: String): Array<String>
    @JvmStatic external fun sheetsFor(path: String, types: Array<String>): Array<String>

    // reader/lookup/deinflector.h

    @JvmStatic external fun wordClass(rules: String): Int

    /** Two strings a candidate, which dict/Deinflector.kt reads. */
    @JvmStatic external fun deinflect(source: String, following: String): Array<String>

    /** One string a piece, which dict/Deinflector.kt reads. */
    @JvmStatic external fun inflectionParts(source: String, expression: String, reading: String, reasons: Array<String>): Array<String>

    // reader/lookup/word_forms.h

    @JvmStatic external fun wordForms(expression: String, reading: String): Array<String>
    /** The spellings in one definition of a "forms" entry, without the dictionary's signs. */
    @JvmStatic external fun listedSpellings(definition: String): Array<String>

    // reader/lookup/frequency.h

    /** The reading, the number (empty: none) and what to show; null when [json] has no figure. */
    @JvmStatic external fun readFrequency(json: String): Array<String>?

    // reader/lookup/word_split.h

    /** The places of [text] to look up first, from [from] on. */
    @JvmStatic external fun placesToLookUp(text: String, from: Int): IntArray
    /** What to look up after that: the offset of each and its length, 0 for as far as a lookup goes. The matches as in [splitWords]. */
    @JvmStatic external fun placesLeft(text: String, from: Int, numbers: LongArray, words: String): IntArray
    /** The matches as a popup lists them, as indexes into them. */
    @JvmStatic external fun orderMatches(text: String, numbers: LongArray, words: String): IntArray
    /** What goes in and comes out: DictionaryLookup.Matches and lineWords. [tokens]: with the tokenizer's advice. */
    @JvmStatic external fun splitWords(text: String, readable: BooleanArray, from: Int, numbers: LongArray, words: String, tokens: Boolean): IntArray
    /** The first unit of the match from [first] to [last] when its start moves a character back ([by] -1) or on (1). */
    @JvmStatic external fun movedStart(text: String, readable: BooleanArray, first: Int, last: Int, by: Int, longest: Int): Int

    // reader/lookup/function_words.h

    @JvmStatic external fun isFunctionWord(expression: String, reading: String): Boolean

    /** [rank] 0: the word has none. */
    @JvmStatic external fun isWorthListing(expression: String, reading: String, isName: Boolean, rank: Long, commonRank: Long): Boolean

    // reader/desktop/steam_bridge.h: Furoshiki's steam/SteamPad.kt, which says what the numbers are

    @JvmStatic external fun steamController(vendor: Int, product: Int): Boolean
    @JvmStatic external fun steamTuning(): DoubleArray
    /** A new controller's state, which the next two change. */
    @JvmStatic external fun steamPad(): ByteArray
    /** The number of events written to [events], or -1 when [data] is no state report. */
    @JvmStatic external fun steamReport(state: ByteArray, data: ByteArray, size: Int, tuning: DoubleArray, events: IntArray): Int
    @JvmStatic external fun steamRelease(state: ByteArray, events: IntArray): Int
    @JvmStatic external fun steamLizardOff(): ByteArray
    @JvmStatic external fun steamHaptic(side: Int, micros: Int, length: Int): ByteArray

    // scripts/script_store.h: ScriptStore.kt and ReaderCatalog.kt, which say what the strings are.
    // `pattern` is Console.GAME_ID's. The installing ones give what went wrong, or "".

    @JvmStatic external fun scriptApi(): Int
    /** Null for a file that is no game's script. */
    @JvmStatic external fun scriptTitleId(fileName: String, pattern: String): String?
    @JvmStatic external fun scriptDescription(source: String): Array<String>
    /** The console an engine script reads every game of, or "". */
    @JvmStatic external fun scriptConsoleRead(source: String): String
    /** Null, with [problem] filled in, for a list this app cannot read. */
    @JvmStatic external fun scriptList(json: ByteArray, pattern: String, engines: Boolean, problem: Array<String?>): Array<Array<String>>?
    @JvmStatic external fun scriptState(api: Int, sha256: String, user: ByteArray?, bundled: ByteArray?, recorded: String): Int
    @JvmStatic external fun scriptsRecover(dir: String, pattern: String)
    @JvmStatic external fun scriptsRecorded(dir: String, id: String): String
    @JvmStatic external fun scriptsInstall(dir: String, pattern: String, entry: Array<String>, names: Array<String>, bytes: Array<ByteArray>): String
    @JvmStatic external fun scriptsNeedNames(dir: String, entry: Array<String>): Boolean
    @JvmStatic external fun scriptsInstallNames(dir: String, entry: Array<String>, bytes: ByteArray): String
    /** The IDs of the scripts installed. [problems] has room for one a file. */
    @JvmStatic external fun scriptsInstallFiles(dir: String, pattern: String, names: Array<String>, bytes: Array<ByteArray>, problems: Array<String?>): Array<String>
    @JvmStatic external fun scriptsRemove(dir: String, pattern: String, id: String): Boolean

    // cores/core_index.h, core_folder.h and ed25519.h: Furoshiki's CoreStore.kt, which says what
    // the strings are. `dir` is the cores folder. Where a result is null, `problem` has the reason.

    /** The public key of the published list, in hex. */
    @JvmStatic external fun coreListKey(): String
    @JvmStatic external fun coreListSigned(list: ByteArray, signatureHex: String, keyHex: String): Boolean
    @JvmStatic external fun coreList(json: String, problem: Array<String?>): Array<Array<String>>?
    /** The position of the release to install, or -1; [offered] says which have a download for this device. [needs] gets the Furoshiki to update to. */
    @JvmStatic external fun corePick(apiVersions: IntArray, minPrograms: Array<String>, offered: BooleanArray, program: String, needs: Array<String?>): Int
    @JvmStatic external fun coreRuns(apiVersion: Int, minProgram: String, program: String): Boolean
    /** Whether release [there] is newer than [here]: never for a [here] that is no release. */
    @JvmStatic external fun newerVersion(there: String, here: String): Boolean
    @JvmStatic external fun coreSpaceNeeded(size: Long, unpacked: Long): Long
    @JvmStatic external fun coreUnpackedLimit(unpacked: Long): Long
    @JvmStatic external fun coreZipPaths(names: Array<String>, sizes: LongArray, limit: Long, problem: Array<String?>): Array<String>?
    @JvmStatic external fun coreJsonEntry(names: Array<String>): Int
    @JvmStatic external fun coreNoJson(): String
    @JvmStatic external fun coreCheckJson(json: String, problem: Array<String?>): Array<String>?
    @JvmStatic external fun coreCheck(folder: String, wantId: String, program: String, problem: Array<String?>): Array<String>?
    @JvmStatic external fun coreMarkLocal(folder: String)
    @JvmStatic external fun coreUsableId(id: String): Boolean
    @JvmStatic external fun coresInstalled(dir: String): Array<Array<String>>
    @JvmStatic external fun coresPlace(dir: String, id: String): String
    @JvmStatic external fun coresRemove(dir: String, id: String): String
    @JvmStatic external fun coresRollBack(dir: String, id: String): String
    /** -1 when there is none. */
    @JvmStatic external fun coresPrevious(dir: String, id: String): Int
    @JvmStatic external fun coresApplyPending(dir: String): Array<String>
    @JvmStatic external fun coresMarkLoading(dir: String, id: String, on: Boolean)
    @JvmStatic external fun coresCrashedLoading(dir: String, id: String): Boolean

    // logs/log_rules.h: Furoshiki's LogReport.kt.

    /** What a settings file's text (JSON, XML) keeps that must not be in a shared log. */
    @JvmStatic external fun logSecrets(text: String): Array<String>
    /** [text] with [secrets], and what reads as a password, a token or a key, written "[hidden]". */
    @JvmStatic external fun logRedact(text: String, secrets: Array<String>): String
    /** The last [lines] of [text], with only the last [keep] of a line that keeps coming. */
    @JvmStatic external fun logShortened(text: String, keep: Int, lines: Int): String

    // ocr/ocr_text.h: Furoshiki's OcrText.kt.

    /**
     * [glyphs] has five numbers for each character (code point, left, top, right, bottom),
     * [lengths] the characters of each line. Returns the lines to read, in order: [upright] then
     * says it of these, and [boxes] gets one array with four numbers for each of their characters.
     */
    @JvmStatic external fun ocrClean(glyphs: IntArray, lengths: IntArray, upright: BooleanArray, width: Int, height: Int, boxes: Array<FloatArray?>): Array<String>
    @JvmStatic external fun ocrHasJapanese(text: String): Boolean
    @JvmStatic external fun ocrSameText(a: String, b: String): Boolean
    @JvmStatic external fun ocrSourceId(text: String): String

    // ocr/ocr_watch.h: Furoshiki's OcrWatch.kt. A look is an array of bytes that only goes back in.

    /** The columns and rows an area is looked at in. */
    @JvmStatic external fun ocrGrid(): IntArray
    /** [areas] is left, top, right and bottom of each, 0 to 1 of the picture. */
    @JvmStatic external fun ocrLook(pixels: IntArray, width: Int, height: Int, areas: FloatArray): ByteArray
    @JvmStatic external fun ocrWatchOpen(): Long
    @JvmStatic external fun ocrWatchClose(watch: Long)
    @JvmStatic external fun ocrWatchSee(watch: Long, look: ByteArray, now: Long, hidden: BooleanArray?): Int
    @JvmStatic external fun ocrWatchChangingSince(watch: Long): Long
    @JvmStatic external fun ocrWatchSame(watch: Long, a: ByteArray, b: ByteArray): Boolean
    @JvmStatic external fun ocrWatchForget(watch: Long)
}
