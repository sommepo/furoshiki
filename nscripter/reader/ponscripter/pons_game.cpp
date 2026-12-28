// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "PonscripterLabel.h"
#include "resources.h"

#include <algorithm>
#include <cstdarg>
#include <stdexcept>
#include <unordered_map>

#include "reader_engine.h"
#include "reader_film.h"
#include "reader_files.h"
#include "reader_game.h"

extern int screen_ratio1, screen_ratio2; // Fontinfo.cpp
void PonsForgetFonts();                  // Fontinfo.cpp

namespace {

PonscripterLabel* g_ons = nullptr;
bool g_ready = false;
std::unordered_map<const AnimationInfo*, std::vector<ReaderGlyph>> g_strings;

bool IsJapanese(uint32_t code) {
    return (code >= 0x3041 && code <= 0x30FF) || (code >= 0x4E00 && code <= 0x9FFF) || code == 0x3005;
}

} // namespace

// ---- What the engine expects of its program ----

/// The program has its icon and a font in it. The core has the font, for games that bring none.
const InternalResource* getResource(const char* filename) {
    static const InternalResource font{"default.ttf", reader_font_data, static_cast<long>(reader_font_size)};
    const std::string name = filename;
    return name.ends_with(".ttf") || name.ends_with(".otf") ? &font : nullptr;
}

int PonsPrint(const char*, ...) {
    return 0;
}

int PonsPrintTo(FILE* file, const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    const int size = ReaderPrint(file, format, arguments);
    va_end(arguments);
    return size;
}

pstring PonscripterLabel::getSavePath(const pstring, const pstring&) {
    return "@s/";
}

int PonscripterLabel::playMPEG(const pstring& filename, bool click_flag, bool loop_flag, bool mixsound_flag,
                               bool nosound_flag, SubtitleDefs&) {
    const size_t length = ScriptHandler::cBR->getFileLength(filename);
    if (length == 0) {
        fprintf(stderr, "no film [%s]\n", static_cast<const char*>(filename));
        return 0;
    }
    ReaderFilm film;
    film.file.resize(length);
    ScriptHandler::cBR->getFile(filename, film.file.data());
    film.volume = volume_on_flag ? static_cast<float>(music_volume) / 100.0f : 0.0f;
    film.sound = audio_open_flag && !nosound_flag && !mixsound_flag;
    film.loops = loop_flag;
    film.click_ends = click_flag;
    if (!ReaderPlayFilm(renderer, std::move(film), [](const SDL_Event&) {})) {
        fprintf(stderr, "the film [%s] is not MPEG-1 and is skipped\n", static_cast<const char*>(filename));
    }
    ctrl_pressed_status = 0;
    // The events that the film took had the one in them that keeps the engine drawing.
    queueRerender();
    return 0;
}

void PonscripterLabel::playAVI(const pstring& filename, bool click_flag) {
    SubtitleDefs none;
    playMPEG(filename, click_flag, false, false, false, none);
}

// ---- The reading layer ----

bool PonsAccess::Shown(const PonscripterLabel& ons) {
    return ons.current_read_language == -1 || ons.current_read_language == ons.current_language;
}

void PonsAccess::Drawn(PonscripterLabel& ons, Fontinfo& font, unsigned short code, float x, int y, float advance,
                       bool page, const AnimationInfo* cache) {
    const float ratio = static_cast<float>(screen_ratio1) / static_cast<float>(screen_ratio2);
    ReaderGlyph glyph;
    glyph.code = code;
    glyph.x = static_cast<int32_t>(x);
    // The letters stand on the line that the font's ascent gives, which some fonts make far more than
    // the letter's own height. A Japanese letter's square reaches 0.88 of its size above that line.
    glyph.y = y + font.font()->ascent() - static_cast<int32_t>(static_cast<float>(font.size()) * ratio * 0.88f);
    glyph.w = std::max(1, static_cast<int32_t>(advance * ratio));
    glyph.h = static_cast<int32_t>(static_cast<float>(font.size()) * ratio);
    if (page || (ons.reader_backlog && cache == &ons.text_info)) {
        ReaderText::PageGlyph(glyph);
    } else if (const auto string = g_strings.find(cache); string != g_strings.end() && x < static_cast<float>(cache->pos.w)) {
        string->second.push_back(glyph);
    }
}

void PonsAccess::StringBegins(const AnimationInfo* picture) {
    g_strings[picture].clear();
}

void PonsAccess::Forget(const AnimationInfo* picture) {
    g_strings.erase(picture);
}

void PonsAccess::PageCleared(const PonscripterLabel& ons, int language) {
    if (Shown(ons) && language == ons.current_language) {
        ReaderText::PageCleared();
    }
}

void PonsAccess::PageBreak(const PonscripterLabel& ons) {
    if (Shown(ons)) {
        ReaderText::PageBreak();
    }
}

void PonsAccess::PieceEnd(const PonscripterLabel& ons, bool last, bool skipped) {
    if (Shown(ons)) {
        ReaderText::PieceEnd(last, skipped);
    }
}

