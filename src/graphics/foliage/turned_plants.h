// turned_plants - the grass and small plants that all face one way in the game
//
// A plant's turn is a random one between two angles that WorldClutter.tbl gives for it. For most plants that is any
// direction, but for the small curls of Celestion both angles are the same, or close: a whole field of them faces one
// way, and as each is a single flat picture, the field is hardly there when seen along it. They are to face any
// direction. They are the models with "curly" in their names, all of which are such curls (build 16042).
//
// Much of the game's grass has one angle too. It is meant to lie one way, as if the wind went over it, but each tuft is
// turned exactly like the next. Any plant with a single angle, other than the curls, gets a small turn to either side
// of it. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_TURNED_PLANTS_H
#define WSMOD_FOLIAGE_TURNED_PLANTS_H

#include <stdint.h>

/// Call to find out how far a plant is to be turned on from the turn the game gave it.
///
/// @param path  Its model's path, in UTF-16, ended by a 0.
/// @param from  The one angle the game turns it between, in radians.
/// @param to    The other.
/// @return The most to either side, in radians: half around for a curl, a little for a plant with a single angle, and
///         0 for one that the game turns itself, however little.
[[nodiscard]] float wsmod_turned_plants_most(const uint16_t* path, float from, float to);

#endif
