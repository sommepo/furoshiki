// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariant>

class QSettings;

namespace ReaderApp {

/**
 * The reader's preferences on the desktop: a file of their own (reader.ini) beside the
 * emulator's settings. The keys are those of the Android app, where there is such a setting
 * there.
 */
class ReaderSettings {
public:
    /// The file the settings are kept in.
    explicit ReaderSettings(const QString& file_path);
    /**
     * The reader settings every reader app on the computer shares (`shared_path`, in Reader
     * Home's folder), and this app's own beside them (`file_path`): the controller's buttons,
     * which each emulator numbers its own way, the CRT picture, the console's menu, this
     * install's statistics ID (IsAppsOwn). What the app's own file still has of the shared
     * settings, from before they were shared, is moved over where the shared file has none.
     */
    ReaderSettings(const QString& file_path, const QString& shared_path);
    /// Whether a setting is one of the app's own rather than one every reader app shares.
    [[nodiscard]] static bool IsAppsOwn(const QString& key);
    /// One-time migration that moves the default card button corner to the top right.
    void MoveCardCornerOnce();
    void KeepPopupOpenOnce();
    ~ReaderSettings();

    [[nodiscard]] QVariant Value(const QString& key, const QVariant& fallback = {}) const;
    /**
     * Settings a program keeps in layers of its own come before this file's: Furoshiki's popup
     * settings, set for one game, its console or all consoles on its CONSOLES page. `layered`
     * answers a key with that value, or with nothing where no layer has it (then the file's
     * value counts).
     */
    using Layered = std::function<std::optional<QString>(const QString& key)>;
    void SetLayered(Layered layered_) {
        layered = std::move(layered_);
    }
    /**
     * Where such a program keeps a value it has in its layers (Furoshiki's CRT picture, for one
     * game, its console or all consoles): `write` answers true when it took the value, which
     * then is not written to this file.
     */
    using LayeredWrite = std::function<bool(const QString& key, const QVariant& value)>;
    void SetLayeredWrite(LayeredWrite write) {
        layered_write = std::move(write);
    }
    /// This file's own value of a key, whatever a layer says.
    [[nodiscard]] QVariant FileValue(const QString& key, const QVariant& fallback = {}) const;
    /// Custom CSS for the popup page (applied after the theme), or empty.
    [[nodiscard]] QString PopupCss() const;
    void SetValue(const QString& key, const QVariant& value);
    /// Writes this file's own value of a key, whatever a layer would take (a one-time change).
    void SetFileValue(const QString& key, const QVariant& value);
    /// Returns whether `key` has an explicitly saved value (not the default), and removes it.
    [[nodiscard]] bool Has(const QString& key) const;
    void Remove(const QString& key);
    /// Writes what is not in the files yet. False when a file could not be written: the values stay
    /// until the program closes, and the next Sync tries again.
    bool Sync();
    /// Called by a Sync that could not write.
    void SetNotSaved(std::function<void()> heard) {
        not_saved = std::move(heard);
    }

