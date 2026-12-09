// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "actor.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <vector>

#include "ability_values.hpp"
#include "actor_data.hpp"
#include "actor_see.hpp"
#include "array2.hpp"
#include "attack.hpp"
#include "debug.hpp"
#include "direction.hpp"
#include "fov.hpp"
#include "game.hpp"
#include "game_time.hpp"
#include "global.hpp"
#include "gods.hpp"
#include "inventory.hpp"
#include "item_data.hpp"
#include "item_weapon.hpp"
#include "line_calc.hpp"
#include "map.hpp"
#include "map_parsing.hpp"
#include "misc.hpp"
#include "msg_log.hpp"
#include "player_bon.hpp"
#include "property.hpp"
#include "property_data.hpp"
#include "property_factory.hpp"
#include "property_handler.hpp"
#include "random.hpp"
#include "rect.hpp"
#include "reload.hpp"
#include "sound.hpp"
#include "spells.hpp"
#include "terrain.hpp"
#include "text_format.hpp"

struct P;

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static bool should_do_reaction_time_for_aware_source(
    const actor::AwareSource source)
{
    switch (source) {
    case actor::AwareSource::attacked:
        return false;
        break;

    case actor::AwareSource::spell_victim:
        return false;
        break;

    case actor::AwareSource::seeing:
        return true;
        break;

    case actor::AwareSource::heard_player_sound:
        return true;
        break;

    case actor::AwareSource::heard_non_player_sound:
        return true;
        break;

    case actor::AwareSource::other:
        return true;
        break;
    }

    ASSERT(false);

    return false;
}

static bool allow_speak_phrase_for_aware_source(
    const actor::AwareSource source,
    const bool is_seeing_player)
{
    switch (source) {
    case actor::AwareSource::attacked:
        return true;
        break;

    case actor::AwareSource::spell_victim:
        return true;
        break;

    case actor::AwareSource::seeing:
        return true;
        break;

    case actor::AwareSource::heard_player_sound:
        // Monsters hearing a sound made by the player is allowed to alert other monsters
        // via sound if they see the player.
        //
        // Rationale: If a monster is within FOV, making noise should have the same
        // consequences as a monster detecting the player by sight (i.e. it alerts other
        // monsters), otherwise it creates a weird behavior where making noise can be
        // preferable to letting the monster see you. However the game should still allow
        // some tactics like throwing stuff to lure a single monster around a corner.
        //
        return is_seeing_player;
        break;

    case actor::AwareSource::heard_non_player_sound:
        // Monsters hearing non-player sounds (e.g. another monster alerting monsters) are
        // NEVER allowed to alert other monsters via sound.
        return false;
        break;

    case actor::AwareSource::other:
        return true;
        break;
    }

    ASSERT(false);

    return false;
}

static void apply_mon_reaction_time_on_aware(actor::Actor& actor, const bool is_seeing_player)
{
    prop::Prop* const prop = prop::make(prop::Id::waiting);

    prop->set_duration(1);

    actor.m_properties.apply(prop);

    // If this is a monster that is pausing when seeing the player (to avoid
    // unfair instant deaths), disable this pausing now to avoid double
    // waiting (the monster is already waiting due to the reaction time on
    // becoming aware, applied above).
    if (actor.m_data->is_pausing_on_player_seen) {
        if (is_seeing_player) {
            actor.m_ai_state.do_wait_on_player_seen_aware = false;
        }
    }
}

static void print_player_see_mon_become_aware_msg(const actor::Actor& mon)
{
    std::string msg = text_format::first_to_upper(mon.name_the()) + " sees me!";

    const std::string dir_str =
        dir_utils::compass_dir_name(map::g_player->m_pos, mon.m_pos);

    msg += "(" + dir_str + ")";

    msg_log::add(msg);
}

static void print_player_see_mon_become_wary_msg(const actor::Actor& mon)
{
    if (mon.m_data->wary_msg.empty()) {
        return;
    }

    std::string msg = text_format::first_to_upper(mon.name_the());

    msg += " " + mon.m_data->wary_msg;

    msg += "(";
    msg += dir_utils::compass_dir_name(map::g_player->m_pos, mon.m_pos);
    msg += ")";

    msg_log::add(msg);
}

