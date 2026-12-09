// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "actor.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "ability_values.hpp"
#include "actor_data.hpp"
#include "actor_player_state.hpp"
#include "colors.hpp"
#include "debug.hpp"
#include "gfx.hpp"
#include "inventory.hpp"
#include "item.hpp"
#include "item_data.hpp"
#include "item_explosive.hpp"
#include "item_misc.hpp"
#include "map.hpp"
#include "player_bon.hpp"
#include "player_spells.hpp"
#include "property.hpp"
#include "property_data.hpp"
#include "property_handler.hpp"
#include "spells.hpp"
#include "text_format.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static Color color_player()
{
    if (!map::g_player->is_alive()) {
        return colors::red();
    }

    if (!item::player_lit_explosives().empty()) {
        // Carrying something with a burning fuse
        return colors::yellow();
    }

    const std::optional<Color> color_override =
        map::g_player->m_properties.override_actor_color();

    if (color_override) {
        return color_override.value();
    }

    const auto* const lantern_item =
        map::g_player->m_inv.item_in_backpack(item::Id::lantern);

    if (lantern_item) {
        const auto* const lantern = static_cast<const item::Lantern*>(lantern_item);

        if (lantern->is_activated()) {
            return actor::player_state::g_lantern_color;
        }
    }

    if (actor::player_shock_tot() >= 75) {
        return colors::magenta();
    }

    if (map::g_player->m_properties.has(prop::Id::invis) ||
        map::g_player->m_properties.has(prop::Id::cloaked)) {
        return colors::gray();
    }

    if (map::g_dark.at(map::g_player->m_pos)) {
        Color tmp_color = map::g_player->m_data->color;

        tmp_color = tmp_color.shaded(40);

        tmp_color.set_rgb(
            tmp_color.r(),
            tmp_color.g(),
            std::min(255, tmp_color.b() + 20));

        return tmp_color;
    }

    return map::g_player->m_data->color;
}

static Color color_monster(const actor::Actor& actor)
{
    if (!actor.is_alive()) {
        return actor.m_data->color;
    }

    // Use the wall color if this is either:
    // * A Lurking Ooze, and the player isn't hallucinating it as something else, or
    // * The player is hallucinating another monster as a Lurking Ooze.
    // HACK: Handle via actor data instead:
    const std::string lurking_ooze_id = "MON_OOZE_LURKING";

    const actor::ActorData* actor_data =
        actor.m_hallucination_mimic_data
        ? actor.m_hallucination_mimic_data
        : actor.m_data;

    if (actor_data->id == lurking_ooze_id) {
        return map::g_wall_color;
    }

    const std::optional<Color> color_override = actor.m_properties.override_actor_color();

    if (color_override) {
        return color_override.value();
    }

    return actor_data->color;
}

