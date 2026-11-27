// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include <string>
#include <vector>

#include "SDL_keycode.h"
#include "SDL_stdinc.h"
#include "audio.hpp"
#include "audio_data.hpp"
#include "colors.hpp"
#include "direction.hpp"
#include "flash.hpp"
#include "gfx.hpp"
#include "graphics_cycle.hpp"
#include "io.hpp"
#include "panel.hpp"
#include "pos.hpp"
#include "rect.hpp"

namespace actor
{
class Actor;
}  // namespace actor

// -----------------------------------------------------------------------------
// io
// -----------------------------------------------------------------------------
namespace io
{
bool g_allow_render = true;

bool is_right_held = false;
bool is_left_held = false;
bool is_up_held = false;
bool is_down_held = false;
bool is_up_right_held = false;
bool is_up_left_held = false;
bool is_down_right_held = false;
bool is_down_left_held = false;

void init_sdl() {}

void init_video()
{
    panels::init({100, 100});
}

void cleanup_sdl() {}

void cleanup_video() {}

void update_screen() {}

void clear_screen() {}

P get_native_resolution()
{
    return {};
}

P get_usable_resolution()
{
    return {};
}

void on_user_toggle_fullscreen() {}
void on_user_toggle_scaling() {}

void draw_map_obj(const MapDrawObj&) {}

void draw_tile(const TileDrawObj&) {}

void draw_character(const CharacterDrawObj&) {}

void draw_text(
    Text,
    Panel,
    P,
    Color,
    const DrawBg,
    const Color&) {}

void draw_text_center(
    const std::string&,
    const Panel,
    P,
    const Color&,
    const DrawBg,
    const Color&,
    const bool) {}

void draw_text_right(
    const std::string&,
    const Panel,
    P,
    const Color&,
    const DrawBg,
    const Color&) {}

void cover_cell(const Panel, const P&) {}

void cover_panel(
    const Panel,
    const Color&) {}

void cover_area(
    const Panel,
    const R&,
    const Color&) {}

void cover_area(
    const Panel,
    const P&,
    const P&,
    const Color&) {}

void draw_rectangle(R, const Color&) {}

void draw_rectangle_filled(R, const Color&, const uint8_t) {}

void draw_rectangle_filled_mod_blending(R, const Color&, uint8_t) {}

void TileDrawObj::draw() const {}

void CharacterDrawObj::draw() const {}

void MapDrawObj::draw() const {}

void draw_logo(Color) {}

void clear_input() {}

InputData read_input()
{
    InputData d = {};

    d.key = SDLK_SPACE;

    return d;
}

Dir controller_support_mode_dir_held()
{
    return Dir::END;
}

std::string sdl_pref_dir()
{
    return "./";
}

void sleep(const Uint32) {}

}  // namespace io

// -----------------------------------------------------------------------------
// audio
// -----------------------------------------------------------------------------
namespace audio
{
void init() {}

void cleanup() {}

void play(const SfxId, const int, const int) {}

void play_from_direction(const SfxId, const Dir, const int) {}

void try_play_ambient(const int) {}

void stop_ambient() {}

void play_music(const MusId) {}

void set_music_volume(const int) {}

void fade_out_music() {}

void init_mixer() {}

void cleanup_mixer() {}

}  // namespace audio

// -----------------------------------------------------------------------------
// graphics_cycle
// -----------------------------------------------------------------------------
namespace graphics_cycle
{
int nr(const GraphicsCycle)
{
    return 0;
}

}  // namespace graphics_cycle

// -----------------------------------------------------------------------------
// flash
// -----------------------------------------------------------------------------
namespace flash
{
void at(const P&, const Color&, const int) {}

void at_actor(const actor::Actor&, const Color&, const int) {}

void draw() {}

void clear_all() {}

}  // namespace flash
