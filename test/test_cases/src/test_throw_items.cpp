// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include <algorithm>
#include <string>
#include <vector>

#include "actor.hpp"
#include "actor_data.hpp"
#include "actor_factory.hpp"
#include "actor_see.hpp"
#include "array2.hpp"
#include "catch.hpp"
#include "game_time.hpp"
#include "global.hpp"
#include "item_data.hpp"
#include "item_factory.hpp"
#include "map.hpp"
#include "msg_log.hpp"
#include "pos.hpp"
#include "property_data.hpp"
#include "property_factory.hpp"
#include "property_handler.hpp"
#include "terrain.hpp"
#include "terrain_factory.hpp"
#include "test_utils.hpp"
#include "text_format.hpp"
#include "throwing.hpp"

namespace item
{
class Item;
}  // namespace item

static const std::string s_msg_hit_suffix = " is hit.";

static const std::string s_msg_blindness_potion_fumes =
    "A cloud of blinding fumes is released.";

static const std::string s_msg_blindness_potion_identified =
    "I have identified a Potion of Blindness.";

static std::string msg_shatter_on(const std::string& name_the)
{
    return "The potion shatters on " + name_the + ".";
}

static std::string msg_shatter_on(const actor::Actor& mon)
{
    return msg_shatter_on(mon.name_the());
}

static std::string msg_shatter_on_unseen()
{
    return msg_shatter_on("it");
}

static std::string msg_blinded(const actor::Actor& mon)
{
    return text_format::first_to_upper(mon.name_the()) + " is blinded.";
}

static std::string msg_unaffected(const actor::Actor& mon)
{
    return text_format::first_to_upper(mon.name_the()) + " is unaffected.";
}

static std::vector<std::string> flush_msg_log()
{
    // Hack to immediately clear the log without fading (sends all messages to the history).
    msg_log::more_prompt();

    std::vector<std::string> result;

    for (const auto& msg : msg_log::history()) {
        result.push_back(msg.text());
    }

    return result;
}

static bool has_msg(const std::vector<std::string>& msgs, const std::string& msg)
{
    return std::find(std::cbegin(msgs), std::cend(msgs), msg) != std::cend(msgs);
}

// Returns true if all messages exist, and in the given order.
static bool has_msgs_in_order(
    const std::vector<std::string>& msgs,
    const std::vector<std::string>& expected)
{
    auto it = std::cbegin(msgs);

    for (const auto& msg : expected) {
        it = std::find(it, std::cend(msgs), msg);

        if (it == std::cend(msgs)) {
            return false;
        }

        ++it;
    }

    return true;
}

// Thrown attacks can always miss (critical fails), so keep throwing until the target is hit.
// Returns the messages logged during the throw which hit.
static std::vector<std::string> throw_potion_until_hit(const item::Id id, const P& target)
{
    for (int i = 0; i < 100; ++i) {
        msg_log::init();

        game_time::g_allow_tick = true;

        throwing::throw_item(*map::g_player, target, *item::make(id));

        const std::vector<std::string> msgs = flush_msg_log();

        const bool is_hit =
            std::any_of(
                std::cbegin(msgs),
                std::cend(msgs),
                [](const std::string& msg) {
                    return msg.find(s_msg_hit_suffix) != std::string::npos;
                });

        if (is_hit) {
            return msgs;
        }
    }

    FAIL("Thrown potion never hit the target");

    return {};
}

static bool is_blindness_potion_identified()
{
    return item::g_data[(size_t)item::Id::potion_blindness].is_identified;
}

static actor::Actor* make_durable_mon_near_player(const std::string& mon_id)
{
    auto* const mon = actor::make(mon_id, map::g_player->m_pos.with_x_offset(2));

    // Do not let the potion damage kill the monster.
    mon->m_hp = 1000;

    return mon;
}

