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
    /// The lines read just before this one, oldest first, for {context} and {previous-sentence}.
    QStringList before;
    /// The line in the reader's own language, when one was made (translate.h).
    QString translation;
    /// The kinds the user gave dictionaries, by title (ReaderSettings::DictionaryKinds), for
    /// {name-glossary}: without them a dictionary's title decides (PopupModel::KindOf).
    QHash<QString, QString> dictionary_kinds;
    /// What the user said each dictionary is on cards, by title
    /// (ReaderSettings::DictionaryCategories): "monolingual" and "bilingual" for
    /// {monolingual-definition} and {bilingual-definition}, "exclude" for a dictionary whose
    /// definitions go on no card (but for its own {single-glossary-...}), "none" for none.
    /// A dictionary that is not in it is what its title says (CategoryOf).
    QHash<QString, QString> dictionary_categories;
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
 * What a dictionary's title says it is on cards, where the user did not: "bilingual" (JMdict,
 * Jitendex, a title with JA-EN, 和英 or English), "monolingual" (a title with JA-JA, 国語, 大辞林,
 * 大辞泉, 広辞苑, 明鏡, 新明解, 辞苑, 実用日本語表現辞典), else nothing. Never "exclude", and nothing for a
 * grammar, names or kanji dictionary by its title (PopupModel::KindOfTitle). The same rule as
 * Android's DictionaryCategories.ofTitle.
 */
[[nodiscard]] QString CategoryOfTitle(const QString& title);
/// The category of the dictionary of that title: the user's (`chosen`, "none" is nothing), else its title's (none for a scoped names dictionary).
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
/// Markers used anywhere in `templates`.
[[nodiscard]] QSet<QString> MarkersIn(const QStringList& templates);
[[nodiscard]] bool NeedsScreenshot(const QStringList& templates);
[[nodiscard]] bool NeedsAudio(const QStringList& templates);
[[nodiscard]] bool NeedsWordAudio(const QStringList& templates);
/// `mapping` with {word-audio} in the fields that are for the word's sound and have nothing in
/// them: a mapping made before that marker existed left them empty.
[[nodiscard]] QMap<QString, QString> OfferWordAudio(const QMap<QString, QString>& mapping);

/// Field values for `templates` (field name to template).
/**
 * A card's tags from the setup's (its words, as the user wrote them with spaces between): a word
 * may hold {source} (the game's title), {console} or {speaker}, which this card's own stand in
 * for, with "_" where they have a space (an Anki tag has none). A word whose marker has nothing
 * for this card is left out, and no tag is said twice.
 */
[[nodiscard]] QStringList Tags(const QStringList& tags, const CardContext& context);

[[nodiscard]] QMap<QString, QString> Build(const QMap<QString, QString>& templates,
                                           const CardContext& context);

/// Fields to write when updating an existing note: never `key_field`, never blank values, and
/// never fields whose template contains only `{word-audio}` when word audio was not fetched.
/// Combined fields such as `{audio}{word-audio}` stay whenever they render non-empty.
[[nodiscard]] QMap<QString, QString> UpdateFields(const QMap<QString, QString>& templates,
                                                  const CardContext& context,
                                                  const QString& key_field);

/// Parses a stored mapping: a JSON object of field name to template.
[[nodiscard]] QMap<QString, QString> ParseMapping(const QString& json);
[[nodiscard]] QString MappingToJson(const QMap<QString, QString>& mapping);
/**
 * A first guess at templates for a note type, from common field names used by popular
 * Japanese mining note types. Fields that match nothing stay empty for the user to fill in.
 */
[[nodiscard]] QMap<QString, QString> SuggestMapping(const QStringList& fields);

/**
 * A first setup's deck, where the user has chosen none: one named for mining, else the first that
 * is not Anki's own Default, else the first there is. Empty with no decks.
 */
[[nodiscard]] QString ChooseDeck(const QStringList& decks);
/**
 * And its note type: the one most notes of that deck are (`notes_in_deck` counts a note type's),
 * else, in a deck with no notes, the first whose field names say where the word goes (`fields_of`,
 * by SuggestMapping). Empty when none does: the user chooses.
 */
[[nodiscard]] QString ChooseNoteType(const QStringList& note_types, const std::function<qsizetype(const QString&)>& notes_in_deck,
                                     const std::function<QStringList(const QString&)>& fields_of);

} // namespace CardBuilder

} // namespace ReaderApp