    // ---- Text in the game's picture ----
    /// Words in the game's own text can be clicked, where the game's profile says where it is.
    [[nodiscard]] bool ScreenText() const;
    /// Draw the outlines of what can be clicked, to check that they sit on the text.
    [[nodiscard]] bool ScreenTextOutline() const;
    /// Playing by touch or click alone, for a game whose profile says how ("-- reader: touch"):
    /// a click beside the text goes on, a click on an answer of a choice picks it.
    [[nodiscard]] bool TouchPlay() const;
    /// How the word being looked up is marked in the game's picture: "outline" (a frame
    /// around it; the first value), "underline" (a line under it), "highlight" (a coloured box
    /// over it), "marker" (a highlighter's stroke over its lower part) or "none".
    [[nodiscard]] QString WordMark() const;
    /// The mark's colour: "default" (each surface's own) or a name (reader_word_mark.h).
    [[nodiscard]] QString WordMarkColour() const;
    /// The font of the Japanese lines in Furoshiki's backlog: "default" (the system's Japanese
    /// gothic), "zen-kaku", "meiryo", "mincho" or "dot".
    [[nodiscard]] QString BacklogFont() const;
    /// The corner of each headword's part of the popup where its card buttons stand:
    /// "top_right" (the default), "top_left", "bottom_left" or "bottom_right".
    [[nodiscard]] QString CardCorner() const;
    /// Text size of the dictionary popup, in percent.
    [[nodiscard]] int PopupScale() const;
    /// How tall the dictionary popup may get, in percent of the picture's height.
    [[nodiscard]] int PopupHeightPercent() const;
    /// Sizes the popup to fit the selected entry (first entry, or d-pad selection) up to
    /// PopupFitLimitPercent of the picture height; when off, fits all content up to
    /// PopupHeightPercent. Enabled by default so the active definition stays in view.
    [[nodiscard]] bool PopupFitEntry() const;
    /// How much of the picture's height a popup fitted to its entry may take.
    static constexpr int PopupFitLimitPercent = 70;
    /// The popup goes away by itself after this long without the pointer on it; 0: it stays.
    [[nodiscard]] int PopupAutoHideSeconds() const;
    /// The popup goes away when the pointer (the mouse, or the controller's cursor) leaves
    /// its word and the popup.
    [[nodiscard]] bool PopupHideOnExit() const;
    /// A word that is not in Anki is marked in the popup (a soft tint behind it).
    [[nodiscard]] bool PopupMarkUnknown() const;
    /// What the popup says of how often a word was looked up: "off", "count" (the first
    /// value) or "where" (with when and in which game first).
    [[nodiscard]] QString PopupLookups() const;
    /// Popup theme: "console" (console colours), "furoshiki", "yomitan-dark", "paper",
    /// "paper-dark", etc. Defaults to Kon. The explicit "auto" choice follows
    /// the app's shelf theme via SetPopupThemeDefault (or "console" in apps without a shelf).
    [[nodiscard]] QString PopupTheme() const;
    // These four are here in the header, as PopupThemes is: Furoshiki's pages use them without
    // the reader's library.
    /// An absent theme starts on Kon. "auto" follows the shelf.
    [[nodiscard]] static QString ResolvePopupTheme(const QString& saved) {
        if (saved.isEmpty()) {
            return QStringLiteral("kon");
        }
        const QString value = CurrentPopupTheme(saved);
        if (value == QStringLiteral("console") || PopupThemes().contains(value)) {
            return value;
        }
        return PopupThemeDefault();
    }
    /// A look the app no longer has as the closest of today's; any other value as it is. Saved
    /// settings, designs and imported style files may name one. Android has the same
    /// (ReaderSettings.currentPopupTheme).
    [[nodiscard]] static QString CurrentPopupTheme(const QString& value) {
        static const QHash<QString, QString> closest{
            {QStringLiteral("kon-neo"), QStringLiteral("kon")},       {QStringLiteral("inaba"), QStringLiteral("kumihan")},
            {QStringLiteral("obsidian"), QStringLiteral("kumihan")},  {QStringLiteral("bunko"), QStringLiteral("shoin")},
            {QStringLiteral("notebook"), QStringLiteral("paper")},    {QStringLiteral("ki"), QStringLiteral("paper")},
            // The popup the program drew itself before the popup page. It is only the fallback
            // where no web engine starts, never a choice.
            {QStringLiteral("classic"), QStringLiteral("kon")},
        };
        // A look that not every build has: Kon, the first look, where it is not there.
        if (value == QStringLiteral("ff7") && !PopupThemes().contains(value)) {
            return QStringLiteral("kon");
        }
        return closest.value(value, value);
    }
    /// The look a shelf theme gives the popup: kon → kon, solarized → solarized-dark, paper →
    /// paper, mono → kumihan; "console" otherwise. Android has the same (popupThemeOfShelf).
    [[nodiscard]] static QString PopupThemeOfShelf(const QString& shelf) {
        if (shelf == QStringLiteral("kon")) {
            return QStringLiteral("kon");
        }
        if (shelf == QStringLiteral("solarized")) {
            return QStringLiteral("solarized-dark");
        }
        if (shelf == QStringLiteral("paper")) {
            return QStringLiteral("paper");
        }
        if (shelf == QStringLiteral("mono")) {
            return QStringLiteral("kumihan");
        }
        return QStringLiteral("console");
    }
    /// The look "auto" stands for: Furoshiki sets it from its shelf theme.
    static void SetPopupThemeDefault(const QString& theme) {
        PopupThemeDefaultHeld() = theme == QStringLiteral("console") || PopupThemes().contains(theme) ? theme : QStringLiteral("console");
    }
    [[nodiscard]] static QString PopupThemeDefault() {
        return PopupThemeDefaultHeld();
    }
    /// Custom dictionary kinds by title ("word", "grammar", "kanji", "name") for popup tabs
    /// (PopupModel::KindOf), stored as a JSON object in reader_dictionary_kinds.
    [[nodiscard]] QHash<QString, QString> DictionaryKinds() const;
    /// Overrides the kind for a dictionary title; an empty or unknown value clears the override
    /// and restores automatic detection from the title.
    void SetDictionaryKind(const QString& title, const QString& kind);
    /// How many of a word's dictionaries the popup opens at first, the rest folded to a line
    /// each: -1 by itself (the first two of more than three), 0 all of them, 1 to 9.
    [[nodiscard]] int PopupFold() const;
    /// A word's frequency: "auto" (one rank from the lists that rank it, the lists a click away)
    /// or "lists" (every list).
    [[nodiscard]] QString PopupFrequency() const;
    /// Whose meaning is kept back until asked: "off", "anki" (words in Anki) or "seen" (looked
    /// up before).
    [[nodiscard]] QString PopupRecall() const;
    /// The speaker by a word in the popup: "button", "auto" (said as the popup opens) or "off".
    [[nodiscard]] QString PopupAudio() const;
    /// Where a word's recording is asked for, a line each (WordAudio::SourcesOf); empty: JapanesePod101.
    [[nodiscard]] QString WordAudioSources() const;
    /// Words the user ignores: off the list of words looked up often, and not unknown in lookup
    /// mode. Each as IgnoredWord has it, the one ignored last at the end.
    [[nodiscard]] QStringList IgnoredWords() const;
    void SetIgnored(const QString& expression, const QString& reading, bool ignored);
    [[nodiscard]] static QString IgnoredWord(const QString& expression, const QString& reading);
    /// A collection of word recordings on this computer, asked before every other source: the
    /// Local Audio Server add-on's entries.db or android.db (WordAudio::LocalCount). Empty: none.
    [[nodiscard]] QString WordAudioLocal() const;
    /// Text replacements made before a lookup, a line a rule (scan_text.h).
    [[nodiscard]] QString ScanReplacements() const;
    /// Dictionaries always open ("open") or always folded ("folded") in the popup, by title. A
    /// JSON object in reader_dictionary_folds; the same on Android.
    [[nodiscard]] QJsonObject DictionaryFolds() const;
    /// Sets that for the dictionary of that title, or with any other word takes the choice back.
    void SetDictionaryFold(const QString& title, const QString& fold);
    /// Custom display names (reader_dictionary_names) and per-dictionary CSS
    /// (reader_dictionary_css) keyed by dictionary title; matches Android.
    [[nodiscard]] QJsonObject DictionaryNames() const;
    [[nodiscard]] QJsonObject DictionaryCss() const;
    /// Sets a custom display name or CSS for a dictionary; passing an empty string clears it.
    void SetDictionaryName(const QString& title, const QString& name);
    void SetDictionaryCss(const QString& title, const QString& css);
    /// Per-dictionary Anki card categories keyed by title: "monolingual", "bilingual" (for
    /// {monolingual-definition} and {bilingual-definition}), "exclude" (omit from cards), or
    /// "none". Unlisted dictionaries fall back to title detection (CardBuilder::CategoryOf).
    /// Stored as a JSON object in reader_dictionary_categories; matches Android.
    [[nodiscard]] QHash<QString, QString> DictionaryCategories() const;
    /// Sets the Anki card category for a dictionary title; an empty or unknown value clears the
    /// override and restores automatic detection from the title.
    void SetDictionaryCategory(const QString& title, const QString& category);
    /// Migrates title-keyed dictionary settings (name, CSS, fold, kind, category) from `from`
    /// to `to` where `to` has no value, and syncs settings.
    void CarryDictionarySettings(const QString& from, const QString& to);
    [[nodiscard]] static QString& PopupThemeDefaultHeld() {
        static QString theme{QStringLiteral("console")};
        return theme;
    }
    /// The looks the page has besides the console's own colours, in the order they are offered.
    /// (Here in the header: Furoshiki's page lists them without the reader's library.)
    [[nodiscard]] static const QStringList& PopupThemes() {
        static const QStringList themes{
            QStringLiteral("furoshiki"),     QStringLiteral("yomitan-dark"),   QStringLiteral("paper"),
            QStringLiteral("paper-dark"),    QStringLiteral("solarized-dark"), QStringLiteral("solarized-light"),
            QStringLiteral("glass"),         QStringLiteral("dense"),          QStringLiteral("kuro"),
            QStringLiteral("shoin"),         QStringLiteral("ookii"),          QStringLiteral("kumihan"),
            QStringLiteral("kon"),
        };
        return themes;
    }
    /// How solid the popup's ground is, 20 to 100 %; 0: as its look has it.
    [[nodiscard]] int PopupOpacity() const;
    /// The popup's corners, 0 to 28 px; -1: as its look has them.
    [[nodiscard]] int PopupRadius() const;
    /// How many senses of a word are shown before "more" (1 to 9); 0: all of them.
    [[nodiscard]] int PopupCompact() const;
    /// Whether the senses' part-of-speech tags (n, v1, vt...) are left out.
    [[nodiscard]] bool PopupHideTags() const;
    /// A name's picture on its card: "small", "large" or "off".
    [[nodiscard]] QString PopupPortrait() const;
    /// How a word's definitions are laid out: "full" (as its dictionary set them, with its own
    /// styles and pictures, as Yomitan does) or "compact" (each sense's glosses on a line).
    [[nodiscard]] QString PopupGlossary() const;
    /// How pitch accent is shown: "over" (a line over the reading, the default), "graph", "text"
    /// (the reading with the fall marked), "number",
    /// "all" or "off".
    [[nodiscard]] QString PopupPitch() const;
    /// The widest the popup may be, in px at 100 % text size (280 to 1000); 0: the default (480).
    [[nodiscard]] int PopupWidth() const;
    /// Those as the page takes them (Reader.show's "look"; shared/popup/README.md), with "width".
    [[nodiscard]] QJsonObject PopupLook() const;
    /// Looking a word up by resting the mouse pointer on it: "off", "shift" (while Shift is
    /// held) or "always".
    [[nodiscard]] QString HoverLookup() const;
    /// Dwell time for the controller pointer only. Mouse hover, taps and lookup mode are independent.
    [[nodiscard]] int PointerHoverDelayMs() const;

