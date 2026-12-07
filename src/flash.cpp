// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "flash.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

#include "SDL_timer.h"
#include "actor.hpp"
#include "actor_see.hpp"
#include "colors.hpp"
#include "config.hpp"
#include "coords.hpp"
#include "game_time.hpp"
#include "io.hpp"
#include "panel.hpp"
#include "pos.hpp"
#include "rect.hpp"
#include "viewport.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
namespace
{
struct FlashData
{
    P pos {};
    // Actor is optional, if set, the flash will "follow" the actor (e.g. if
    // knocked back).
    const actor::Actor* actor_flashed_at {nullptr};
    R px_rect {};
    Color color {};
    int alpha_pct {0};
    int alpha_pct_decr_step {-1};
};

}  // namespace

static std::vector<FlashData> s_flashes;

static const uint32_t s_animation_delay_ms = 40U;
static const int s_alpha_pct_start_value = 80;
static const int s_alpha_pct_default_decr = 12;
static uint32_t s_last_animation_step_ms = 0U;

// Convert map position to a pixel area on the screen for drawing a flash
// rectangle.
static R map_pos_to_px_rect(const P& pos)
{
    const P view_pos = viewport::to_view_pos(pos);

    const P px_pos = coords::map_to_px(Panel::map, view_pos);

    const P px_dims(
        config::map_cell_px_w(),
        config::map_cell_px_h());

    return {px_pos, px_pos + px_dims - 1};
}

static bool does_actor_exist(const actor::Actor* const actor)
{
    const auto result =
        std::find(
            std::cbegin(game_time::g_actors),
            std::cend(game_time::g_actors),
            actor);

    return (result != std::cend(game_time::g_actors));
}

static void update_flash_with_seen_actor(FlashData& flash)
{
    // Update rectangle to this actor's position.
    flash.px_rect = map_pos_to_px_rect(flash.actor_flashed_at->m_pos);

    if (!flash.actor_flashed_at->is_alive()) {
        // The actor is dead - fade out faster.
        flash.alpha_pct -= flash.alpha_pct_decr_step;
    }
}

static void update_flash_with_existing_actor(FlashData& flash)
{
    if (actor::can_player_see_actor(*flash.actor_flashed_at)) {
        update_flash_with_seen_actor(flash);
    }
    else {
        // The actor's position is not seeen by the player -
        // stop drawing a flash here.
        flash.alpha_pct = 0;
    }
}

static void update_flash_with_actor(FlashData& flash)
{
    if (does_actor_exist(flash.actor_flashed_at)) {
        update_flash_with_existing_actor(flash);
    }
    else {
        // Actor no longer exists - fade out faster.
        flash.alpha_pct -= flash.alpha_pct_decr_step;
    }
}

static void erase_finished_flashes()
{
    s_flashes.erase(
        std::remove_if(
            std::begin(s_flashes),
            std::end(s_flashes),
            [](auto const& f) { return f.alpha_pct <= 0; }),
        s_flashes.end());
}

static void erase_flashes_at(const P& pos)
{
    s_flashes.erase(
        std::remove_if(
            std::begin(s_flashes),
            std::end(s_flashes),
            [pos](auto const& f) { return f.pos == pos; }),
        s_flashes.end());
}

static void erase_flashes_with_actor(const actor::Actor* const actor)
{
    s_flashes.erase(
        std::remove_if(
            std::begin(s_flashes),
            std::end(s_flashes),
            [actor](auto const& f) { return f.actor_flashed_at == actor; }),
        s_flashes.end());
}

// -----------------------------------------------------------------------------
// flash
// -----------------------------------------------------------------------------
namespace flash
{
void at(const P& pos, const Color& color, const int speed_pct)
{
    erase_flashes_at(pos);

    FlashData data;

    data.pos = pos;
    data.px_rect = map_pos_to_px_rect(pos);
    data.color = color;
    data.alpha_pct = s_alpha_pct_start_value;
    data.alpha_pct_decr_step = (s_alpha_pct_default_decr * speed_pct) / 100;

    s_flashes.push_back(data);
}

void at_actor(const actor::Actor& actor, const Color& color, const int speed_pct)
{
    erase_flashes_with_actor(&actor);

    FlashData data;

    data.actor_flashed_at = &actor;
    data.px_rect = map_pos_to_px_rect(actor.m_pos);
    data.color = color;
    data.alpha_pct = s_alpha_pct_start_value;
    data.alpha_pct_decr_step = (s_alpha_pct_default_decr * speed_pct) / 100;

    s_flashes.push_back(data);
}

bool step()
{
    const uint32_t current_time_ms = SDL_GetTicks();

    const uint32_t d = current_time_ms - s_last_animation_step_ms;

    if (d < s_animation_delay_ms) {
        return false;
    }

    s_last_animation_step_ms = current_time_ms;

    bool did_step = false;

    for (FlashData& data : s_flashes) {
        data.alpha_pct -= data.alpha_pct_decr_step;

        update_flash_with_actor(data);

        did_step = true;
    }

    erase_finished_flashes();

    return did_step;
}

void draw()
{
    // TODO: This works for now, when only stuff on the map is flashed. But
    // this will have to be updated if flashing shall be implemented for gui
    // elements (like flashing text):
    io::set_clip_rect_to_panel(Panel::map);

    for (const FlashData& data : s_flashes) {
        const auto a = (uint8_t)((255 * data.alpha_pct) / 100);

        io::draw_rectangle_filled(data.px_rect, data.color, a);
    }

    io::disable_clip_rect();
}

void clear_all()
{
    s_flashes.clear();
}

}  // namespace flash
