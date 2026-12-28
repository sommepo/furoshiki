// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// What Ponscripter's own files call under READER_CORE. PonsAccess is a friend of PonscripterLabel.

#pragma once

#include "reader_text.h"

class AnimationInfo;
class PonscripterLabel;
class Fontinfo;

struct PonsAccess {
    /// A character was drawn at x, y of the picture that `cache` caches, and the next one goes
    /// `advance` further. `page` when the engine adds it to the page's text.
    static void Drawn(PonscripterLabel& ons, Fontinfo& font, unsigned short code, float x, int y, float advance,
                      bool page, const AnimationInfo* cache);
    /// The picture of a string is drawn from here on; Forget when it is gone. The engine copies
    /// its AnimationInfo objects byte by byte, so what belongs to one is not kept in it.
    static void StringBegins(const AnimationInfo* picture);
    static void Forget(const AnimationInfo* picture);
    /// Whether the text being read is in the language that is shown.
    static bool Shown(const PonscripterLabel& ons);
    static void PageCleared(const PonscripterLabel& ons, int language);
    static void PageBreak(const PonscripterLabel& ons);
    static void PieceEnd(const PonscripterLabel& ons, bool last, bool skipped);

    /// Moves the pointer to the next button down (1) or up (-1): the engine's own way is turned off.
    static void Step(PonscripterLabel& ons, int way);
    static void Look(PonscripterLabel& ons);
    static void SaveAll(PonscripterLabel& ons);
    static void Free(PonscripterLabel* ons);
    static struct SDL_Window* Window(PonscripterLabel& ons);
    static void Size(PonscripterLabel& ons, uint32_t& width, uint32_t& height);
};