    // ---- Cursor ----
    /// The emulated button (a NativeButton number) that, held, lets the sticks steer a cursor
    /// over the game's picture. -1 for none.
    [[nodiscard]] int CursorButton() const;
    /// The controller button that opens the Quick menu over the game; -1 for none (the
    /// console's choice at first: reader/core/console.h).
    [[nodiscard]] int MenuButton() const;
    /// The controller button that pauses and resumes the statistics; -1 for none.
    [[nodiscard]] int StatsButton() const;
    /// What back button `button` does (the four grips of a Steam Controller are 1 to 4, its
    /// "..." button is 5): the name of one of the reader's actions, or nothing. Out of the
    /// box: pause the game, pause the statistics, a card of the sentence, the backlog, the
    /// reader's menu.
    [[nodiscard]] QString BackButtonAction(int button) const;
    [[nodiscard]] static QString DefaultBackButtonAction(int button);
    /// The cursor's button switches it on and off with a press each, instead of being held.
    [[nodiscard]] bool CursorToggle() const;
    /// What starts and stops reading with the controller's d-pad (a host that has it): "select",
    /// "l3", "r3", two buttons together ("select+a", "l3+r3", "lb+rb"), or "always" (whenever a
    /// line is on screen and no choice is up).
    [[nodiscard]] QString ReadStart() const;
    /// Whose button marks the popup and the hints have over a game: "console", or "controller", which
    /// is so until one is chosen (shared/controllers/game_marks.h).
    [[nodiscard]] QString PadMarks() const;
    /// The state mark ("LOOKUP MODE") and the hint bar over the game while reading that way.
    [[nodiscard]] bool ReadMark() const;
    [[nodiscard]] bool ReadHints() const;
    /// A small controller drawn under the mark in Lookup mode, its pressed buttons lit (off by
    /// default; a row of development builds only).
    [[nodiscard]] bool ReadInputShown() const;
    /// The shoulder buttons pass over a word whose frequency rank is this or lower (1 is the
    /// most common word); 0: no word is passed over for being common.
    [[nodiscard]] int ReadSkipRank() const;
    /// The d-pad passes over a word whose frequency rank is this or lower, whether it is in Anki
    /// or not (WordWalk::Common); 250 by default, 0: no word is passed over.
    [[nodiscard]] int ReadStepSkipRank() const;
    /// Lookup mode's Next new word stops on a word whose cards have been reviewed fewer times
    /// than this, as on a word not in Anki (WordWalk::New); 0 for off.
    [[nodiscard]] int ReadMinReviews() const;
    /// How fast the cursor moves, in percent.
    [[nodiscard]] int CursorSpeed() const;
    /// On a character of the game's text the cursor is a frame around that character.
    [[nodiscard]] bool CursorFrame() const;
    /// With a new line the cursor is put just before its first character.
    [[nodiscard]] bool CursorHome() const;

