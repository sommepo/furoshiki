// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import android.content.SharedPreferences
import org.readers.app.reader.store.LookedUpWord

/** The popup's settings that a console or a game has of its own; null where it has none ([ReaderSettings.popupLayer]). */
interface PopupLayer {
    val theme: String?
    val opacity: Int?
    val scale: Int?

    /** The stylesheet of the changes made to [style], a theme's name. */
    fun css(style: String): String
}

/** Typed access to the reader's preferences. Keys match the pages res/xml/reader_prefs_*.xml. */
class ReaderSettings(context: Context) {
    val preferences: SharedPreferences = fresh(context)

    /**
     * True on devices with a second display (such as the AYN Thor). On-screen touch controls are
     * always suppressed on dual-screen devices.
     */
    val twoScreens: Boolean = secondDisplay(context)

    init {
        // Run the one-time migration that moves the card button corner to the top right.
        cardCorner
        // One-time migration to re-enable touch play on devices without built-in controls (such as
        // tablets where it was previously saved as false while an external controller was attached).
        // Explicit changes after this migration are preserved.
        if (!preferences.getBoolean(KEY_TOUCH_PLAY_ONCE, false)) {
            val edit = preferences.edit().putBoolean(KEY_TOUCH_PLAY_ONCE, true)
            if (!ayn && preferences.contains(KEY_TOUCH_PLAY) && !preferences.getBoolean(KEY_TOUCH_PLAY, true)) {
                edit.putBoolean(KEY_TOUCH_PLAY, true)
            }
            edit.apply()
        }
        // Remove obsolete preference keys left over from the removed Next line button setting.
        if (FORMER_KEYS.any { preferences.contains(it) }) {
            preferences.edit().apply { for (key in FORMER_KEYS) remove(key) }.apply()
        }
        // A look the app no longer has becomes the closest one, so that the settings show its name.
        for (key in listOf(KEY_POPUP_THEME, KEY_STATS_STYLE)) {
            val saved = preferences.all[key] as? String ?: continue
            val now = currentPopupTheme(saved)
            if (now != saved) preferences.edit().putString(key, now).apply()
        }
        // The popup used to close after 15 seconds, and the settings page stored that default as
        // soon as it was opened. A stored 15 is taken out once, so that the popup stays open; any
        // other time was chosen and is kept.
        if (!preferences.getBoolean(KEY_POPUP_STAYS_ONCE, false)) {
            val edit = preferences.edit().putBoolean(KEY_POPUP_STAYS_ONCE, true)
            if (preferences.all[KEY_POPUP_AUTOHIDE]?.toString() == "15") edit.remove(KEY_POPUP_AUTOHIDE)
            edit.apply()
        }
        // The idle time was kept in minutes; it is kept in seconds now. A stored value converts once.
        if (preferences.contains(KEY_IDLE_MINUTES)) {
            val edit = preferences.edit().remove(KEY_IDLE_MINUTES)
            val minutes = (preferences.all[KEY_IDLE_MINUTES] as? Number)?.toInt()
            if (minutes != null && !preferences.contains(KEY_IDLE_SECONDS)) {
                edit.putInt(KEY_IDLE_SECONDS, (minutes * 60).coerceIn(IDLE_SECONDS_MIN, IDLE_SECONDS_MAX))
            }
            edit.apply()
        }
    }

    // ---- Text on screen ----
    /** Words in the game's own text can be tapped, where the game's profile says where it is. */
    val screenText get() = preferences.getBoolean(KEY_SCREEN_TEXT, true)

    /** Draw the outlines of what can be tapped, to check that they sit on the text. */
    val screenTextOutline get() = preferences.getBoolean(KEY_SCREEN_TEXT_OUTLINE, false)

    /** How the word being looked up is marked: "outline" (a frame around it), "underline" (a
     *  line under it), "highlight" (a coloured box over it), "marker" (a highlighter's stroke over
     *  its lower part) or "none". */
    val wordMark: String get() = when (val value = preferences.getString(KEY_WORD_MARK, WORD_MARK_OUTLINE)) {
        WORD_MARK_UNDERLINE, WORD_MARK_HIGHLIGHT, WORD_MARK_MARKER, WORD_MARK_NONE -> value
        else -> WORD_MARK_OUTLINE
    }

    /** The mark's colour: "default" (each surface's own) or a name of [ui.WordMarkLook.COLOURS]. */
    val wordMarkColour: String get() = preferences.getString(KEY_WORD_MARK_COLOUR, WORD_MARK_COLOUR_DEFAULT)!!

    /**
     * Corner of each popup headword section where Anki card buttons are placed:
     * "top_right" (default), "top_left", "bottom_left", or "bottom_right".
     *
     * A one-time migration ([KEY_CARD_CORNER_MOVED]) resets existing saved values to "top_right";
     * subsequent changes are preserved.
     */
    val cardCorner: String
        get() {
            if (!preferences.getBoolean(KEY_CARD_CORNER_MOVED, false)) {
                preferences.edit().putString(KEY_CARD_CORNER, CARD_CORNER_DEFAULT).putBoolean(KEY_CARD_CORNER_MOVED, true).apply()
                return CARD_CORNER_DEFAULT
            }
            return when (val value = preferences.getString(KEY_CARD_CORNER, CARD_CORNER_DEFAULT)) {
                "bottom_left", "bottom_right", "top_left", "top_right" -> value
                else -> CARD_CORNER_DEFAULT
            }
        }

    /** Text size of the dictionary popup, in percent. */
    val popupScale get() = (popupLayer?.scale ?: preferences.getInt(KEY_POPUP_SCALE, 100)).coerceIn(60, 200)

    /** The popup goes away by itself after this long without being touched; 0, the default: it stays. */
    val popupAutoHideSeconds get() = preferences.getInt(KEY_POPUP_AUTOHIDE, 0).coerceIn(0, 120)

    /**
     * Automatically hides the dictionary popup when the cursor moves off both the looked-up word
     * and the popup itself. Enabled by default.
     */
    val popupHideOnCursorExit get() = preferences.getBoolean(KEY_POPUP_HIDE_ON_EXIT, true)

    /**
     * Active popup visual theme: "console" (console accent colours), one of [POPUP_THEMES]
     * ("furoshiki", "yomitan-dark", "paper", etc.).
     * Defaults to Kon. The explicit "auto" option derives the theme from the home shelf theme
     * ([shelfTheme], [popupThemeOfShelf]).
     */
    val popupTheme: String get() = themeOf(popupLayer?.theme ?: preferences.getString(KEY_POPUP_THEME, "kon"))

    /** Resolves a popup theme preference value to its effective theme name. */
    fun themeOf(saved: String?): String = when (val value = currentPopupTheme(saved)) {
        "console" -> value
        in POPUP_THEMES -> value!!
        else -> popupThemeOfShelf(shelfTheme)
    }

    /**
     * The theme of the app's home page (Furoshiki's shelf: "kon", "solarized", "paper", "mono"), as
     * the page last had it (HomeActivity keeps it); null in an app without one.
     */
    val shelfTheme: String? get() = preferences.getString(KEY_SHELF_THEME, null)

    /** Per-dictionary Anki card category overrides keyed by dictionary title (DictionaryCategories). */
    val dictionaryCategories: Map<String, String> get() =
        org.readers.app.reader.dict.DictionaryCategories.parse(preferences.getString(KEY_DICTIONARY_CATEGORIES, null))