TEST_CASE("Throw weapon at wall")
{
    // Throwing a weapon at a wall should make it land in front of the wall,
    // i.e. the last cell it travelled through BEFORE the wall.

    // Setup:
    // . <- Floor                              (5,  7)
    // # <- Wall  --- Aim position             (5,  8)
    // . <- Floor --- Weapon should land here  (5,  9)
    // @ <- Floor --- Origin position          (5, 10)

    test_utils::init_all();

    map::update_terrain(terrain::make(terrain::Id::floor, {5, 7}));
    map::update_terrain(terrain::make(terrain::Id::wall, {5, 8}));
    map::update_terrain(terrain::make(terrain::Id::floor, {5, 9}));
    map::update_terrain(terrain::make(terrain::Id::floor, {5, 10}));

    map::g_player->m_pos = {5, 10};

    auto* item = item::make(item::Id::thr_knife);

    throwing::throw_item(*(map::g_player), {5, 8}, *item);

    REQUIRE(map::g_items.at(5, 9) == item);

    test_utils::cleanup_all();
}

TEST_CASE("Throw potion at monster")
{
    test_utils::init_all();

    map::update_terrain(terrain::make(terrain::Id::floor, {5, 7}));
    map::update_terrain(terrain::make(terrain::Id::floor, {6, 7}));

    map::g_player->m_pos = {5, 7};

    auto* const mon = actor::make("MON_ZOMBIE", {6, 7});

    REQUIRE(!mon->m_properties.has(prop::Id::r_fire));

    bool did_test_r_fire = false;

    // Throw potions at the monster until it is killed, plus one more throw
    // at the corpse
    while (true) {
        bool is_dead = false;

        if (mon->m_state != ActorState::alive) {
            is_dead = true;

            // Clear fire resistance, throwing at the corpse should
            // not re-apply it
            mon->m_properties.end_prop(prop::Id::r_fire);
        }

        game_time::g_allow_tick = true;

        throwing::throw_item(
            *map::g_player,
            {6, 7},
            *item::make(item::Id::potion_resistance));

        if (is_dead) {
            REQUIRE(!mon->m_properties.has(prop::Id::r_fire));
        }
        else {
            // Not dead
            if (mon->m_hp < mon->max_hp()) {
                did_test_r_fire = true;

                REQUIRE(mon->m_properties.has(prop::Id::r_fire));
            }
        }

        if (is_dead) {
            break;
        }
    }

    REQUIRE(did_test_r_fire);
}

TEST_CASE("Throw unidentified blindness potion at seen monster")
{
    test_utils::init_all();

    auto* const mon = make_durable_mon_near_player("MON_ZOMBIE");

    map::update_vision();

    REQUIRE(actor::can_player_see_actor(*mon));
    REQUIRE(!mon->m_properties.is_resisting_prop(prop::Id::blind));
    REQUIRE(!is_blindness_potion_identified());

    const auto msgs = throw_potion_until_hit(item::Id::potion_blindness, mon->m_pos);

    REQUIRE(
        has_msgs_in_order(
            msgs,
            {msg_shatter_on(*mon),
             s_msg_blindness_potion_fumes,
             msg_blinded(*mon),
             s_msg_blindness_potion_identified}));

    REQUIRE(mon->m_properties.has(prop::Id::blind));
    REQUIRE(is_blindness_potion_identified());

    test_utils::cleanup_all();
}

TEST_CASE("Throw unidentified blindness potion at seen monster resisting blindness")
{
    test_utils::init_all();

    auto* const mon = make_durable_mon_near_player("MON_ZEALOT");

    map::update_vision();

    REQUIRE(actor::can_player_see_actor(*mon));
    REQUIRE(mon->m_properties.is_resisting_prop(prop::Id::blind));
    REQUIRE(!is_blindness_potion_identified());

    const auto msgs = throw_potion_until_hit(item::Id::potion_blindness, mon->m_pos);

    // The fumes message tells the player what the potion was, so that the identification
    // makes sense even though the monster was not affected.
    REQUIRE(
        has_msgs_in_order(
            msgs,
            {msg_shatter_on(*mon),
             s_msg_blindness_potion_fumes,
             msg_unaffected(*mon),
             s_msg_blindness_potion_identified}));

    REQUIRE(!mon->m_properties.has(prop::Id::blind));
    REQUIRE(is_blindness_potion_identified());

    test_utils::cleanup_all();
}

