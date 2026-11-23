// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "actor.hpp"
#include "actor_factory.hpp"
#include "actor_see.hpp"
#include "catch.hpp"
#include "direction.hpp"
#include "game_time.hpp"
#include "global.hpp"
#include "inventory.hpp"
#include "item.hpp"
#include "item_data.hpp"
#include "item_factory.hpp"
#include "item_rod.hpp"
#include "map.hpp"
#include "misc.hpp"
#include "player_bon.hpp"
#include "pos.hpp"
#include "property_data.hpp"
#include "property_factory.hpp"
#include "property_handler.hpp"
#include "terrain.hpp"
#include "terrain_door.hpp"
#include "terrain_factory.hpp"
#include "test_utils.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static std::vector<item::Id> all_rod_ids()
{
    std::vector<item::Id> ids;

    for (const item::ItemData& d : item::g_data) {
        if (d.type == ItemType::rod) {
            ids.push_back(d.id);
        }
    }

    return ids;
}

static std::unique_ptr<rod::Rod> make_rod(const item::Id id)
{
    return std::unique_ptr<rod::Rod>(
        static_cast<rod::Rod*>(item::make(id)));
}

static ConsumeItem activate(rod::Rod& rod)
{
    // Activating a rod passes the turn (if the rod is actually used)
    game_time::g_allow_tick = true;

    return rod.activate(map::g_player);
}

// The remaining charge time is only shown for identified rods, so use forced
// identification to always see it
static std::string charge_info(const rod::Rod& rod)
{
    return rod.name_info_str(ItemNameIdentified::force_identified);
}

static void apply_to_player(const prop::Id id)
{
    map::g_player->m_properties.apply(prop::make(id));
}

static bool player_has(const prop::Id id)
{
    return map::g_player->m_properties.has(id);
}

static terrain::Door* put_closed_door(const P& pos)
{
    auto* const door =
        static_cast<terrain::Door*>(
            terrain::make(terrain::Id::door, pos));

    door->init_type_and_state(
        terrain::DoorType::wood,
        terrain::DoorSpawnState::closed);

    map::update_terrain(door);

    return door;
}

static rod::Rod* put_rod_in_backpack(const item::Id id)
{
    auto* const rod = static_cast<rod::Rod*>(item::make(id));

    map::g_player->m_inv.put_in_backpack(rod);

    return rod;
}

// Activates a carried rod, and returns the number of standard turns until it
// is fully charged again
static int activate_and_wait_until_charged(rod::Rod& rod)
{
    // Only to stop the test if the rod never finishes charging
    const int max_nr_turns = 100000;

    const int turn_activated = game_time::turn_nr();

    activate(rod);

    REQUIRE(!charge_info(rod).empty());

    std::string prev_charge_info;

    while (!charge_info(rod).empty()) {
        // The countdown progresses every turn
        REQUIRE(charge_info(rod) != prev_charge_info);

        prev_charge_info = charge_info(rod);

        game_time::g_allow_tick = true;
        game_time::tick();

        REQUIRE((game_time::turn_nr() - turn_activated) < max_nr_turns);
    }

    return game_time::turn_nr() - turn_activated;
}

// -----------------------------------------------------------------------------
// Test cases
// -----------------------------------------------------------------------------
TEST_CASE("Rods have unique fake names until identified")
{
    test_utils::init_all();

    const std::vector<item::Id> rod_ids = all_rod_ids();

    REQUIRE(!rod_ids.empty());

    std::set<std::string> fake_names;
    std::set<std::string> real_names;

    for (const item::Id id : rod_ids) {
        CAPTURE((int)id);

        const auto rod = make_rod(id);

        const std::string real_name = rod->real_name();

        REQUIRE(!real_name.empty());
        REQUIRE(!rod->data().is_identified);

        const std::string fake_name =
            rod->name(ItemNameType::plain, ItemNameInfo::none);

        // The fake name must not give away what the rod does
        REQUIRE(fake_name.find(real_name) == std::string::npos);

        rod->identify(Verbose::no);

        REQUIRE(rod->data().is_identified);

        const std::string identified_name =
            rod->name(ItemNameType::plain, ItemNameInfo::none);

        REQUIRE(identified_name != fake_name);
        REQUIRE(identified_name.find(real_name) != std::string::npos);

        fake_names.insert(fake_name);
        real_names.insert(real_name);
    }

    REQUIRE(fake_names.size() == rod_ids.size());
    REQUIRE(real_names.size() == rod_ids.size());

    test_utils::cleanup_all();
}

