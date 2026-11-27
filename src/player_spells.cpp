// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "player_spells.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

#include "actor.hpp"
#include "actor_player_state.hpp"
#include "actor_see.hpp"
#include "array2.hpp"
#include "browser.hpp"
#include "colors.hpp"
#include "common_text.hpp"
#include "debug.hpp"
#include "direction.hpp"
#include "draw_box.hpp"
#include "io.hpp"
#include "item_data.hpp"
#include "map.hpp"
#include "msg_log.hpp"
#include "panel.hpp"
#include "player_bon.hpp"
#include "pos.hpp"
#include "property_data.hpp"
#include "property_handler.hpp"
#include "query.hpp"
#include "random.hpp"
#include "rect.hpp"
#include "saving.hpp"
#include "terrain.hpp"
#include "terrain_data.hpp"
#include "text_format.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static std::vector<Spell*> s_learned_spells;

static SpellSkill s_spell_skills[(size_t)SpellId::END];

static bool s_is_forgotten[(size_t)SpellId::END];

// Number of empty cells between each type of info on a spell menu line.
static constexpr int s_menu_info_spacing = 2;

static void draw_descr_box(const std::vector<ColoredString>& lines)
{
    io::cover_panel(Panel::inventory_descr);

    P pos(0, 0);

    for (const ColoredString& line : lines) {
        const std::vector<std::string> formatted =
            text_format::split(line.str, panels::w(Panel::inventory_descr));

        for (const std::string& formatted_line : formatted) {
            io::draw_text(formatted_line, Panel::inventory_descr, pos, line.color);

            ++pos.y;
        }

        ++pos.y;
    }
}

static bool can_fully_afford(const Spell& spell)
{
    const SpellSkill skill = map::g_player->spell_skill(spell.id());

    const Range cost_range = spell.cost_range(skill, map::g_player);

    int resource_avail = 0;

    switch (spell.cost_type()) {
    case SpellCostType::spirit: {
        resource_avail = map::g_player->m_sp;

        // If the player is an Exorcist, also take fervor into account (Exorcists can cast with
        // fervor if SP runs out).
        if (player_bon::is_bg(Bg::exorcist)) {
            resource_avail += actor::player_state::g_exorcist_fervor;
        }
    } break;

    case SpellCostType::hit_points: {
        resource_avail = map::g_player->m_hp;
    }
    }

    return cost_range.max < resource_avail;
}

static void try_cast(Spell* const spell)
{
    const prop::PropHandler& props = map::g_player->m_properties;

    if (spells::allow_properties_prevent_player_intr_spell(spell->id())) {
        if (!props.allow_cast_intr_spell_absolute(Verbose::yes)) {
            return;
        }
    }

    // TODO: Not all spells "require making noise", it seems insconsistent to outright prevent
    // casting here.
    if (!props.allow_speak(Verbose::yes)) {
        return;
    }

    if (player_spells::is_spell_forgotten(spell->id())) {
        const std::string name = text_format::first_to_upper(spell->name());

        msg_log::add(name + " has faded from my memory, I can no longer cast it.");

        return;
    }

    msg_log::clear();

    const SpellSkill skill = map::g_player->spell_skill(spell->id());

    if (!can_fully_afford(*spell)) {
        const std::string resource_name =
            (spell->cost_type() == SpellCostType::spirit)
            ? "spirit"
            : "health";

        const std::string msg =
            "Low " +
            resource_name +
            ", try casting spell anyway? " +
            common_text::g_yes_or_no_hint;

        msg_log::add(
            msg,
            colors::light_white(),
            MsgInterruptPlayer::no,
            MorePromptOnMsg::no,
            CopyToMsgHistory::no);

        if (query::yes_or_no() == BinaryAnswer::no) {
            msg_log::clear();

            return;
        }

        msg_log::clear();
    }

    msg_log::add("I cast " + spell->name() + "!");

    if (map::g_player->is_alive()) {
        const std::vector<actor::Actor*> seen_foes = actor::seen_foes(*map::g_player);

        spell->cast(
            map::g_player,
            skill,
            SpellSrc::learned,
            seen_foes);
    }
}

// Draws "<label><value>" at the given position, if there is room for the label and the longest
// possible value in the menu panel. Returns the x position of the next column (including the
// spacing), or -1 if there was not enough room.
static int try_draw_menu_column(
    const std::string& label,
    const std::string& value,
    const int max_value_w,
    const P& pos)
{
    const int column_w = (int)label.size() + max_value_w;

    if ((pos.x + column_w) > panels::w(Panel::inventory_menu)) {
        return -1;
    }

    io::draw_text(label, Panel::inventory_menu, pos, colors::dark_gray());

    io::draw_text(
        value,
        Panel::inventory_menu,
        pos.with_x_offset((int)label.size()),
        colors::white());

    return pos.x + column_w + s_menu_info_spacing;
}

