// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "actor.hpp"

#include <algorithm>
#include <climits>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "ability_values.hpp"
#include "actor_data.hpp"
#include "actor_items.hpp"
#include "actor_player_state.hpp"
#include "actor_see.hpp"
#include "array2.hpp"
#include "colors.hpp"
#include "debug.hpp"
#include "direction.hpp"
#include "fov.hpp"
#include "game_time.hpp"
#include "global.hpp"
#include "inventory.hpp"
#include "item.hpp"
#include "item_data.hpp"
#include "item_explosive.hpp"
#include "map.hpp"
#include "map_parsing.hpp"
#include "msg_log.hpp"
#include "player_bon.hpp"
#include "pos.hpp"
#include "property.hpp"
#include "property_data.hpp"
#include "property_handler.hpp"
#include "random.hpp"
#include "rect.hpp"
#include "spells.hpp"
#include "text_format.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static LightSize calc_light_size_player_specific()
{
    auto light_size = LightSize::none;

    const item::Explosive* active_explosive = actor::player_state::g_active_explosive.get();

    if (active_explosive) {
        const item::Id id = active_explosive->data().id;

        if (id == item::Id::flare) {
            light_size = LightSize::fov;
        }
    }

    for (auto* const item : map::g_player->m_inv.m_backpack) {
        const auto item_light_size = item->light_size();

        if ((int)light_size < (int)item_light_size) {
            light_size = std::max(light_size, item_light_size);
        }
    }

    return light_size;
}

static LightSize calc_light_size(const actor::Actor& actor)
{
    bool do_radiant_self = false;
    bool do_radiant_adj = false;
    bool do_radiant_fov = false;

    if (actor.is_alive()) {
        do_radiant_self = actor.m_properties.has(prop::Id::radiant_self);
        do_radiant_adj = actor.m_properties.has(prop::Id::radiant_adjacent);
        do_radiant_fov = actor.m_properties.has(prop::Id::radiant_fov);
    }

    const bool is_burning = actor.m_properties.has(prop::Id::burning);

    auto light_size = LightSize::none;

    if (do_radiant_fov) {
        light_size = LightSize::fov;
    }
    else if (do_radiant_adj) {
        light_size = LightSize::small;
    }
    else if (is_burning || do_radiant_self) {
        light_size = LightSize::single;
    }
    else {
        light_size = LightSize::none;
    }

    if (actor::is_player(&actor)) {
        light_size = std::max(light_size, calc_light_size_player_specific());
    }

    return light_size;
}

static void apply_light(
    const LightSize light_size,
    const P& origin,
    Array2<bool>& light_map)
{
    switch (light_size) {
    case LightSize::none: {
    } break;

    case LightSize::single: {
        light_map.at(origin) = true;
    } break;

    case LightSize::small: {
        for (const auto d : dir_utils::g_dir_list_w_center) {
            light_map.at(origin + d) = true;
        }
    } break;

    case LightSize::fov: {
        const R fov_lmt = fov::fov_rect(origin, map::dims());

        Array2<bool> blocked(map::dims());

        map_parsers::BlocksLos().run(blocked, fov_lmt, MapParseMode::overwrite);

        FovMap fov_map;
        fov_map.hard_blocked = &blocked;
        fov_map.light = &map::g_light;
        fov_map.dark = &map::g_dark;

        const auto actor_fov = fov::run(origin, fov_map);

        for (int x = fov_lmt.p0.x; x <= fov_lmt.p1.x; ++x) {
            for (int y = fov_lmt.p0.y; y <= fov_lmt.p1.y; ++y) {
                if (!actor_fov.at(x, y).is_blocked_hard) {
                    light_map.at(x, y) = true;
                }
            }
        }
    } break;
    }
}