    /** Per-dictionary popup tab kind overrides keyed by dictionary title (DictionaryKinds). */
    val dictionaryKinds: Map<String, String> get() =
        org.readers.app.reader.dict.DictionaryKinds.parse(preferences.getString(KEY_DICTIONARY_KINDS, null))

    /** How solid the popup's ground is (100, 80, 60, or 40 %). Accepts legacy Int or String. */
    val popupOpacity: Int get() {
        val v = popupLayer?.opacity ?: preferences.all[KEY_POPUP_OPACITY]?.toString()?.toIntOrNull() ?: POPUP_OPACITY_DEFAULT
        return v.coerceIn(0, 100).let { if (it == 0) 0 else maxOf(20, it) }
    }

    /** The popup's corners (Sharp = 0, Rounded = 12, Rounded+ = 24). Accepts legacy Int or String. */
    val popupRadius: Int get() =
        (preferences.all[KEY_POPUP_RADIUS]?.toString()?.toIntOrNull() ?: POPUP_RADIUS_DEFAULT).coerceIn(-1, 28)

    /** How many senses of a word are shown before "more" (1 to 9); 0: all of them. */
    val popupCompact: Int get() = preferences.getInt(KEY_POPUP_COMPACT, 0).coerceIn(0, 9)

    /** Whether the senses' part-of-speech tags (n, v1, vt...) are left out. */
    val popupHideTags: Boolean get() = preferences.getBoolean(KEY_POPUP_HIDE_TAGS, false)

    /** A name's picture on its card: "small", "large" or "off". */
    val popupPortrait: String get() = preferences.getString(KEY_POPUP_PORTRAIT, "small").let { if (it == "large" || it == "off") it!! else "small" }

    /**
     * How a word's definitions are laid out: "full" (as its dictionary set them, with its own
     * styles and pictures, as Yomitan does) or "compact" (each sense's glosses on a line).
     */
    val popupGlossary: String get() = if (preferences.getString(KEY_POPUP_GLOSSARY, "full") == "compact") "compact" else "full"

    /** How pitch accent is shown: "over" (a line over the reading), "graph", "text" (the reading with the fall marked), "number", "all" or "off". */
    val popupPitch: String get() = preferences.getString(KEY_POPUP_PITCH, "over").let {
        if (it == "graph" || it == "text" || it == "number" || it == "all" || it == "off") it!! else "over"
    }

    /** The widest the popup may be, in dp (240 to 900); 0: the default (400). */
    val popupWidth: Int get() = preferences.getInt(KEY_POPUP_WIDTH, 0).coerceIn(0, 900).let { if (it == 0) 0 else maxOf(POPUP_WIDTH_LEAST, it) }

    /**
     * How many of a word's dictionaries the popup opens at first, the rest folded to a line each:
     * -1 by itself (the first two of more than three), 0 all of them, 1 to 9.
     */
    val popupFold: Int get() = (preferences.getString(KEY_POPUP_FOLD, "-1")?.toIntOrNull() ?: -1).coerceIn(-1, 9)

    /** A word's frequency: "auto" (one rank from the lists that rank it, the lists a tap away) or "lists". */
    val popupFrequency: String get() = if (preferences.getString(KEY_POPUP_FREQUENCY, "auto") == "lists") "lists" else "auto"

    /** Whose meaning is kept back until asked: "off", "anki" (words in Anki) or "seen" (looked up before). */
    val popupRecall: String get() = preferences.getString(KEY_POPUP_RECALL, "off").let { if (it == "anki" || it == "seen") it!! else "off" }

    /** Dictionaries always open or always folded in the popup: a JSON object, title → "open" or "folded". */
    val dictionaryFolds: org.json.JSONObject get() =
        runCatching { org.json.JSONObject(preferences.getString(KEY_DICTIONARY_FOLDS, null) ?: "{}") }.getOrDefault(org.json.JSONObject())

    /** Custom display names for dictionaries in the popup, stored as a JSON map of title to name. */
    val dictionaryNames: org.json.JSONObject get() =
        runCatching { org.json.JSONObject(preferences.getString(KEY_DICTIONARY_NAMES, null) ?: "{}") }.getOrDefault(org.json.JSONObject())

    /** Per-dictionary custom CSS applied after the dictionary's own stylesheet, stored as a JSON map of title to CSS. */
    val dictionaryCss: org.json.JSONObject get() =
        runCatching { org.json.JSONObject(preferences.getString(KEY_DICTIONARY_CSS, null) ?: "{}") }.getOrDefault(org.json.JSONObject())

    /** Those as the page takes them (Reader.show's "look"; shared/popup/README.md). */
    val popupLook: org.json.JSONObject get() = org.json.JSONObject()
        .put("opacity", popupOpacity).put("radius", popupRadius).put("compact", popupCompact)
        .put("hideTags", popupHideTags).put("portrait", popupPortrait)
        .put("glossary", popupGlossary).put("pitch", popupPitch).put("width", popupWidth)
        .put("fit", popupFitEntry)
        .put("fold", popupFold).put("folds", dictionaryFolds).put("frequency", popupFrequency).put("recall", popupRecall)
        .put("audio", popupAudio).put("names", dictionaryNames)

    /** The speaker by a word in the popup: "button", "auto" (said as the popup opens) or "off". */
    val popupAudio: String get() = preferences.getString(KEY_POPUP_AUDIO, "button").let { if (it == "auto" || it == "off") it!! else "button" }

    /** Where a word's recording is asked for, a line each, in order (WordAudio.sourcesOf); empty: JapanesePod101. */
    val wordAudioSources: String get() = preferences.getString(KEY_WORD_AUDIO_SOURCES, "")!!

    /**
     * Words the user ignores ([LookedUpWord.key]): off the list of words looked up often, and not
     * unknown in lookup mode.
     */
    val ignoredWords: Set<String> get() = preferences.getStringSet(KEY_IGNORED_WORDS, emptySet())!!

    fun setIgnored(word: LookedUpWord, ignored: Boolean) = preferences.edit()
        .putStringSet(KEY_IGNORED_WORDS, if (ignored) ignoredWords + word.key else ignoredWords - word.key).apply()

    /** The Local Audio Server add-on's file on this device, asked before every other source (WordAudio.fromLocal); empty: none. */
    val wordAudioLocal: String get() = preferences.getString(KEY_WORD_AUDIO_LOCAL, "")!!

    /**
     * CSS injected into the dictionary popup page after its theme stylesheet (shared/popup/README.md):
     * the user's own, then what the popup's editor changed on the style in use.
     */
    val popupCss: String get() {
        val own = preferences.getString(KEY_POPUP_CSS, "")!!
        val custom = popupLayer?.css(popupTheme).orEmpty()
        return if (own.isEmpty() || custom.isEmpty()) own + custom else own + "\n" + custom
    }

    /** A word that is not in Anki is marked in the popup (a soft tint behind it). */
    val popupMarkUnknown get() = preferences.getBoolean(KEY_POPUP_MARK_UNKNOWN, true)

    /**
     * The words of a line underlined by how well Anki has them (an app that shows lines, such as
     * Furochibi, draws them): words well known are left as they are, weak ones and new ones
     * (not in Anki, or never reviewed) each get an underline in their own colour. Off where an
     * app does not say otherwise ([wordMarksDefault]).
     */
    fun wordMarks(wordMarksDefault: Boolean = false) = preferences.getBoolean(KEY_WORD_MARKS, wordMarksDefault)

