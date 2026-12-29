// placed_plants - turns the plants that all face one way (turned_plants) and tips the game's long grass up (grass_lean)
// as a square's plants are grown
//
// The job that grows a square's plants (FUN_140381970, build 16042) first picks each plant's place, turn, and size,
// then makes room for all their points, then writes these. In between, this changes how the plants are to stand, once
// for each: drawing them costs no more. The light on the grass still comes from the ground's normal, which the job has
// noted by then.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_PLACED_PLANTS_H
#define WSMOD_FOLIAGE_PLACED_PLANTS_H

#include <stdint.h>

/// Call on the main thread before a square's job starts. The job only looks at a plant's up if a flag of the plant says
/// so; this sets it for the listed grass that does not have it, or takes it away again.
///
/// @param square  The square of ground.
/// @param ours    True if the job's plants will be changed, false for the game's flags.
void wsmod_placed_plants_starting(const uint8_t* square, bool ours);

/// Call on the worker thread when a job has placed its plants.
///
/// @param result  The job's result.
void wsmod_placed_plants_change(uint8_t* result);

/// Call each frame on the main thread, for the log.
void wsmod_placed_plants_frame();

#endif
