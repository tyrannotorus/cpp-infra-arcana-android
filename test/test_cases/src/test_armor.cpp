// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

// NOTE: These tests intentionally avoid exact durability values, so that the
// durability formula and the armor data can be tuned without updating tests.

#include <cstddef>
#include <vector>

#include "actor.hpp"
#include "actor_factory.hpp"
#include "actor_hit.hpp"
#include "catch.hpp"
#include "global.hpp"
#include "inventory.hpp"
#include "item_armor.hpp"
#include "item_data.hpp"
#include "item_factory.hpp"
#include "map.hpp"
#include "player_bon.hpp"
#include "pos.hpp"
#include "test_utils.hpp"

// Highest damage of a single hit used for measuring durability loss
static const int s_max_dmg = 60;

static void remove_worn_armor(actor::Actor& actor)
{
    if (actor.m_inv.has_item_in_slot(SlotId::body)) {
        actor.m_inv.remove_item_in_slot(SlotId::body, true);
    }
}

static item::Armor* wear_fresh_armor(actor::Actor& actor, const item::Id id)
{
    remove_worn_armor(actor);

    auto* const armor = static_cast<item::Armor*>(item::make(id));

    actor.m_inv.put_in_slot(SlotId::body, armor, Verbose::no);

    armor->set_max_durability();

    return armor;
}

static int hp_lost_from_hit(actor::Actor& actor, const int dmg, const DmgType dmg_type)
{
    const int hp_before = actor.m_hp;

    actor::hit(actor, dmg, dmg_type, nullptr, AllowWound::no);

    return hp_before - actor.m_hp;
}

// Durability lost by a fresh Leather Jacket for a single hit of each damage
// value from 1 to s_max_dmg (the vector is indexed by damage, index 0 unused).
static std::vector<int> leather_jacket_durability_losses(actor::Actor& actor)
{
    std::vector<int> losses((size_t)s_max_dmg + 1, 0);

    for (int dmg = 1; dmg <= s_max_dmg; ++dmg) {
        auto* const armor = wear_fresh_armor(actor, item::Id::armor_leather_jacket);

        const int durability_before = armor->durability();

        armor->hit(dmg);

        losses[(size_t)dmg] = durability_before - armor->durability();
    }

    return losses;
}

TEST_CASE("Armor durability loss does not decrease with higher damage")
{
    test_utils::init_all();

    const std::vector<int> losses = leather_jacket_durability_losses(*map::g_player);

    for (int dmg = 1; dmg <= s_max_dmg; ++dmg) {
        REQUIRE(losses[(size_t)dmg] >= 0);

        if (dmg > 1) {
            REQUIRE(losses[(size_t)dmg] >= losses[(size_t)dmg - 1]);
        }
    }

    // A very strong hit must wear the armor
    REQUIRE(losses[(size_t)s_max_dmg] > 0);

    test_utils::cleanup_all();
}

TEST_CASE("Armor with lower damage to durability factor wears slower")
{
    test_utils::init_all();

    auto& armor_data = item::g_data[(size_t)item::Id::armor_leather_jacket];

    const double df_orig = armor_data.armor.dmg_to_durability_factor;

    armor_data.armor.dmg_to_durability_factor = 1.0;

    const std::vector<int> losses_fragile = leather_jacket_durability_losses(*map::g_player);

    armor_data.armor.dmg_to_durability_factor = 0.25;

    const std::vector<int> losses_sturdy = leather_jacket_durability_losses(*map::g_player);

    armor_data.armor.dmg_to_durability_factor = df_orig;

    bool is_any_strictly_lower = false;

    for (int dmg = 1; dmg <= s_max_dmg; ++dmg) {
        const int sturdy = losses_sturdy[(size_t)dmg];
        const int fragile = losses_fragile[(size_t)dmg];

        REQUIRE(sturdy <= fragile);

        if (sturdy < fragile) {
            is_any_strictly_lower = true;
        }
    }

    REQUIRE(is_any_strictly_lower);

    test_utils::cleanup_all();
}