// -----------------------------------------------------------------------------
// actor
// -----------------------------------------------------------------------------
namespace actor
{
// -----------------------------------------------------------------------------
// Actor
// -----------------------------------------------------------------------------
Actor::~Actor()
{
    // Free all items owning actors.
    for (auto* item : m_inv.m_backpack) {
        item->clear_actor_carrying();
    }

    for (auto& slot : m_inv.m_slots) {
        if (slot.item) {
            slot.item->clear_actor_carrying();
        }
    }

    // Free monster spells.
    for (const auto& spell : m_mon_spells) {
        delete spell.spell;
    }
}

std::string Actor::id() const
{
    return m_data->id;
}

int Actor::max_hp() const
{
    int result = m_base_max_hp;

    // First apply a percentage based change, then change by absolute value.

    const int pct_mod = m_properties.max_hp_pct_mod();

    const int absolute_mod = m_properties.max_hp_mod();

    result = (result * (100 + pct_mod)) / 100;

    result += absolute_mod;

    return std::max(1, result);
}

int Actor::max_sp() const
{
    int result = m_base_max_sp;

    // First apply a percentage based change, then change by absolute value.

    const int pct_mod = m_properties.max_sp_pct_mod();

    const int absolute_mod = m_properties.max_sp_mod();

    result = (result * (100 + pct_mod)) / 100;

    result += absolute_mod;

    return std::max(1, result);
}

bool Actor::is_leader_of(const Actor* const actor) const
{
    if (actor) {
        return actor->m_leader == this;
    }
    else {
        return false;
    }
}

bool Actor::is_actor_my_leader(const Actor* const actor) const
{
    if (m_leader) {
        return m_leader == actor;
    }
    else {
        return false;
    }
}

bool Actor::is_alive() const
{
    return m_state == ActorState::alive;
}

bool Actor::is_corpse() const
{
    return m_state == ActorState::corpse;
}

std::string Actor::death_msg() const
{
    // Do not print a standard split message if this monster will split on death (it will print a
    // split message instead).
    if (m_properties.has(prop::Id::splits_on_death)) {
        const auto* const splits =
            static_cast<const prop::SplitsOnDeath*>(
                m_properties.prop(prop::Id::splits_on_death));

        if (splits->prevent_std_death_msg()) {
            return "";
        }
    }

    std::string msg =
        m_data->death_msg_override.empty()
        ? "{} dies."
        : m_data->death_msg_override;

    msg = text_format::replace_all(msg, "{}", name_the());
    msg = text_format::first_to_upper(msg);

    return msg;
}

std::string Actor::summoned_msg() const
{
    std::string msg =
        m_data->summoned_msg_override.empty()
        ? "{} appears!"
        : m_data->summoned_msg_override;

    msg = text_format::replace_all(msg, "{}", name_a());
    msg = text_format::first_to_upper(msg);

    return msg;
}

int Actor::armor_points() const
{
    int result = 0;

    if (m_data->is_humanoid) {
        // Add armor from items.
        const std::vector<SlotId> slot_ids {
            SlotId::body,
            SlotId::head};

        for (SlotId slot_id : slot_ids) {
            item::Item* item = m_inv.item_in_slot(slot_id);

            if (item) {
                result += item->armor_points();
            }
        }
    }

    // Add armor from properties.
    result += m_properties.armor_points();

    if (is_player(this)) {
        // Add armor from player traits.
        if (player_bon::has_trait(TraitId::thick_skinned)) {
            ++result;
        }

        if (player_bon::has_trait(TraitId::callous)) {
            ++result;
        }
    }

    return result;
}

Color Actor::color() const
{
    if (is_player(this)) {
        return color_player();
    }
    else {
        return color_monster(*this);
    }
}

gfx::TileId Actor::tile() const
{
    if (is_corpse()) {
        return gfx::TileId::corpse2;
    }

    if (m_hallucination_mimic_data) {
        return m_hallucination_mimic_data->tile;
    }

    const auto tile_override = m_properties.override_actor_tile();

    if (tile_override) {
        return tile_override.value();
    }

    // HACK: Overriding tile for (firearm) Cultists
    if (id() == "MON_CULTIST") {
        const item::Item* const wpn = m_inv.item_in_slot(SlotId::wpn);

        ASSERT(wpn);

        if (!wpn) {
            return gfx::TileId::cultist_pistol;
        }

        switch (wpn->id()) {
        case item::Id::pistol:
        case item::Id::revolver:
            return gfx::TileId::cultist_pistol;

        case item::Id::pump_shotgun:
            return gfx::TileId::cultist_pump_shotgun;

        case item::Id::sawed_off:
            return gfx::TileId::cultist_sawed_off_shotgun;

        case item::Id::tommy_gun:
            return gfx::TileId::cultist_tommygun;

        case item::Id::rifle:
            return gfx::TileId::cultist_rifle;

        default:
            ASSERT(false);
            return gfx::TileId::cultist_pistol;
        }
    }

    return m_data->tile;
}

char Actor::character() const
{
    if (is_corpse()) {
        return '&';
    }

    if (m_hallucination_mimic_data) {
        return m_hallucination_mimic_data->character;
    }

    const auto c_override = m_properties.override_actor_character();

    if (c_override) {
        return c_override.value();
    }

    return m_data->character;
}

std::string Actor::name_the() const
{
    if (m_hallucination_mimic_data) {
        return m_hallucination_mimic_data->name_the;
    }

    const auto name_override = m_properties.override_actor_name_the();

    if (name_override) {
        return name_override.value();
    }

    return m_data->name_the;
}

std::string Actor::name_a() const
{
    if (m_hallucination_mimic_data) {
        return m_hallucination_mimic_data->name_a;
    }

    const auto name_override = m_properties.override_actor_name_a();

    if (name_override) {
        return name_override.value();
    }

    return m_data->name_a;
}

std::string Actor::descr() const
{
    if (m_hallucination_mimic_data) {
        return m_hallucination_mimic_data->descr;
    }

    const auto descr_override = m_properties.override_actor_descr();

    if (descr_override) {
        return descr_override.value();
    }

    return m_data->descr;
}

SpellSkill Actor::spell_skill(const SpellId id) const
{
    if (is_player(this)) {
        return player_spells::spell_skill(id);
    }
    else {
        for (const auto& spell : m_mon_spells) {
            if (spell.spell->id() == id) {
                return spell.skill;
            }
        }

        ASSERT(false);

        return SpellSkill::basic;
    }
}

int Actor::ability(
    const AbilityId id,
    const AbilityAffectedByProperties affected_by_props) const
{
    return m_data->ability_values.val(id, affected_by_props, *this);
}

bool Actor::is_aware_of_player() const
{
    return m_mon_aware_state.aware_counter > 0;
}

bool Actor::is_wary_of_player() const
{
    return m_mon_aware_state.wary_counter > 0;
}

bool Actor::is_player_aware_of_me() const
{
    return m_mon_aware_state.player_aware_of_me_counter > 0;
}

bool Actor::has_ai(const AiId id) const
{
    return m_data->ai[(size_t)id];
}

}  // namespace actor
