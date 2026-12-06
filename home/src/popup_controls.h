// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Structured popup appearance controls (text sizes, colors, border widths, fonts) stored as a
// managed block inside a custom CSS file so settings can be edited without hand-writing CSS:
//
//   /* furoshiki-controls {"headword":"30","background":"#ff2b2119"} */
//   ... generated rules with !important to override theme defaults ...
//   /* furoshiki-controls end */
//
// Any CSS outside the managed block is preserved; controls left at theme defaults emit no rules.

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace Home::PopupControls {

struct Control {
    enum Kind { Size, Colour, Font };
    QString key;
    QString label;
    QString group; ///< "Text", "Colours", "Box"
    Kind kind;
    int low = 0; ///< A size's range, in the popup's pixels at 100 %
    int high = 0;
};

/// Every control, in the order they are shown.
[[nodiscard]] const QList<Control>& Controls();
/// The font choices (Font): key and name.
[[nodiscard]] const QList<QPair<QString, QString>>& Fonts();

/// Key to value: a size as a number, a colour as #AARRGGBB, a font as its key.
using Values = QMap<QString, QString>;

/// The block for `values` (nothing when they are empty).
[[nodiscard]] QString Block(const Values& values);
/// What the block in `css` says, or nothing when it has none.
[[nodiscard]] Values Read(const QString& css);
/// `css` with its block made from `values`: replaced where it was, else added at the end;
/// taken out when `values` are empty.
[[nodiscard]] QString With(const QString& css, const Values& values);

} // namespace Home::PopupControls