static void draw_spell_menu_line(
    const Spell* const spell,
    const int y,
    const char menu_key,
    const bool is_marked)
{
    std::string key_str = "(?)";

    key_str[1] = menu_key;

    const std::string name = spell->name();

    constexpr int cost_label_x = 30;

    // The cost label has room for e.g. "SP: 10-12".
    constexpr int cost_label_max_w = 9;

    // Skill, domain, and shock info is placed after the cost label. Missing info does not leave
    // a gap, the following info is shifted left instead.
    constexpr int info_x = cost_label_x + cost_label_max_w + s_menu_info_spacing;

    int x = 0;

    Color color =
        is_marked
        ? colors::menu_key_highlight()
        : colors::menu_key_dark();

    io::draw_text(key_str, Panel::inventory_menu, {x, y}, color);

    x = (int)key_str.size() + 1;

    if (s_is_forgotten[(size_t)spell->id()]) {
        color = is_marked ? colors::light_magenta() : colors::magenta().shaded(20);
    }
    else if (can_fully_afford(*spell)) {
        color = is_marked ? colors::light_green() : colors::green();
    }
    else {
        color = is_marked ? colors::gray() : colors::dark_gray();
    }

    io::draw_text(name, Panel::inventory_menu, {x, y}, color);

    std::string fill_str;

    const size_t fill_size = cost_label_x - x - name.size();

    for (size_t ii = 0; ii < fill_size; ++ii) {
        fill_str.push_back('.');
    }

    const SpellSkill skill = player_spells::spell_skill(spell->id());

    const Range cost = spell->cost_range(skill, map::g_player);

    if (cost.min > 0) {
        const Color fill_color = colors::gray().shaded(70);

        io::draw_text(
            fill_str,
            Panel::inventory_menu,
            {x + (int)name.size(), y},
            fill_color);

        x = cost_label_x;

        const std::string cost_label =
            (spell->cost_type() == SpellCostType::spirit)
            ? "SP: "
            : "HP: ";

        io::draw_text(
            cost_label,
            Panel::inventory_menu,
            {x, y},
            colors::dark_gray());

        x += (int)cost_label.size();

        const Color cost_color =
            (spell->cost_type() == SpellCostType::spirit)
            ? colors::light_blue()
            : colors::light_red();

        io::draw_text(cost.str(), Panel::inventory_menu, {x, y}, cost_color);
    }

    // NOTE: Once a column does not fit in the menu panel, no more columns are drawn.
    int info_col_x = info_x;

    if (spell->can_be_improved_with_skill()) {
        std::string str;

        switch (skill) {
        case SpellSkill::basic:        str = "I"; break;
        case SpellSkill::expert:       str = "II"; break;
        case SpellSkill::master:       str = "III"; break;
        case SpellSkill::transcendent: str = "IV"; break;
        }

        info_col_x = try_draw_menu_column("Skill: ", str, 3, {info_col_x, y});
    }

    const SpellDomain domain = spell->domain();

    if ((info_col_x >= 0) && (domain != SpellDomain::END)) {
        // NOTE: All abbreviated domain titles have the same length.
        const std::string str = spells::spell_domain_title_short(domain);

        info_col_x = try_draw_menu_column("Domain: ", str, (int)str.size(), {info_col_x, y});
    }

    if ((info_col_x >= 0) && (spell->shock_type() != SpellShock::none)) {
        const std::string str = std::string((int)spell->shock_type(), '*');

        try_draw_menu_column("Shock: ", str, (int)SpellShock::severe, {info_col_x, y});
    }
}

static void draw_spell_descr(const Spell* const spell)
{
    const SpellSkill skill = player_spells::spell_skill(spell->id());

    const std::vector<std::string> descr = spell->descr(skill, SpellSrc::learned);

    std::vector<ColoredString> lines;

    lines.reserve(descr.size());

    for (const std::string& line : descr) {
        lines.emplace_back(line, colors::text());
    }

    if (!lines.empty()) {
        draw_descr_box(lines);
    }
}

