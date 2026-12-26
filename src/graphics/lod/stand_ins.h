// stand_ins - the stand-ins around the player
//
// The thread that reads the map's squares (game/map_squares) finds the objects on them that have stand-ins
// (placed_models) and the kind of each (kinds). The thread that renders chooses each frame what is drawn (stand_in).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_STAND_INS_H
#define WSMOD_LOD_STAND_INS_H

#include "stand_in.h"

/// Call from the feature's apply to have them read.
///
/// @return False if the game's code is not the build this knows, or they cannot be.
[[nodiscard]] bool wsmod_stand_ins_read();

/// Call on the thread that renders to choose those that are drawn.
///
/// @param view   How they are seen; which kinds are ready is filled in.
/// @param drawn  Receives them.
void wsmod_stand_ins_choose(WSModStandInView* view, WSModStandInsDrawn* drawn);

/// Call on the thread that renders to have all of them made anew, as others are right for the player's settings now.
/// Those there are stay until what comes in their place can be drawn.
void wsmod_stand_ins_make_anew();

#endif