static bool is_ranged_attack_blocked(const actor::Actor& mon, const P& target_pos)
{
    const auto line =
        line_calc::calc_new_line(
            mon.m_pos,
            target_pos,
            true,
            9999,
            false);

    const bool ignore_blocking_friend = rnd::one_in(20);

    auto is_blocking_at = [&](const auto& p) {
        if ((p == mon.m_pos) || (p == target_pos)) {
            return false;
        }

        if (!ignore_blocking_friend) {
            // TODO: This does not consider allies/hostiles.
            const auto* const actor = map::living_actor_at(p);

            if (actor &&
                (actor->m_data->actor_size != actor::Size::floor)) {
                return true;
            }
        }

        const terrain::Terrain* const terrain = map::g_terrain.at(p);

        if (!terrain->is_projectile_passable()) {
            return true;
        }

        return false;
    };

    return (
        std::any_of(
            std::cbegin(line),
            std::cend(line),
            is_blocking_at));
}

static item::Wpn* avail_wielded_melee(const actor::Actor& mon)
{
    auto* const item = mon.m_inv.item_in_slot(SlotId::wpn);

    if (item) {
        auto* const wpn = static_cast<item::Wpn*>(item);

        if (wpn->data().melee.is_melee_wpn) {
            return wpn;
        }
    }

    return nullptr;
}

static item::Wpn* avail_wielded_ranged(const actor::Actor& mon)
{
    auto* const item = mon.m_inv.item_in_slot(SlotId::wpn);

    if (item) {
        auto* const wpn = static_cast<item::Wpn*>(item);

        if (wpn->data().ranged.is_ranged_wpn) {
            return wpn;
        }
    }

    return nullptr;
}

static bool is_redundant_grip_attack(
    const item::Wpn& wpn,
    const actor::Actor& attacker,
    const actor::Actor& defender)
{
    if (!wpn.base_melee_dmg().is_zero_max_damage()) {
        return false;
    }

    const ItemAttackProp& att_prop = wpn.prop_applied_on_melee(&attacker);

    if (!att_prop.prop || (att_prop.prop->id() != prop::Id::gripped)) {
        return false;
    }

    const auto* const gripped =
        static_cast<const prop::Gripped*>(
            defender.m_properties.prop(prop::Id::gripped));

    return gripped && gripped->is_actor_gripping(attacker);
}

static std::vector<item::Wpn*> avail_intr_melee(
    const actor::Actor& mon,
    const actor::Actor& defender)
{
    std::vector<item::Wpn*> result;

    for (auto* const item : mon.m_inv.m_intrinsics) {
        auto* wpn = static_cast<item::Wpn*>(item);

        if (wpn->data().melee.is_melee_wpn &&
            !is_redundant_grip_attack(*wpn, mon, defender)) {
            result.push_back(wpn);
        }
    }

    return result;
}

static std::vector<item::Wpn*> avail_intr_ranged(const actor::Actor& mon)
{
    std::vector<item::Wpn*> result;

    for (auto* const item : mon.m_inv.m_intrinsics) {
        auto* const wpn = static_cast<item::Wpn*>(item);

        if (wpn->data().ranged.is_ranged_wpn) {
            result.push_back(wpn);
        }
    }

    return result;
}

static bool should_reload(const actor::Actor& mon, const item::Wpn& wpn)
{
    // TODO: If the monster does not see any enemies it should reload even
    // if the weapon is not completely empty
    // TODO: Reloading should not be handled here, it should be done as a
    // separate action
    return (
        (wpn.m_ammo_loaded == 0) &&
        !wpn.data().ranged.has_infinite_ammo &&
        mon.m_inv.has_ammo_for_firearm_in_inventory());
}