    /** Where weak stops and well known starts (anki.WordMarkRule; its defaults suit a 75 % retention). */
    val wordMarkRule: org.readers.app.reader.anki.WordMarkRule get() = org.readers.app.reader.anki.WordMarkRule(
        minRetrievability = preferences.getInt(KEY_WORD_MARKS_MIN_R, 75).coerceIn(0, 99),
        minInterval = preferences.getInt(KEY_WORD_MARKS_MIN_INTERVAL, 21).coerceIn(0, 3650),
        minReviews = preferences.getInt(KEY_WORD_MARKS_MIN_REVIEWS, 0).coerceIn(0, 1000),
        maxLapses = preferences.getInt(KEY_WORD_MARKS_MAX_LAPSES, -1).coerceIn(-1, 1000),
        unreviewed = preferences.getString(KEY_WORD_MARKS_UNREVIEWED, null)
            .takeIf { it == org.readers.app.reader.anki.WordMarkRule.UNREVIEWED_WEAK }
            ?: org.readers.app.reader.anki.WordMarkRule.UNREVIEWED_NEW,
        suspended = when (val value = preferences.getString(KEY_WORD_MARKS_SUSPENDED, null)) {
            org.readers.app.reader.anki.WordMarkRule.SUSPENDED_KNOWN, org.readers.app.reader.anki.WordMarkRule.SUSPENDED_NEW -> value
            else -> org.readers.app.reader.anki.WordMarkRule.SUSPENDED_RULE
        },
        search = preferences.getString(KEY_WORD_MARKS_SEARCH, "")!!,
    )

    /**
     * Frequency rank threshold below which words not in Anki are treated as well known (0 disables).
     * Defaults to 2000, above which fewer than 1% of mined vocabulary words typically rank.
     */
    val wordMarkCommonRank get() = preferences.getInt(KEY_WORD_MARKS_COMMON, 2000).coerceIn(0, 100_000)

    /** The colour of a weak word's underline. */
    val wordMarkWeakColor get() = preferences.getInt(KEY_WORD_MARKS_WEAK_COLOR, WORD_MARK_WEAK_DEFAULT)

    /** The colour of a new word's underline. */
    val wordMarkNewColor get() = preferences.getInt(KEY_WORD_MARKS_NEW_COLOR, WORD_MARK_NEW_DEFAULT)

    /**
     * What the popup says of how often a word was looked up: "off", "count" (the first value)
     * or "where" (with when and in which game first).
     */
    val popupLookups: String get() = when (val value = preferences.getString(KEY_POPUP_LOOKUPS, "count")) {
        "off", "where" -> value
        else -> "count"
    }

    /** How tall the dictionary popup may get, in percent of the screen's height; then it scrolls. */
    val popupHeightPercent get() = preferences.getInt(KEY_POPUP_HEIGHT, 27).coerceIn(10, 80)

    /**
     * Sizes the popup height to fit the active entry (first entry or d-pad selection) up to
     * [POPUP_FIT_LIMIT_PERCENT] of the screen height so definitions stay visible; when off,
     * caps height at [popupHeightPercent]. Enabled by default.
     */
    val popupFitEntry get() = preferences.getBoolean(KEY_POPUP_FIT, true)

    // ---- Cursor ----
    /**
     * The button that, held, turns the second display, or else the game's screen, into a
     * trackpad for a cursor on the game's picture (by the numbers the app hears its buttons by:
     * [Console.CURSOR_BUTTON_DEFAULT]). -1 for none.
     */
    val cursorButton get() = preferences.getString(layered(KEY_CURSOR_BUTTON), null)?.toIntOrNull() ?: Console.CURSOR_BUTTON_DEFAULT

    /** The button that turns lookup mode on or off (Select by default); -1 for none. */
    val readButton get() = preferences.getString(layered(KEY_READ_BUTTON), null)?.toIntOrNull() ?: android.view.KeyEvent.KEYCODE_BUTTON_SELECT

    /** Show the reading mode status badge while walking words with the controller. */
    val readMark get() = preferences.getBoolean(KEY_READ_MARK, true)

    /** Show controller hints along the bottom while walking words with the controller. */
    val readHints get() = preferences.getBoolean(KEY_READ_HINTS, true)

    /**
     * Lookup mode works on the line that a second display shows ([lowerLine]), not on the game's own
     * text. While no line is shown there it works on the game's.
     */
    var readLower
        get() = preferences.getBoolean(KEY_READ_LOWER, false)
        set(value) = preferences.edit().putBoolean(KEY_READ_LOWER, value).apply()

    /** Draw the controller's input under the status badge in lookup mode (a row of dev builds only). */
    val readInputShown get() = preferences.getBoolean(KEY_READ_INPUT_SHOWN, false)

    /**
     * In lookup mode the shoulder buttons pass over a word whose frequency rank is this or lower
     * (1 is the most common word); 0: no word is passed over for being common.
     */
    val readSkipRank get() = (preferences.getString(KEY_READ_SKIP_RANK, null)?.toIntOrNull() ?: 1000).coerceIn(0, 100_000)

    /**
     * In lookup mode the d-pad passes over a word whose frequency rank is this or lower, in Anki
     * or not; 250 by default, 0: no word is passed over. Matches the desktop's ReadStepSkipRank.
     */
    val readStepSkipRank get() = (preferences.getString(KEY_READ_STEP_SKIP_RANK, null)?.toIntOrNull() ?: 250).coerceIn(0, 100_000)

    /**
     * Lookup mode's Next new word stops on a word whose cards were reviewed fewer times than
     * this, as on a word not in Anki; 0 for off. Matches the desktop's ReadMinReviews.
     */
    val readMinReviews get() = (preferences.getString(KEY_READ_MIN_REVIEWS, null)?.toIntOrNull() ?: 0).coerceIn(0, 1000)

    /**
     * A button's setting as the console in play has it (the controller mapping screen's layer
     * `<key>@<console>`, [ButtonMap]), else all consoles' plain key.
     */
    private fun layered(key: String): String =
        console?.takeIf { it.isNotEmpty() }?.let { "$key@$it" }?.takeIf { preferences.contains(it) } ?: key

    /** The button that opens the lookup menu (the reader's menu over the game); -1 for none. */
    val menuButton get() = preferences.getString(layered(KEY_MENU_BUTTON), "-1")!!.toIntOrNull() ?: -1

    /** The action put on [button] (an action id of shared/controllers/controllers.json), or null. */
    fun buttonAction(button: Int): String? = ButtonMap.action(preferences, button, console)

    /**
     * On a device with two displays: the one the game is not on is the cursor's trackpad (and
     * holds the reader's panel) while a game runs.
     */
    val secondScreen get() = preferences.getBoolean(KEY_SECOND_SCREEN, true)

    /** The cursor's button switches it on and off with a press each, instead of being held. */
    val cursorToggle get() = preferences.getBoolean(KEY_CURSOR_TOGGLE, false)

    /** How fast the cursor moves, in percent. */
    val cursorSpeed get() = preferences.getInt(KEY_CURSOR_SPEED, 100).coerceIn(25, 300)

    /**
     * Delay in milliseconds before hovering over a word triggers a lookup (0 to 700, default 100),
     * preventing accidental lookups while sweeping the cursor across text.
     */
    val hoverDelayMs get() = preferences.getInt(KEY_HOVER_DELAY, HOVER_DELAY_DEFAULT).coerceIn(0, 700)

