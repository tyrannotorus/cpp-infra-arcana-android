// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "study_inscription.hpp"

#include <cstddef>
#include <ostream>
#include <string>
#include <vector>

#include "actor.hpp"
#include "array2.hpp"
#include "audio.hpp"
#include "audio_data.hpp"
#include "debug.hpp"
#include "game.hpp"
#include "global.hpp"
#include "inventory.hpp"
#include "item.hpp"
#include "item_data.hpp"
#include "item_potion.hpp"
#include "item_scroll.hpp"
#include "map.hpp"
#include "messages.hpp"
#include "msg_log.hpp"
#include "player_spells.hpp"
#include "pos.hpp"
#include "property_data.hpp"
#include "property_handler.hpp"
#include "random.hpp"
#include "spells.hpp"
#include "state.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static std::vector<SpellId> get_all_forgotten_spells()
{
    std::vector<SpellId> result;

    result.reserve((size_t)SpellId::END);

    for (int i = 0; i < (int)SpellId::END; ++i) {
        const auto id = (SpellId)i;

        if (player_spells::is_spell_forgotten(id)) {
            result.push_back(id);
        }
    }

    return result;
}

static void recall_random_spell(const std::vector<SpellId>& spell_ids)
{
    TRACE_FUNC_BEGIN;

    if (spell_ids.empty()) {
        ASSERT(false);

        return;
    }

    msg_log::more_prompt();

    player_spells::recall_spell(rnd::element(spell_ids));

    TRACE_FUNC_END;
}

static std::vector<const item::Item*> get_all_unknown_items()
{
    std::vector<const item::Item*> result;

    for (const item::Item* const item : map::g_player->m_inv.m_backpack) {
        const item::ItemData& d = item->data();

        if (d.is_identified) {
            continue;
        }

        if ((d.type == ItemType::potion) && (!d.is_alignment_known)) {
            result.push_back(item);
        }
        else if ((d.type == ItemType::scroll) && (!d.is_spell_domain_known)) {
            result.push_back(item);
        }
    }

    return result;
}

static void reveal_random_item(const std::vector<const item::Item*>& items)
{
    TRACE_FUNC_BEGIN;

    if (items.empty()) {
        ASSERT(false);

        return;
    }

    const item::Item* const item = rnd::element(items);

    ASSERT(!item->data().is_identified);

    TRACE << "Revealing info about '" << item->name(ItemNameType::plain) << "'" << "\n";

    msg_log::more_prompt();

    switch (item->data().type) {
    case ItemType::scroll: {
        TRACE << "Item type is 'scroll'" << "\n";

        ASSERT(!item->data().is_spell_domain_known);

        static_cast<const scroll::Scroll*>(item)->reveal_domain();
    } break;

    case ItemType::potion: {
        TRACE << "Item type is 'potion'" << "\n";

        ASSERT(!item->data().is_alignment_known);

        static_cast<const potion::Potion*>(item)->reveal_alignment();
    } break;

    default: {
        TRACE << "Bad item type: " << item->name(ItemNameType::plain) << "\n";
        ASSERT(false);
    } break;
    }

    TRACE_FUNC_END;
}

static std::string get_random_study_message(const bool force_reveal_knowledge_msg)
{
    if (force_reveal_knowledge_msg) {
        return messages::get_random_terrain_inscription_msg_reveal_knowledge();
    }
    else {
        return messages::get_random_terrain_inscription_msg_any();
    }
}

// -----------------------------------------------------------------------------
// study_inscription
// -----------------------------------------------------------------------------
namespace study_inscription
{
bool allow_player_read_inscription()
{
    // Check properties which never allows reading.
    if (!map::g_player->m_properties.allow_read_absolute(Verbose::yes)) {
        return false;
    }

    const P& player_pos = map::g_player->m_pos;

    if (map::g_dark.at(player_pos) &&
        !map::g_light.at(player_pos) &&
        !map::g_player->m_properties.has(prop::Id::darkvision)) {
        msg_log::add("It's too dark to read the inscriptions here.");

        return false;
    }

    return true;
}

bool run()
{
    TRACE_FUNC_BEGIN;

    const bool allow_read = allow_player_read_inscription();

    if (!allow_read) {
        TRACE_FUNC_END;

        return false;
    }

    // Recall a forgotten spell and/or gain insight on a manuscript/potion.  Either none of the
    // above happens, or one, or both. The chances for recalling a spell or gaining insight are
    // independent of each other.
    //
    // The player also always gains some XP.
    //

    // The chance to recall a spell is the same regardless of the number of forgotten spells.
    const std::vector<SpellId> forgotten_spells = get_all_forgotten_spells();

    TRACE << "Found '" << forgotten_spells.size() << "' forgotten spells" << "\n";

    const bool should_recall_spell = (!forgotten_spells.empty() && rnd::coin_toss());

    TRACE << "Should recall spell: '" << should_recall_spell << "'" << "\n";

    // The chance to gain insight on an item increases the more items that are carried.
    //
    // This ensures that there is no benefit to for example drop every item except the one that you
    // want to reveal (which would be very tedious). Doing so would not increase the chance to
    // reveal that particular item at all. Carrying item A and B gives the exact same chance to
    // reveal A, as when only carrying A.
    //
    const std::vector<const item::Item*> unknown_items = get_all_unknown_items();

    TRACE << "Found '" << unknown_items.size() << "' unknown items" << "\n";

    const int pct_chance_to_reveal = (int)unknown_items.size() * 40;

    TRACE << "Percent chance to reveal item: '" << pct_chance_to_reveal << "'" << "\n";

    const bool should_reveal_item = rnd::percent(pct_chance_to_reveal);

    TRACE << "Should reveal item: '" << should_reveal_item << "'" << "\n";

    audio::play(audio::SfxId::study_inscription);

    const bool force_reveal_knowledge_msg = (should_recall_spell || should_reveal_item);

    const std::string msg = get_random_study_message(force_reveal_knowledge_msg);

    msg_log::add(msg);

    game::incr_player_xp(g_xp_on_study_inscription);

    msg_log::more_prompt();

    if (should_recall_spell) {
        recall_random_spell(forgotten_spells);
    }

    if (should_reveal_item) {
        reveal_random_item(unknown_items);
    }

    if (states::current_state()->id() == StateId::pick_trait) {
        msg_log::more_prompt();
    }

    actor::incr_player_shock(3.0, ShockSrc::misc);

    TRACE_FUNC_END;

    return true;
}

}  // namespace study_inscription
