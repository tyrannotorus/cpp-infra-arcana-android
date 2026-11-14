// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include <memory>

#include "actor.hpp"
#include "actor_factory.hpp"
#include "catch.hpp"
#include "game_time.hpp"
#include "global.hpp"
#include "item_data.hpp"
#include "item_factory.hpp"
#include "item_scroll.hpp"
#include "map.hpp"
#include "player_bon.hpp"
#include "player_spells.hpp"
#include "pos.hpp"
#include "property_data.hpp"
#include "property_factory.hpp"
#include "property_handler.hpp"
#include "spells.hpp"
#include "terrain.hpp"
#include "terrain_door.hpp"
#include "terrain_factory.hpp"
#include "test_utils.hpp"

TEST_CASE("Test opening spell effect")
{
    test_utils::init_all();

    const P wood_door_pos(3, 3);
    const P warded_door_pos(10, 10);
    const P lever_1_pos(50, 50);
    const P lever_2_pos(75, 75);

    auto* const wood_door =
        static_cast<terrain::Door*>(
            terrain::make(terrain::Id::door, wood_door_pos));

    wood_door->init_type_and_state(
        terrain::DoorType::wood,
        terrain::DoorSpawnState::closed);

    auto* const warded_door =
        static_cast<terrain::Door*>(
            terrain::make(terrain::Id::door, warded_door_pos));

    warded_door->init_type_and_state(
        terrain::DoorType::wood,
        terrain::DoorSpawnState::warded);

    auto* const crystal_1 =
        static_cast<terrain::CrystalKey*>(
            terrain::make(terrain::Id::crystal_key, lever_1_pos));

    auto* const crystal_2 =
        static_cast<terrain::CrystalKey*>(
            terrain::make(terrain::Id::crystal_key, lever_2_pos));

    map::update_terrain(wood_door);
    map::update_terrain(warded_door);
    map::update_terrain(crystal_1);
    map::update_terrain(crystal_2);

    crystal_1->set_linked_door(*warded_door);
    crystal_2->set_linked_door(*warded_door);
    crystal_1->add_sibbling(crystal_2);
    crystal_2->add_sibbling(crystal_1);

    REQUIRE(!wood_door->is_open());
    REQUIRE(!warded_door->is_open());
    REQUIRE(crystal_1->is_active());
    REQUIRE(crystal_2->is_active());

    const terrain::DidOpen did_open_wood_door =
        spells::run_opening_spell_effect_at(
            wood_door_pos,
            SpellSkill::master);

    REQUIRE(did_open_wood_door == terrain::DidOpen::yes);

    REQUIRE(wood_door->is_open());
    REQUIRE(!warded_door->is_open());
    REQUIRE(crystal_1->is_active());
    REQUIRE(crystal_2->is_active());

    const terrain::DidOpen did_open_warded_door =
        spells::run_opening_spell_effect_at(
            warded_door_pos,
            SpellSkill::master);

    REQUIRE(did_open_warded_door == terrain::DidOpen::yes);

    REQUIRE(wood_door->is_open());
    REQUIRE(map::g_terrain.at(warded_door_pos)->id() != terrain::Id::door);
    REQUIRE(!crystal_1->is_active());
    REQUIRE(!crystal_2->is_active());
}

