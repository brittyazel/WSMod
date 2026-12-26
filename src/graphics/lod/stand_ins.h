// stand_ins - the stand-ins around the player
//
// The thread that reads the map's squares (game/map_squares) finds the objects on them that have stand-ins, and reads
// the shape of each kind of model the first time it comes up. Its helpers read the kind's textures meanwhile
// (kept_textures), and make a solid kind a simple shape (simple_shape). A kind that no square around has any more makes
// room for another. The thread that renders draws the kinds' pictures (model_pictures) and takes the simple shapes over
// (simple_shapes), for a share of each frame, and chooses what is drawn (stand_in).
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

/// Call once a frame on the thread that renders, between the game's passes: finishes kinds that were read.
///
/// @param pixels_a_metre  How many pixels high a metre is at the view distance, by which it is chosen how fine
///                        stand-ins are that are read from now on; 0: not known, as before.
void wsmod_stand_ins_frame(float pixels_a_metre);

/// Call to learn whether there are kinds of objects around that were read and are not finished yet.
///
/// @return True if so.
[[nodiscard]] bool wsmod_stand_ins_loading();

/// Call on the thread that renders to choose those that are drawn.
///
/// @param view   How they are seen; which kinds are ready is filled in.
/// @param drawn  Receives them.
void wsmod_stand_ins_choose(WSModStandInView* view, WSModStandInsDrawn* drawn);

#endif
