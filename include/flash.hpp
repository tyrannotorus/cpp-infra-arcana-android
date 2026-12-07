// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#ifndef FLASH_HPP
#define FLASH_HPP

#include "colors.hpp"
#include "pos.hpp"

namespace actor
{
class Actor;
}  // namespace actor

// Fading colored highlights on map cells (e.g. when something is hit).
namespace flash
{
// Run a flash animation at map position.
void at(const P& pos, const Color& color, int speed_pct = 100);

// Run a flash animation at actor. The flash will follow the actor if it moves.
void at_actor(const actor::Actor& actor, const Color& color, int speed_pct = 100);

// Advance all active flash animations if enough time has passed. Returns true
// if any flash was stepped (i.e. a redraw is needed).
bool step();

// Draw all currently active flash animations.
void draw();

// Clear all ongoing flash animations.
void clear_all();

}  // namespace flash

#endif  // FLASH_HPP