TEST_CASE("Activating a rod without noticeable effect marks it as tried")
{
    test_utils::init_all();

    // The player is not bound in any way, so Unbinding has no effect
    const auto rod = make_rod(item::Id::rod_unbinding);

    REQUIRE(rod->name_info_str(ItemNameIdentified::use_item_status).empty());
    REQUIRE(charge_info(*rod).empty());

    const int turn_before = game_time::turn_nr();

    REQUIRE(activate(*rod) == ConsumeItem::no);

    REQUIRE(game_time::turn_nr() == turn_before + 1);

    REQUIRE(!rod->data().is_identified);
    REQUIRE(rod->data().is_tried);
    REQUIRE(rod->name_info_str(ItemNameIdentified::use_item_status) == "(Tried)");

    // Charging started even though the player does not know what it does
    REQUIRE(!charge_info(*rod).empty());

    test_utils::cleanup_all();
}

TEST_CASE("Rod recharge time")
{
    test_utils::init_all();

    const int turns_std =
        activate_and_wait_until_charged(
            *put_rod_in_backpack(item::Id::rod_unbinding));

    const int turns_cloud_minds =
        activate_and_wait_until_charged(
            *put_rod_in_backpack(item::Id::rod_cloud_minds));

    REQUIRE(turns_std > 0);
    REQUIRE(turns_cloud_minds > 0);

    // Cloud Minds recharges faster than standard rods
    REQUIRE(turns_cloud_minds < turns_std);

    // Electrically Inclined halves the recharge time
    player_bon::pick_trait(TraitId::elec_incl);

    REQUIRE(
        activate_and_wait_until_charged(
            *put_rod_in_backpack(item::Id::rod_unbinding)) ==
        (turns_std / 2));

    REQUIRE(
        activate_and_wait_until_charged(
            *put_rod_in_backpack(item::Id::rod_cloud_minds)) ==
        (turns_cloud_minds / 2));

    test_utils::cleanup_all();
}

TEST_CASE("Rods only recharge while carried")
{
    test_utils::init_all();

    auto* const carried_rod = put_rod_in_backpack(item::Id::rod_unbinding);

    const int recharge_turns = activate_and_wait_until_charged(*carried_rod);

    // Fully charged - the rod works again
    apply_to_player(prop::Id::entangled);

    activate(*carried_rod);

    REQUIRE(!player_has(prop::Id::entangled));

    // A rod which is not carried does not recharge
    const auto rod_not_carried = make_rod(item::Id::rod_unbinding);

    activate(*rod_not_carried);

    const std::string charge_info_before = charge_info(*rod_not_carried);

    REQUIRE(!charge_info_before.empty());

    for (int i = 0; i < recharge_turns; ++i) {
        game_time::g_allow_tick = true;
        game_time::tick();
    }

    REQUIRE(charge_info(*rod_not_carried) == charge_info_before);

    test_utils::cleanup_all();
}