// -----------------------------------------------------------------------------
// actor
// -----------------------------------------------------------------------------
namespace actor
{
std::string get_cultist_phrase()
{
    std::vector<std::string> phrase_bucket = {
        "Apigami!",
        "Bhuudesco invisuu!",
        "Bhuuesco marana!",
        "Crudux cruo!",
        "Cruento paashaeximus!",
        "Cruento pestis shatruex!",
        "Cruo crunatus durbe!",
        "Cruo lokemundux!",
        "Cruo stragara-na!",
        "Gero shay cruo!",
        "In marana domus-bhaava crunatus!",
        "Caecux infirmux!",
        "Malax sayti!",
        "Marana pallex!",
        "Marana malax!",
        "Pallex ti!",
        "Peroshay bibox malax!",
        "Pestis Cruento!",
        "Pestis cruento vilomaxus pretiacruento!",
        "Pretaanluxis cruonit!",
        "Pretiacruento!",
        "Stragar-Naya!",
        "Vorox esco marana!",
        "Vilomaxus!",
        "Prostragaranar malachtose!",
        "Apigami!"};

    if (rnd::one_in(4)) {
        const God& god = gods::current_god();

        const std::vector<std::string> god_phrases = {
            god.name + " save us!",
            god.descr + " will save us!",
            god.name + " watches over us!",
            god.descr + " watches over us!",
            god.name + ", guide us!",
            god.descr + " guides us!",
            "For " + god.name + "!",
            "For " + god.descr + "!",
            "Blood for " + god.name + "!",
            "Blood for " + god.descr + "!",
            "Perish for " + god.name + "!",
            "Perish for " + god.descr + "!",
            "In the name of " + god.name + "!",
        };

        phrase_bucket.insert(
            std::end(phrase_bucket),
            std::begin(god_phrases),
            std::end(god_phrases));
    }

    return rnd::element(phrase_bucket);
}

std::string get_cultist_aware_msg_seen(const Actor& actor)
{
    const std::string name_the = text_format::first_to_upper(actor.name_the());

    return name_the + ": " + get_cultist_phrase();
}

std::string get_cultist_aware_msg_hidden()
{
    return "Voice: " + get_cultist_phrase();
}

std::vector<Actor*> foes_aware_of(const Actor& mon)
{
    std::vector<Actor*> result;

    if (mon.is_actor_my_leader(map::g_player)) {
        // Player allied monster - add all player hostile monsters which
        // the player is aware of.
        for (auto* const actor : game_time::g_actors) {
            if (!is_player(actor) &&
                !actor->is_actor_my_leader(map::g_player) &&
                actor->is_player_aware_of_me()) {
                result.push_back(actor);
            }
        }
    }
    else if (mon.is_aware_of_player()) {
        // Player-hostile monster aware of the player - add the player,
        // and all creatures allied to the player.
        result.push_back(map::g_player);

        for (auto* const actor : game_time::g_actors) {
            if (!actor::is_player(actor) &&
                actor->is_actor_my_leader(map::g_player)) {
                result.push_back(actor);
            }
        }
    }

    return result;
}

void speak_phrase(Actor& mon, AlertsMon alerts_others)
{
    if (mon.m_properties.has(prop::Id::always_aware)) {
        // This monster is always aware of the player - avoid
        // continuously alerting other mosnters.
        alerts_others = AlertsMon::no;
    }

    const bool is_seen_by_player = can_player_see_actor(mon);

    std::string msg =
        is_seen_by_player
        ? aware_msg_mon_seen(mon)
        : aware_msg_mon_hidden(mon);

    msg = text_format::first_to_upper(msg);

    const auto sfx =
        is_seen_by_player
        ? mon.m_data->aware_sfx_mon_seen
        : mon.m_data->aware_sfx_mon_hidden;

    Snd snd(
        msg,
        sfx,
        IgnoreMsgIfOriginSeen::no,
        mon.m_pos,
        &mon,
        SndVol::low,
        alerts_others);

    snd_emit::run(snd);
}

std::string aware_msg_mon_seen(const Actor& mon)
{
    if (mon.m_data->use_cultist_aware_msg_mon_seen) {
        return get_cultist_aware_msg_seen(mon);
    }

    std::string msg_end = mon.m_data->aware_msg_mon_seen;

    if (msg_end.empty()) {
        return "";
    }

    const std::string name = text_format::first_to_upper(mon.name_the());

    return name + " " + msg_end;
}

std::string aware_msg_mon_hidden(const Actor& mon)
{
    if (mon.m_data->use_cultist_aware_msg_mon_hidden) {
        return get_cultist_aware_msg_hidden();
    }

    return mon.m_data->aware_msg_mon_hidden;
}

int nr_turns_to_be_aware(const Actor& mon, const int factor)
{
    int nr_turns = mon.m_data->nr_turns_aware * factor;

    if (player_bon::has_trait(TraitId::elusive)) {
        nr_turns = ((nr_turns + 1) / 2);
    }

    return nr_turns;
}

void become_aware_player(Actor& mon, const AwareSource source, const int factor)
{
    if (!mon.is_alive() || mon.is_actor_my_leader(map::g_player)) {
        return;
    }

    const int nr_turns = nr_turns_to_be_aware(mon, factor);

    const int aware_counter_before = mon.m_mon_aware_state.aware_counter;
    const bool was_aware_before = mon.is_aware_of_player();

    mon.m_mon_aware_state.aware_counter = std::max(nr_turns, aware_counter_before);

    mon.m_mon_aware_state.wary_counter = mon.m_mon_aware_state.aware_counter;

    const bool do_reaction_time = should_do_reaction_time_for_aware_source(source);

    if (!do_reaction_time) {
        // No reaction time - clear any waiting status. The monster may for example have
        // become aware through an attack sound before the actual attack is executed, which
        // would apply a waiting status (as becoming aware by hearing sounds do), but if the
        // monster is attacked we want it to act immediately.
        mon.m_properties.end_prop(prop::Id::waiting);

        // Also for sources of awareness that instantly alerts the monster (e.g. getting
        // attacked), never wait due to seeing the player (some monster types skip a turn
        // when coming into sight of the player, to avoid unfair deahts).
        mon.m_ai_state.do_wait_on_player_seen_aware = false;
    }

    if (!was_aware_before) {
        // Monster became aware now.

        if ((source == AwareSource::seeing) && can_player_see_actor(mon)) {
            print_player_see_mon_become_aware_msg(mon);
        }

        Array2<bool> blocks_los(map::dims());

        const R r = fov::fov_rect(mon.m_pos, blocks_los.dims());

        map_parsers::BlocksLos().run(blocks_los, r, MapParseMode::overwrite);

        const bool is_seeing_player = can_mon_see_actor(mon, *map::g_player, blocks_los);

        const bool allow_speak_phrase =
            allow_speak_phrase_for_aware_source(
                source,
                is_seeing_player);

        if (allow_speak_phrase && rnd::coin_toss()) {
            speak_phrase(mon, AlertsMon::yes);
        }

        if (do_reaction_time && !mon.is_actor_my_leader(map::g_player)) {
            apply_mon_reaction_time_on_aware(mon, is_seeing_player);
        }
    }
}

void become_wary_player(Actor& mon)
{
    if (!mon.is_alive() || mon.is_actor_my_leader(map::g_player)) {
        return;
    }

    // NOTE: Reusing aware duration to determine number of wary turns
    const int nr_turns = mon.m_data->nr_turns_aware;

    const int wary_counter_before = mon.m_mon_aware_state.wary_counter;

    mon.m_mon_aware_state.wary_counter =
        std::max(nr_turns, wary_counter_before);

    if (wary_counter_before <= 0) {
        if (can_player_see_actor(mon)) {
            print_player_see_mon_become_wary_msg(mon);
        }

        if (rnd::one_in(4)) {
            speak_phrase(mon, AlertsMon::no);
        }
    }
}

void make_player_aware_of_mon(Actor& mon, int duration_factor)
{
    int nr_turns = 2 * duration_factor;

    if (player_bon::bg() == Bg::rogue) {
        nr_turns *= 8;
    }

    mon.m_mon_aware_state.player_aware_of_me_counter =
        std::max(
            nr_turns,
            mon.m_mon_aware_state.player_aware_of_me_counter);

    if (mon.is_alive() && can_player_see_actor(mon)) {
        game::player_discover_monster(mon);
    }
}

DidAction try_attack(Actor& mon, Actor& defender)
{
    if (!mon.is_alive()) {
        return DidAction::no;
    }

    if (!mon.is_aware_of_player() && !actor::is_player(mon.m_leader)) {
        return DidAction::no;
    }

    map::update_light_map();

    const auto my_avail_attacks = avail_attacks(mon, defender);

    const auto att = choose_attack(my_avail_attacks);

    if (!att.wpn) {
        return DidAction::no;
    }

    if (att.is_melee) {
        if (att.wpn->data().melee.is_melee_wpn) {
            attack::melee(&mon, mon.m_pos, defender.m_pos, *att.wpn);

            return DidAction::yes;
        }

        return DidAction::no;
    }

    if (att.wpn->data().ranged.is_ranged_wpn) {
        if (my_avail_attacks.should_reload) {
            reload::try_reload(mon, att.wpn);

            return DidAction::yes;
        }

        if (is_ranged_attack_blocked(mon, defender.m_pos)) {
            return DidAction::no;
        }

        // TODO: Why is this handled as a range value in the monster
        // data, but monsters with melee cooldown have a property
        // instead (melee_cooldown)? It should be unified.
        if (mon.m_data->ranged_cooldown_turns > 0) {
            prop::Prop* prop = prop::make(prop::Id::disabled_ranged);

            prop->set_duration(mon.m_data->ranged_cooldown_turns);

            mon.m_properties.apply(prop);
        }

        const auto did_attack = attack::ranged(&mon, mon.m_pos, defender.m_pos, *att.wpn);

        return did_attack;
    }

    return DidAction::no;
}

AiAvailAttacksData avail_attacks(const Actor& mon, const Actor& defender)
{
    AiAvailAttacksData result;

    if (!mon.m_properties.allow_attack(Verbose::no)) {
        return result;
    }

    result.is_melee = is_pos_adj(mon.m_pos, defender.m_pos, false);

    if (result.is_melee) {
        if (!mon.m_properties.allow_attack_melee(Verbose::no)) {
            return result;
        }

        result.weapons = avail_intr_melee(mon, defender);

        auto* wielded_wpn = avail_wielded_melee(mon);

        if (wielded_wpn) {
            result.weapons.push_back(wielded_wpn);
        }
    }
    else {
        // Ranged attack
        if (!mon.m_properties.allow_attack_ranged(Verbose::no)) {
            return result;
        }

        result.weapons = avail_intr_ranged(mon);

        auto* const wielded_wpn = avail_wielded_ranged(mon);

        if (wielded_wpn) {
            result.weapons.push_back(wielded_wpn);

            result.should_reload = should_reload(mon, *wielded_wpn);
        }
    }

    return result;
}

AiAttData choose_attack(const AiAvailAttacksData& avail_attacks)
{
    AiAttData result;

    result.is_melee = avail_attacks.is_melee;

    if (avail_attacks.weapons.empty()) {
        return result;
    }

    result.wpn = rnd::element(avail_attacks.weapons);

    return result;
}

void add_spell(Actor& mon, SpellSkill skill, Spell* const spell)
{
    const auto search = std::find_if(
        std::begin(mon.m_mon_spells),
        std::end(mon.m_mon_spells),
        [spell](MonSpell& spell_entry) {
            return spell_entry.spell->id() == spell->id();
        });

    if (search != std::end(mon.m_mon_spells)) {
        delete spell;

        return;
    }

    MonSpell spell_entry;

    spell_entry.spell = spell;

    spell_entry.skill = skill;

    mon.m_mon_spells.push_back(spell_entry);
}

}  // namespace actor
