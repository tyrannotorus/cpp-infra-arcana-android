// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#ifndef STUDY_INSCRIPTION_HPP
#define STUDY_INSCRIPTION_HPP

namespace study_inscription
{
// Returns true if the player is able to read inscriptions under current conditions (not too dark,
// and no properties preventing reading). Prints a message explaining why if not.
bool allow_player_read_inscription();

// Studies an inscription if possible to read under current conditions. Returns true if the
// inscription was studied.
bool run();
}  // namespace study_inscription

#endif  // STUDY_INSCRIPTION_HPP
