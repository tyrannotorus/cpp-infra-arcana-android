// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include <string>

#include "actor.hpp"
#include "actor_factory.hpp"
#include "actor_player_state.hpp"
#include "catch.hpp"
#include "game_time.hpp"
#include "global.hpp"
#include "item.hpp"
#include "item_data.hpp"
#include "item_factory.hpp"
#include "map.hpp"
#include "marker.hpp"
#include "pos.hpp"
#include "property_data.hpp"
#include "property_factory.hpp"
#include "property_handler.hpp"
#include "spells.hpp"
#include "terrain.hpp"
#include "terrain_data.hpp"
#include "terrain_door.hpp"
#include "terrain_factory.hpp"
#include "test_utils.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
// Creates a door without placing it on the map (the caller owns it).
static terrain::Door* make_door(
    const P& pos,
    const terrain::DoorType type,
    const terrain::DoorSpawnState state)
{
    auto* const door = static_cast<terrain::Door*>(terrain::make(terrain::Id::door, pos));

    // Gates are never allowed to have a mimic (they cannot be secret).
    if (type != terrain::DoorType::gate) {
        door->set_mimic_terrain(terrain::make(terrain::Id::wall, pos));
    }

    door->init_type_and_state(type, state);

    return door;
}

static terrain::Door* put_door(
    const P& pos,
    const terrain::DoorType type,
    const terrain::DoorSpawnState state)
{
    terrain::Door* const door = make_door(pos, type, state);

    map::update_terrain(door);

    return door;
}

static terrain::Id terrain_id_at(const P& pos)
{
    return map::g_terrain.at(pos)->id();
}

static void try_open(terrain::Door& door, actor::Actor& actor)
{
    game_time::g_allow_tick = true;
    door.actor_try_open(actor);
}

static void try_close(terrain::Door& door, actor::Actor& actor)
{
    game_time::g_allow_tick = true;
    door.actor_try_close(actor);
}

static bool try_jam(terrain::Door& door, actor::Actor& actor)
{
    game_time::g_allow_tick = true;
    return door.actor_try_jam(actor);
}

static void kick(terrain::Door& door, actor::Actor& actor, const int dmg)
{
    door.hit(DmgType::kicking, &actor, actor.m_pos, dmg);
}

// -----------------------------------------------------------------------------
// Test cases
// -----------------------------------------------------------------------------
TEST_CASE("Doors are initialized according to the spawn state")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);

    struct Expected
    {
        terrain::DoorSpawnState state;
        bool is_open;
        bool is_stuck;
        bool is_hidden;
        bool is_warded;
    };

    const Expected expected_list[] = {
        {terrain::DoorSpawnState::open, true, false, false, false},
        {terrain::DoorSpawnState::closed, false, false, false, false},
        {terrain::DoorSpawnState::stuck, false, true, false, false},
        {terrain::DoorSpawnState::secret, false, false, true, false},
        {terrain::DoorSpawnState::secret_and_stuck, false, true, true, false},
        {terrain::DoorSpawnState::warded, false, false, false, true},
    };

    for (const Expected& e : expected_list) {
        const terrain::Door* const door = put_door(pos, terrain::DoorType::wood, e.state);

        CAPTURE((int)e.state);

        REQUIRE(door->is_open() == e.is_open);
        REQUIRE(door->is_stuck() == e.is_stuck);
        REQUIRE(door->is_hidden() == e.is_hidden);
        REQUIRE(door->is_warded() == e.is_warded);

        // The player never starts out knowing that a door is stuck.
        REQUIRE(!door->is_known_stuck());
    }

    test_utils::cleanup_all();
}

TEST_CASE("Random door spawn states respect door type restrictions")
{
    test_utils::init_all();

    // A deep level, to make secret doors more common.
    map::g_dlvl = 30;

    const P pos = map::g_player->m_pos.with_x_offset(1);

    for (int i = 0; i < 2000; ++i) {
        terrain::Door* const gate =
            make_door(pos, terrain::DoorType::gate, terrain::DoorSpawnState::any);
        terrain::Door* const metal =
            make_door(pos, terrain::DoorType::metal, terrain::DoorSpawnState::any);
        terrain::Door* const wood =
            make_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::any);

        REQUIRE(!gate->is_hidden());
        REQUIRE(!metal->is_stuck());

        // Random doors are never warded.
        REQUIRE(!gate->is_warded());
        REQUIRE(!metal->is_warded());
        REQUIRE(!wood->is_warded());

        delete gate;
        delete metal;
        delete wood;
    }

    test_utils::cleanup_all();
}