TEST_CASE("Test spell bonuses for learned spells")
{
    test_utils::init_all();

    auto& player = *map::g_player;

    player.m_pos.set(5, 5);

    player_spells::learn_spell(SpellId::heal, Verbose::no);

    REQUIRE(player_spells::is_spell_learned(SpellId::heal));

    REQUIRE(
        player_spells::spell_skill(SpellId::heal) ==
        SpellSkill::basic);

    // With altar bonus
    map::update_terrain(
        terrain::make(
            terrain::Id::altar,
            player.m_pos.with_x_offset(1)));

    REQUIRE(
        player_spells::spell_skill(SpellId::heal) ==
        SpellSkill::expert);

    // With eruditon bonus
    player.m_properties.apply(prop::make(prop::Id::erudition));

    REQUIRE(
        player_spells::spell_skill(SpellId::heal) ==
        SpellSkill::master);

    // Remove altar bonus
    map::update_terrain(
        terrain::make(
            terrain::Id::wall,
            player.m_pos.with_x_offset(1)));

    REQUIRE(
        player_spells::spell_skill(SpellId::heal) ==
        SpellSkill::expert);

    // Necronomicon bonus
    map::g_player->m_inv.put_in_backpack(
        item::make(item::Id::necronomicon));

    REQUIRE(
        player_spells::spell_skill(SpellId::heal) ==
        SpellSkill::master);

    // Re-add the altar bonus
    map::update_terrain(
        terrain::make(
            terrain::Id::altar,
            player.m_pos.with_x_offset(1)));

    REQUIRE(
        player_spells::spell_skill(SpellId::heal) ==
        SpellSkill::transcendent);

    // Increase spell skill to master level
    player_spells::incr_spell_skill(SpellId::heal, Verbose::no);
    player_spells::incr_spell_skill(SpellId::heal, Verbose::no);

    REQUIRE(
        player_spells::spell_skill(SpellId::heal) ==
        SpellSkill::transcendent);

    // Remove necronomicon
    map::g_player->m_inv.drop_all_non_intrinsic(map::g_player->m_pos);

    // Even with intrinsic master level + erudition + altar, the total skill
    // should still only be master without necronomicon.
    REQUIRE(
        player_spells::spell_skill(SpellId::heal) ==
        SpellSkill::master);
}

TEST_CASE("Test spell bonuses for manuscripts")
{
    // TODO: Add check for Transcendent level casting (with Necronomicon).

    // NOTE: There is no functionality to get a spell skill from a scroll,
    // so instead we actually cast the spell and check the effect. This is
    // somewhat ugly though since it depends on game design.

    test_utils::init_all();

    auto& player = *map::g_player;

    player.m_pos.set(5, 5);

    auto* const item = item::make(item::Id::scroll_heal);
    auto* const scroll = static_cast<scroll::Scroll*>(item);

    // Casting healing from manuscript (expert level) should clear
    // poisoning, but not deafness.
    player.m_properties.apply(prop::make(prop::Id::poisoned));
    player.m_properties.apply(prop::make(prop::Id::deaf));

    REQUIRE(player.m_properties.has(prop::Id::poisoned));
    REQUIRE(player.m_properties.has(prop::Id::deaf));

    scroll->activate(map::g_player);

    REQUIRE(!player.m_properties.has(prop::Id::poisoned));
    REQUIRE(player.m_properties.has(prop::Id::deaf));

    // Casting healing from manuscript at altar (master level) should clear
    // both poisoning and deafness.
    map::update_terrain(
        terrain::make(
            terrain::Id::altar,
            player.m_pos.with_x_offset(1)));

    player.m_properties.apply(prop::make(prop::Id::poisoned));
    player.m_properties.apply(prop::make(prop::Id::deaf));

    game_time::g_allow_tick = true;

    scroll->activate(map::g_player);

    REQUIRE(!player.m_properties.has(prop::Id::poisoned));
    REQUIRE(!player.m_properties.has(prop::Id::deaf));

    // Remove the altar
    map::update_terrain(
        terrain::make(
            terrain::Id::wall,
            player.m_pos.with_x_offset(1)));

    // Casting healing from manuscript with erudition (master level) should
    // clear both poisoning and deafness.
    player.m_properties.apply(prop::make(prop::Id::erudition));

    player.m_properties.apply(prop::make(prop::Id::poisoned));
    player.m_properties.apply(prop::make(prop::Id::deaf));

    game_time::g_allow_tick = true;

    scroll->activate(map::g_player);

    REQUIRE(!player.m_properties.has(prop::Id::poisoned));
    REQUIRE(!player.m_properties.has(prop::Id::deaf));
}