    // ---- Statistics ----
    [[nodiscard]] bool StatsPaused() const;
    void SetStatsPaused(bool paused);
    [[nodiscard]] qint64 IdleTimeoutMs() const;
    /// Show the running session's characters, speed and time in a corner of the game.
    [[nodiscard]] bool SessionHud() const;
    /// The popup look the session line is drawn in: "popup" (the default: the popup's own look
    /// as PopupTheme() has it), "console" or one of PopupThemes().
    [[nodiscard]] QString StatsStyle() const;
    /// What the corner stats overlay counts: "session" (current session) or "day" (today, 4am rollover).
    [[nodiscard]] QString StatsScope() const;
    /// Show daily goal progress on the corner stats overlay when a daily goal is set.
    [[nodiscard]] bool StatsGoal() const;
    /// Text size of the corner stats overlay as a percentage (60 to 200, default 100).
    [[nodiscard]] int StatsScale() const;
    /// Discord Rich Presence (DiscordPresence): disabled by default, and inactive unless a
    /// Discord application ID is configured.
    [[nodiscard]] bool DiscordEnabled() const;
    [[nodiscard]] QString DiscordApplicationId() const;

    // ---- Text output ----
    [[nodiscard]] bool TextHookEnabled() const;
    [[nodiscard]] int TextHookPort() const;
    [[nodiscard]] bool TextHookLan() const;
    [[nodiscard]] QString TextHookFormat() const;
    [[nodiscard]] bool TextHookSpeaker() const;
    [[nodiscard]] bool ClipboardAuto() const;

