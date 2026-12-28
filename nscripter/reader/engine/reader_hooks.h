// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// What the engine's own files call under READER_CORE. ReaderAccess is a friend of ONScripter.

#pragma once

#include <vector>

#include "reader_text.h"

class ONScripter;
class FontInfo;
class AnimationInfo;

/// The places of a string sprite's characters, from the picture's top left corner.
using ReaderGlyphs = std::vector<ReaderGlyph>;

struct ReaderAccess {
    /// A character was drawn: `text` in the script's encoding, at x, y of the picture that
    /// `cache` caches. `page` when the engine adds it to the page's text.
    static void Drawn(ONScripter& ons, const FontInfo& font, const char* text, int x, int y, bool page,
                      AnimationInfo* cache);
    static void Ruby(ONScripter& ons, const char* start, const char* end);
    static void Tag(const char* text, int size);
    static void PieceEnd(ONScripter& ons, bool last, bool skipped);

    static void Look(ONScripter& ons);
    static void SaveAll(ONScripter& ons);
    static void Free(ONScripter* ons);
    static struct SDL_Window* Window(ONScripter& ons);
};
