// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "coords.hpp"

#include "config.hpp"
#include "panel.hpp"
#include "pos.hpp"
#include "rect.hpp"

// -----------------------------------------------------------------------------
// coords
// -----------------------------------------------------------------------------
namespace coords
{
R gui_to_px_rect(const R& rect)
{
    const int gui_cell_px_w = config::gui_cell_px_w();
    const int gui_cell_px_h = config::gui_cell_px_h();

    const auto px_rect = rect.scaled_up(gui_cell_px_w, gui_cell_px_h);

    return px_rect;
}

int gui_to_px_x(const int value)
{
    return value * config::gui_cell_px_w();
}

int gui_to_px_y(const int value)
{
    return value * config::gui_cell_px_h();
}

int map_to_px_x(const int value)
{
    return value * config::map_cell_px_w();
}

int map_to_px_y(const int value)
{
    return value * config::map_cell_px_h();
}

P gui_to_px(const P& pos)
{
    return {gui_to_px_x(pos.x), gui_to_px_y(pos.y)};
}

P gui_to_px(const int x, const int y)
{
    return gui_to_px({x, y});
}

P map_to_px(const P& pos)
{
    return {map_to_px_x(pos.x), map_to_px_y(pos.y)};
}

P map_to_px(const int x, const int y)
{
    return map_to_px({x, y});
}

P px_to_gui(const P& px_pos)
{
    return {
        px_pos.x / config::gui_cell_px_w(),
        px_pos.y / config::gui_cell_px_h()};
}

P px_to_map(const P& px_pos)
{
    return {
        px_pos.x / config::map_cell_px_w(),
        px_pos.y / config::map_cell_px_h()};
}

P gui_to_map(const P& gui_pos)
{
    const auto px_coords = gui_to_px(gui_pos);

    return px_to_map(px_coords);
}

P gui_to_px(const Panel panel, const P& offset)
{
    const auto pos = panels::p0(panel) + offset;

    return gui_to_px(pos);
}

P map_to_px(const Panel panel, const P& offset)
{
    const auto px_p0 = gui_to_px(panels::p0(panel));

    const auto px_offset = map_to_px(offset);

    return px_p0 + px_offset;
}

int panel_px_w(const Panel panel)
{
    return gui_to_px_x(panels::w(panel));
}

int panel_px_h(const Panel panel)
{
    return gui_to_px_y(panels::h(panel));
}

P panel_px_dims(const Panel panel)
{
    return gui_to_px(panels::dims(panel));
}

}  // namespace coords