    /**
     * When enabled, snaps the cursor into a highlight frame around the hovered character;
     * when off (default), renders a free-moving ring over the text.
     */
    val cursorFrame get() = preferences.getBoolean(KEY_CURSOR_FRAME, false)

    /**
     * When enabled, moves the cursor just before the first character on each new line;
     * when off (default), keeps the cursor at its last position.
     */
    val cursorHome get() = preferences.getBoolean(KEY_CURSOR_HOME, false)

    // ---- Panel ----
    val panelEnabled get() = preferences.getBoolean(KEY_PANEL_ENABLED, true)

    /**
     * Uses hardware volume buttons to advance to the next line instead of adjusting volume.
     * Disabled by default; toggled from the in-game menu (two-finger tap). Always off with a second
     * display, where neither the menu nor the settings have its row.
     */
    var volumeAdvance
        get() = !twoScreens && preferences.getBoolean(KEY_VOLUME_ADVANCE, false)
        set(value) = preferences.edit().putBoolean(KEY_VOLUME_ADVANCE, value).apply()

    /**
     * Whether the line is shown on a second display that shows no game, whatever the game's own
     * picture shows; the rules of the panel over a game do not count there. Until it is chosen: on,
     * unless the text panel was turned off or put on the game's display.
     */
    var lowerLine
        get() = preferences.getBoolean(KEY_LOWER_LINE, panelEnabled && panelDisplay != DISPLAY_PRIMARY)
        set(value) = preferences.edit().putBoolean(KEY_LOWER_LINE, value).apply()

    /** The text there fills the display: every line of the game to scroll through, in the trackpad's place. */
    val lowerStream get() = preferences.getBoolean(KEY_LOWER_STREAM, false)

    /** [lowerLine] and [lowerStream] together, so that nothing is seen between the two. */
    fun showLower(line: Boolean, stream: Boolean) =
        preferences.edit().putBoolean(KEY_LOWER_LINE, line).putBoolean(KEY_LOWER_STREAM, stream).apply()

    /** A second display that shows no game is dimmed while the game has no text to read. */
    val lowerDim get() = preferences.getBoolean(KEY_LOWER_DIM, true)

    /** Keep the panel away while the line it would show can be tapped in the game's picture. */
    val panelAutoHide get() = preferences.getBoolean(KEY_PANEL_AUTO_HIDE, true)
    val panelDisplay get() = preferences.getString(KEY_PANEL_DISPLAY, DISPLAY_AUTO)!!
    val panelPosition get() = preferences.getString(KEY_PANEL_POSITION, POSITION_BOTTOM)!!
    val panelHeightPercent get() = preferences.getInt(KEY_PANEL_HEIGHT, 38).coerceIn(15, 100)
    val panelOpacityPercent get() = preferences.getInt(KEY_PANEL_OPACITY, 85).coerceIn(0, 100)
    var fontSizeSp
        get() = preferences.getInt(KEY_FONT_SIZE, 22).coerceIn(FONT_SIZES)
        set(value) = preferences.edit().putInt(KEY_FONT_SIZE, value.coerceIn(FONT_SIZES)).apply()
    val showFurigana get() = preferences.getBoolean(KEY_FURIGANA, true)
    val showChoices get() = preferences.getBoolean(KEY_SHOW_CHOICES, true)
    val rereadColour get() = preferences.getBoolean(KEY_REREAD_COLOUR, true)

    /**
     * Console button pressed by the panel advance control, touch play, and volume-button advance.
     * Always uses the console's confirm button ([Console.advanceButton]); legacy preference keys
     * from the removed Next line button setting are ignored.
     */
    val advanceButton: Int get() = Console.advanceButton(null)

    /**
     * Playing by touch alone, for the games whose profile says how ("-- reader: touch press"): a
     * tap on the game's picture where there is no text goes on (the advance button), a tap on an
     * answer of a choice picks it, and a held finger on an answer looks its word up. A game
     * made for a touch screen ("-- reader: touch game") gets those taps itself.
     */
    val touchPlay get() = preferences.getBoolean(KEY_TOUCH_PLAY, touchPlayAtFirst())

    private val ayn get() = android.os.Build.MANUFACTURER.equals("AYN", ignoreCase = true)

    /**
     * Compact on-screen gamepad overlay (ui/TouchButtons: d-pad on the left, face buttons on the
     * right, collapsible via tabs, plus a corner menu button). Enabled by default on devices
     * without built-in game controls, and disabled on dual-screen devices.
     */
    var touchButtons
        get() = !twoScreens && preferences.getBoolean(KEY_TOUCH_BUTTONS, touchPlayAtFirst())
        set(value) = preferences.edit().putBoolean(KEY_TOUCH_BUTTONS, value).apply()

    /**
     * Persists the initial touch-play and touch-buttons defaults so settings switches reflect them:
     * enabled on phones and tablets without built-in controls, disabled on dedicated handhelds
     * with built-in controllers (such as the AYN Thor).
     */
    fun keepTouchPlayDefault() {
        if (!preferences.contains(KEY_TOUCH_PLAY)) {
            preferences.edit().putBoolean(KEY_TOUCH_PLAY, touchPlayAtFirst()).apply()
        }
        if (!preferences.contains(KEY_TOUCH_BUTTONS)) {
            preferences.edit().putBoolean(KEY_TOUCH_BUTTONS, touchPlayAtFirst()).apply()
        }
    }

    // ---- Statistics ----
    var statsPaused: Boolean
        get() = preferences.getBoolean(KEY_STATS_PAUSED, false)
        set(value) = preferences.edit().putBoolean(KEY_STATS_PAUSED, value).apply()
    /** Reading time stops counting after this long without a new line or a lookup. */
    val idleTimeoutMs get() =
        preferences.getInt(KEY_IDLE_SECONDS, IDLE_SECONDS_DEFAULT).coerceIn(IDLE_SECONDS_MIN, IDLE_SECONDS_MAX) * 1000L

    /** Show the running session's characters, speed and time in a corner of the game. */
    var sessionHud: Boolean
        get() = preferences.getBoolean(KEY_SESSION_HUD, true)
        set(value) = preferences.edit().putBoolean(KEY_SESSION_HUD, value).apply()

    /**
     * The popup look the session line is drawn in: "popup" (the default: the popup's own look,
     * [popupTheme]), "console" or one of [POPUP_THEMES]. The old "paper" and "paper-dark" are popup
     * looks too; "card", "ink" and anything unknown follow the popup.
     */
    val statsStyle: String
        get() = preferences.getString(KEY_STATS_STYLE, "popup").let { saved ->
            val value = currentPopupTheme(saved)
            if (value == "console" || value in POPUP_THEMES) value!! else "popup"
        }

    /** What the corner stats overlay counts: "session" (current session) or "day" (today, 4am rollover). */
    val statsScope: String
        get() = if (preferences.getString(KEY_STATS_SCOPE, "session") == "day") "day" else "session"

    /** Show daily goal progress on the corner stats overlay when a daily goal is set. */
    val statsGoal: Boolean
        get() = preferences.getBoolean(KEY_STATS_GOAL, false)

    /** Text size of the corner stats overlay as a percentage (60 to 200, default 100). */
    val statsScale: Int
        get() = preferences.getInt(KEY_STATS_SCALE, 100).coerceIn(60, 200)

