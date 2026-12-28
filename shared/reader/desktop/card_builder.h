// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <optional>
#include <utility>
#include <QHash>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include "reader/desktop/dictionary.h"
#include "reader/desktop/text_line.h"

namespace ReaderApp {

/// Everything a card can be made from. Only `line` is always present.
struct CardContext {
    TextLine line;
    QString game_title;
    /// The console the game is for, as its core names it ("PlayStation 2"), for {console}; empty
    /// where nobody said.
    QString console;
    /// The looked-up word, or nothing for a card of the sentence alone.
    std::optional<LookupResult> word;
    /// UTF-16 range of the word within the line's text: first and last index, or -1.
    int word_first{-1};
    int word_last{-1};
    /// Stored media file names, once the files are in Anki.
    QString screenshot_name;
    QString audio_name;
    /// The word as somebody says it (word_audio.h), once it is in Anki.
    QString word_audio_name;
    /// The game's page (SourceAddress::Of); empty when the game is not known.
    QString game_url;
    /// The address that opens the game at this line's scene, for {scene}; empty where none was kept.
    QString scene_url;
    /// The lines read just before this one, oldest first, for {context} and {previous-sentence}.
    QStringList before;
    /// The line in the reader's own language, when one was made (translate.h).
    QString translation;
    /// Configured dictionary kinds keyed by title (ReaderSettings::DictionaryKinds), used by
    /// {name-glossary}. Dictionaries not listed fall back to title detection (PopupModel::KindOf).
    QHash<QString, QString> dictionary_kinds;
    /// Configured card categories keyed by dictionary title (ReaderSettings::DictionaryCategories):
    /// "monolingual" and "bilingual" for {monolingual-definition} and {bilingual-definition},
    /// "exclude" to omit a dictionary from general card glossaries (still allowed via
    /// {single-glossary-...}), or "none" for uncategorized. Unlisted dictionaries fall back to
    /// title detection (CategoryOf).
    QHash<QString, QString> dictionary_categories;
    /// The titles of the dictionaries in use, for {single-glossary-NAME} and
    /// {single-frequency-NAME}; empty: those the word was found in.
    QStringList dictionary_titles;
};

/**
 * Fills note fields from templates such as "{expression}" or "{sentence}<br>{screenshot}".
 * A template may mix markers and ordinary text; an unknown marker is left as written so a
 * typo is visible on the card rather than silently empty.
 */
namespace CardBuilder {

/// Markers offered in the field mapping screen, with what they produce.
[[nodiscard]] QList<std::pair<QString, QString>> Markers();
/**
 * A dictionary's card category by its title when none is set: "bilingual", "monolingual" or empty
 * (reader/lookup/dictionary_titles.h).
 */
[[nodiscard]] QString CategoryOfTitle(const QString& title);
/// Returns the card category for `title`: the explicit override in `chosen` ("none" maps to empty),
/// otherwise the title-inferred category (empty for scoped names dictionaries).
[[nodiscard]] QString CategoryOf(const QString& title, const QHash<QString, QString>& chosen, bool scoped = false);
/**
 * The marker for one dictionary's definitions alone, named as Yomitan names it:
 * "single-glossary-" and the title in lower case, spaces and underscores as hyphens, everything
 * but letters, digits and hyphens left out ("JMdict (English)" → "single-glossary-jmdict-english").
 * With "-brief" after it the definitions have no tags or dictionary name before them, with
 * "-no-dictionary" the tags alone.
 */
[[nodiscard]] QString SingleGlossaryMarker(const QString& dictionary);
/// Those markers for `dictionaries` (titles), with what they produce, for the mapping screen.
[[nodiscard]] QList<std::pair<QString, QString>> SingleGlossaryMarkers(const QStringList& dictionaries);
/**
 * The name of a pitch pattern, as Yomitan names it: `position` is the mora after which the pitch
 * drops (0: it does not). "heiban" for 0; for a verb or an i-adjective any drop is "kifuku"; else
 * "atamadaka" (after the first mora), "odaka" (after the last) or "nakadaka" (between).
 */
[[nodiscard]] QString PitchCategory(const QString& reading, int position, bool verb_or_adjective);
/// The marker for one frequency list's figure alone ("single-frequency-jpdb"), named as SingleGlossaryMarker.
[[nodiscard]] QString SingleFrequencyMarker(const QString& dictionary);
/// How many morae `reading` has: every kana but a small one after another.
[[nodiscard]] int MoraCount(const QString& reading);
/**
 * A pitch pattern as a small picture (SVG): a dot a mora, high or low, joined by a line, and a
 * hollow dot for what follows the word. Drawn in the text's own colour (currentColor), a line and
 * a half tall, so it suits a light card and a dark one. Empty for a reading with no kana or a
 * position that is none. The same picture on Android (CardBuilder.pitchGraph).
 */
[[nodiscard]] QString PitchGraph(const QString& reading, int position);
/// Puts `marker` ("{scene}") in one field: after what the field already has, on a line of its own, and out
/// of every other field. An empty `field` only takes it out.
void PlaceMarker(QMap<QString, QString>& templates, const QString& marker, const QString& field);
/// The first of `fields` whose template has `marker`, or empty.
[[nodiscard]] QString FieldWith(const QMap<QString, QString>& templates, const QStringList& fields, const QString& marker);
/// Markers used anywhere in `templates`.
[[nodiscard]] QSet<QString> MarkersIn(const QStringList& templates);
[[nodiscard]] bool NeedsScreenshot(const QStringList& templates);
[[nodiscard]] bool NeedsAudio(const QStringList& templates);
[[nodiscard]] bool NeedsWordAudio(const QStringList& templates);
/// `mapping` with {word-audio} in the fields that are for the word's sound and have nothing in
/// them: a mapping made before that marker existed left them empty.
[[nodiscard]] QMap<QString, QString> OfferWordAudio(const QMap<QString, QString>& mapping);
/// `mapping` with {word-audio} in place of {audio} in the fields for the word's sound (ExpressionAudio,
/// WordAudio...) that hold {audio} alone, as Yomitan's guides set them up: there {audio} is the word.
[[nodiscard]] QMap<QString, QString> YomitanWordAudio(const QMap<QString, QString>& mapping);

/**
 * Expands configured card tags, substituting {source}, {console}, and {speaker} with values from
 * `context` (replacing whitespace with "_" for Anki tag compatibility). Tags whose marker expands
 * to empty are omitted, and duplicates are removed.
 */
[[nodiscard]] QStringList Tags(const QStringList& tags, const CardContext& context);

/// Renders field values from `templates` (field name to template string) using `context`. `styles`
/// has the style of each field that has one (Anki::FieldStyle).
[[nodiscard]] QMap<QString, QString> Build(const QMap<QString, QString>& templates, const CardContext& context,
                                           const QMap<QString, QString>& styles = {});

/**
 * `word` with the entries chosen in the popup (their numbers in word.entries) first. The markers of
 * one definition ({glossary-first}, the category ones) then give those alone, and {glossary} begins
 * with them, a dictionary kept off cards included.
 */
[[nodiscard]] LookupResult Pick(LookupResult word, const QList<int>& chosen);

/// How {screenshot} is written for the picture stored in Anki as `name`, and how {audio} and
/// {word-audio} are written for a sound.
[[nodiscard]] QString PictureTag(const QString& name);
[[nodiscard]] QString SoundTag(const QString& name);

/**
 * The name of the word's recording that a note already plays, or nothing: the first sound named
 * as this app names a pronunciation (WordAudio::FileName) in a field of `existing` (field name to
 * what the note holds) whose template has {word-audio}.
 */
[[nodiscard]] QString KeptWordAudio(const QMap<QString, QString>& templates,
                                    const QMap<QString, QString>& existing);

/**
 * Of `built` (what Build made), the fields to write when updating an existing note: never
 * `key_field`, never blank values, and never a field whose template contains only {word-audio},
 * so that a pronunciation the note already plays there is not replaced. A field that mixes
 * {word-audio} with other markers, such as "{audio}{word-audio}", is written with the
 * pronunciation; without one (`has_word_audio` false) only when the note holds no sound in it
 * other than line clips of this app: any other sound may be the pronunciation, which the new
 * value would not have.
 */
[[nodiscard]] QMap<QString, QString> Updatable(const QMap<QString, QString>& templates,
                                               const QMap<QString, QString>& built, const QString& key_field,
                                               bool has_word_audio, const QMap<QString, QString>& existing);

/// Build and Updatable in one: the fields to write when updating a note that holds `existing`.
/// Without a pronunciation in `context`, the one the note already plays is kept in its field.
[[nodiscard]] QMap<QString, QString> UpdateFields(const QMap<QString, QString>& templates,
                                                  const CardContext& context, const QString& key_field,
                                                  const QMap<QString, QString>& existing = {});

/// Parses a stored mapping: a JSON object of field name to template.
[[nodiscard]] QMap<QString, QString> ParseMapping(const QString& json);
[[nodiscard]] QString MappingToJson(const QMap<QString, QString>& mapping);
/**
 * Suggests initial field templates for a note type by matching common field names from popular
 * Japanese mining note types. Unmatched fields are left empty for manual configuration.
 */
[[nodiscard]] QMap<QString, QString> SuggestMapping(const QStringList& fields);
/**
 * The name of a popular note type ("Lapis", "Kiku", "Senren", "JPMN") whose fields `fields` are,
 * told by fields only it has, or empty. For such a note type SuggestMapping gives the whole
 * template its guide sets up, in this app's markers.
 */
[[nodiscard]] QString KnownNoteType(const QStringList& fields);

/**
 * Picks a default deck during initial setup: prefers a deck whose name contains "mining",
 * otherwise the first non-Default deck, otherwise the first available deck. Returns empty if
 * `decks` is empty.
 */
[[nodiscard]] QString ChooseDeck(const QStringList& decks);
/// A game's own deck as it is offered: named after the game, inside the deck cards usually go to.
[[nodiscard]] QString GameDeck(const QString& usual, const QString& title);
/// The deck a word is looked for in when a card goes to `deck`: the usual deck where that one is
/// inside it, so that a word mined in another game is still known.
[[nodiscard]] QString ScopeOf(const QString& deck, const QString& usual);
/**
 * Picks a default note type for the selected deck: prefers the most frequently used note type
 * (`notes_in_deck`), or in an empty deck the first note type with a recognized expression field
 * (`fields_of` via SuggestMapping). Returns empty if none match so one can be chosen manually.
 */
[[nodiscard]] QString ChooseNoteType(const QStringList& note_types, const std::function<qsizetype(const QString&)>& notes_in_deck,
                                     const std::function<QStringList(const QString&)>& fields_of);

} // namespace CardBuilder

} // namespace ReaderApp