    // ---- Mining ----
    /**
     * What a card does with its line's audio. That audio is everything the game played while
     * the line was up, so a game without voices still has some: music and effects.
     */
    enum class CardAudio {
        Always,
        Ask, ///< Prompt for each card, with an option to preview the clip first.
        Never
    };
    [[nodiscard]] static QString CardAudioValue(CardAudio choice);
    [[nodiscard]] static std::optional<CardAudio> CardAudioOfValue(const QString& value);
    /// The general choice, for every game that has none of its own.
    [[nodiscard]] CardAudio CardAudioGeneral() const;
    /// The choice made for the game `game_key` alone, or nothing while it follows the
    /// general one.
    [[nodiscard]] std::optional<CardAudio> CardAudioOf(const QString& game_key) const;
    /// Sets the choice for the game; nothing makes it follow the general one again.
    void SetCardAudioOf(const QString& game_key, std::optional<CardAudio> choice);
    /// Resolves the line audio setting for `game_key`: per-game override first, then the game
    /// profile default (`profile_default`, e.g. Never for unvoiced games), then the global default.
    [[nodiscard]] CardAudio CardAudioFor(const QString& game_key,
                                         std::optional<CardAudio> profile_default = {}) const;

    [[nodiscard]] bool CaptureAudio() const;
    [[nodiscard]] int AudioHistorySeconds() const {
        return 90;
    }
    [[nodiscard]] int AudioClipMaxSeconds() const;
    [[nodiscard]] int AudioLeadMs() const;
    /// Whether a card's clip is cut to what is said in it (PcmTools::TrimToVoice).
    [[nodiscard]] bool AudioVoiceTrim() const;
    /// How many of the lines before a card's line its {context} holds (0 to 5).
    [[nodiscard]] int CardContextLines() const;
    /// Explaining a line (explain.h): the Claude Code program and the model asked.
    [[nodiscard]] QString ExplainCommand() const;
    [[nodiscard]] QString ExplainModel() const;
    [[nodiscard]] int ScreenshotCacheLines() const;
    [[nodiscard]] int ScreenshotMaxWidth() const;
    /// A card picture's file type: "jpeg" or "webp".
    [[nodiscard]] QString PictureFormat() const;
    /// What is cut off a card picture: "bars" (only black bars) or a ratio such as "16:9", whose
    /// middle is kept after the bars are cut.
    [[nodiscard]] QString PictureCrop() const;