TEST_CASE("Door passability depends on door type and open state")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);

    for (const terrain::DoorType type :
         {terrain::DoorType::wood, terrain::DoorType::metal, terrain::DoorType::gate}) {
        CAPTURE((int)type);

        {
            const terrain::Door* const door = put_door(pos, type, terrain::DoorSpawnState::open);

            REQUIRE(door->is_walkable());
            REQUIRE(door->is_los_passable());
            REQUIRE(door->is_projectile_passable());
            REQUIRE(door->is_smoke_passable());
        }

        {
            const terrain::Door* const door = put_door(pos, type, terrain::DoorSpawnState::closed);

            // Gates can be seen and shot through, but not walked through.
            const bool is_gate = (type == terrain::DoorType::gate);

            REQUIRE(!door->is_walkable());
            REQUIRE(door->is_los_passable() == is_gate);
            REQUIRE(door->is_projectile_passable() == is_gate);
            REQUIRE(door->is_smoke_passable() == is_gate);
        }
    }

    test_utils::cleanup_all();
}

TEST_CASE("Some creatures can move through closed doors")
{
    test_utils::init_all();

    const P door_pos = map::g_player->m_pos.with_x_offset(1);
    const P mon_pos = door_pos.with_x_offset(1);

    actor::Actor* const mon = actor::make("MON_ZOMBIE", mon_pos);

    SECTION("Normal creatures can only pass open doors")
    {
        for (const terrain::DoorType type :
             {terrain::DoorType::wood, terrain::DoorType::metal, terrain::DoorType::gate}) {
            const terrain::Door* const closed =
                put_door(door_pos, type, terrain::DoorSpawnState::closed);

            REQUIRE(!closed->can_move(*mon));

            const terrain::Door* const open =
                put_door(door_pos, type, terrain::DoorSpawnState::open);

            REQUIRE(open->can_move(*mon));
        }
    }

    SECTION("Ethereal and ooze creatures pass all closed doors")
    {
        const prop::Id prop_id =
            GENERATE(prop::Id::ethereal, prop::Id::ooze);

        mon->m_properties.apply(prop::make(prop_id));

        for (const terrain::DoorType type :
             {terrain::DoorType::wood, terrain::DoorType::metal, terrain::DoorType::gate}) {
            const terrain::Door* const door =
                put_door(door_pos, type, terrain::DoorSpawnState::closed);

            REQUIRE(door->can_move(*mon));
        }
    }

    SECTION("Small crawling creatures pass closed gates only")
    {
        mon->m_properties.apply(prop::make(prop::Id::small_crawling));

        const terrain::Door* door =
            put_door(door_pos, terrain::DoorType::gate, terrain::DoorSpawnState::closed);

        REQUIRE(door->can_move(*mon));

        door = put_door(door_pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        REQUIRE(!door->can_move(*mon));

        door = put_door(door_pos, terrain::DoorType::metal, terrain::DoorSpawnState::closed);

        REQUIRE(!door->can_move(*mon));
    }

    test_utils::cleanup_all();
}

TEST_CASE("Opening doors")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);
    actor::Actor& player = *map::g_player;

    SECTION("A seeing player opens a closed door")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        map::g_seen.at(pos) = true;

        try_open(*door, player);

        REQUIRE(door->is_open());
    }

    SECTION("Stuck doors cannot be opened")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::stuck);

        map::g_seen.at(pos) = true;

        try_open(*door, player);

        REQUIRE(!door->is_open());
        REQUIRE(door->is_stuck());
    }

    SECTION("A blind player sometimes fails to open a door")
    {
        player.m_properties.apply(prop::make(prop::Id::blind));

        bool tested_success = false;
        bool tested_fail = false;

        for (int i = 0; (i < 1000) && !(tested_success && tested_fail); ++i) {
            terrain::Door* const door =
                put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

            try_open(*door, player);

            if (door->is_open()) {
                tested_success = true;
            }
            else {
                tested_fail = true;
            }
        }

        REQUIRE(tested_success);
        REQUIRE(tested_fail);
    }

    SECTION("A monster opening a secret door reveals it")
    {
        const P mon_pos = pos.with_x_offset(1);

        actor::Actor* const mon = actor::make("MON_ZOMBIE", mon_pos);

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret);

        try_open(*door, *mon);

        REQUIRE(door->is_open());
        REQUIRE(!door->is_hidden());
    }

    test_utils::cleanup_all();
}