TEST_CASE("Throw unidentified blindness potion at invisible monster resisting blindness")
{
    test_utils::init_all();

    auto* const mon = make_durable_mon_near_player("MON_GHOST");

    map::update_vision();

    REQUIRE(map::g_seen.at(mon->m_pos));
    REQUIRE(!actor::can_player_see_actor(*mon));
    REQUIRE(mon->m_properties.is_resisting_prop(prop::Id::blind));
    REQUIRE(!is_blindness_potion_identified());

    const auto msgs = throw_potion_until_hit(item::Id::potion_blindness, mon->m_pos);

    REQUIRE(has_msg(msgs, msg_shatter_on_unseen()));
    REQUIRE(!has_msg(msgs, s_msg_blindness_potion_fumes));
    REQUIRE(!has_msg(msgs, msg_unaffected(*mon)));
    REQUIRE(!has_msg(msgs, s_msg_blindness_potion_identified));

    REQUIRE(!is_blindness_potion_identified());

    test_utils::cleanup_all();
}

TEST_CASE("Throw unidentified blindness potion at invisible monster")
{
    test_utils::init_all();

    auto* const mon = make_durable_mon_near_player("MON_ZOMBIE");

    mon->m_properties.apply(prop::make(prop::Id::invis));

    map::update_vision();

    REQUIRE(map::g_seen.at(mon->m_pos));
    REQUIRE(!actor::can_player_see_actor(*mon));
    REQUIRE(!is_blindness_potion_identified());

    const auto msgs = throw_potion_until_hit(item::Id::potion_blindness, mon->m_pos);

    REQUIRE(has_msg(msgs, msg_shatter_on_unseen()));
    REQUIRE(!has_msg(msgs, s_msg_blindness_potion_fumes));
    REQUIRE(!has_msg(msgs, msg_blinded(*mon)));
    REQUIRE(!has_msg(msgs, s_msg_blindness_potion_identified));

    // The monster is still blinded, the player just does not see it.
    REQUIRE(mon->m_properties.has(prop::Id::blind));
    REQUIRE(!is_blindness_potion_identified());

    test_utils::cleanup_all();
}

TEST_CASE("Throw unidentified blindness potion at monster in darkness seen via see invisible")
{
    test_utils::init_all();

    auto* const mon = make_durable_mon_near_player("MON_ZEALOT");

    map::g_dark.at(mon->m_pos) = true;

    map::g_player->m_properties.apply(prop::make(prop::Id::see_invis));

    map::update_vision();

    // The cell is not seen, but the monster is.
    REQUIRE(!map::g_seen.at(mon->m_pos));
    REQUIRE(actor::can_player_see_actor(*mon));
    REQUIRE(!is_blindness_potion_identified());

    const auto msgs = throw_potion_until_hit(item::Id::potion_blindness, mon->m_pos);

    REQUIRE(
        has_msgs_in_order(
            msgs,
            {s_msg_blindness_potion_fumes,
             msg_unaffected(*mon),
             s_msg_blindness_potion_identified}));

    REQUIRE(is_blindness_potion_identified());

    test_utils::cleanup_all();
}

TEST_CASE("Throw unidentified blindness potion killing the monster")
{
    // If the monster is killed by the thrown potion, the potion should have no effect.

    test_utils::init_all();

    auto* const mon = actor::make("MON_ZOMBIE", map::g_player->m_pos.with_x_offset(2));

    mon->m_hp = 1;

    map::update_vision();

    REQUIRE(actor::can_player_see_actor(*mon));
    REQUIRE(!is_blindness_potion_identified());

    // NOTE: The monster may be deleted by the throw, so the messages are created before.
    const std::string msg_shatter_on_mon = msg_shatter_on(*mon);
    const std::string msg_mon_blinded = msg_blinded(*mon);

    const auto msgs = throw_potion_until_hit(item::Id::potion_blindness, mon->m_pos);

    REQUIRE(!has_msg(msgs, msg_shatter_on_mon));
    REQUIRE(!has_msg(msgs, s_msg_blindness_potion_fumes));
    REQUIRE(!has_msg(msgs, msg_mon_blinded));
    REQUIRE(!has_msg(msgs, s_msg_blindness_potion_identified));

    REQUIRE(!is_blindness_potion_identified());

    test_utils::cleanup_all();
}