    // ---- Anki ----
    /// "none" or "ankiconnect".
    [[nodiscard]] QString AnkiTransport() const;
    [[nodiscard]] QString AnkiDeck() const;
    [[nodiscard]] QString AnkiModel() const;
    [[nodiscard]] QString AnkiFieldMap() const;
    [[nodiscard]] QString AnkiTags() const;
    /// The fields' styles as a map like the templates' (Anki::FieldStyle), or empty: none set.
    [[nodiscard]] QString AnkiFieldStyles() const;
    /// Default tags added to new cards before custom tags are configured: the app key
    /// ("ppsspp-reader"), or a custom default for multi-console apps (e.g. "furoshiki").
    static QString& AnkiTagsDefault();
    [[nodiscard]] QString AnkiConnectUrl() const;
    [[nodiscard]] QString AnkiConnectKey() const;
    [[nodiscard]] bool AnkiAllowDuplicates() const;
    /// A word counts as known when any deck has it, not only the one cards go to.
    [[nodiscard]] bool AnkiDuplicatesAnywhere() const;
    /// A card asked for a word Anki has already brings that note up to date (the line, its
    /// picture and audio), where duplicates are not allowed.
    [[nodiscard]] bool AnkiUpdateExisting() const;
    /// A state is kept with a card whose field has {scene}, and the card links to it. Furoshiki on the desktop alone.
    [[nodiscard]] bool AnkiScenes() const;
    /// A state is kept at each choice, to go back to it from the backlog's Choices. Furoshiki on the desktop alone.
    [[nodiscard]] bool ChoiceStates() const;
    /// The voices of a session saved as one recording when its game ends.
    [[nodiscard]] bool SessionAudio() const;
    /// The colours of a reading log: "paper", "dark", or "ask" until one was chosen.
    [[nodiscard]] QString ScrollColours() const;
    /// The first field of note type `model`, which is what Anki tells notes apart by, or
    /// empty when it was not recorded for this note type.
    [[nodiscard]] QString AnkiKeyField(const QString& model) const;
    /// What KeyAnkiKeyField holds: the note type the field belongs to, and the field.
    [[nodiscard]] static QString KeyFieldValue(const QString& model, const QString& field);
    /// The field VN Library's media add-on wanted a web address in when a card went through
    /// it at `address`, or empty. Remembered so that the next card has it at once
    /// (SourceAddress in anki.h).
    [[nodiscard]] QString AnkiAddressField(const QString& address) const;
    /// What KeyAnkiAddressField holds: the AnkiConnect address it was learnt at, and the field.
    [[nodiscard]] static QString AddressFieldValue(const QString& address, const QString& field);