TEST_CASE("War Veteran armor lasts about twice as long")
{
    test_utils::init_all();

    // No background is picked by default - the baseline is a non-War Veteran
    REQUIRE(!player_bon::is_bg(Bg::war_vet));

    const std::vector<int> losses_normal = leather_jacket_durability_losses(*map::g_player);

    player_bon::pick_bg(Bg::war_vet);

    const std::vector<int> losses_war_vet = leather_jacket_durability_losses(*map::g_player);

    bool is_any_ratio_checked = false;

    for (int dmg = 1; dmg <= s_max_dmg; ++dmg) {
        const int normal = losses_normal[(size_t)dmg];
        const int war_vet = losses_war_vet[(size_t)dmg];

        REQUIRE(war_vet <= normal);

        // For hits that wear the armor enough to make rounding insignificant
        // (and not so much that the durability is clamped at zero), the War
        // Veteran should lose half as much durability, give or take one point.
        if ((normal >= 10) && (normal <= 90)) {
            REQUIRE(war_vet * 2 >= normal - 1);
            REQUIRE(war_vet * 2 <= normal + 1);

            is_any_ratio_checked = true;
        }
    }

    REQUIRE(is_any_ratio_checked);

    test_utils::cleanup_all();
}

TEST_CASE("War Veteran armor bonus does not apply to monsters")
{
    test_utils::init_all();

    // No background is picked by default - the baseline is a non-War Veteran
    REQUIRE(!player_bon::is_bg(Bg::war_vet));

    const std::vector<int> losses_player_normal = leather_jacket_durability_losses(*map::g_player);

    player_bon::pick_bg(Bg::war_vet);

    const std::vector<int> losses_player_war_vet = leather_jacket_durability_losses(*map::g_player);

    // Sanity check that the bonus is active for the player in this setup
    REQUIRE(losses_player_war_vet != losses_player_normal);

    actor::Actor* const mon = actor::make("MON_CULTIST", map::g_player->m_pos.with_x_offset(1));

    const std::vector<int> losses_mon = leather_jacket_durability_losses(*mon);

    // The monster wears its armor like a non-War Veteran player
    REQUIRE(losses_mon == losses_player_normal);

    test_utils::cleanup_all();
}

TEST_CASE("Repeated physical hits destroy worn armor")
{
    test_utils::init_all();

    actor::Actor& player = *map::g_player;

    player.m_base_max_hp = 100000;
    player.m_hp = player.m_base_max_hp;

    const item::Armor* armor = wear_fresh_armor(player, item::Id::armor_leather_jacket);

    int durability_before = armor->durability();

    // Bounded, in case the armor is never destroyed.
    for (int i = 0; i < 1000; ++i) {
        actor::hit(player, 10, DmgType::blunt, nullptr, AllowWound::no);

        if (!player.m_inv.has_item_in_slot(SlotId::body)) {
            // The armor was destroyed (and deleted)
            break;
        }

        REQUIRE(armor->durability() <= durability_before);

        durability_before = armor->durability();
    }

    REQUIRE(!player.m_inv.has_item_in_slot(SlotId::body));
    REQUIRE(player.is_alive());

    test_utils::cleanup_all();
}