void PonsAccess::Look(PonscripterLabel& ons) {
    ReaderText::Shown shown;
    const bool menu = ons.system_menu_mode != PonscripterLabel::SYSTEM_NULL;
    shown.page = !menu && (ons.display_mode & PonscripterLabel::TEXT_DISPLAY_MODE) != 0 &&
                 (ons.refresh_shadow_text_mode & PonscripterLabel::REFRESH_TEXT_MODE) != 0;
    shown.backlog = ons.system_menu_mode == PonscripterLabel::SYSTEM_LOOKBACK;

    struct Line {
        std::vector<ReaderGlyph> glyphs;
        bool under_pointer = false;
    };
    std::vector<Line> lines;
    const auto add = [&](const AnimationInfo* picture, bool under_pointer) {
        const auto string = g_strings.find(picture);
        if (string == g_strings.end() || picture->trans_mode != AnimationInfo::TRANS_STRING) {
            return;
        }
        std::vector<ReaderGlyph> glyphs = string->second;
        if (std::none_of(glyphs.begin(), glyphs.end(), [](const ReaderGlyph& glyph) { return IsJapanese(glyph.code); })) {
            return;
        }
        for (ReaderGlyph& glyph : glyphs) {
            glyph.x += picture->pos.x;
            glyph.y += picture->pos.y;
        }
        lines.push_back({std::move(glyphs), under_pointer});
    };
    if (!shown.backlog) {
        for (const auto& [number, button] : ons.buttons) {
            if (button.button_type == PonscripterLabel::ButtonElt::TMP_SPRITE_BUTTON && button.anim[0] != nullptr) {
                add(button.anim[0], number == ons.current_over_button);
            }
        }
        shown.choice = !menu && !ons.select_links.empty() && !lines.empty();
    }
    if (!menu && !shown.choice && !ons.all_sprite_hide_flag && !g_strings.empty()) {
        const auto over = ons.buttons.find(ons.current_over_button);
        const int under_pointer =
            over != ons.buttons.end() && over->second.isSprite() ? over->second.sprite_no : -1;
        for (int i = 0; i < MAX_SPRITE_NUM; ++i) {
            AnimationInfo& sprite = ons.sprite_info[i];
            if (sprite.showing() && sprite.trans != 0) {
                add(&sprite, i == under_pointer);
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

void PonsAccess::Step(PonscripterLabel& ons, int way) {
    if (way == 0) {
        return;
    }
    struct Place {
        int y, x, number;
        auto operator<=>(const Place&) const = default;
    };
    std::vector<Place> places;
    for (auto& [number, button] : ons.buttons) {
        const SDL_Rect& rect = button.select_rect;
        if (number != 0 && rect.w > 0 && rect.h > 0 && (!button.isSprite() || ons.sprite_info[button.sprite_no].showing())) {
            places.push_back({rect.y + rect.h / 2, rect.x + rect.w / 2, number});
        }
    }
    if (places.empty()) {
        return;
    }
    std::sort(places.begin(), places.end());
    const int count = static_cast<int>(places.size());
    const auto at = std::find_if(places.begin(), places.end(),
                                 [&](const Place& place) { return place.number == ons.current_over_button; });
    const int now = at != places.end() ? static_cast<int>(at - places.begin()) : way > 0 ? -1 : count;
    const Place& next = places[static_cast<size_t>((now + way + count) % count)];
    ons.warpMouse(std::clamp(next.x, 0, ons.screen_width - 1), std::clamp(next.y, 0, ons.screen_height - 1));
}

void PonsAccess::SaveAll(PonscripterLabel& ons) {
    ons.saveAll();
}

SDL_Window* PonsAccess::Window(PonscripterLabel& ons) {
    return ons.screen;
}

void PonsAccess::Size(PonscripterLabel& ons, uint32_t& width, uint32_t& height) {
    width = static_cast<uint32_t>(ons.screen_width);
    height = static_cast<uint32_t>(ons.screen_height);
}

/// The object's destructor still draws in these, and the engine leaves them to the program's end.
void PonsAccess::Free(PonscripterLabel* ons) {
    SDL_Surface* surfaces[] = {ons->image_surface, ons->accumulation_surface, ons->backup_surface,
                               ons->effect_src_surface, ons->effect_dst_surface, ons->effect_tmp_surface};
    SDL_Texture* texture = ons->screen_tex;
    SDL_Renderer* renderer = ons->renderer;
    SDL_Window* window = ons->screen;
    ons->~PonscripterLabel();
    std::free(ons);
    Mix_CloseAudio();
    for (SDL_Surface* surface : surfaces) {
        SDL_FreeSurface(surface);
    }
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
}

namespace {

void Load(uint32_t& width, uint32_t& height) {
    screen_ratio1 = screen_ratio2 = 1;
    g_strings.clear();
    g_ready = false;
    // The engine is a global object of its program and counts on its memory being zero.
    void* memory = std::calloc(1, sizeof(PonscripterLabel));
    if (memory == nullptr) {
        throw std::bad_alloc();
    }
    g_ons = new (memory) PonscripterLabel();
    g_ons->setArchivePath("@g");
    g_ons->setSavePath("@s");
    g_ons->setWindowMode();
    if (g_ons->init(nullptr) != 0) {
        throw std::runtime_error("the game's script could not be read");
    }
    g_ready = true;
    PonsAccess::Size(*g_ons, width, height);
}

SDL_Window* Window() {
    return PonsAccess::Window(*g_ons);
}

void Run() {
    g_ons->eventLoop();
}

void SaveAll() {
    if (g_ons != nullptr && g_ready) {
        PonsAccess::SaveAll(*g_ons);
    }
}

void Unload() {
    if (g_ons != nullptr && g_ready) {
        PonsAccess::Free(g_ons);
        PonsForgetFonts();
    }
    // A game that did not get as far as init() cannot be taken apart: its memory is left.
    g_ons = nullptr;
    g_ready = false;
    g_strings.clear();
}

void Look() {
    if (g_ons != nullptr && g_ready) {
        PonsAccess::Look(*g_ons);
    }
}

} // namespace

const ReaderPlayer& PonscripterPlayer() {
    static const ReaderPlayer player{Load, Window, Run, SaveAll, Unload, Look, 0};
    return player;
}