TEST_CASE("Closing doors")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);
    actor::Actor& player = *map::g_player;

    terrain::Door* const door =
        put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::open);

    map::g_seen.at(pos) = true;

    SECTION("A seeing player closes an open door")
    {
        try_close(*door, player);

        REQUIRE(!door->is_open());
    }

    SECTION("An item in the doorway blocks closing")
    {
        map::g_items.at(pos) = item::make(item::Id::dagger);

        try_close(*door, player);

        REQUIRE(door->is_open());
    }

    SECTION("A creature in the doorway blocks closing")
    {
        actor::make("MON_ZOMBIE", pos);

        try_close(*door, player);

        REQUIRE(door->is_open());
    }

    SECTION("A destroyed creature in the doorway does not block closing")
    {
        actor::Actor* const mon = actor::make("MON_ZOMBIE", pos);

        mon->m_state = ActorState::destroyed;

        try_close(*door, player);

        REQUIRE(!door->is_open());
    }

    SECTION("A door being opened by a living creature cannot be closed")
    {
        actor::Actor* const mon = actor::make("MON_ZOMBIE", pos.with_x_offset(1));

        door->open(mon);

        REQUIRE(door->actor_currently_opening() == mon);

        try_close(*door, player);

        REQUIRE(door->is_open());

        // When the opener is dead, the door can be closed again.
        mon->m_state = ActorState::corpse;

        try_close(*door, player);

        REQUIRE(!door->is_open());
        REQUIRE(door->actor_currently_opening() == nullptr);
    }

    SECTION("A blind player sometimes fails to close a door")
    {
        player.m_properties.apply(prop::make(prop::Id::blind));

        bool tested_success = false;
        bool tested_fail = false;

        for (int i = 0; (i < 1000) && !(tested_success && tested_fail); ++i) {
            terrain::Door* const blind_door =
                put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::open);

            map::g_seen.at(pos) = false;

            try_close(*blind_door, player);

            if (blind_door->is_open()) {
                tested_fail = true;
            }
            else {
                tested_success = true;
            }
        }

        REQUIRE(tested_success);
        REQUIRE(tested_fail);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Jamming doors")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);
    actor::Actor& player = *map::g_player;

    SECTION("The player jams a closed door, and knows that it is stuck")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        map::g_seen.at(pos) = true;

        REQUIRE(try_jam(*door, player));

        REQUIRE(door->is_stuck());
        REQUIRE(door->is_known_stuck());

        try_open(*door, player);

        REQUIRE(!door->is_open());
    }

    SECTION("A blind player remembers the jammed door")
    {
        player.m_properties.apply(prop::make(prop::Id::blind));

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        map::g_seen.at(pos) = false;

        REQUIRE(!map::g_terrain_memory.at(pos).appearance.is_defined());

        REQUIRE(try_jam(*door, player));

        const map::PlayerMemoryTerrain& memory = map::g_terrain_memory.at(pos);

        REQUIRE(memory.id == terrain::Id::door);
        REQUIRE(memory.appearance.tile == door->tile());
        REQUIRE(memory.appearance.character == door->character());
    }

    SECTION("A monster jamming a door does not inform the player")
    {
        actor::Actor* const mon = actor::make("MON_ZOMBIE", pos.with_x_offset(1));

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        REQUIRE(try_jam(*door, *mon));

        REQUIRE(door->is_stuck());
        REQUIRE(!door->is_known_stuck());
    }

    SECTION("Open, secret, and metal doors cannot be jammed")
    {
        terrain::Door* door = put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::open);

        REQUIRE(!try_jam(*door, player));
        REQUIRE(!door->is_stuck());

        door = put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret);

        REQUIRE(!try_jam(*door, player));
        REQUIRE(!door->is_stuck());

        door = put_door(pos, terrain::DoorType::metal, terrain::DoorSpawnState::closed);

        REQUIRE(!try_jam(*door, player));
        REQUIRE(!door->is_stuck());
    }

    SECTION("Warded doors cannot be jammed")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::warded);

        REQUIRE(!try_jam(*door, player));
        REQUIRE(!door->is_stuck());
        REQUIRE(door->is_warded());

        REQUIRE(!CtrlObjJamDoor().can_control(*door, SpellSkill::basic));
    }

    SECTION("A jammed unwarded door becomes a regular jammed wooden door")
    {
        // Jammed by the player (iron spike), or by Control Object.
        const bool use_ctrl_obj = GENERATE(false, true);

        const auto do_jam = [&](terrain::Door& door) {
            if (use_ctrl_obj) {
                door.jam(&player);
            }
            else {
                REQUIRE(try_jam(door, player));
            }
        };

        terrain::Door* const unwarded =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::warded);

        unwarded->remove_ward();

        REQUIRE(CtrlObjJamDoor().can_control(*unwarded, SpellSkill::basic));

        do_jam(*unwarded);

        const P ref_pos = map::g_player->m_pos.with_y_offset(1);

        terrain::Door* const ref =
            put_door(ref_pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        do_jam(*ref);

        REQUIRE(unwarded->is_stuck());
        REQUIRE(unwarded->is_known_stuck());
        REQUIRE(!unwarded->is_warded());

        REQUIRE(unwarded->name(Article::a) == ref->name(Article::a));
        REQUIRE(unwarded->tile() == ref->tile());
        REQUIRE(unwarded->character() == ref->character());
        REQUIRE(unwarded->color() == ref->color());
        REQUIRE(
            unwarded->minimap_appearance()->legend_text ==
            ref->minimap_appearance()->legend_text);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Bashing doors")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);
    actor::Actor& player = *map::g_player;

    // High enough to make any player bash attempt with a non-zero chance
    // succeed.
    const int overwhelming_dmg = 1000;

    SECTION("The player can bash down wooden doors and gates")
    {
        const terrain::DoorType type = GENERATE(terrain::DoorType::wood, terrain::DoorType::gate);

        terrain::Door* const door = put_door(pos, type, terrain::DoorSpawnState::closed);

        map::g_seen.at(pos) = true;

        kick(*door, player, overwhelming_dmg);

        REQUIRE(terrain_id_at(pos) == terrain::Id::rubble_low);
    }

    SECTION("The player cannot bash down a seen metal door")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::metal, terrain::DoorSpawnState::closed);

        map::g_seen.at(pos) = true;

        kick(*door, player, overwhelming_dmg);

        REQUIRE(terrain_id_at(pos) == terrain::Id::door);
    }

    SECTION("The player cannot bash down a secret door")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret);

        map::g_seen.at(pos) = true;

        kick(*door, player, overwhelming_dmg);

        REQUIRE(terrain_id_at(pos) == terrain::Id::door);
        REQUIRE(door->is_hidden());
    }

    SECTION("A weakened player cannot bash down doors physically")
    {
        player.m_properties.apply(prop::make(prop::Id::weakened));

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        map::g_seen.at(pos) = true;

        kick(*door, player, overwhelming_dmg);

        REQUIRE(terrain_id_at(pos) == terrain::Id::door);
    }

    SECTION("A weakened player can still break doors with Control Object")
    {
        player.m_properties.apply(prop::make(prop::Id::weakened));

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        map::g_seen.at(pos) = true;

        door->hit(
            DmgType::control_object_spell,
            &player,
            pos,
            overwhelming_dmg);

        REQUIRE(terrain_id_at(pos) == terrain::Id::rubble_low);
    }

    SECTION("Monsters never bash down metal doors")
    {
        actor::Actor* const mon = actor::make("MON_ZOMBIE", pos.with_x_offset(1));

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::metal, terrain::DoorSpawnState::closed);

        for (int i = 0; i < 1000; ++i) {
            kick(*door, *mon, overwhelming_dmg);

            REQUIRE(terrain_id_at(pos) == terrain::Id::door);
        }
    }

    SECTION("Weakened monsters never bash down doors")
    {
        actor::Actor* const mon = actor::make("MON_ZOMBIE", pos.with_x_offset(1));

        mon->m_properties.apply(prop::make(prop::Id::weakened));

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        for (int i = 0; i < 1000; ++i) {
            kick(*door, *mon, overwhelming_dmg);

            REQUIRE(terrain_id_at(pos) == terrain::Id::door);
        }
    }

    SECTION("Monsters can eventually bash down heavily jammed doors")
    {
        actor::Actor* const mon = actor::make("MON_ZOMBIE", pos.with_x_offset(1));

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        for (int i = 0; i < 100; ++i) {
            door->jam(mon);
        }

        bool is_destroyed = false;

        for (int i = 0; (i < 100000) && !is_destroyed; ++i) {
            kick(*door, *mon, 1);

            is_destroyed = (terrain_id_at(pos) == terrain::Id::rubble_low);
        }

        REQUIRE(is_destroyed);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Doors hit by different damage types")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);

    SECTION("Explosions and pure damage destroy all door types")
    {
        const DmgType dmg_type = GENERATE(DmgType::explosion, DmgType::pure);

        for (const terrain::DoorType type :
             {terrain::DoorType::wood, terrain::DoorType::metal, terrain::DoorType::gate}) {
            terrain::Door* const door = put_door(pos, type, terrain::DoorSpawnState::closed);

            door->hit(dmg_type, nullptr, pos, 1);

            REQUIRE(terrain_id_at(pos) == terrain::Id::rubble_low);
        }
    }

    SECTION("Shotgun blasts destroy closed wooden doors and gates")
    {
        const terrain::DoorType type = GENERATE(terrain::DoorType::wood, terrain::DoorType::gate);

        terrain::Door* const door = put_door(pos, type, terrain::DoorSpawnState::closed);

        door->hit(DmgType::shotgun, nullptr, pos, 1);

        REQUIRE(terrain_id_at(pos) == terrain::Id::rubble_low);
    }

    SECTION("Shotgun blasts do not destroy metal doors or open doors")
    {
        terrain::Door* door =
            put_door(pos, terrain::DoorType::metal, terrain::DoorSpawnState::closed);

        door->hit(DmgType::shotgun, nullptr, pos, 1);

        REQUIRE(terrain_id_at(pos) == terrain::Id::door);

        door = put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::open);

        door->hit(DmgType::shotgun, nullptr, pos, 1);

        REQUIRE(terrain_id_at(pos) == terrain::Id::door);
    }

    SECTION("Fire ignites wooden doors, and reveals secret doors")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret);

        door->hit(DmgType::fire, nullptr, pos, 1);

        REQUIRE(door->is_burning());
        REQUIRE(!door->is_hidden());
    }

    SECTION("Fire does not ignite metal doors or warded doors")
    {
        terrain::Door* door =
            put_door(pos, terrain::DoorType::metal, terrain::DoorSpawnState::closed);

        door->hit(DmgType::fire, nullptr, pos, 1);

        REQUIRE(!door->is_burning());

        door = put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::warded);

        door->hit(DmgType::fire, nullptr, pos, 1);

        REQUIRE(!door->is_burning());
        REQUIRE(door->is_warded());
    }

    SECTION("A door that has burned down becomes burned rubble")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        REQUIRE(door->on_finished_burning() == WasDestroyed::yes);

        const terrain::Terrain* const t = map::g_terrain.at(pos);

        REQUIRE(t->id() == terrain::Id::rubble_low);
        REQUIRE(t->m_burn_state == terrain::BurnState::has_burned);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Warded doors")
{
    test_utils::init_all();

    const P door_pos = map::g_player->m_pos.with_x_offset(1);
    const P crystal_pos = map::g_player->m_pos.with_x_offset(-1);

    actor::Actor& player = *map::g_player;

    terrain::Door* const door =
        put_door(door_pos, terrain::DoorType::wood, terrain::DoorSpawnState::warded);

    auto* const crystal =
        static_cast<terrain::CrystalKey*>(
            terrain::make(terrain::Id::crystal_key, crystal_pos));

    crystal->set_linked_door(*door);

    map::update_terrain(crystal);

    REQUIRE(crystal->is_active());

    map::g_seen.at(door_pos) = true;

    SECTION("Opening a warded door destroys it and punishes the player")
    {
        const double shock_before = actor::player_state::g_shock;

        try_open(*door, player);

        REQUIRE(terrain_id_at(door_pos) == terrain::Id::rubble_low);
        REQUIRE(!crystal->is_active());
        REQUIRE(actor::player_state::g_shock > shock_before);
    }

    SECTION("Bumping a warded door and confirming the query triggers the ward")
    {
        door->bump(player);

        REQUIRE(terrain_id_at(door_pos) == terrain::Id::rubble_low);
        REQUIRE(!crystal->is_active());
    }

    SECTION("Deactivating the crystal removes the ward")
    {
        crystal->deactivate();

        REQUIRE(!door->is_warded());

        try_open(*door, player);

        REQUIRE(terrain_id_at(door_pos) == terrain::Id::door);
        REQUIRE(door->is_open());
    }

    SECTION("Destroying a warded door unlinks the crystal")
    {
        map::update_terrain(terrain::make(terrain::Id::floor, door_pos));

        REQUIRE(crystal->is_linked_to(nullptr));
    }

    test_utils::cleanup_all();
}