    /** Daily character reading goal mirrored from the home screen for the in-game overlay (0 = off). */
    val dailyGoal: Int
        get() = preferences.getInt(KEY_DAILY_GOAL, 0).coerceAtLeast(0)

    // ---- Text output ----
    val textHookEnabled get() = preferences.getBoolean(KEY_HOOK_ENABLED, false)
    val textHookPort get() = preferences.getString(KEY_HOOK_PORT, "6677")!!.toIntOrNull() ?: 6677
    val textHookLan get() = preferences.getBoolean(KEY_HOOK_LAN, false)
    val textHookFormat get() = preferences.getString(KEY_HOOK_FORMAT, FORMAT_PLAIN)!!
    val textHookSpeaker get() = preferences.getBoolean(KEY_HOOK_SPEAKER, false)
    val clipboardAuto get() = preferences.getBoolean(KEY_CLIPBOARD_AUTO, false)

    /** Text replacements made before a lookup, a line a rule (dict/ScanText). */
    val scanReplacements: String get() = preferences.getString(KEY_SCAN_REPLACEMENTS, "")!!


    // ---- Mining ----
    /** The controller button that pauses and resumes the statistics; -1 for none. */
    val statsButton get() = preferences.getString(layered(KEY_STATS_BUTTON), "-1")!!.toIntOrNull() ?: -1

    /** The controller button that goes on to the next choice (and stops it); -1 for none. */
    val nextChoiceButton get() = preferences.getString(layered(KEY_NEXT_CHOICE_BUTTON), "-1")!!.toIntOrNull() ?: -1

    val captureAudio get() = preferences.getBoolean(KEY_CAPTURE_AUDIO, true)
    val audioHistorySeconds get() = 90
    val audioClipMaxSeconds get() = preferences.getInt(KEY_AUDIO_MAX, 20).coerceIn(3, 60)
    val audioLeadMs get() = preferences.getInt(KEY_AUDIO_LEAD, 0).coerceIn(0, 2000)

    /** Whether a card's clip is cut to what is said in it ([org.readers.app.reader.mining.PcmTools.trimToVoice]). */
    val audioVoiceTrim get() = preferences.getBoolean(KEY_AUDIO_VOICE_TRIM, true)

    /** How many of the lines before a card's line its {context} holds. */
    val cardContextLines get() = preferences.getInt(KEY_CARD_CONTEXT_LINES, 2).coerceIn(0, 5)
    val screenshotCacheLines get() = preferences.getInt(KEY_SCREENSHOT_CACHE, 30).coerceIn(0, 200)
    val screenshotMaxWidth get() = preferences.getInt(KEY_SCREENSHOT_WIDTH, 1280).coerceIn(320, 3840)
    /** A card picture's file type: "jpeg" or "webp". */
    val pictureFormat: String
        get() = if (preferences.getString(KEY_PICTURE_FORMAT, null)?.trim()?.lowercase() == "webp") "webp" else "jpeg"
    /**
     * What is cut off a card picture: "bars" (only black bars) or a ratio such as "16:9", whose
     * middle is kept after the bars are cut.
     */
    val pictureCrop: String
        get() = preferences.getString(KEY_PICTURE_CROP, null)?.trim()?.takeIf { it in PICTURE_CROPS } ?: "bars"

    /**
     * What a card does with the audio of its line. That audio is everything the game played
     * while the line was up, so a game without voices still has some: music and effects.
     */
    enum class CardAudio(val value: String) {
        ALWAYS("always"),

        /** Prompts on each card with an option to preview the audio clip first. */
        ASK("ask"),
        NEVER("never");

        companion object {
            fun of(value: String?): CardAudio? = values().firstOrNull { it.value == value }
        }
    }

    /** The general choice, for every game that has none of its own. */
    val cardAudioGeneral: CardAudio
        get() = CardAudio.of(preferences.getString(KEY_CARD_AUDIO, null)) ?: CardAudio.ASK

    /** The choice made for the game [gameKey] alone, or null while it follows the general one. */
    fun cardAudioOf(gameKey: String): CardAudio? =
        if (gameKey.isEmpty()) null else CardAudio.of(preferences.getString(KEY_CARD_AUDIO_GAME + gameKey, null))

    /** Sets the choice for the game [gameKey]; null makes it follow the general one again. */
    fun setCardAudioOf(gameKey: String, choice: CardAudio?) {
        if (gameKey.isEmpty()) return
        val editor = preferences.edit()
        if (choice == null) {
            editor.remove(KEY_CARD_AUDIO_GAME + gameKey)
        } else {
            editor.putString(KEY_CARD_AUDIO_GAME + gameKey, choice.value)
        }
        editor.apply()
    }

    /**
     * Resolves card line audio behaviour for [gameKey]: per-game override first, then the game
     * profile default ([profileDefault], e.g. NEVER for unvoiced games), then [cardAudioGeneral].
     */
    fun cardAudioFor(gameKey: String, profileDefault: CardAudio? = null): CardAudio =
        cardAudioOf(gameKey) ?: profileDefault ?: cardAudioGeneral

    // ---- Anki ----
    val ankiTransport get() = preferences.getString(KEY_ANKI_TRANSPORT, ANKI_ANKIDROID)!!
    /** The package of the Android Anki app chosen in Anki setup; empty until one is chosen. */
    val ankiApp get() = preferences.getString(KEY_ANKI_APP, "")!!
    val ankiDeck get() = preferences.getString(KEY_ANKI_DECK, "")!!
    val ankiModel get() = preferences.getString(KEY_ANKI_MODEL, "")!!
    /**
     * The fields' templates. Once, a mapping made before {word-audio} existed gets it in the
     * fields that are for the word's sound and were left empty.
     */
    val ankiFieldMap: String
        get() {
            var stored = preferences.getString(KEY_ANKI_FIELDS, "")!!
            // A field for the word's sound set to {audio} as a Yomitan guide says gets the word's sound.
            if (stored.isNotEmpty()) {
                val word = try {
                    org.readers.app.reader.anki.CardBuilder.run {
                        val mapping = parseMapping(stored)
                        yomitanWordAudio(mapping).takeIf { it != mapping }?.let { mappingToJson(it) }
                    }
                } catch (_: Exception) {
                    null
                }
                if (word != null) {
                    stored = word
                    preferences.edit().putString(KEY_ANKI_FIELDS, word).apply()
                }
            }
            if (stored.isEmpty() || preferences.getBoolean(KEY_ANKI_WORD_AUDIO_OFFERED, false)) return stored
            val offered = try {
                org.readers.app.reader.anki.CardBuilder.run { mappingToJson(offerWordAudio(parseMapping(stored))) }
            } catch (_: Exception) {
                stored
            }
            preferences.edit().putString(KEY_ANKI_FIELDS, offered)
                .putBoolean(KEY_ANKI_WORD_AUDIO_OFFERED, true).apply()
            return offered
        }
    /** The fields' styles as a map like the templates'; empty: none set. */
    val ankiFieldStyles get() = preferences.getString(KEY_ANKI_FIELD_STYLES, "")!!
    val ankiTags get() = preferences.getString(KEY_ANKI_TAGS, ankiTagsDefault ?: Console.APP_KEY)!!
    val ankiConnectUrl get() = preferences.getString(KEY_ANKICONNECT_URL, "")!!
    val ankiConnectKey get() = preferences.getString(KEY_ANKICONNECT_KEY, "")!!
    val ankiAllowDuplicates get() = preferences.getBoolean(KEY_ANKI_DUPLICATES, false)

