// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Visual dictionary popup customization without hand-written CSS. A design extends a base theme
// (popup.theme) with per-element property overrides (sizes, colors, toggles, choices) and custom
// ordering for entry blocks and header parts. At render time, the design is compiled into CSS and
// applied via Reader.setStyle("user") so it works identically across all desktop engines, themes,
// and Android without exposing raw CSS.
//
// Designs are stored as JSON in <program>/popup-styles/<name>.json:
//   { "format": 1, "kind": "reader-popup-design", "name": "yomitan-dark-mine", "base": "yomitan-dark",
//     "values": { "headword.size": 30, "glosses.colour": "#f2f2f2" },
//     "order": { "entry": ["head", "senses", "card", "forms", "buttons", "lookups"], "head": [...] },
//     "for": "all" }
// The popup.design setting selects the active design for a settings layer; a design targeting a
// different base theme is ignored until the matching theme is active.

#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace Home::PopupDesign {

struct Property {
    enum Kind { Size, Number, Colour, Toggle, Choice };
    QString key;     ///< "headword.size"
    QString label;   ///< "Size"
    Kind kind{Size};
    double low{}, high{}, step{1};
    QString unit;    ///< "px", "%", ""
    QList<QPair<QString, QString>> choices; ///< value, label
    double start{};  ///< Where a slider stands before it is moved: about what most looks have
};

struct Element {
    QString id;      ///< "headword"
    QString label;   ///< "Headword"
    QList<Property> properties;
};

/// Every element the popup has, and what a design can set of each. The popup's editor changes the
/// last one ("custom", popup_custom.h); the others are in designs made before 0.7.2 and in style
/// files, and are drawn as they are.
[[nodiscard]] const QList<Element>& Elements();
[[nodiscard]] const Property* PropertyOf(const QString& key);

struct Design {
    QString name;   ///< Its file's name
    QString base;   ///< The look it is made over
    QJsonObject values;
    QStringList entry_order, head_order; ///< Empty: as the page has them
    /// Whose own changes to the style they are: "all" (all consoles), a console's key or
    /// "<console>/<game>" for one the popup's editor keeps, empty for one with a name of its own.
    QString place;
    [[nodiscard]] bool Empty() const {
        return values.isEmpty() && entry_order.isEmpty() && head_order.isEmpty();
    }
};

/// The stylesheet the page draws a design with: every value, the orders; empty for an empty design.
[[nodiscard]] QString Css(const Design& design);

/// The designs of a folder, all, or those made over `base` only.
[[nodiscard]] QList<Design> InFolder(const QString& folder, const QString& base = {});
[[nodiscard]] std::optional<Design> Load(const QString& folder, const QString& name);
bool Save(const QString& folder, const Design& design);
bool Remove(const QString& folder, const QString& name);
/// A free name for a new design over `base`: "<base>-mine", then "<base>-mine-2"...
[[nodiscard]] QString FreeName(const QString& folder, const QString& base);
/// The name an imported design is kept by: `name` in the characters a file here can have, with -2,
/// -3 and so on after it where another design has that name. The name of a file that exists only
/// where that file is the same design and nobody's own changes to a style.
[[nodiscard]] QString ImportName(const QString& folder, const Design& design, const QString& name);
/// Whether a file is a design kept here, and no style file to share.
[[nodiscard]] bool IsDesignFile(const QString& file);
/// A design's name as the window says it: "Serif noir · custom".
[[nodiscard]] QString Shown(const QString& name, const QString& base);
/// A design from a style file's "design", or from its JSON form.
[[nodiscard]] Design FromJson(const QJsonObject& json);
[[nodiscard]] QJsonObject ToJson(const Design& design);
/// A value set within its property's bounds (a number), or as it was (the rest); null when it is no
/// value of that property.
[[nodiscard]] QJsonValue Clean(const Property& property, const QJsonValue& value);

} // namespace Home::PopupDesign
