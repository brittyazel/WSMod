// stand_ins - the stand-ins around the player
//
// The thread that reads the map's squares (game/map_squares) finds the objects on them that have stand-ins, and reads
// the shape of each kind of model the first time it comes up; its textures once no square waits, so that nobody else
// waits for them. A kind that no square around has any more makes room for another. The thread that renders draws the
// kinds' pictures (model_pictures), one kind a frame, and chooses each frame what is drawn (stand_in).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_STAND_INS_H
#define WSMOD_LOD_STAND_INS_H

#include "stand_in.h"

#include <stddef.h>

/// How many are drawn at most.
#define WSMOD_MOST_STAND_INS 8192

/// Call from the feature's apply to have them read.
///
/// @return False if the game's code is not the build this knows, or they cannot be.
[[nodiscard]] bool wsmod_stand_ins_read();

/// Call once a frame on the thread that renders, between the game's passes: draws the pictures of a kind that was read.
void wsmod_stand_ins_frame();

/// Call to learn whether there are kinds that were read and do not have their pictures yet.
///
/// @return True if so.
[[nodiscard]] bool wsmod_stand_ins_loading();

/// Call on the thread that renders to choose those that are drawn.
///
/// @param view   How they are seen; which kinds are ready is filled in.
/// @param drawn  Receives them: room for WSMOD_MOST_STAND_INS.
/// @return How many there are.
[[nodiscard]] size_t wsmod_stand_ins_choose(WSModStandInView* view, WSModStandInDrawn* drawn);

#endif