    // ---- Save sync ----
    /// Configured save sync mode.
    enum class SaveSyncMethod {
        Off,
        /// This computer keeps them: the app runs the service itself (SaveSync::Hub).
        Hub,
        /// Another computer does: an app with the choice above, or the standalone service.
        Client,
    };
    /// A setup from before there was a choice (only the switch) counts as Client.
    [[nodiscard]] SaveSyncMethod SaveSyncMode() const;
    [[nodiscard]] static QString SaveSyncModeText(SaveSyncMethod method);
    /// Saves are kept the same as those of the other devices (src/save_sync).
    [[nodiscard]] bool SaveSyncEnabled() const;
    /// The port this computer answers on when it keeps the saves.
    [[nodiscard]] int SaveSyncPort() const;
    /// True once the first-run save sync prompt has been shown.
    [[nodiscard]] bool SaveSyncAsked() const;
    /// The service's address, or several separated by commas.
    [[nodiscard]] QString SaveSyncServer() const;
    [[nodiscard]] QString SaveSyncCode() const;
    /// What this computer is called on the other devices; its own name until one is entered.
    [[nodiscard]] QString SaveSyncDevice() const;
    /// What tells this install's reading statistics from another's on the save sync service:
    /// sixteen hexadecimal digits, made up once.
    [[nodiscard]] QString StatsInstall();