    /**
     * A card asked for a word Anki has already brings that note up to date (the line, its
     * picture and audio, whatever this lookup has) where duplicates are not allowed.
     */
    val ankiUpdateExisting get() = preferences.getBoolean(KEY_ANKI_UPDATE_EXISTING, false)

    /** A word counts as known when any deck has it, not only the one cards go to. */
    val ankiDuplicatesAnywhere get() = preferences.getBoolean(KEY_ANKI_DUPLICATES_ANYWHERE, false)

    /**
     * The first field of note type [model], which is what Anki tells notes apart by, or null
     * when it was not recorded for this note type.
     */
    fun ankiKeyField(model: String): String? {
        val stored = preferences.getString(KEY_ANKI_KEY_FIELD, "")!!
        val at = stored.indexOf(SEPARATOR)
        return if (at > 0 && stored.substring(0, at) == model) stored.substring(at + 1) else null
    }

    /**
     * The field VN Library's media add-on wanted a web address in when a card went through
     * it at [address], or null. Remembered so that the next card has it at once
     * ([org.readers.app.reader.anki.SourceAddress]).
     */
    fun ankiAddressField(address: String): String? {
        val stored = preferences.getString(KEY_ANKI_ADDRESS_FIELD, "")!!
        val at = stored.indexOf(SEPARATOR)
        return if (at > 0 && stored.substring(0, at) == address.trim()) stored.substring(at + 1) else null
    }

    fun rememberAnkiAddressField(address: String, field: String) {
        preferences.edit().putString(KEY_ANKI_ADDRESS_FIELD, address.trim() + SEPARATOR + field).apply()
    }

