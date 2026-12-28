// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ONScripter.h"
#include "sjis2utf16.h"

#include <algorithm>
#include <stdexcept>

#include "Utils.h"
#include "reader_engine.h"
#include "reader_film.h"
#include "reader_files.h"
#include "reader_game.h"
#include "reader_hooks.h"

// What the engine's program (onscripter_main.cpp, which is left out) defines.
Coding2UTF16* coding2utf16 = nullptr;
std::string g_stdoutpath;
std::string g_stderrpath;
// The game that runs, for the effects that were written against the program's global object.
ONScripter* reader_ons = nullptr;

namespace {

bool g_ready = false; ///< ONScripter::init is done
std::vector<unsigned char> g_font;
char g_font_name[] = "reader-font";

uint32_t CodeOf(const char* text) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(text);
    if (bytes[0] < 0x80) {
        return bytes[0];
    }
    if ((bytes[0] & 0xE0) == 0xA0 || (bytes[0] & 0xE0) == 0xC0) { // half-width katakana
        return bytes[0] - 0xA0u + 0xFF60u;
    }
    // The engine's table names what it draws. It draws the dash as a box line, so that two of them
    // join, and has no entry for the signs that code page 932 has twice.
    const auto code = static_cast<uint16_t>(bytes[0] << 8 | bytes[1]);
    switch (code) {
    case 0x815C: return 0x2015; // ―
    case 0x8790: return 0x2252; // ≒
    case 0x8791: return 0x2261; // ≡
    case 0x8792: return 0x222B; // ∫
    case 0x8794: return 0x2211; // ∑
    case 0x8795: return 0x221A; // √
    case 0x8796: return 0x22A5; // ⊥
    case 0x8797: return 0x2220; // ∠
    case 0x879A: return 0x2235; // ∵
    case 0x879B: return 0x2229; // ∩
    case 0x879C: return 0x222A; // ∪
    default: return coding2utf16->conv2UTF16(code);
    }
}

std::string Utf8Of(const char* text, const char* end) {
    std::string out;
    while (text < end && *text != '\0') {
        const uint32_t code = CodeOf(text);
        const auto first = static_cast<unsigned char>(*text);
        text += first >= 0x80 && !((first & 0xE0) == 0xA0 || (first & 0xE0) == 0xC0) ? 2 : 1;
        if (code < 0x80) {
            out.push_back(static_cast<char>(code));
        } else {
            unsigned char bytes[4] = {};
            const int size = coding2utf16->convUTF16ToUTF8(bytes, static_cast<unsigned short>(code));
            out.append(reinterpret_cast<const char*>(bytes), size);
        }
    }
    return out;
}

bool IsJapanese(uint32_t code) {
    return (code >= 0x3041 && code <= 0x30FF) || (code >= 0x4E00 && code <= 0x9FFF) || code == 0x3005;
}

/// The game's own font when it has one, as copies made for other systems do, or the core's.
void ChooseFont() {
    g_font.clear();
    if (FILE* file = ReaderFopen("@g/default.ttf", "rb")) {
        unsigned char part[65536];
        while (const size_t size = fread(part, 1, sizeof part, file)) {
            g_font.insert(g_font.end(), part, part + size);
        }
        fclose(file);
    }
    const bool own = g_font.size() > 1024;
    FontInfo::readerForgetFonts();
    FontInfo::cache_font_file = g_font_name;
    FontInfo::font_cache = own ? g_font.data() : const_cast<unsigned char*>(reader_font_data);
    FontInfo::font_cache_size = static_cast<int>(own ? g_font.size() : reader_font_size);
}

} // namespace

