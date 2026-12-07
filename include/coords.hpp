// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#ifndef COORDS_HPP
#define COORDS_HPP

#include "panel.hpp"
#include "pos.hpp"
#include "rect.hpp"

// Conversion between gui cell, map cell, and pixel coordinates.
namespace coords
{
R gui_to_px_rect(const R& rect);

// Scale from gui/map cell coordinate(s) to pixel coordinate(s)
int gui_to_px_x(int value);
int gui_to_px_y(int value);

int map_to_px_x(int value);
int map_to_px_y(int value);

P gui_to_px(const P& pos);
P gui_to_px(int x, int y);

P map_to_px(const P& pos);
P map_to_px(int x, int y);

P px_to_gui(const P& px_pos);

P px_to_map(const P& px_pos);

P gui_to_map(const P& gui_pos);

// Returns a screen pixel position, relative to a cell position in a panel
P gui_to_px(Panel panel, const P& offset);
P map_to_px(Panel panel, const P& offset);

int panel_px_w(Panel panel);
int panel_px_h(Panel panel);
P panel_px_dims(Panel panel);

}  // namespace coords

#endif  // COORDS_HPP