// -----------------------------------------------------------------------------
// player_spells
// -----------------------------------------------------------------------------
namespace player_spells
{
void init()
{
    cleanup();
}

void cleanup()
{
    for (Spell* spell : s_learned_spells) {
        delete spell;
    }

    s_learned_spells.clear();

    for (size_t i = 0; i < (size_t)SpellId::END; ++i) {
        s_spell_skills[i] = (SpellSkill)0;

        s_is_forgotten[i] = false;
    }
}

void save()
{
    saving::put_int((int)s_learned_spells.size());

    for (Spell* s : s_learned_spells) {
        saving::put_int((int)s->id());
    }

    for (size_t i = 0; i < (size_t)SpellId::END; ++i) {
        saving::put_int((int)s_spell_skills[i]);

        saving::put_bool(s_is_forgotten[i]);
    }
}

void load()
{
    const int nr_spells = saving::get_int();

    for (int i = 0; i < nr_spells; ++i) {
        const auto id = (SpellId)saving::get_int();

        s_learned_spells.push_back(spells::make(id));
    }

    for (size_t i = 0; i < (size_t)SpellId::END; ++i) {
        s_spell_skills[i] = (SpellSkill)saving::get_int();

        s_is_forgotten[i] = saving::get_bool();
    }
}

bool is_spell_learned(const SpellId id)
{
    return (
        std::any_of(
            std::cbegin(s_learned_spells),
            std::cend(s_learned_spells),
            [id](const auto* const s) {
                return s->id() == id;
            }));
}

void learn_spell(const SpellId id, const Verbose verbose)
{
    ASSERT(id != SpellId::END);

    if (is_spell_learned(id)) {
        // Spell already known
        return;
    }

    Spell* const spell = spells::make(id);

    if (verbose == Verbose::yes) {
        msg_log::add("I can now cast " + spell->name() + " from memory.");
    }

    s_learned_spells.push_back(spell);
}

void remove_learned_spell(const SpellId id)
{
    ASSERT(id != SpellId::END);

    if (!is_spell_learned(id)) {
        return;
    }

    auto spell_iterator = std::begin(s_learned_spells);

    for (; spell_iterator != std::end(s_learned_spells);
         ++spell_iterator) {
        if ((*spell_iterator)->id() == id) {
            break;
        }
    }

    if (spell_iterator == std::end(s_learned_spells)) {
        return;
    }

    const Spell* const spell = *spell_iterator;

    delete spell;

    s_learned_spells.erase(spell_iterator);
}

bool is_spell_forgotten(SpellId id)
{
    ASSERT(id != SpellId::END);

    return s_is_forgotten[(size_t)id];
}

void forget_spell(const SpellId id)
{
    if (is_spell_forgotten(id)) {
        return;
    }

    std::unique_ptr<const Spell> spell(spells::make(id));

    const std::string name = spell->name();

    msg_log::add("I no longer recall how to cast " + name + "!");

    s_is_forgotten[(size_t)id] = true;
}

bool recall_spell(const SpellId id)
{
    TRACE_FUNC_BEGIN;

    TRACE << "Trying to recall spell id '" << (int)id << "'" << "\n";

    if (!is_spell_forgotten(id)) {
        TRACE << "Spell not forgotten" << "\n";

        TRACE_FUNC_END;

        return false;
    }

    TRACE << "Spell is forgotten, recalling" << "\n";

    std::unique_ptr<const Spell> spell(spells::make(id));

    const std::string name = spell->name();

    msg_log::add("I remember how to cast " + name + " again!");

    s_is_forgotten[(size_t)id] = false;

    TRACE_FUNC_END;

    return true;
}

bool recall_all_spells()
{
    bool is_any_recalled = false;

    for (size_t i = 0; i < (size_t)SpellId::END; ++i) {
        const bool is_recalled = recall_spell((SpellId)i);

        is_any_recalled = is_recalled || is_any_recalled;
    }

    return is_any_recalled;
}

void incr_spell_skill(const SpellId id, const Verbose verbose)
{
    ASSERT(id != SpellId::END);

    TRACE << "Increasing spell skill for spell id: " << (int)id << "\n";

    SpellSkill& skill = s_spell_skills[(size_t)id];

    TRACE << "skill before: " << (int)skill << "\n";

    if (skill != SpellSkill::master) {
        skill = (SpellSkill)((int)skill + 1);

        if (is_spell_learned(id) && (verbose == Verbose::yes)) {
            const std::unique_ptr<const Spell> spell(spells::make(id));

            const auto name = spell->name();

            msg_log::add("I am more skilled at casting " + name + "!");
        }
    }

    TRACE << "skill after: " << (int)skill << "\n";
}

void decr_spell_skill(const SpellId id, const Verbose verbose)
{
    ASSERT(id != SpellId::END);

    TRACE << "Decreasing spell skill for spell id: " << (int)id << "\n";

    SpellSkill& skill = s_spell_skills[(size_t)id];

    TRACE << "skill before: " << (int)skill << "\n";

    if (skill != SpellSkill::basic) {
        skill = (SpellSkill)((int)skill - 1);

        if (is_spell_learned(id) && (verbose == Verbose::yes)) {
            const std::unique_ptr<const Spell> spell(spells::make(id));

            const auto name = spell->name();

            msg_log::add("I am less skilled at casting " + name + "!");
        }
    }

    TRACE << "skill after: " << (int)skill << "\n";
}

SpellSkill spell_skill(const SpellId id)
{
    ASSERT(id != SpellId::END);

    if (id == SpellId::END) {
        return SpellSkill::basic;
    }

    const prop::PropHandler& properties = map::g_player->m_properties;

    SpellSkill skill = s_spell_skills[(size_t)id];

    // Altar skill bonus - max level is master.
    if ((skill < SpellSkill::master) && is_getting_altar_bonus()) {
        skill = (SpellSkill)((int)skill + 1);
    }

    // Erudition skill bonus - max level is master.
    if ((skill < SpellSkill::master) && properties.has(prop::Id::erudition)) {
        skill = (SpellSkill)((int)skill + 1);
    }

    // Necronomicon skill bonus - transcendent skill allowed.
    const bool has_necronomicon =
        map::g_player->m_inv.has_item_in_backpack(
            item::Id::necronomicon);

    if ((skill != SpellSkill::transcendent) && has_necronomicon) {
        skill = (SpellSkill)((int)skill + 1);
    }

    return skill;
}

void set_spell_skill(const SpellId id, const SpellSkill val)
{
    ASSERT(id != SpellId::END);

    if (id == SpellId::END) {
        return;
    }

    s_spell_skills[(size_t)id] = val;
}

bool is_getting_altar_bonus()
{
    if (player_bon::is_bg(Bg::exorcist)) {
        return false;
    }

    for (const P& d : dir_utils::g_dir_list) {
        const P p = map::g_player->m_pos + d;

        if (map::g_terrain.at(p)->id() == terrain::Id::altar) {
            return true;
        }
    }

    return false;
}

}  // namespace player_spells