TEST_CASE("Test spell shield")
{
    test_utils::init_all();

    map::update_terrain(terrain::make(terrain::Id::floor, {10, 10}));
    map::update_terrain(terrain::make(terrain::Id::floor, {11, 10}));

    map::g_player->m_pos.set(10, 10);

    SECTION("Temporary spell shield")
    {
        auto* const mon = actor::make("MON_ZOMBIE", {11, 10});

        map::update_vision();

        mon->m_properties.apply(prop::make(prop::Id::r_spell));

        const auto* const darkbolt = spells::make(SpellId::darkbolt);

        REQUIRE(mon->m_properties.has(prop::Id::r_spell));

        darkbolt->run_effect(map::g_player, SpellSkill::basic, {}, PlayerAwareOfCast::yes);

        REQUIRE(mon->m_hp == actor::max_hp(*mon));
        REQUIRE(!mon->m_properties.has(prop::Id::r_spell));

        darkbolt->run_effect(map::g_player, SpellSkill::basic, {}, PlayerAwareOfCast::yes);

        REQUIRE(mon->m_hp < actor::max_hp(*mon));
        REQUIRE(!mon->m_properties.has(prop::Id::r_spell));
    }

    SECTION("Natural spell shield")
    {
        auto* const mon = actor::make("MON_KHAGA", {11, 10});

        map::update_vision();

        const auto* const darkbolt = spells::make(SpellId::darkbolt);

        REQUIRE(mon->m_properties.has(prop::Id::r_spell));

        darkbolt->run_effect(map::g_player, SpellSkill::basic, {}, PlayerAwareOfCast::yes);

        REQUIRE(mon->m_hp == actor::max_hp(*mon));
        REQUIRE(mon->m_properties.has(prop::Id::r_spell));

        darkbolt->run_effect(map::g_player, SpellSkill::basic, {}, PlayerAwareOfCast::yes);

        REQUIRE(mon->m_hp == actor::max_hp(*mon));
        REQUIRE(mon->m_properties.has(prop::Id::r_spell));
    }
}

TEST_CASE("Monsters only cast cancellation to remove effects that can be cancelled")
{
    test_utils::init_all();

    map::update_terrain(terrain::make(terrain::Id::floor, {10, 10}));

    // The monster is unaware of the player, so only its own negative effects matter.
    auto* const mon = actor::make("MON_CULTIST_PRIEST", {10, 10});

    // Enough spirit that the spell cost can never kill the monster.
    mon->m_sp = 100;

    const std::unique_ptr<const Spell> cancellation(spells::make(SpellId::cancellation));

    REQUIRE(!cancellation->allow_mon_cast_now(*mon, {}, SpellSkill::basic));

    prop::Prop* const light_sensitive = prop::make(prop::Id::light_sensitive);

    bool expect_cancelled = false;

    SECTION("Permanent negative effect")
    {
        light_sensitive->set_indefinite();

        expect_cancelled = false;
    }

    SECTION("Temporary negative effect")
    {
        light_sensitive->set_duration(10);

        expect_cancelled = true;
    }

    mon->m_properties.apply(light_sensitive);

    REQUIRE(mon->m_properties.has(prop::Id::light_sensitive));

    REQUIRE(
        cancellation->allow_mon_cast_now(*mon, {}, SpellSkill::basic) ==
        expect_cancelled);

    game_time::g_allow_tick = true;

    cancellation->cast(mon, SpellSkill::basic, SpellSrc::learned, {});

    REQUIRE(actor::is_alive(*mon));

    REQUIRE(
        mon->m_properties.has(prop::Id::light_sensitive) ==
        !expect_cancelled);

    test_utils::cleanup_all();
}

static void init_doomed_caster()
{
    auto& player = *map::g_player;

    // Exorcists never trigger random spell side effects, which could otherwise alter the map,
    // spawn monsters, or harm the player.
    player_bon::pick_bg(Bg::exorcist);

    // Enough spirit that the spell cost can never kill the player.
    player.m_base_max_sp = 100;

    // Prevent shock from accumulating over many casts.
    prop::Prop* const r_shock = prop::make(prop::Id::r_shock);
    r_shock->set_indefinite();
    player.m_properties.apply(r_shock);

    // Doomed gives a chance to fail casting intrinsic spells and reading manuscripts.
    prop::Prop* const doomed = prop::make(prop::Id::doomed);
    doomed->set_indefinite();
    player.m_properties.apply(doomed);
}

