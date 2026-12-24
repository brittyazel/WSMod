// raised_grass - tips the game's long grass up (grass_lean) as a square's plants are grown
//
// The job that grows a square's plants (FUN_140381970, build 16042) first picks each plant's place, turn and size, then
// makes room for all their points, then writes these. This hooks the function that makes the room (FUN_140389e30, which
// only this job calls) and changes where the listed grass is to stand, once for each tuft: drawing it costs no more.
// The light on the grass still comes from the ground's normal, which the job has noted by then.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_RAISED_GRASS_H
#define WSMOD_FOLIAGE_RAISED_GRASS_H

#include <stdint.h>

/// Call once at start-up: hooks the job. If the game's code is not the build this knows, it logs that and the grass
/// lies as in the game.
void wsmod_raised_grass_start();

/// Call on the main thread for each plant of a square before its job starts. The job only looks at a plant's up if a
/// flag of the plant says so; this sets it for the listed grass that does not have it, or takes it away again.
///
/// @param plant  The plant.
/// @param on     True to have its grass tipped up, false for the game's flag.
void wsmod_raised_grass_prepare(uint8_t* plant, bool on);

/// Call each frame on the main thread, while no square is grown if `on` changes.
///
/// @param on  True to tip up the grass of squares grown from now on, false to leave it.
void wsmod_raised_grass_frame(bool on);

#endif