// -----------------------------------------------------------------------------
// BrowseSpell
// -----------------------------------------------------------------------------
StateId BrowseSpell::id() const
{
    return StateId::browse_spells;
}

void BrowseSpell::on_start()
{
    if (s_learned_spells.empty()) {
        // Exit screen
        states::pop();

        msg_log::add("I do not know any spells.");
        return;
    }

    m_browser.reset(
        (int)s_learned_spells.size(),
        panels::h(Panel::inventory_menu));

    m_browser.set_selection_audio_enabled(false);
}

void BrowseSpell::draw()
{
    draw_box(panels::area(Panel::screen));

    io::draw_text_center(
        " Known spells ",
        Panel::screen,
        {panels::center_x(Panel::screen), 0},
        colors::title());

    io::draw_text_center(
        " " + common_text::g_screen_exit_hint + " ",
        Panel::screen,
        {panels::center_x(Panel::screen), panels::y1(Panel::screen)},
        colors::title());

    const Range idx_range_shown = m_browser.range_shown();

    int y = 0;

    for (int i = idx_range_shown.min; i <= idx_range_shown.max; ++i) {
        const char key = m_browser.menu_keys()[y];

        Spell* const spell = s_learned_spells[i];

        const bool is_marked = m_browser.is_at_idx(i);

        draw_spell_menu_line(spell, y, key, is_marked);

        if (is_marked) {
            draw_spell_descr(spell);
        }

        ++y;
    }

    // Draw "more" labels
    if (!m_browser.is_on_top_page()) {
        io::draw_text(
            common_text::g_next_page_up_hint,
            Panel::inventory_menu,
            {0, -1},
            colors::light_white());
    }

    if (!m_browser.is_on_btm_page()) {
        io::draw_text(
            common_text::g_next_page_down_hint,
            Panel::inventory_menu,
            {0, panels::h(Panel::inventory_menu)},
            colors::light_white());
    }
}

void BrowseSpell::update()
{
    auto input = io::read_input();

    const MenuAction action = m_browser.read(input, MenuInputMode::scrolling_and_letters);

    switch (action) {
    case MenuAction::selected: {
        if (m_allow_cast) {
            Spell* const spell = s_learned_spells[m_browser.y()];

            // Exit screen
            states::pop();

            try_cast(spell);
        }
        return;
    } break;

    case MenuAction::esc:
    case MenuAction::space: {
        // Exit screen
        states::pop();
        return;
    } break;

    default:
        break;
    }
}
