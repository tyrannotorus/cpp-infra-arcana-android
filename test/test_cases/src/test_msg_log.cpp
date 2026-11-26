// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include <string>

#include "actor.hpp"
#include "catch.hpp"
#include "map.hpp"
#include "msg_log.hpp"
#include "property_factory.hpp"
#include "property_handler.hpp"
#include "test_utils.hpp"

static std::string add_msg_and_get_history_text(const std::string& str)
{
    msg_log::init();

    msg_log::add(str);

    // Immediately clear the log and send the messages to history.
    msg_log::more_prompt();

    const auto history = msg_log::history();

    REQUIRE(history.size() == 1);

    return history[0].text();
}

TEST_CASE("Messages are converted to frenzied messages")
{
    test_utils::init_all();

    map::g_player->m_properties.apply(prop::make(prop::Id::frenzied));

    REQUIRE(add_msg_and_get_history_text("I hear a door.") == "I HEAR A DOOR!!!");

    REQUIRE(add_msg_and_get_history_text("I hear a door...") == "I HEAR A DOOR...");

    // Parentheses in the middle of the message are converted like the rest of the message.
    REQUIRE(
        add_msg_and_get_history_text("I hear (something) here.") ==
        "I HEAR (SOMETHING) HERE!!!");

    // A trailing direction is kept unchanged after the converted message.
    REQUIRE(add_msg_and_get_history_text("I hear a door.(NW)") == "I HEAR A DOOR!!!(NW)");

    REQUIRE(add_msg_and_get_history_text("I hear a door...(E)") == "I HEAR A DOOR...(E)");

    REQUIRE(
        add_msg_and_get_history_text("I hear (something).(NW)") ==
        "I HEAR (SOMETHING)!!!(NW)");

    // Messages consisting only of a parenthesized part are not converted.
    REQUIRE(add_msg_and_get_history_text("(a thing)") == "(a thing)");

    test_utils::cleanup_all();
}