void ReaderAccess::Drawn(ONScripter& ons, const FontInfo& font, const char* text, int x, int y, bool page, AnimationInfo* cache) {
    ReaderGlyph glyph;
    glyph.code = CodeOf(text);
    glyph.x = x;
    glyph.y = y;
    glyph.w = font.font_size_xy[0] * ons.screen_ratio1 / ons.screen_ratio2;
    glyph.h = font.font_size_xy[1] * ons.screen_ratio1 / ons.screen_ratio2;
    if (static_cast<unsigned char>(text[0]) < 0x80 || glyph.code >= 0xFF60) {
        glyph.w /= 2;
    }
    if (&font == &ons.ruby_font) {
        return; // its text is given whole (Ruby)
    }
    if (page || (ons.reader_backlog && cache == &ons.text_info)) {
        ReaderText::PageGlyph(glyph);
    } else if (cache != nullptr && cache->reader_glyphs != nullptr && x < cache->pos.w) {
        cache->reader_glyphs->push_back(glyph);
    }
}

void ReaderAccess::Ruby(ONScripter&, const char* start, const char* end) {
    ReaderText::RubyEnd(Utf8Of(start, end));
}

void ReaderAccess::Tag(const char* text, int size) {
    ReaderText::Tag(text != nullptr ? Utf8Of(text, text + size) : std::string{});
}

void ReaderAccess::PieceEnd(ONScripter&, bool last, bool skipped) {
    ReaderText::PieceEnd(last, skipped);
}

void ReaderAccess::Look(ONScripter& ons) {
    ReaderText::Shown shown;
    const bool menu = ons.system_menu_mode != ONScripter::SYSTEM_NULL;
    shown.page = !menu && (ons.display_mode & ONScripter::DISPLAY_MODE_TEXT) != 0 &&
                 (ons.refresh_shadow_text_mode & ONScripter::REFRESH_TEXT_MODE) != 0;
    shown.backlog = ons.system_menu_mode == ONScripter::SYSTEM_LOOKBACK;

    struct Line {
        ReaderGlyphs glyphs;
        bool under_pointer = false;
    };
    std::vector<Line> lines;
    const auto add = [&](const AnimationInfo& picture, bool under_pointer) {
        if (picture.reader_glyphs == nullptr || picture.trans_mode != AnimationInfo::TRANS_STRING) {
            return;
        }
        ReaderGlyphs glyphs = *picture.reader_glyphs;
        if (std::none_of(glyphs.begin(), glyphs.end(), [](const ReaderGlyph& glyph) { return IsJapanese(glyph.code); })) {
            return;
        }
        for (ReaderGlyph& glyph : glyphs) {
            glyph.x += picture.pos.x;
            glyph.y += picture.pos.y;
        }
        lines.push_back({std::move(glyphs), under_pointer});
    };
    if (!shown.backlog) {
        for (const ButtonLink* button = ons.root_button_link.next; button != nullptr; button = button->next) {
            if (button->button_type == ButtonLink::TMP_SPRITE_BUTTON && button->anim[0] != nullptr) {
                add(*button->anim[0], button->no == ons.current_over_button);
            }
        }
        // The engine's own choice: the script's select commands, and csel's in a page of its own.
        shown.choice = !menu && ons.root_select_link.next != nullptr && !lines.empty();
    }
    if (!menu && !shown.choice && !ons.all_sprite_hide_flag) {
        for (int i = 0; i < MAX_SPRITE_NUM; ++i) {
            const AnimationInfo& sprite = ons.sprite_info[i];
            if (sprite.visible && sprite.trans != 0 && sprite.reader_glyphs != nullptr) {
                const bool over = ons.current_button_link != nullptr && ons.current_over_button != -1 &&
                                  ons.current_button_link->button_type == ButtonLink::SPRITE_BUTTON &&
                                  ons.current_button_link->sprite_no == i;
                add(sprite, over);
            }
        }
    }
    std::stable_sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) {
        const ReaderGlyph &first = a.glyphs.front(), &second = b.glyphs.front();
        return first.y != second.y ? first.y < second.y : first.x < second.x;
    });
    for (Line& line : lines) {
        if (line.under_pointer) {
            shown.cursor = static_cast<int>(shown.lines.size());
        }
        shown.lines.push_back(std::move(line.glyphs));
    }
    ReaderText::SetShown(std::move(shown));
}

