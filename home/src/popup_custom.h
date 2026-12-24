// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The few things the popup's editor changes on a style: its font, and the colours of its
// background, its text and its highlight. They are kept in a design (popup_design.h) as
// custom.font, custom.ground, custom.text and custom.highlight. The choices and the stylesheet made
// from them are shared with Android (shared/popup_rules/popup_custom.h); this is their Qt form.

#include <functional>
#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QString>

namespace Home::PopupCustom {

inline const QString Font = QStringLiteral("custom.font");
inline const QString Ground = QStringLiteral("custom.ground");
inline const QString Text = QStringLiteral("custom.text");
inline const QString Highlight = QStringLiteral("custom.highlight");

struct Swatch {
    QString name;
    QColor colour;
};
[[nodiscard]] const QList<Swatch>& Grounds();
[[nodiscard]] const QList<Swatch>& Highlights();
/// The text colours that can be read on `ground`.
[[nodiscard]] QList<Swatch> TextsOn(const QColor& ground);
[[nodiscard]] const QList<Swatch>& Texts();

struct FontChoice {
    QString id, name;
    QString stack;        ///< As CSS takes it
};
[[nodiscard]] const QList<FontChoice>& FontChoices();

/// What a style itself has, from its stylesheet.
struct Own {
    QColor ground, text, accent;
    bool top{};     ///< It colours the line along the popup's top by itself
    bool corners{}; ///< Its background is lit from the four corners (--win-tl, -tr, -bl, -br)
};
[[nodiscard]] Own OwnOf(const QString& css);
/// A style's stylesheet, by its name. The program gives it at its start (LookupPopup::ThemeStyle).
std::function<QString(const QString& style)>& StyleSheet();

/// What the popup is drawn with, the changes in `values` made to a style.
struct Drawn {
    QColor ground, text, accent;
};
[[nodiscard]] Drawn DrawnWith(const QJsonObject& values, const Own& own);
/// The stylesheet of those changes; empty without any.
[[nodiscard]] QString Css(const QJsonObject& values, const Own& own);
/// Whether the text colour in `values`, if any, is one offered on their background.
[[nodiscard]] bool TextFits(const QJsonObject& values, const Own& own);
/// What the editor's rows offer, the style's own ("Default") first.
struct Offered {
    QList<Swatch> grounds, texts, highlights;
};
[[nodiscard]] Offered OfferedFor(const QJsonObject& values, const Own& own);
/// Whether any of the four is in `values`.
[[nodiscard]] bool Any(const QJsonObject& values);
/// Takes the four out of `values`.
void Clear(QJsonObject& values);

/// How far apart two colours are in brightness, 1 to 21 (WCAG's contrast ratio).
[[nodiscard]] double Contrast(const QColor& a, const QColor& b);

} // namespace Home::PopupCustom