TEST_CASE("Revealing secret doors")
{
    test_utils::init_all();

    SECTION("Revealing an adjacent secret stuck door also reveals that it is stuck")
    {
        const P pos = map::g_player->m_pos.with_x_offset(1);

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret_and_stuck);

        door->reveal(terrain::PrintRevealMsg::no);

        REQUIRE(!door->is_hidden());
        REQUIRE(door->is_known_stuck());
    }

    SECTION("Revealing a distant secret stuck door does not reveal that it is stuck")
    {
        const P pos = map::g_player->m_pos.with_x_offset(3);

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret_and_stuck);

        door->reveal(terrain::PrintRevealMsg::no);

        REQUIRE(!door->is_hidden());
        REQUIRE(!door->is_known_stuck());
    }

    test_utils::cleanup_all();
}

TEST_CASE("Bumping into doors")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);
    actor::Actor& player = *map::g_player;

    SECTION("Bumping a seen closed door opens it")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        map::g_seen.at(pos) = true;

        game_time::g_allow_tick = true;
        door->bump(player);

        REQUIRE(door->is_open());
    }

    SECTION("Bumping a secret door does not open or reveal it")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret);

        map::g_seen.at(pos) = true;

        door->bump(player);

        REQUIRE(!door->is_open());
        REQUIRE(door->is_hidden());
    }

    SECTION("Blindly bumping a stuck door reveals that it is stuck")
    {
        player.m_properties.apply(prop::make(prop::Id::blind));

        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::stuck);

        map::g_seen.at(pos) = false;

        door->bump(player);

        REQUIRE(!door->is_open());
        REQUIRE(door->is_known_stuck());
    }

    test_utils::cleanup_all();
}

