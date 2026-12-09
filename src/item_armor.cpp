// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "item_armor.hpp"

#include <algorithm>
#include <cmath>

#include "actor.hpp"
#include "debug.hpp"
#include "item_data.hpp"
#include "map.hpp"
#include "msg_log.hpp"
#include "player_bon.hpp"
#include "property.hpp"
#include "property_data.hpp"
#include "property_factory.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static int calc_durability_dmg(
    const int dmg,
    const item::ItemData& armor_data,
    const actor::Actor& actor_carrying)
{
    // Damage factor
    const auto dmg_db = double(dmg);

    // Armor durability factor
    const double df = armor_data.armor.dmg_to_durability_factor;

    // Scaling factor
    const double k = 1.6;

    // Armor lasts twice as long for War Vets
    double war_vet_k = 1.0;

    if (actor::is_player(&actor_carrying) && player_bon::is_bg(Bg::war_vet)) {
        war_vet_k = 0.5;
    }

    return (int)round(dmg_db * df * k * war_vet_k);
}

// -----------------------------------------------------------------------------
// item
// -----------------------------------------------------------------------------
namespace item
{
Armor::Armor(ItemData* const item_data) :
    Item(item_data) {}

void Armor::hit(const int dmg)
{
    const int ap_before = armor_points();

    ASSERT(m_actor_carrying);

    m_durability -= calc_durability_dmg(dmg, *m_data, *m_actor_carrying);

    m_durability = std::max(0, m_durability);

    const int ap_after = armor_points();

    if ((ap_after < ap_before) && (ap_after != 0)) {
        const std::string armor_name = name(ItemNameType::plain);

        msg_log::add("My " + armor_name + " is damaged!", colors::msg_note());
    }
}

std::string Armor::name_info_str(const ItemNameIdentified id_type) const
{
    (void)id_type;

    const int ap = armor_points();

    const std::string ap_str = std::to_string(std::max(1, ap));

    return "(" + ap_str + " armor)";
}

void ArmorAsbSuit::on_equip_hook(const Verbose verbose)
{
    (void)verbose;

    prop::Prop* prop_r_fire = prop::make(prop::Id::r_fire);
    prop::Prop* prop_r_elec = prop::make(prop::Id::r_elec);

    prop_r_fire->set_indefinite();
    prop_r_elec->set_indefinite();

    add_carrier_prop(prop_r_fire, Verbose::no);
    add_carrier_prop(prop_r_elec, Verbose::no);
}

void ArmorAsbSuit::on_unequip_hook()
{
    clear_carrier_props();
}

void ArmorMiGo::on_equip_hook(const Verbose verbose)
{
    if (verbose == Verbose::yes) {
        msg_log::add(
            "The armor joins with my skin!",
            colors::text(),
            MsgInterruptPlayer::no,
            MorePromptOnMsg::yes);

        actor::incr_player_shock(12.0, ShockSrc::use_strange_item);
    }
}

}  // namespace item
