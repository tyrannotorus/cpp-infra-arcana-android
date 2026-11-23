// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#ifndef CLOSE_HPP
#define CLOSE_HPP

struct P;

namespace close
{
void player_try_close_or_jam();

// Attempt to close or jam the terrain at the given position (adjacent to the
// player), without querying for a direction.
void player_try_close_or_jam_at(const P& pos);

}  // namespace close

#endif  // CLOSE_HPP