TEST_CASE("Doors opened and closed by levers")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);

    terrain::Door* const door =
        put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::secret_and_stuck);

    REQUIRE(door->open(nullptr) == terrain::DidOpen::yes);

    REQUIRE(door->is_open());
    REQUIRE(!door->is_hidden());
    REQUIRE(!door->is_stuck());

    REQUIRE(door->close(nullptr) == terrain::DidClose::yes);

    REQUIRE(!door->is_open());

    test_utils::cleanup_all();
}

TEST_CASE("Door names")
{
    test_utils::init_all();

    const P pos = map::g_player->m_pos.with_x_offset(1);
    actor::Actor& player = *map::g_player;

    SECTION("Wooden doors")
    {
        terrain::Door* door = put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::open);

        REQUIRE(door->name(Article::a) == "an open wooden door");
        REQUIRE(door->name(Article::the) == "the open wooden door");

        door = put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        REQUIRE(door->name(Article::a) == "a wooden door");
        REQUIRE(door->name(Article::the) == "the wooden door");

        REQUIRE(try_jam(*door, player));

        REQUIRE(door->name(Article::a) == "a stuck wooden door");
        REQUIRE(door->name(Article::the) == "the stuck wooden door");

        door = put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::closed);

        door->hit(DmgType::fire, nullptr, pos, 1);

        REQUIRE(door->name(Article::a) == "a burning wooden door");
        REQUIRE(door->name(Article::the) == "the burning wooden door");
    }

    SECTION("Metal doors")
    {
        terrain::Door* door =
            put_door(pos, terrain::DoorType::metal, terrain::DoorSpawnState::open);

        REQUIRE(door->name(Article::a) == "an open metal door");

        door = put_door(pos, terrain::DoorType::metal, terrain::DoorSpawnState::closed);

        REQUIRE(door->name(Article::a) == "a metal door");
    }

    SECTION("Gates")
    {
        terrain::Door* door = put_door(pos, terrain::DoorType::gate, terrain::DoorSpawnState::open);

        REQUIRE(door->name(Article::a) == "an open barred gate");

        door = put_door(pos, terrain::DoorType::gate, terrain::DoorSpawnState::closed);

        REQUIRE(door->name(Article::a) == "a barred gate");

        REQUIRE(try_jam(*door, player));

        REQUIRE(door->name(Article::a) == "a stuck barred gate");
    }

    SECTION("Warded and unwarded doors")
    {
        terrain::Door* const door =
            put_door(pos, terrain::DoorType::wood, terrain::DoorSpawnState::warded);

        REQUIRE(door->name(Article::a) == "a warded door");

        door->remove_ward();

        REQUIRE(door->name(Article::a) == "an unwarded door");
        REQUIRE(door->name(Article::the) == "the unwarded door");

        REQUIRE(try_jam(*door, player));

        REQUIRE(door->name(Article::a) == "a stuck wooden door");
        REQUIRE(door->name(Article::the) == "the stuck wooden door");
    }

    test_utils::cleanup_all();
}
