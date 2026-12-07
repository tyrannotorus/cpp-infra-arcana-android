// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "actor_sneak.hpp"

#include "ability_values.hpp"
#include "actor.hpp"
#include "array2.hpp"
#include "map.hpp"
#include "misc.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static int calc_sneak_skill_mod(const actor::SneakParameters& data)
{
    return data.actor_sneaking->ability(AbilityId::stealth);
}

static int calc_search_mod(const actor::SneakParameters& data)
{
    const int search_skill = data.actor_searching->ability(AbilityId::searching);

    const int mod = -search_skill;

    return mod;
}

static int calc_dist_mod(const actor::SneakParameters& data)
{
    const int dist = king_dist(data.actor_sneaking->m_pos, data.actor_searching->m_pos);

    // Distance  Sneak bonus
    // ----------------------
    // 1         -7
    // 2          0
    // 3          7
    // 4         14
    // 5         21
    // 6         28
    // 7         35
    // 8         42
    const int dist_mod = (dist - 2) * 7;

    return dist_mod;
}

static int calc_light_mod(const actor::SneakParameters& data)
{
    const bool is_lit = map::g_light.at(data.actor_sneaking->m_pos);

    const int light_mod = is_lit ? -40 : 0;

    return light_mod;
}

static int calc_dark_mod(const actor::SneakParameters& data)
{
    const bool is_lit = map::g_light.at(data.actor_sneaking->m_pos);
    const bool is_dark = map::g_dark.at(data.actor_sneaking->m_pos);

    const int dark_mod = (is_dark && !is_lit) ? 10 : 0;

    return dark_mod;
}

// -----------------------------------------------------------------------------
// actor
// -----------------------------------------------------------------------------
namespace actor
{
bool is_sneaking(const Actor& mon)
{
    // NOTE: We require a stealth ability greater than zero, both for the
    // basic skill value, AND when including current properties - This
    // prevents monsters who should never be able to sneak from suddenly
    // gaining this ability due to some bonus.

    const int stealth_base =
        mon.ability(
            AbilityId::stealth,
            AbilityAffectedByProperties::no);

    const int stealth_current =
        mon.ability(
            AbilityId::stealth,
            AbilityAffectedByProperties::yes);

    return (
        (!mon.is_player_aware_of_me()) &&
        (stealth_base > 0) &&
        (stealth_current > 0) &&
        !mon.is_actor_my_leader(map::g_player));
}

int calc_total_sneak_ability(const SneakParameters& data)
{
    const int tot_value =
        calc_sneak_skill_mod(data) +
        calc_search_mod(data) +
        calc_dist_mod(data) +
        calc_light_mod(data) +
        calc_dark_mod(data);

    return tot_value;
}

ActionResult roll_sneak(const SneakParameters& data)
{
    // NOTE: There is no need to cap the sneak value here, since there's always critical fails.
    const int tot_value = calc_total_sneak_ability(data);

    const auto result = ability_roll::roll(tot_value);

    return result;
}

}  // namespace actor
