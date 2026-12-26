// haze - a thin haze instead of a wall of it at the view distance
//
// The game's ordinary haze is complete at 700 m, and the last quarter of the way to the view distance fades into the
// colour of the sky besides, so that the world ends in a wall of it. This makes the haze so thin that it only softens
// what is far away, and takes the fade away where there is land behind it. A fog that belongs to a place stays as it
// is, and so does the haze under water. A room with a light of its own, a cave say, has a haze of its own too, and is
// seen from outside through its mouth: with land behind the view distance it is made as thin as the outdoors', or the
// mouth would be a flat patch of the haze's colour in a clear mountain. Works on copies of the block in which the game
// hands a scene's light to its renderer (build 16042). Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_HAZE_H
#define WSMOD_DISTANCE_RENDER_HAZE_H

#include "../../platform/game/outdoor_light.h"

/// How thick a haze is, as the game's shaders work it out: what it hides at a distance d (in metres) is
/// full * (1 - 2^-((d * d + d) * per_m2)), at most all.
typedef struct {
    float per_m2;
    float full;
} WSModHazeThickness;

/// Call to make a scene's haze thin, as far as it is the ordinary one over distant things. A fog that belongs to the
/// place (a storm, a swamp, an ice cave, the fogs a player can buy for a house) is much thicker: where one turns into
/// the other, the haze and the fade come up with it. It is never made thicker.
///
/// @param block  A copy of the block; changed.
/// @param land   There is land to be seen behind the view distance: the fade there goes too.
void wsmod_haze_thin(float block[WSMOD_SUN_BLOCK_FLOATS], bool land);

/// Call to learn how thick a block's haze is.
///
/// @param block  The block.
/// @return The numbers, both 0 for no haze.
[[nodiscard]] WSModHazeThickness wsmod_haze_thickness(const float block[WSMOD_SUN_BLOCK_FLOATS]);

#endif