TEST_CASE("Non-physical damage does not wear armor")
{
    test_utils::init_all();

    actor::Actor& player = *map::g_player;

    player.m_base_max_hp = 100000;
    player.m_hp = player.m_base_max_hp;

    const item::Armor* const armor = wear_fresh_armor(player, item::Id::armor_leather_jacket);

    const int durability_before = armor->durability();

    for (int i = 0; i < (int)DmgType::END; ++i) {
        const auto dmg_type = (DmgType)i;

        if (is_physical_dmg_type(dmg_type)) {
            continue;
        }

        actor::hit(player, 3, dmg_type, nullptr, AllowWound::no);

        REQUIRE(player.m_inv.item_in_slot(SlotId::body) == armor);
        REQUIRE(armor->durability() == durability_before);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Worn armor reduces physical damage taken by its armor points")
{
    test_utils::init_all();

    actor::Actor& player = *map::g_player;

    player.m_base_max_hp = 100000;
    player.m_hp = player.m_base_max_hp;

    for (int i = 0; i < (int)DmgType::END; ++i) {
        const auto dmg_type = (DmgType)i;

        if (!is_physical_dmg_type(dmg_type)) {
            continue;
        }

        remove_worn_armor(player);

        const int ap_without_armor = player.armor_points();

        REQUIRE(ap_without_armor == 0);

        wear_fresh_armor(player, item::Id::armor_iron_suit);

        const int ap_with_armor = player.armor_points();

        REQUIRE(ap_with_armor > ap_without_armor);

        // Strong enough that the armor does not hit the minimum damage of one
        const int dmg = ap_with_armor + 5;

        const int hp_lost_with_armor = hp_lost_from_hit(player, dmg, dmg_type);

        remove_worn_armor(player);

        const int hp_lost_without_armor = hp_lost_from_hit(player, dmg, dmg_type);

        REQUIRE(hp_lost_with_armor < hp_lost_without_armor);

        REQUIRE(
            (hp_lost_without_armor - hp_lost_with_armor) ==
            (ap_with_armor - ap_without_armor));
    }

    test_utils::cleanup_all();
}

TEST_CASE("Armor never reduces physical damage to zero")
{
    test_utils::init_all();

    actor::Actor& player = *map::g_player;

    player.m_base_max_hp = 100000;
    player.m_hp = player.m_base_max_hp;

    wear_fresh_armor(player, item::Id::armor_iron_suit);

    const int ap = player.armor_points();

    REQUIRE(ap > 0);

    // Damage that the armor points fully cover.
    for (int dmg = 1; dmg <= ap; ++dmg) {
        wear_fresh_armor(player, item::Id::armor_iron_suit);

        REQUIRE(hp_lost_from_hit(player, dmg, DmgType::blunt) == 1);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Armor protects with its armor points from before the hit, also when damaged or destroyed")
{
    test_utils::init_all();

    actor::Actor& player = *map::g_player;

    player.m_base_max_hp = 100000;
    player.m_hp = player.m_base_max_hp;

    wear_fresh_armor(player, item::Id::armor_iron_suit);

    const int dmg = player.armor_points() + 5;

    bool is_armor_destroyed = false;

    // Bounded, in case the armor is never destroyed.
    for (int i = 0; i < 1000; ++i) {
        const int ap_before = player.armor_points();

        const int hp_lost = hp_lost_from_hit(player, dmg, DmgType::blunt);

        REQUIRE(hp_lost == (dmg - ap_before));

        if (!player.m_inv.has_item_in_slot(SlotId::body)) {
            // This hit destroyed the armor, but it still protected
            REQUIRE(ap_before > 0);

            is_armor_destroyed = true;

            break;
        }
    }

    REQUIRE(is_armor_destroyed);

    test_utils::cleanup_all();
}

TEST_CASE("Armor does not reduce non-physical damage")
{
    test_utils::init_all();

    actor::Actor& player = *map::g_player;

    player.m_base_max_hp = 100000;
    player.m_hp = player.m_base_max_hp;

    const int dmg = 10;

    for (const DmgType dmg_type : {DmgType::fire, DmgType::electric, DmgType::pure}) {
        remove_worn_armor(player);

        const int hp_lost_without_armor = hp_lost_from_hit(player, dmg, dmg_type);

        REQUIRE(hp_lost_without_armor > 0);

        wear_fresh_armor(player, item::Id::armor_iron_suit);

        REQUIRE(player.armor_points() > 0);

        const int hp_lost_with_armor = hp_lost_from_hit(player, dmg, dmg_type);

        REQUIRE(hp_lost_with_armor == hp_lost_without_armor);
    }

    test_utils::cleanup_all();
}
