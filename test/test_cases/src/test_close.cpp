// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "actor.hpp"
#include "catch.hpp"
#include "close.hpp"
#include "game_time.hpp"
#include "inventory.hpp"
#include "item_data.hpp"
#include "item_factory.hpp"
#include "map.hpp"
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
static terrain::Door* put_door(
    const P& pos,
    const terrain::DoorType type,
    const terrain::DoorSpawnState state)
{
    auto* const door = static_cast<terrain::Door*>(terrain::make(terrain::Id::door, pos));

    door->set_mimic_terrain(terrain::make(terrain::Id::wall, pos));

    door->init_type_and_state(type, state);

    map::update_terrain(door);

    return door;
}

static int nr_spikes()
{
    return map::g_player->m_inv.item_stack_size_in_backpack(item::Id::iron_spike);
}

static void set_nr_spikes(const int nr)
{
    Inventory& inv = map::g_player->m_inv;

    while (inv.has_item_in_backpack(item::Id::iron_spike)) {
        inv.decr_item_type_in_backpack(item::Id::iron_spike);
    }

    if (nr > 0) {
        inv.put_in_backpack(item::make(item::Id::iron_spike, nr));
    }
}

// Returns true if the attempt passed the turn (assumes the player is the only
// actor, so that each tick is one standard turn).
static bool try_close_or_jam_passes_turn(const P& pos)
{
    const int turn_before = game_time::turn_nr();

    game_time::g_allow_tick = true;

    close::player_try_close_or_jam_at(pos);

    return game_time::turn_nr() != turn_before;
}

// -----------------------------------------------------------------------------
// Test cases
// -----------------------------------------------------------------------------
TEST_CASE("Closing or jamming unseen positions always takes time")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);

    map::g_player->m_properties.apply(prop::make(prop::Id::blind));

    map::g_seen.at(pos) = false;

    SECTION("No door, without spikes")
    {
        set_nr_spikes(0);

        map::update_terrain(terrain::make(terrain::Id::wall, pos));

        REQUIRE(try_close_or_jam_passes_turn(pos));
    }

    SECTION("No door, with spikes")
    {
        set_nr_spikes(3);

        map::update_terrain(terrain::make(terrain::Id::wall, pos));

        REQUIRE(try_close_or_jam_passes_turn(pos));
        REQUIRE(nr_spikes() == 3);
    }

    SECTION("Secret door, with spikes")
    {
        set_nr_spikes(3);

        const terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret);

        REQUIRE(try_close_or_jam_passes_turn(pos));
        REQUIRE(door->is_hidden());
        REQUIRE(!door->is_stuck());
        REQUIRE(nr_spikes() == 3);
    }

    SECTION("Closed door, without spikes")
    {
        set_nr_spikes(0);

        const terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        REQUIRE(try_close_or_jam_passes_turn(pos));
        REQUIRE(!door->is_stuck());
    }

    SECTION("Closed door, with spikes")
    {
        set_nr_spikes(3);

        const terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        REQUIRE(try_close_or_jam_passes_turn(pos));
        REQUIRE(door->is_stuck());
        REQUIRE(nr_spikes() == 2);
    }

    SECTION("Closed metal door, with spikes")
    {
        set_nr_spikes(3);

        const terrain::Door* const door =
            put_door(pos, terrain::DoorType::metal, terrain::DoorSpawnState::closed);

        REQUIRE(try_close_or_jam_passes_turn(pos));
        REQUIRE(!door->is_stuck());
        REQUIRE(nr_spikes() == 3);
    }

    SECTION("Open door blocked by an item")
    {
        const terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::open);

        map::g_items.at(pos) = item::make(item::Id::dagger);

        REQUIRE(try_close_or_jam_passes_turn(pos));
        REQUIRE(door->is_open());
    }

    test_utils::cleanup_all();
}

TEST_CASE("Blindly touching a closed door that cannot be jammed remembers it")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);

    map::g_player->m_properties.apply(prop::make(prop::Id::blind));

    struct Setup
    {
        terrain::DoorType type;
        terrain::DoorSpawnState state;
        int nr_spikes;
    };

    const Setup setup =
        GENERATE(
            Setup {terrain::DoorType::wood, terrain::DoorSpawnState::closed, 0},
            Setup {terrain::DoorType::metal, terrain::DoorSpawnState::closed, 3},
            Setup {terrain::DoorType::wood, terrain::DoorSpawnState::warded, 3});

    set_nr_spikes(setup.nr_spikes);

    const terrain::Door* const door = put_door(pos, setup.type, setup.state);

    map::g_seen.at(pos) = false;

    REQUIRE(!map::g_terrain_memory.at(pos).appearance.is_defined());

    REQUIRE(try_close_or_jam_passes_turn(pos));
    REQUIRE(!door->is_stuck());
    REQUIRE(nr_spikes() == setup.nr_spikes);

    const map::PlayerMemoryTerrain& memory = map::g_terrain_memory.at(pos);

    REQUIRE(memory.id == terrain::Id::door);
    REQUIRE(memory.appearance.tile == door->tile());
    REQUIRE(memory.appearance.character == door->character());

    test_utils::cleanup_all();
}

TEST_CASE("Closing or jamming seen positions")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);

    map::g_seen.at(pos) = true;

    SECTION("Nothing to close or jam does not take time")
    {
        set_nr_spikes(3);

        map::update_terrain(terrain::make(terrain::Id::wall, pos));

        REQUIRE(!try_close_or_jam_passes_turn(pos));
        REQUIRE(nr_spikes() == 3);
    }

    SECTION("Secret doors are treated as nothing to close or jam")
    {
        set_nr_spikes(3);

        const terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret);

        REQUIRE(!try_close_or_jam_passes_turn(pos));
        REQUIRE(door->is_hidden());
        REQUIRE(!door->is_stuck());
        REQUIRE(nr_spikes() == 3);
    }

    SECTION("Trying to jam a door without spikes does not take time")
    {
        set_nr_spikes(0);

        const terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        REQUIRE(!try_close_or_jam_passes_turn(pos));
        REQUIRE(!door->is_stuck());
    }

    SECTION("Jamming a door uses a spike and takes time")
    {
        set_nr_spikes(3);

        const terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        REQUIRE(try_close_or_jam_passes_turn(pos));
        REQUIRE(door->is_stuck());
        REQUIRE(door->is_known_stuck());
        REQUIRE(nr_spikes() == 2);
    }

    test_utils::cleanup_all();
}