TEST_CASE("Miscasting a spell spends a turn, but costs no spirit")
{
    test_utils::init_all();

    init_doomed_caster();

    auto& player = *map::g_player;

    // NOTE: Bless cannot be used here, since Blessed ends Doomed.
    const std::unique_ptr<const Spell> see_invis(spells::make(SpellId::see_invis));

    int nr_miscasts = 0;
    int nr_successful_casts = 0;

    for (int i = 0; (i < 1000) && (nr_miscasts < 3); ++i) {
        player.m_sp = actor::max_sp(player);
        player.m_properties.end_prop(prop::Id::see_invis);

        const int turn_before = game_time::turn_nr();

        game_time::g_allow_tick = true;

        see_invis->cast(&player, SpellSkill::basic, SpellSrc::learned, {});

        REQUIRE(player.m_properties.has(prop::Id::doomed));
        REQUIRE(game_time::turn_nr() == (turn_before + 1));

        if (player.m_properties.has(prop::Id::see_invis)) {
            ++nr_successful_casts;

            REQUIRE(player.m_sp < actor::max_sp(player));
        }
        else {
            ++nr_miscasts;

            REQUIRE(player.m_sp == actor::max_sp(player));
        }
    }

    REQUIRE(nr_miscasts == 3);
    REQUIRE(nr_successful_casts > 0);

    test_utils::cleanup_all();
}

TEST_CASE("Focused player never miscasts")
{
    test_utils::init_all();

    init_doomed_caster();

    auto& player = *map::g_player;

    const std::unique_ptr<const Spell> see_invis(spells::make(SpellId::see_invis));

    for (int i = 0; i < 200; ++i) {
        prop::Prop* const focused = prop::make(prop::Id::meditative_focused);
        focused->set_indefinite();
        player.m_properties.apply(focused);

        player.m_sp = actor::max_sp(player);
        player.m_properties.end_prop(prop::Id::see_invis);

        const int turn_before = game_time::turn_nr();

        // Allow ticking, so that an unexpected tick fails the turn check below instead of
        // triggering an assert.
        game_time::g_allow_tick = true;

        see_invis->cast(&player, SpellSkill::basic, SpellSrc::learned, {});

        REQUIRE(player.m_properties.has(prop::Id::doomed));
        REQUIRE(player.m_properties.has(prop::Id::see_invis));
        REQUIRE(!player.m_properties.has(prop::Id::meditative_focused));
        REQUIRE(game_time::turn_nr() == turn_before);
    }

    test_utils::cleanup_all();
}

TEST_CASE("Failing to read a manuscript spends a turn, but does not consume it")
{
    test_utils::init_all();

    init_doomed_caster();

    auto& player = *map::g_player;

    const std::unique_ptr<item::Item> scroll(item::make(item::Id::scroll_see_invis));

    int nr_failures = 0;
    int nr_successful_reads = 0;

    for (int i = 0; (i < 1000) && (nr_failures < 3); ++i) {
        player.m_properties.end_prop(prop::Id::see_invis);

        const int turn_before = game_time::turn_nr();

        game_time::g_allow_tick = true;

        const ConsumeItem consumed = scroll->activate(&player);

        REQUIRE(player.m_properties.has(prop::Id::doomed));
        REQUIRE(game_time::turn_nr() == (turn_before + 1));

        if (player.m_properties.has(prop::Id::see_invis)) {
            ++nr_successful_reads;

            REQUIRE(consumed == ConsumeItem::yes);
        }
        else {
            ++nr_failures;

            REQUIRE(consumed == ConsumeItem::no);
        }
    }

    REQUIRE(nr_failures == 3);
    REQUIRE(nr_successful_reads > 0);

    test_utils::cleanup_all();
}

TEST_CASE("Focused player never fails to read a manuscript")
{
    test_utils::init_all();

    init_doomed_caster();

    auto& player = *map::g_player;

    const std::unique_ptr<item::Item> scroll(item::make(item::Id::scroll_see_invis));

    for (int i = 0; i < 200; ++i) {
        prop::Prop* const focused = prop::make(prop::Id::meditative_focused);
        focused->set_indefinite();
        player.m_properties.apply(focused);

        player.m_properties.end_prop(prop::Id::see_invis);

        const int turn_before = game_time::turn_nr();

        // Allow ticking, so that an unexpected tick fails the turn check below instead of
        // triggering an assert.
        game_time::g_allow_tick = true;

        const ConsumeItem consumed = scroll->activate(&player);

        REQUIRE(consumed == ConsumeItem::yes);
        REQUIRE(player.m_properties.has(prop::Id::doomed));
        REQUIRE(player.m_properties.has(prop::Id::see_invis));
        REQUIRE(!player.m_properties.has(prop::Id::meditative_focused));
        REQUIRE(game_time::turn_nr() == turn_before);
    }

    test_utils::cleanup_all();
}