void ReaderAccess::SaveAll(ONScripter& ons) {
    ons.saveAll();
}

SDL_Window* ReaderAccess::Window(ONScripter& ons) {
    return ons.window;
}

/// ONScripter::quit frees these before its object is gone, whose destructor still draws in them.
void ReaderAccess::Free(ONScripter* ons) {
    SDL_Surface* surfaces[] = {ons->image_surface, ons->accumulation_surface, ons->backup_surface,
                               ons->effect_src_surface, ons->effect_dst_surface, ons->effect_tmp_surface};
    SDL_Texture* texture = ons->texture;
    SDL_Renderer* renderer = ons->renderer;
    SDL_Window* window = ons->window;
    ons->~ONScripter();
    std::free(ons);
    Mix_CloseAudio();
    for (SDL_Surface* surface : surfaces) {
        SDL_FreeSurface(surface);
    }
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
}

int ONScripter::playMPEG(const char* filename, bool click_flag, bool loop_flag) {
    const size_t length = script_h.cBR->getFileLength(filename);
    if (length == 0) {
        utils::printError("no film [%s]", filename);
        return 0;
    }
    ReaderFilm film;
    film.file.resize(length);
    script_h.cBR->getFile(filename, film.file.data());
    film.volume = static_cast<float>(music_volume) / 100.0f;
    film.sound = audio_open_flag;
    film.loops = loop_flag;
    film.click_ends = click_flag;
    if (!ReaderPlayFilm(renderer, std::move(film), [this](const SDL_Event& event) {
            if (event.type == SDL_KEYUP && event.key.keysym.sym == SDLK_LCTRL) {
                ctrl_pressed_status &= ~0x02;
            }
        })) {
        utils::printError("the film [%s] is not MPEG-1 and is skipped", filename);
    }
    return 0;
}

int ONScripter::playAVI(const char* filename, bool click_flag) {
    return playMPEG(filename, click_flag, false);
}

namespace {

void Load(uint32_t& width, uint32_t& height) {
    if (coding2utf16 == nullptr) {
        coding2utf16 = new SJIS2UTF16();
    }
    // The engine is a global object of its program and counts on its memory being zero.
    void* memory = std::calloc(1, sizeof(ONScripter));
    if (memory == nullptr) {
        throw std::bad_alloc();
    }
    g_ready = false;
    reader_ons = new (memory) ONScripter();
    reader_ons->setArchivePath(ReaderGameFolder);
    reader_ons->setSaveDir(ReaderSaveFolder);
    reader_ons->setWindowMode();
    reader_ons->setVsyncOff();
    reader_ons->setFontFile(g_font_name);
    ChooseFont();
    if (reader_ons->openScript() != 0) {
        throw std::runtime_error("the game's script could not be read");
    }
    if (reader_ons->init() != 0) {
        throw std::runtime_error("the engine could not start");
    }
    g_ready = true;
    width = static_cast<uint32_t>(reader_ons->getWidth());
    height = static_cast<uint32_t>(reader_ons->getHeight());
}

SDL_Window* Window() {
    return ReaderAccess::Window(*reader_ons);
}

void Run() {
    reader_ons->executeLabel();
}

void SaveAll() {
    if (reader_ons != nullptr && g_ready) {
        ReaderAccess::SaveAll(*reader_ons);
    }
}

void Unload() {
    if (reader_ons != nullptr && g_ready) {
        ReaderAccess::Free(reader_ons);
    }
    // A game that did not get as far as init() cannot be taken apart: its memory is left.
    reader_ons = nullptr;
    g_ready = false;
}

void Look() {
    if (reader_ons != nullptr && g_ready) {
        ReaderAccess::Look(*reader_ons);
    }
}

} // namespace

const ReaderPlayer& NScripterPlayer() {
    // BreakEvent: ONS_BREAK_EVENT of ONScripter_event.cpp.
    static const ReaderPlayer player{Load, Window, Run, SaveAll, Unload, Look, SDL_USEREVENT + 5};
    return player;
}