TEST_CASE("Rods have no effect while charging")
{
    test_utils::init_all();

    SECTION("Identified rods cannot be used while charging")
    {
        const auto rod = make_rod(item::Id::rod_unbinding);

        apply_to_player(prop::Id::entangled);

        activate(*rod);

        REQUIRE(rod->data().is_identified);
        REQUIRE(!player_has(prop::Id::entangled));

        const std::string charge_info_before = charge_info(*rod);

        REQUIRE(!charge_info_before.empty());

        apply_to_player(prop::Id::entangled);

        const int turn_before = game_time::turn_nr();

        REQUIRE(activate(*rod) == ConsumeItem::no);

        // The player knows that the rod is charging - no turn is wasted
        REQUIRE(game_time::turn_nr() == turn_before);
        REQUIRE(player_has(prop::Id::entangled));
        REQUIRE(charge_info(*rod) == charge_info_before);
    }

    SECTION("Unidentified rods can be used while charging, but do nothing")
    {
        const auto rod = make_rod(item::Id::rod_unbinding);

        // No noticeable effect - stays unidentified
        activate(*rod);

        REQUIRE(!rod->data().is_identified);

        const std::string charge_info_before = charge_info(*rod);

        REQUIRE(!charge_info_before.empty());

        apply_to_player(prop::Id::entangled);

        const int turn_before = game_time::turn_nr();

        activate(*rod);

        // The player does not know that the rod is charging - a turn is
        // wasted
        REQUIRE(game_time::turn_nr() == turn_before + 1);
        REQUIRE(player_has(prop::Id::entangled));
        REQUIRE(!rod->data().is_identified);
        REQUIRE(charge_info(*rod) == charge_info_before);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Rod of Unbinding")
{
    test_utils::init_all();

    const std::vector<prop::Id> bonds = {
        prop::Id::entangled,
        prop::Id::gripped,
        prop::Id::nailed,
        prop::Id::stuck,
        prop::Id::slowed,
    };

    for (const prop::Id id : bonds) {
        apply_to_player(id);

        REQUIRE(player_has(id));
    }

    const auto rod = make_rod(item::Id::rod_unbinding);

    activate(*rod);

    for (const prop::Id id : bonds) {
        REQUIRE(!player_has(id));
    }

    REQUIRE(rod->data().is_identified);

    test_utils::cleanup_all();
}

TEST_CASE("Rod of Cloud Minds")
{
    test_utils::init_all();

    actor::Actor* const mon =
        actor::make(
            "MON_CULTIST",
            map::g_player->m_pos.with_x_offset(3));

    mon->m_mon_aware_state.aware_counter = 100;
    mon->m_mon_aware_state.wary_counter = 100;

    const auto rod = make_rod(item::Id::rod_cloud_minds);

    activate(*rod);

    REQUIRE(mon->m_mon_aware_state.aware_counter == 0);
    REQUIRE(mon->m_mon_aware_state.wary_counter == 0);
    REQUIRE(rod->data().is_identified);

    test_utils::cleanup_all();
}

TEST_CASE("Rod of Deafening")
{
    test_utils::init_all();

    const P& player_pos = map::g_player->m_pos;

    // The effect range is at least two times the FOV radius
    actor::Actor* const mon_near =
        actor::make(
            "MON_CULTIST",
            player_pos.with_x_offset(g_fov_radi_int * 2));

    // The effect range is at most three times the FOV radius
    actor::Actor* const mon_far =
        actor::make(
            "MON_CULTIST",
            player_pos.with_x_offset(-(g_fov_radi_int * 3 + 1)));

    const auto rod = make_rod(item::Id::rod_deafening);

    activate(*rod);

    REQUIRE(mon_near->m_properties.has(prop::Id::deaf));
    REQUIRE(!mon_far->m_properties.has(prop::Id::deaf));
    REQUIRE(!player_has(prop::Id::deaf));

    test_utils::cleanup_all();
}

TEST_CASE("Rod of Gateways")
{
    test_utils::init_all();

    const auto rod = make_rod(item::Id::rod_door_creation);

    SECTION("A door is created in an adjacent wall")
    {
        const P wall_pos = map::g_player->m_pos.with_y_offset(-1);

        map::update_terrain(terrain::make(terrain::Id::wall, wall_pos));

        map::g_seen.at(wall_pos) = true;

        activate(*rod);

        const terrain::Terrain* const t = map::g_terrain.at(wall_pos);

        REQUIRE(t->id() == terrain::Id::door);
        REQUIRE(!static_cast<const terrain::Door*>(t)->is_open());
        REQUIRE(rod->data().is_identified);

        // Nothing else was changed around the player
        for (const P& d : dir_utils::g_dir_list) {
            const P p = map::g_player->m_pos + d;

            if (p != wall_pos) {
                REQUIRE(map::g_terrain.at(p)->id() == terrain::Id::floor);
            }
        }
    }

    SECTION("Nothing happens without adjacent walls")
    {
        activate(*rod);

        for (const P& d : dir_utils::g_dir_list) {
            const P p = map::g_player->m_pos + d;

            REQUIRE(map::g_terrain.at(p)->id() == terrain::Id::floor);
        }

        REQUIRE(!rod->data().is_identified);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Rod of Opening")
{
    test_utils::init_all();

    const auto rod = make_rod(item::Id::rod_opening);

    const P& player_pos = map::g_player->m_pos;

    SECTION("Seen doors are opened")
    {
        const P door_pos = player_pos.with_x_offset(3);

        const auto* const door = put_closed_door(door_pos);

        map::g_seen.at(door_pos) = true;

        activate(*rod);

        REQUIRE(door->is_open());
        REQUIRE(rod->data().is_identified);
    }

    SECTION("Unseen doors are not opened")
    {
        const P door_pos = player_pos.with_x_offset(3);

        const auto* const door = put_closed_door(door_pos);

        map::g_seen.at(door_pos) = false;

        activate(*rod);

        REQUIRE(!door->is_open());
        REQUIRE(!rod->data().is_identified);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Rod of Shockwave")
{
    test_utils::init_all();

    const P& player_pos = map::g_player->m_pos;

    actor::Actor* const mon =
        actor::make(
            "MON_CULTIST",
            player_pos.with_x_offset(1));

    const auto rod = make_rod(item::Id::rod_shockwave);

    activate(*rod);

    // The monster is either killed, or knocked away from the player
    REQUIRE(
        (!mon->is_alive() ||
         !is_pos_adj(player_pos, mon->m_pos, true)));

    REQUIRE(rod->data().is_identified);

    test_utils::cleanup_all();
}

TEST_CASE("Use Rod of Shockwave to kill monsters which spawn new monsters on death")
{
    test_utils::init_all();

    // Carrion worms split into new worms when killed
    std::vector<actor::Actor*> worms;

    for (const P& d : dir_utils::g_dir_list) {
        actor::Actor* const worm =
            actor::make(
                "MON_CARRION_WORM",
                map::g_player->m_pos + d);

        // Make sure the worm is killed by the shock wave
        worm->m_hp = 1;

        worms.push_back(worm);
    }

    const size_t nr_actors_before = game_time::g_actors.size();

    // Make sure that any new actor reallocates the actor vector, so that the
    // shock wave must handle monsters being added while it hits creatures
    game_time::g_actors.shrink_to_fit();

    const auto rod = make_rod(item::Id::rod_shockwave);

    activate(*rod);

    for (const actor::Actor* const worm : worms) {
        REQUIRE(!worm->is_alive());
    }

    REQUIRE(game_time::g_actors.size() > nr_actors_before);
    REQUIRE(map::g_player->is_alive());

    test_utils::cleanup_all();
}

TEST_CASE("Rod of Mist")
{
    test_utils::init_all();

    const auto rod = make_rod(item::Id::rod_mist);

    activate(*rod);

    const terrain::Terrain* const mob =
        map::first_mob_at_pos(map::g_player->m_pos);

    REQUIRE(mob);
    REQUIRE(mob->id() == terrain::Id::mist);
    REQUIRE(rod->data().is_identified);

    test_utils::cleanup_all();
}

TEST_CASE("Rod of Displacement")
{
    test_utils::init_all();

    const P pos_before = map::g_player->m_pos;

    const auto rod = make_rod(item::Id::rod_displacement);

    activate(*rod);

    const P& pos_after = map::g_player->m_pos;

    REQUIRE(pos_after != pos_before);
    REQUIRE(king_dist(pos_before, pos_after) <= g_fov_radi_int - 1);
    REQUIRE(rod->data().is_identified);

    test_utils::cleanup_all();
}

TEST_CASE("Rod of Sleep")
{
    test_utils::init_all();

    const auto rod = make_rod(item::Id::rod_hypno);

    SECTION("A seen hostile creature is put to sleep")
    {
        actor::Actor* const mon =
            actor::make(
                "MON_CULTIST",
                map::g_player->m_pos.with_x_offset(2));

        map::update_vision();

        REQUIRE(actor::can_player_see_actor(*mon));

        activate(*rod);

        REQUIRE(mon->m_properties.has(prop::Id::fainted));
        REQUIRE(rod->data().is_identified);
    }

    SECTION("Nothing happens without seen hostile creatures")
    {
        map::update_vision();

        activate(*rod);

        REQUIRE(!player_has(prop::Id::fainted));
        REQUIRE(!rod->data().is_identified);
    }

    test_utils::cleanup_all();
}
