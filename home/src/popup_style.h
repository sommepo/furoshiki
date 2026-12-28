// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The dictionary popup's look in the program's layers (play_settings.h): its theme, the design over
// it (popup_design.h), whether words not in Anki are marked, how often a word was looked up, set
// for all consoles, one console or one game on the CONSOLES page like any other setting
// (popup.theme, popup.design, popup.mark_unknown, popup.lookups). The reader asks for them through
// ReaderSettings::SetLayered and takes its own settings (reader.ini) where no layer has one.
//
// Designs are stored as <program>/popup-styles/<name>.json and exposed as choices for popup.design
// (legacy standalone CSS files are no longer applied). A complete popup style can be exported or
// imported as a single JSON file shared with Android, with "css" containing the compiled design:
//   { "format": 1, "kind": "reader-popup-style", "theme": "yomitan-dark", "design": { ... },
//     "markUnknown": true, "lookups": "where", "css": "...",
//     "look": { "opacity": 85, "radius": -1, "compact": 2, "hideTags": false, "portrait": "small" } }

#include <functional>
#include <optional>
#include <QJsonObject>
#include <QList>
#include <QString>
#include "play_settings.h"

namespace Home::PopupStyle {

/// The look's own settings as the page takes them (Reader.show's "look"), from what `value`
/// says for each of the reader's keys (reader_popup_opacity, _radius, _compact, _hide_tags,
/// _portrait).
[[nodiscard]] QJsonObject LookOf(const std::function<QString(const QString&)>& value);

/// The popup's page with its sample word, drawn somewhere else than over a game (the Popup page's
/// preview, the controller's setup): what the page is given.
struct Drawn {
    QString theme;     ///< A style of ReaderUi::LookupPopup::ThemeStyle
    QString css;       ///< The changes made to it
    QJsonObject model; ///< Reader.show's
};
/// How tall the popup is over a game in a window `window` pixels high, from what its page says of
/// its size: as tall as its entry (`fit_entry`), or the height set, in percent of the window's
/// (ReaderSettings::PopupFitEntry, PopupHeightPercent).
[[nodiscard]] int TallOf(const QJsonObject& size, int window, bool fit_entry, int percent);

/// Moves every layer's look that the app no longer has to the closest one
/// (ReaderSettings::CurrentPopupTheme). How many layers were moved. Not saved: the caller saves.
int CarryOver(PlaySettings& play);

/// Returns the popup-styles directory (<program>/popup-styles), creating it if needed.
[[nodiscard]] QString Folder(const QString& program_folder);
/// The popup's settings as the CONSOLES page shows them, popup.design with a choice for each
/// design in `folder` ("none" first).
[[nodiscard]] QList<PlaySetting> Settings(const QString& folder);
/// The layer the popup's settings are changed in while `console` and `game` play (both empty:
/// nothing plays): the game's own where it has any of them, else its console's where that has
/// any, else all consoles'. The Popup page and the Popup editor both start there, so that they
/// show and change the same values.
struct Layer {
    QString console;
    QString game;
};
[[nodiscard]] Layer PageLayer(const PlaySettings& play, const QString& folder, const QString& console, const QString& game);
/// What applies from that layer down: its own value of `key`, else the next layer's, else empty.
[[nodiscard]] QString Resolved(const PlaySettings& play, const QString& key, const Layer& layer);
/// Whether that layer has any of the popup's settings of its own, and takes them all out of it,
/// with the changes to the styles that were made for it. Not saved: the caller saves.
[[nodiscard]] bool HasOwn(const PlaySettings& play, const QString& folder, const Layer& layer);
void ClearOwn(PlaySettings& play, const QString& folder, const Layer& layer);

// ---- A style and the changes made to it (popup_custom.h), as the Popup page and its editor have them ----

/// One of the styles to choose from on a layer: a style as that layer has it, with its own
/// changes, or a design with a name of its own over a style.
struct Choice {
    QString theme;  ///< popup.theme's value
    QString design; ///< popup.design's value; empty: the style as it is
    QString name;   ///< "Kon", "Kon · custom"
};
struct Choices {
    QList<Choice> all;
    int now{}; ///< The one in use on that layer
};
[[nodiscard]] Choices ChoicesOn(const PlaySettings& play, const QString& folder, const Layer& layer);
void Choose(PlaySettings& play, const Choice& choice, const Layer& layer);
/// The style in use on a layer, as ReaderSettings::ResolvePopupTheme has it, and its changes.
struct InUse {
    QString style;
    QJsonObject values; ///< The design's values, empty without one
};
[[nodiscard]] InUse InUseOn(const PlaySettings& play, const QString& folder, const Layer& layer);
/// Changes one of popup_custom.h's four on that layer (an empty `value`: the style's own again):
/// in the layer's own changes to the style, made now from what applied there where it has none.
/// A chosen text colour that cannot be read on a new background goes. False when the design could
/// not be written. The settings are not saved: the caller saves.
bool SetCustom(PlaySettings& play, const QString& folder, const Layer& layer, const QString& key, const QString& value);
/// Takes all four back on that layer.
bool ResetCustom(PlaySettings& play, const QString& folder, const Layer& layer);

/// What a layer says for one of the reader's popup settings (reader_popup_theme and so on) on
/// `console` and `game`, or nothing where no layer has it. reader_popup_css is the stylesheet of
/// the design in use there over its own look, else empty (never the reader's own).
[[nodiscard]] std::optional<QString> Layered(const PlaySettings& play, const QString& folder,
                                             const QString& reader_key, const QString& console,
                                             const QString& game);
/// A popup style as one file's content, from what applies on that layer: `fallback` gives the
/// reader's own value of a reader key where no layer has one.
[[nodiscard]] QJsonObject Export(const PlaySettings& play, const QString& folder,
                                 const QString& console, const QString& game,
                                 const std::function<QString(const QString&)>& fallback);
/// Takes a popup style into that layer (all consoles: console empty), its design into a file of
/// the folder named after `name`. Returns what went wrong, or nothing.
[[nodiscard]] QString Import(const QJsonObject& style, PlaySettings& play, const QString& folder,
                             const QString& name, const QString& console, const QString& game);

} // namespace Home::PopupStyle