    static const QString KeyAnkiAddressField;
    static const QString KeySaveSyncMode;
    static const QString KeySaveSyncPort;
    static const QString KeySaveSyncAsked;
    static const QString KeySaveSyncEnabled;
    static const QString KeySaveSyncServer;
    static const QString KeySaveSyncCode;
    static const QString KeySaveSyncDevice;
    static const QString KeyScreenText;
    static const QString KeyScreenTextOutline;
    static const QString KeyTouchPlay;
    static const QString KeyWordMark;
    static const QString KeyWordMarkColour;
    static const QString KeyBacklogFont;
    static const QString KeyCardCorner;
    /// Marks that the one-time migration to the top-right card corner has run so later changes persist.
    static const QString KeyCardCornerMoved;
    static const QString KeyPopupStaysOnce;
    static const QString KeyPopupScale;
    static const QString KeyPopupHeight;
    static const QString KeyPopupFit;
    static const QString KeyPopupAutoHide;
    static const QString KeyPopupHideOnExit;
    static const QString KeyPopupMarkUnknown;
    static const QString KeyPopupLookups;
    static const QString KeyPopupTheme;
    static const QString KeyDictionaryKinds;
    static const QString KeyDictionaryCategories;
    static const QString KeyPopupCss;
    static const QString KeyPopupOpacity;
    static const QString KeyPopupRadius;
    static const QString KeyPopupCompact;
    static const QString KeyPopupHideTags;
    static const QString KeyPopupPortrait;
    static const QString KeyPopupGlossary;
    static const QString KeyPopupPitch;
    static const QString KeyPopupFold;
    static const QString KeyPopupFrequency;
    static const QString KeyPopupRecall;
    static const QString KeyPopupAudio;
    static const QString KeyWordAudioSources;
    static const QString KeyIgnoredWords;
    static const QString KeyWordAudioLocal;
    static const QString KeyScanReplacements;
    static const QString KeyDictionaryNames;
    static const QString KeyDictionaryCss;
    static const QString KeyDictionaryFolds;
    static const QString KeyPopupWidth;
    static const QString KeyHoverLookup;
    static const QString KeyPointerHoverDelay;
    static const QString KeyCursorButton;
    static const QString KeyStatsButton;
    static const QString KeyMenuButton;
    /// The app's own dictionaries were taken over into the shared ones (ReaderSession).
    static const QString KeyDictionariesShared;
    /// What a controller's back button does: this, with the button's number (1 to 5) after it.
    static const QString KeyBackButton;
    static const QString KeyStatsInstall;
    static const QString KeyCursorToggle;
    static const QString KeyReadStart;
    static const QString KeyReadHints;
    static const QString KeyReadSkipRank;
    static const QString KeyReadStepSkipRank;
    static const QString KeyReadMinReviews;
    static const QString KeyPadMarks;
    static const QString KeyReadMark;
    static const QString KeyReadInputShown;
    static const QString KeyCursorSpeed;
    static const QString KeyCursorFrame;
    static const QString KeyCursorHome;
    static const QString KeyStatsPaused;
    static const QString KeyIdleSeconds;
    /// The reading clock's idle timeout: 30 s unless changed, 10 s to 5 min.
    static constexpr int IdleSecondsDefault = 30;
    static constexpr int IdleSecondsMin = 10;
    static const QString KeySessionHud;
    static const QString KeyStatsStyle;
    static const QString KeyStatsScope;
    static const QString KeyStatsGoal;
    static const QString KeyStatsScale;
    static const QString KeyDiscordEnabled;
    static const QString KeyDiscordApplicationId;
    static const QString KeyHookEnabled;
    static const QString KeyHookPort;
    static const QString KeyHookLan;
    static const QString KeyHookFormat;
    static const QString KeyHookSpeaker;
    static const QString KeyClipboardAuto;
    static const QString KeyCaptureAudio;
    static const QString KeyAudioMax;
    static const QString KeyAudioLead;
    static const QString KeyAudioVoiceTrim;
    static const QString KeyCardContextLines;
    static const QString KeyExplainCommand;
    static const QString KeyExplainModel;
    static const QString KeyScreenshotCache;
    static const QString KeyScreenshotWidth;
    static const QString KeyPictureFormat;
    static const QString KeyPictureCrop;
    static const QString KeyCardAudio;
    /// Followed by a game's key: that game's own choice.
    static const QString KeyCardAudioGame;
    static const QString KeyAnkiTransport;
    static const QString KeyAnkiDeck;
    static const QString KeyAnkiModel;
    static const QString KeyAnkiFields;
    static const QString KeyAnkiTags;
    static const QString KeyAnkiFieldStyles;
    static const QString KeyAnkiConnectUrl;
    static const QString KeyAnkiConnectKey;
    static const QString KeyAnkiDuplicates;
    static const QString KeyAnkiDuplicatesAnywhere;
    static const QString KeyAnkiUpdateExisting;
    static const QString KeyAnkiScenes;
    static const QString KeyChoiceStates;
    static const QString KeySessionAudio;
    static const QString KeyScrollColours;
    static const QString KeyAnkiKeyField;

private:
    [[nodiscard]] bool Bool(const QString& key, bool fallback) const;
    [[nodiscard]] int Int(const QString& key, int fallback, int low, int high) const;
    [[nodiscard]] QString String(const QString& key, const QString& fallback) const;

    Layered layered;
    LayeredWrite layered_write;
    std::function<void()> not_saved;
    std::unique_ptr<QSettings> settings;
    /// The settings every reader app shares; null when this app keeps all its own.
    std::unique_ptr<QSettings> shared;
    /// Where a setting is kept.
    [[nodiscard]] QSettings& For(const QString& key) const;
};

} // namespace ReaderApp
