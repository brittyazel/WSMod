// kept_lists - what is not to get all of a raised density
//
// Roads and floors: some grow a few weeds and pebbles of their own, which are to stay few. And sets of solid things
// (stones, bones, crystals, mushroom caps): the game never looks whether two of them touch, and where leaves grown into
// each other look lush, these visibly cut into each other. Each such set has a cap: the density up to which it does not
// happen too much. And sets that hide the ground: a field of wheat looks no fuller with more, it only costs more. Their
// cap is the density at which they hide it. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_KEPT_LISTS_H
#define WSMOD_FOLIAGE_KEPT_LISTS_H

#include <stdint.h>

/// Call to find out whether a ground texture is a road or a floor that grows something.
///
/// @param layer_id  Its number in WorldLayer.tbl.
/// @return True if so.
[[nodiscard]] bool wsmod_kept_road(uint32_t layer_id);

/// What wsmod_kept_set_most returns for a set without a cap.
constexpr uint32_t WSMOD_KEPT_NO_CAP = UINT32_MAX;

/// Call to find out how dense a plant set may get before its things run into each other, or hide all that is between
/// them.
///
/// @param set_id  Its number in WorldClutter.tbl.
/// @return The density, in sixteenths of the game's (at least 16), or WSMOD_KEPT_NO_CAP.
[[nodiscard]] uint32_t wsmod_kept_set_most(uint32_t set_id);

#endif