// -----------------------------------------------------------------------------
// actor
// -----------------------------------------------------------------------------
namespace actor
{
void init_actor(Actor& actor, const P& pos, ActorData& data)
{
    actor.m_pos = pos;
    actor.m_data = &data;

    if (is_player(&actor)) {
        player_state::init();
        actor.m_base_max_hp = data.hp;
    }
    else {
        const int hp_max_variation_pct = 25;
        const int hp_variation = (data.hp * hp_max_variation_pct) / 100;
        Range hp_range(data.hp - hp_variation, data.hp + hp_variation);
        hp_range.min = std::max(1, hp_range.min);
        actor.m_base_max_hp = hp_range.roll();
    }

    actor.m_hp = actor.m_base_max_hp;
    actor.m_sp = actor.m_base_max_sp = data.spi;
    actor.m_ai_state.spawn_pos = actor.m_pos;

    actor.m_properties.apply_natural_props_from_actor_data();

    if (!actor::is_player(&actor)) {
        actor_items::make_for_actor(actor);
    }
}

bool is_player(const Actor* const actor)
{
    return actor && (actor->m_data->id == "MON_PLAYER");
}

void add_light(const Actor& actor, Array2<bool>& light_map)
{
    const LightSize light_size = calc_light_size(actor);

    apply_light(light_size, actor.m_pos, light_map);
}

bool restore_hp(
    Actor& actor,
    const int hp_restored,
    const AllowRestoreAboveMax allow_above_max,
    const Verbose verbose)
{
    bool is_hp_gained = (allow_above_max == AllowRestoreAboveMax::yes);

    const int dif_from_max = actor.max_hp() - hp_restored;

    // If HP is below limit, but restored HP will push it over the limit, HP
    // is set to max.
    if (!(allow_above_max == AllowRestoreAboveMax::yes) &&
        (actor.m_hp > dif_from_max) &&
        (actor.m_hp < actor.max_hp())) {
        actor.m_hp = actor.max_hp();

        is_hp_gained = true;
    }

    // If HP is below limit, and restored HP will NOT push it over the
    // limit, restored HP is added to current.
    if ((allow_above_max == AllowRestoreAboveMax::yes) ||
        (actor.m_hp <= dif_from_max)) {
        actor.m_hp += hp_restored;

        is_hp_gained = true;
    }

    if ((verbose == Verbose::yes) && is_hp_gained) {
        if (is_player(&actor)) {
            msg_log::add("I feel healthier!", colors::msg_good());
        }
        else if (can_player_see_actor(actor)) {
            const std::string actor_name_the =
                text_format::first_to_upper(
                    actor.m_data->name_the);

            msg_log::add(actor_name_the + " looks healthier.");
        }
    }

    return is_hp_gained;
}

bool restore_sp(
    Actor& actor,
    const int sp_restored,
    const AllowRestoreAboveMax allow_above_max,
    const Verbose verbose)
{
    // Maximum allowed level to increase spirit to
    // * If we allow above max, we can raise spirit "infinitely"
    // * Otherwise we cap to max sp, or current sp, whichever is higher
    const int limit =
        (allow_above_max == AllowRestoreAboveMax::yes)
        ? INT_MAX
        : std::max(actor.m_sp, actor.max_sp());

    const int sp_before = actor.m_sp;

    actor.m_sp = std::min(actor.m_sp + sp_restored, limit);

    const bool is_sp_gained = actor.m_sp > sp_before;

    if ((verbose == Verbose::yes) && is_sp_gained) {
        if (is_player(&actor)) {
            msg_log::add("I feel more spirited!", colors::msg_good());
        }
        else {
            if (can_player_see_actor(actor)) {
                const std::string actor_name_the =
                    text_format::first_to_upper(
                        actor.m_data->name_the);

                msg_log::add(actor_name_the + " looks more spirited.");
            }
        }
    }

    return is_sp_gained;
}

void change_max_hp(
    Actor& actor,
    const int change,
    const Verbose verbose)
{
    actor.m_base_max_hp = std::max(1, actor.m_base_max_hp + change);

    if (verbose == Verbose::no) {
        return;
    }

    if (is_player(&actor)) {
        if (change > 0) {
            msg_log::add("I feel more vigorous!", colors::msg_good());
        }
        else if (change < 0) {
            msg_log::add("I feel frailer!", colors::msg_bad());
        }
    }
    else if (can_player_see_actor(actor)) {
        const std::string actor_name_the =
            text_format::first_to_upper(
                actor.name_the());

        if (change > 0) {
            msg_log::add(actor_name_the + " looks more vigorous.");
        }
        else if (change < 0) {
            msg_log::add(actor_name_the + " looks frailer.");
        }
    }
}

void change_max_sp(
    Actor& actor,
    const int change,
    const Verbose verbose)
{
    actor.m_base_max_sp = std::max(1, actor.m_base_max_sp + change);

    if (verbose == Verbose::no) {
        return;
    }

    if (is_player(&actor)) {
        if (change > 0) {
            msg_log::add("My spirit is stronger!", colors::msg_good());
        }
        else if (change < 0) {
            msg_log::add("My spirit is weaker!", colors::msg_bad());
        }
    }
    else if (can_player_see_actor(actor)) {
        const std::string actor_name_the =
            text_format::first_to_upper(
                actor.name_the());

        if (change > 0) {
            msg_log::add(actor_name_the + " appears to grow in spirit.");
        }
        else if (change < 0) {
            msg_log::add(actor_name_the + " appears to shrink in spirit.");
        }
    }
}

bool is_allied(const Actor* actor_1, const Actor* actor_2)
{
    if (!actor_1 || !actor_2) {
        return false;
    }

    if (actor_1 == actor_2) {
        return true;
    }

    const bool is_actor_1_in_player_team = is_in_same_group(actor_1, map::g_player);
    const bool is_actor_2_in_player_team = is_in_same_group(actor_2, map::g_player);

    // Consider the actors allied if both of them are on the player team, or none of them are.
    return is_actor_1_in_player_team == is_actor_2_in_player_team;
}

std::vector<Actor*> other_allied_actors(const actor::Actor* const actor)
{
    std::vector<Actor*> result;

    if (!actor) {
        return result;
    }

    std::copy_if(
        std::begin(game_time::g_actors),
        std::end(game_time::g_actors),
        std::back_inserter(result),
        [actor](const actor::Actor* const other_actor) {
            return (is_allied(actor, other_actor) && (actor != other_actor));
        });

    return result;
}

bool is_in_same_group(const Actor* actor_1, const Actor* actor_2)
{
    if (!actor_1 || !actor_2) {
        return false;
    }

    if (actor_1 == actor_2) {
        return true;
    }

    // Consider the actors to be in the same group if one of the actors is
    // the leader of the other, or they have the same leader.
    return (
        actor_1->is_leader_of(actor_2) ||
        actor_2->is_leader_of(actor_1) ||
        actor_1->is_actor_my_leader(actor_2->m_leader));
}

std::vector<Actor*> other_actors_in_same_group(const actor::Actor* const actor)
{
    std::vector<Actor*> result;

    if (!actor) {
        return result;
    }

    std::copy_if(
        std::begin(game_time::g_actors),
        std::end(game_time::g_actors),
        std::back_inserter(result),
        [actor](const actor::Actor* const other_actor) {
            return (is_in_same_group(actor, other_actor) && (actor != other_actor));
        });

    return result;
}

int nr_other_actors_in_same_group(const actor::Actor* const actor)
{
    const int nr_in_group =
        (int)std::count_if(
            std::begin(game_time::g_actors),
            std::end(game_time::g_actors),
            [actor](const actor::Actor* const other_actor) {
                return (
                    (is_in_same_group(actor, other_actor) &&
                     (actor != other_actor)));
            });

    return nr_in_group;
}

void disconnect_from_group(actor::Actor& actor)
{
    TRACE << "Disconnecting '" << actor.name_a() << "' from group" << std::endl;

    const bool has_leader_before = actor.m_leader;

    actor.m_leader = nullptr;

    for (actor::Actor* const other_actor : game_time::g_actors) {
        if (other_actor->m_leader == &actor) {
            ASSERT(!has_leader_before);

            other_actor->m_leader = nullptr;
        }
    }
}

void set_leader(const LeaderParameters& params)
{
    ASSERT(params.follower);
    ASSERT(params.leader);

    Actor* const follower = params.follower;
    Actor* const leader = params.leader;

    follower->m_leader = leader;

    leader->m_leader = nullptr;

    // Redirect everyone who followed the follower to the new leader instead.
    for (Actor* const actor : game_time::g_actors) {
        if (actor->m_leader == follower) {
            actor->m_leader = leader;
        }
    }
}

}  // namespace actor
