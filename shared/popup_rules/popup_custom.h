// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The few things the popup's editor changes on a style: its font, and the colours of its
// background, its text and its highlight. The other colours a style has (its dim text, its lines,
// its boxes) are made from the chosen ones, so that every pair offered can be read. The desktop's
// window (home/src/popup_custom.h) and Android's page both take the choices and the stylesheet
// from here.

#include <string>
#include <string_view>
#include <vector>

namespace PopupCustom {

struct Colour {
    int red = -1, green = -1, blue = -1;

    [[nodiscard]] bool Valid() const {
        return red >= 0;
    }
    bool operator==(const Colour&) const = default;
    /// "#rrggbb"; empty for none.
    [[nodiscard]] std::string Hex() const;
    /// Of "#rrggbb" or "#aarrggbb" (the alpha is passed by); no colour for anything else.
    [[nodiscard]] static Colour Of(std::string_view text);
};

struct Swatch {
    std::string name;
    Colour colour;
};
[[nodiscard]] const std::vector<Swatch>& Grounds();
[[nodiscard]] const std::vector<Swatch>& Texts();
[[nodiscard]] const std::vector<Swatch>& Highlights();
/// The text colours that can be read on `ground`.
[[nodiscard]] std::vector<Swatch> TextsOn(const Colour& ground);

struct FontChoice {
    std::string id, name;
    std::string stack; ///< As CSS takes it
};
[[nodiscard]] const std::vector<FontChoice>& FontChoices();

/// What was changed on a style: a font's id, and colours; empty where the style's own stays.
struct Values {
    std::string font;
    Colour ground, text, highlight;
};

/// What a style itself has, from its stylesheet.
struct Own {
    Colour ground, text, accent;
    bool top{};     ///< It colours the line along the popup's top by itself
    bool corners{}; ///< Its background is lit from the four corners (--win-tl, -tr, -bl, -br)
};
[[nodiscard]] Own OwnOf(std::string_view css);

/// What the popup is drawn with, the changes in `values` made to a style.
struct Drawn {
    Colour ground, text, accent;
};
[[nodiscard]] Drawn DrawnWith(const Values& values, const Own& own);
/// The stylesheet of those changes; empty without any.
[[nodiscard]] std::string Css(const Values& values, const Own& own);
/// Whether the text colour in `values`, if any, is one that is offered on their background. Where
/// it is not, after another background was chosen, it is taken out.
[[nodiscard]] bool TextFits(const Values& values, const Own& own);

/// What the editor's rows offer: the style's own first, as "Default" in the colour it comes to
/// with the other changes, then the swatches.
struct Offered {
    std::vector<Swatch> grounds, texts, highlights;
};
[[nodiscard]] Offered OfferedFor(const Values& values, const Own& own);
/// The same for Android's page, as JSON: {"css", "fonts": [{"id", "name"}], "grounds": [{"name",
/// "colour"}], "texts", "highlights"}, where a font or colour of "" is the style's own and
/// "shown" the colour that comes to.
[[nodiscard]] std::string OfferedJson(const Values& values, const Own& own);

/// How far apart two colours are in brightness, 1 to 21 (WCAG's contrast ratio).
[[nodiscard]] double Contrast(const Colour& a, const Colour& b);

} // namespace PopupCustom
