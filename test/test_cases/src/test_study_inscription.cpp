// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include <memory>

#include "actor.hpp"
#include "array2.hpp"
#include "catch.hpp"
#include "game.hpp"
#include "map.hpp"
#include "pos.hpp"
#include "property_data.hpp"
#include "property_factory.hpp"
#include "property_handler.hpp"
#include "state.hpp"
#include "terrain.hpp"
#include "terrain_data.hpp"
#include "terrain_factory.hpp"
#include "test_utils.hpp"

namespace
{
class TestGameState : public State
{
public:
    StateId id() const override
    {
        return StateId::game;
    }
};

}  // namespace

// Places an inscribed pillar next to the player, sets the light/dark state of the player's
// position, and has the player bump the pillar. Returns true if the inscription was studied.
static bool bump_inscribed_pillar(const bool is_player_pos_dark, const bool is_player_pos_lit)
{
    const P player_pos = map::g_player->m_pos;
    const P pillar_pos = player_pos.with_x_offset(1);

    terrain::Terrain* const pillar = terrain::make(terrain::Id::pillar, pillar_pos);
    pillar->set_inscribed();
    map::set_terrain(pillar);

    map::g_seen.at(pillar_pos) = true;
    map::g_dark.at(player_pos) = is_player_pos_dark;
    map::g_light.at(player_pos) = is_player_pos_lit;

    REQUIRE(pillar->can_be_studied());

    pillar->bump(*map::g_player);

    return !map::g_terrain.at(pillar_pos)->can_be_studied();
}

// Places a monolith next to the player, sets the dark state of the player's position, and has the
// player bump the monolith. Returns true if the monolith was activated (the player gained XP).
//
// NOTE: The light map is recalculated when bumping the monolith, so the player position cannot be
// lit by the test here.
static bool bump_monolith(const bool is_player_pos_dark)
{
    const P player_pos = map::g_player->m_pos;
    const P monolith_pos = player_pos.with_x_offset(1);

    terrain::Terrain* const monolith = terrain::make(terrain::Id::monolith, monolith_pos);
    map::set_terrain(monolith);

    map::g_dark.at(player_pos) = is_player_pos_dark;

    const int xp_before = game::xp_accumulated();

    monolith->bump(*map::g_player);

    return game::xp_accumulated() > xp_before;
}

TEST_CASE("Cannot study inscription when standing in darkness")
{
    test_utils::init_all();
    states::push(std::make_unique<TestGameState>());

    SECTION("Dark position")
    {
        REQUIRE(!bump_inscribed_pillar(true, false));
    }

    SECTION("Dark but lit position")
    {
        REQUIRE(bump_inscribed_pillar(true, true));
    }

    SECTION("Not dark position")
    {
        REQUIRE(bump_inscribed_pillar(false, false));
    }

    SECTION("Dark position with darkvision")
    {
        map::g_player->m_properties.apply(prop::make(prop::Id::darkvision));

        REQUIRE(bump_inscribed_pillar(true, false));
    }

    states::pop_all();
    test_utils::cleanup_all();
}

TEST_CASE("Cannot study inscription with the cannot read curse")
{
    test_utils::init_all();
    states::push(std::make_unique<TestGameState>());

    map::g_player->m_properties.apply(prop::make(prop::Id::cannot_read_curse));

    // Not dark, so darkness does not prevent studying
    REQUIRE(!bump_inscribed_pillar(false, false));

    states::pop_all();
    test_utils::cleanup_all();
}

TEST_CASE("Cannot activate monolith when unable to read")
{
    test_utils::init_all();
    states::push(std::make_unique<TestGameState>());

    SECTION("Dark position")
    {
        REQUIRE(!bump_monolith(true));
    }

    SECTION("Not dark position")
    {
        REQUIRE(bump_monolith(false));
    }

    SECTION("Dark position with darkvision")
    {
        map::g_player->m_properties.apply(prop::make(prop::Id::darkvision));

        REQUIRE(bump_monolith(true));
    }

    SECTION("Not dark position with the cannot read curse")
    {
        map::g_player->m_properties.apply(prop::make(prop::Id::cannot_read_curse));

        REQUIRE(!bump_monolith(false));
    }

    states::pop_all();
    test_utils::cleanup_all();
}