    companion object {
        /**
         * What an app sets on the popup beside the settings here: for the console or the game being
         * played, and the changes made to a style. Null in an app without the popup's editor.
         */
        @Volatile
        var popupLayer: PopupLayer? = null

        /** [hasSecondDisplay] as last asked, kept up to date by [displayListener]; null until first asked. */
        @Volatile
        private var secondDisplayKnown: Boolean? = null
        private var displayListener: android.hardware.display.DisplayManager.DisplayListener? = null

        /**
         * [hasSecondDisplay], asked of the system once a process and then again only when a display
         * is added, removed or changed, as settings are made often (a game's buttons, its menus).
         */
        fun secondDisplay(context: Context): Boolean {
            secondDisplayKnown?.let { return it }
            val app = context.applicationContext
            val answer = hasSecondDisplay(app)
            synchronized(this) {
                if (displayListener == null) {
                    val dm = app.getSystemService(android.hardware.display.DisplayManager::class.java)
                    if (dm != null) {
                        val listener = object : android.hardware.display.DisplayManager.DisplayListener {
                            override fun onDisplayAdded(displayId: Int) { secondDisplayKnown = hasSecondDisplay(app) }
                            override fun onDisplayRemoved(displayId: Int) { secondDisplayKnown = hasSecondDisplay(app) }
                            override fun onDisplayChanged(displayId: Int) { secondDisplayKnown = hasSecondDisplay(app) }
                        }
                        runCatching { dm.registerDisplayListener(listener, android.os.Handler(android.os.Looper.getMainLooper())) }
                            .onSuccess { displayListener = listener }
                    }
                }
                // Kept only while the listener keeps it up to date.
                if (displayListener != null) secondDisplayKnown = answer
            }
            return answer
        }

        /** Whether the device has a display of its own besides the one the app is on (Android's presentation displays). */
        fun hasSecondDisplay(context: Context): Boolean = secondDisplayOf(context) != null

        /**
         * The second display, by the one rule every part of the app uses: a presentation display
         * that is not the built-in one or [own] (the display the caller is on), is valid and not
         * switched off, is not private, and is not named like the built-in one. Casting, screen
         * recorders and desktop modes make virtual displays that fail one of these, and a window
         * put on one of them would be off-screen.
         */
        fun secondDisplayOf(context: Context, own: Int? = null): android.view.Display? = runCatching {
            val dm = context.getSystemService(android.hardware.display.DisplayManager::class.java) ?: return@runCatching null
            val main = dm.getDisplay(android.view.Display.DEFAULT_DISPLAY)?.name
            dm.getDisplays(android.hardware.display.DisplayManager.DISPLAY_CATEGORY_PRESENTATION).firstOrNull { d ->
                d.displayId != android.view.Display.DEFAULT_DISPLAY && d.displayId != own && d.isValid &&
                    d.state != android.view.Display.STATE_OFF &&
                    (d.flags and android.view.Display.FLAG_PRIVATE) == 0 &&
                    (main == null || d.name != main)
            }
        }.getOrNull()

        /**
         * Whether an input device's sources are a controller's. Each source is compared whole:
         * SOURCE_GAMEPAD shares a bit with SOURCE_KEYBOARD, which a phone's volume keys have.
         */
        fun hasPadSource(sources: Int): Boolean =
            sources and android.view.InputDevice.SOURCE_GAMEPAD == android.view.InputDevice.SOURCE_GAMEPAD ||
                sources and android.view.InputDevice.SOURCE_JOYSTICK == android.view.InputDevice.SOURCE_JOYSTICK

        /**
         * Whether a controller is in reach: a built-in or connected gamepad, an AYN handheld, or a
         * Steam Controller (read by the app itself over USB). The pointer's settings are only for one.
         */
        fun hasController(context: Context): Boolean {
            if (android.os.Build.MANUFACTURER.equals("AYN", ignoreCase = true)) return true
            val pad = android.view.InputDevice.getDeviceIds().any { id ->
                val device = android.view.InputDevice.getDevice(id) ?: return@any false
                hasPadSource(device.sources) && !device.isVirtual
            }
            if (pad) return true
            return runCatching {
                val usb = context.getSystemService(android.hardware.usb.UsbManager::class.java)
                usb?.deviceList?.values?.any { it.vendorId == STEAM_VENDOR } == true
            }.getOrDefault(false)
        }

        /** Valve's USB vendor: the Steam Controller and its wireless receiver. */
        private const val STEAM_VENDOR = 0x28DE

        /**
         * Default tags applied to newly created cards when no custom tags are configured:
         * uses the app key unless a multi-console host sets its own (e.g. "furoshiki").
         */
        @JvmStatic
        var ankiTagsDefault: String? = null

        /**
         * Play by touch's first value: on unless the device has game controls of its own. A
         * controller that is plugged in or paired (external) does not count; on Android before 10,
         * which cannot tell, any controller does. AYN's handhelds by their maker, in case theirs
         * reports itself as external.
         */
        fun touchPlayAtFirst(): Boolean {
            if (android.os.Build.MANUFACTURER.equals("AYN", ignoreCase = true)) return false
            val builtIn = android.view.InputDevice.getDeviceIds().any { id ->
                val device = android.view.InputDevice.getDevice(id) ?: return@any false
                val isControls = hasPadSource(device.sources) && !device.isVirtual
                isControls && (android.os.Build.VERSION.SDK_INT < 29 || !device.isExternal)
            }
            return !builtIn
        }

        const val KEY_TOUCH_BUTTONS = "reader_touch_buttons"

        /** Haptic feedback when a card is created or when stepping between popup entries (ReaderHaptics). */
        const val KEY_HAPTICS = "reader_haptics"
        const val KEY_REDUCED_MOTION = "reader_reduced_motion"
        const val KEY_SCREEN_TEXT = "reader_screen_text"
        const val KEY_SCREEN_TEXT_OUTLINE = "reader_screen_text_outline"
        const val KEY_CARD_CORNER = "reader_card_corner"
        /** Default card button placement in the top-right pinned header so controls remain in view. */
        const val CARD_CORNER_DEFAULT = "top_right"
        const val KEY_CARD_CORNER_MOVED = "reader_card_corner_top_right"
        const val KEY_WORD_MARK = "reader_word_mark"
        const val WORD_MARK_HIGHLIGHT = "highlight"
        const val WORD_MARK_OUTLINE = "outline"
        const val WORD_MARK_UNDERLINE = "underline"
        const val WORD_MARK_MARKER = "marker"
        const val WORD_MARK_NONE = "none"
        const val KEY_WORD_MARK_COLOUR = "reader_word_mark_colour"
        const val WORD_MARK_COLOUR_DEFAULT = "white"
        const val KEY_POPUP_SCALE = "reader_popup_scale"
        const val KEY_POPUP_HEIGHT = "reader_popup_height"
        const val KEY_POPUP_FIT = "reader_popup_fit"
        const val POPUP_FIT_LIMIT_PERCENT = 70
        const val KEY_POPUP_AUTOHIDE = "reader_popup_autohide"
        private const val KEY_POPUP_STAYS_ONCE = "reader_popup_stays_once"
        const val KEY_POPUP_HIDE_ON_EXIT = "reader_popup_hide_on_exit"
        const val KEY_POPUP_MARK_UNKNOWN = "reader_popup_mark_unknown"
        const val KEY_WORD_MARKS = "reader_word_marks"
        const val KEY_WORD_MARKS_MIN_R = "reader_word_marks_min_r"
        const val KEY_WORD_MARKS_MIN_INTERVAL = "reader_word_marks_min_interval"
        const val KEY_WORD_MARKS_MIN_REVIEWS = "reader_word_marks_min_reviews"
        const val KEY_WORD_MARKS_MAX_LAPSES = "reader_word_marks_max_lapses"
        const val KEY_WORD_MARKS_UNREVIEWED = "reader_word_marks_unreviewed"
        const val KEY_WORD_MARKS_SUSPENDED = "reader_word_marks_suspended"
        const val KEY_WORD_MARKS_COMMON = "reader_word_marks_common"
        const val KEY_WORD_MARKS_SEARCH = "reader_word_marks_search"
        const val KEY_WORD_MARKS_WEAK_COLOR = "reader_word_marks_weak_color"
        const val KEY_WORD_MARKS_NEW_COLOR = "reader_word_marks_new_color"
        const val WORD_MARK_WEAK_DEFAULT = 0xFFD08700.toInt()
        const val WORD_MARK_NEW_DEFAULT = 0xFFA566EF.toInt()
        const val KEY_POPUP_THEME = "reader_popup_theme"
        /** The popup theme value for following the home page. */
        const val POPUP_THEME_AUTO = "auto"
        const val KEY_SHELF_THEME = "reader_shelf_theme"
        const val KEY_DICTIONARY_KINDS = "reader_dictionary_kinds"
        const val KEY_DICTIONARY_CATEGORIES = "reader_dictionary_categories"

        /**
         * The popup's look for a home page theme: Kon's own Kon, Solarized's dark Solarized, Paper's
         * paper, and Mono's Kumihan (type and hairlines on near-black); the console's colours for
         * none (an app without a home page). The desktop has the same (ReaderSettings::PopupThemeOfShelf).
         */
        fun popupThemeOfShelf(shelf: String?): String = when (shelf) {
            "kon" -> "kon"
            "solarized" -> "solarized-dark"
            "paper" -> "paper"
            "mono" -> "kumihan"
            else -> "console"
        }
        const val KEY_POPUP_CSS = "reader_popup_css"
        const val KEY_POPUP_OPACITY = "reader_popup_opacity"
        const val KEY_POPUP_RADIUS = "reader_popup_radius"
        const val POPUP_OPACITY_DEFAULT = 80
        const val POPUP_RADIUS_DEFAULT = 12
        const val KEY_POPUP_COMPACT = "reader_popup_compact"
        const val KEY_POPUP_GLOSSARY = "reader_popup_glossary"
        const val KEY_POPUP_PITCH = "reader_popup_pitch"
        const val KEY_POPUP_FOLD = "reader_popup_fold"
        const val KEY_POPUP_FREQUENCY = "reader_popup_frequency"
        const val KEY_POPUP_RECALL = "reader_popup_recall"
        const val KEY_POPUP_AUDIO = "reader_popup_audio"
        const val KEY_WORD_AUDIO_SOURCES = "reader_word_audio_sources"
        const val KEY_IGNORED_WORDS = "reader_often_hidden"
        const val KEY_WORD_AUDIO_LOCAL = "reader_word_audio_local"
        const val KEY_DICTIONARY_FOLDS = "reader_dictionary_folds"
        const val KEY_DICTIONARY_NAMES = "reader_dictionary_names"
        const val KEY_DICTIONARY_CSS = "reader_dictionary_css"
        const val KEY_POPUP_WIDTH = "reader_popup_width"
        /** The narrowest the popup is drawn; a smaller stored number is read as this. */
        const val POPUP_WIDTH_LEAST = 240
        const val KEY_POPUP_HIDE_TAGS = "reader_popup_hide_tags"
        const val KEY_POPUP_PORTRAIT = "reader_popup_portrait"
        /** The looks the page has besides the console's own colours (shared/popup/themes). */
        val POPUP_THEMES = listOf("furoshiki", "yomitan-dark", "paper", "paper-dark", "solarized-dark", "solarized-light",
            "glass", "dense", "kuro", "shoin", "ookii", "kumihan", "kon",
        )

        /** A look the app no longer has as the closest of today's; any other value as it is. The
         *  desktop has the same (ReaderSettings::CurrentPopupTheme). */
        fun currentPopupTheme(value: String?): String? = when (value) {
            "kon-neo" -> "kon"
            "inaba", "obsidian" -> "kumihan"
            "bunko" -> "shoin"
            "notebook", "ki" -> "paper"
            // The popup the app drew with its own views before the popup page: only the fallback
            // where no WebView starts, never a choice.
            "classic" -> "kon"
            // A look that not every build has: Kon, the first look, where it is not there.
            "ff7" -> if (value in POPUP_THEMES) value else "kon"
            else -> value
        }
        const val KEY_POPUP_LOOKUPS = "reader_popup_lookups"
        const val KEY_CURSOR_BUTTON = "reader_cursor_button"
        const val KEY_READ_BUTTON = "reader_read_button"
        const val KEY_READ_MARK = "reader_read_mark"
        const val KEY_READ_INPUT_SHOWN = "reader_read_input_shown"
        const val KEY_READ_HINTS = "reader_read_hints"
        const val KEY_READ_LOWER = "reader_read_lower"
        const val KEY_READ_SKIP_RANK = "reader_read_skip_rank"
        const val KEY_READ_STEP_SKIP_RANK = "reader_read_step_skip_rank"
        const val KEY_READ_MIN_REVIEWS = "reader_read_min_reviews"
        const val KEY_CURSOR_TOGGLE = "reader_cursor_toggle"
        const val KEY_CURSOR_SPEED = "reader_cursor_speed"
        const val KEY_HOVER_DELAY = "reader_hover_delay_ms"
        const val HOVER_DELAY_DEFAULT = 100
        const val KEY_CURSOR_FRAME = "reader_cursor_frame"
        const val KEY_CURSOR_HOME = "reader_cursor_home"
        const val KEY_SECOND_SCREEN = "reader_second_screen"
        const val KEY_PANEL_ENABLED = "reader_panel_enabled"
        const val KEY_VOLUME_ADVANCE = "reader_volume_advance"
        const val KEY_LOWER_LINE = "reader_lower_line"
        const val KEY_LOWER_STREAM = "reader_lower_stream"
        const val KEY_LOWER_DIM = "reader_lower_dim"
        const val KEY_PANEL_AUTO_HIDE = "reader_panel_auto_hide"
        const val KEY_PANEL_DISPLAY = "reader_panel_display"
        const val KEY_PANEL_POSITION = "reader_panel_position"
        const val KEY_PANEL_HEIGHT = "reader_panel_height"
        const val KEY_PANEL_OPACITY = "reader_panel_opacity"
        const val KEY_FONT_SIZE = "reader_font_size"

        /** The sizes that its row in the settings offers (reader_prefs_text_panel.xml). */
        val FONT_SIZES = 10..64
        const val KEY_FURIGANA = "reader_furigana"
        const val KEY_SHOW_CHOICES = "reader_show_choices"
        const val KEY_REREAD_COLOUR = "reader_reread_colour"
        /** Keys of settings that are gone, taken out of the preferences once. */
        private val FORMER_KEYS = listOf("reader_advance_button", "reader_advance_button_fixed")
        const val KEY_TOUCH_PLAY = "reader_touch_play"
        private const val KEY_TOUCH_PLAY_ONCE = "reader_touch_play_on_once"
        const val KEY_STATS_PAUSED = "reader_stats_paused"
        const val KEY_STATS_BUTTON = "reader_stats_button"
        const val KEY_NEXT_CHOICE_BUTTON = "reader_next_choice_button"
        const val KEY_MENU_BUTTON = "reader_menu_button"

        /**
         * The console of the game in play (its key: psp, ps2, switch...), set as a game starts:
         * the buttons' settings of that console's layer win ([ButtonMap]). Null: all consoles'.
         */
        @Volatile
        var console: String? = null

        /**
         * The preferences, read again where another process wrote them since (the app's page
         * writes the controller's buttons from its own process; the reader's screens and games
         * run in another, which would otherwise keep, and write back, what it read first).
         */
        @Suppress("DEPRECATION")
        fun fresh(context: Context): SharedPreferences = context.applicationContext.getSharedPreferences(
            context.applicationContext.packageName + "_preferences", Context.MODE_MULTI_PROCESS
        )
        // The key alone is in every build: SharedStats reads it (empty where nothing sends statistics).
        const val KEY_STATS_INSTALL = "reader_stats_install"
        const val KEY_IDLE_SECONDS = "reader_idle_seconds"
        const val IDLE_SECONDS_DEFAULT = 30
        const val IDLE_SECONDS_MIN = 10
        const val IDLE_SECONDS_MAX = 300
        /** The idle time in minutes, as it was kept before; converted to [KEY_IDLE_SECONDS] once. */
        const val KEY_IDLE_MINUTES = "reader_idle_minutes"
        const val KEY_SESSION_HUD = "reader_session_hud"
        const val KEY_STATS_STYLE = "reader_stats_style"
        const val KEY_STATS_SCOPE = "reader_stats_scope"
        const val KEY_STATS_GOAL = "reader_stats_goal"
        const val KEY_STATS_SCALE = "reader_stats_scale"
        const val KEY_DAILY_GOAL = "reader_daily_goal"
        const val KEY_HOOK_ENABLED = "reader_texthook_enabled"
        const val KEY_HOOK_PORT = "reader_texthook_port"
        const val KEY_HOOK_LAN = "reader_texthook_lan"
        const val KEY_HOOK_FORMAT = "reader_texthook_format"
        const val KEY_HOOK_SPEAKER = "reader_texthook_speaker"
        const val KEY_CLIPBOARD_AUTO = "reader_clipboard_auto"
        const val KEY_SCAN_REPLACEMENTS = "reader_scan_replacements"
        const val KEY_CAPTURE_AUDIO = "reader_capture_audio"
        const val KEY_AUDIO_MAX = "reader_audio_max_seconds"
        const val KEY_AUDIO_LEAD = "reader_audio_lead_ms"
        const val KEY_AUDIO_VOICE_TRIM = "reader_audio_voice_trim"
        const val KEY_CARD_CONTEXT_LINES = "reader_card_context_lines"
        const val KEY_SCREENSHOT_CACHE = "reader_screenshot_cache"
        const val KEY_SCREENSHOT_WIDTH = "reader_screenshot_width"
        const val KEY_PICTURE_FORMAT = "reader_picture_format"
        const val KEY_PICTURE_CROP = "reader_picture_crop"
        private val PICTURE_CROPS = setOf("16:9", "16:10", "4:3", "3:2")
        const val KEY_CARD_AUDIO = "reader_card_audio"

        /** Followed by a game's key: that game's own choice. */
        const val KEY_CARD_AUDIO_GAME = "reader_card_audio_game_"
        const val KEY_ANKI_TRANSPORT = "reader_anki_transport"
        const val KEY_ANKI_APP = "reader_anki_app"
        const val KEY_ANKI_DECK = "reader_anki_deck"
        const val KEY_ANKI_MODEL = "reader_anki_model"
        const val KEY_ANKI_FIELDS = "reader_anki_fields"
        const val KEY_ANKI_WORD_AUDIO_OFFERED = "reader_anki_word_audio_offered"
        const val KEY_ANKI_FIELD_STYLES = "reader_anki_field_styles"
        const val KEY_ANKI_TAGS = "reader_anki_tags"
        const val KEY_ANKICONNECT_URL = "reader_ankiconnect_url"
        const val KEY_ANKICONNECT_KEY = "reader_ankiconnect_key"
        const val KEY_ANKI_DUPLICATES = "reader_anki_duplicates"
        const val KEY_ANKI_DUPLICATES_ANYWHERE = "reader_anki_duplicates_anywhere"
        const val KEY_ANKI_UPDATE_EXISTING = "reader_anki_update_existing"
        const val KEY_ANKI_KEY_FIELD = "reader_anki_key_field"
        const val KEY_ANKI_ADDRESS_FIELD = "reader_anki_address_field"

        // A line break: fine in a preferences file, and in no note type's name.
        private const val SEPARATOR = '\n'

        /** What [KEY_ANKI_KEY_FIELD] holds: the note type the field belongs to, and the field. */
        fun keyFieldValue(model: String, field: String) = model + SEPARATOR + field

        const val DISPLAY_AUTO = "auto"
        const val DISPLAY_PRIMARY = "primary"
        const val DISPLAY_SECONDARY = "secondary"
        const val POSITION_TOP = "top"
        const val POSITION_BOTTOM = "bottom"
        const val FORMAT_PLAIN = "plain"
        const val FORMAT_SENTENCE = "sentence"
        const val FORMAT_JSON = "json"
        const val ANKI_NONE = "none"
        const val ANKI_ANKIDROID = "ankidroid"
        const val ANKI_ANKICONNECT = "ankiconnect"
    }
}
