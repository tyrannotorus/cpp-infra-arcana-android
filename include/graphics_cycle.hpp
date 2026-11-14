// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#ifndef GRAPHICS_CYCLE_HPP
#define GRAPHICS_CYCLE_HPP

// Timers for periodically changing graphics (blinking, animated terrain, etc).
enum class GraphicsCycle
{
    fast,
    slow,

    END
};

namespace graphics_cycle
{
// Steps each cycle whose delay has elapsed, and lets the current states react
// to it. Returns true if any cycle was stepped (i.e. a redraw is needed).
bool step();

// Number of times the given cycle has been stepped.
int nr(GraphicsCycle cycle);

}  // namespace graphics_cycle

#endif  // GRAPHICS_CYCLE_HPP
