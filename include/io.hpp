// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#ifndef IO_HPP
#define IO_HPP

#include <cstdint>
#include <string>

#include "SDL_pixels.h"
#include "colors.hpp"
#include "gfx.hpp"
#include "panel.hpp"
#include "pos.hpp"
#include "rect.hpp"
#include "text.hpp"

namespace io
{

// Character indicating a filled square
inline constexpr char g_filled_rect_char = 1;

enum class DrawBg
{
    no,
    yes
};

struct TileDrawObj
{
    void draw() const;

    gfx::TileId tile {gfx::TileId::END};

    Panel panel {Panel::screen};
    P pos {-1, -1};

    Color color {colors::black()};
    Color bg_color = {colors::black()};
    DrawBg draw_bg {DrawBg::yes};
};

struct CharacterDrawObj
{
    void draw() const;

    char character {0};

    Panel panel {Panel::screen};
    P pos {-1, -1};

    Color color {colors::black()};
    Color bg_color = {colors::black()};
    DrawBg draw_bg {DrawBg::yes};
};

struct MapDrawObj
{
    void draw() const;

    gfx::TileId tile {gfx::TileId::END};
    char character {0};
    P pos {-1, -1};
    Color color {colors::black()};
    Color color_bg {colors::black()};
};

struct InputData
{
    int key {-1};
    bool is_shift_held {false};
    bool is_ctrl_held {false};
    bool is_alt_held {false};
};

void init_sdl();
void cleanup_sdl();

void init_video();
void cleanup_video();

// Updates the sceen with what is currently drawn
#ifndef NDEBUG
extern bool g_allow_render;
#endif  // NDEBUG
void update_screen();

void clear_screen();

std::string sdl_pref_dir();

// Actual user resolution (i.e. not logical size), the whole display
P get_native_resolution();

// Area of the display not covered by OS elements such as taskbars or docks
P get_usable_resolution();

void on_user_toggle_fullscreen();
void on_user_toggle_scaling();

void draw_map_obj(const MapDrawObj& obj);

void draw_tile(const TileDrawObj& obj);

void draw_character(const CharacterDrawObj& obj);

void draw_text(
    Text text,
    Panel panel,
    P pos,
    Color color,
    DrawBg draw_bg = DrawBg::yes,
    const Color& bg_color = colors::black());

void draw_text_center(
    const std::string& str,
    Panel panel,
    P pos,
    const Color& color,
    DrawBg draw_bg = DrawBg::yes,
    const Color& bg_color = colors::black(),
    bool is_pixel_pos_adj_allowed = true);

void draw_text_right(
    const std::string& str,
    Panel panel,
    P pos,
    const Color& color,
    DrawBg draw_bg = DrawBg::yes,
    const Color& bg_color = colors::black());

void set_clip_rect_to_panel(Panel panel);
void disable_clip_rect();

void cover_cell(Panel panel, const P& offset);

void cover_panel(Panel panel, const Color& color = colors::black());

void cover_area(Panel panel, const R& area, const Color& color = colors::black());

void cover_area(
    Panel panel,
    const P& offset,
    const P& dims,
    const Color& color = colors::black());

void draw_rectangle(R px_rect, const Color& color);

void draw_rectangle_filled(
    R px_rect,
    const Color& color,
    uint8_t alpha = SDL_ALPHA_OPAQUE);

void draw_rectangle_filled_mod_blending(
    R px_rect,
    const Color& color,
    uint8_t alpha = SDL_ALPHA_OPAQUE);

void draw_logo(Color color);

void sleep(uint32_t duration);

void clear_input();

InputData read_input();

Dir controller_support_mode_dir_held();

}  // namespace io

#endif  // IO_HPP
