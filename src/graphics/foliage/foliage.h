// foliage - fuller grass and small plants
//
// The game grows its grass and small plants ("clutter") itself: for each 32 m square of ground near the camera a job
// scatters them over it, by what the ground's texture there grows (WorldLayer.tbl, WorldClutter.tbl), and makes one
// mesh of them all. Most ground asks for few plants, and the job stops at a fixed mesh size, so the greenest squares
// lose more than half of theirs. This has it try more often and raises that size (square_limits). The scatter's random
// numbers start from the square's place, so the plants that were there stay where they were and more are added, on the
// same ground and by the same rules: none where the game grows none, no more on roads, and of solid things such as
// stones only as many as fit (kept_sets). No draw is added, only bigger ones. Celestion's small flat curls, which all
// face one way in the game and nearly vanish seen from the side, face any direction, and grass whose tufts are all
// turned alike lies a little less evenly (turned_plants). Grass whose models lie nearly flat stands up more
// (placed_plants). Plants that come out of a wall are left out (wall_guard).
//
// Hooks FUN_140355bf0 (build 16042), which works out each frame which squares of a scene have plants, for the off
// switch (while the file wsmod\foliage_off is there, the game's own numbers are back) and for trying densities while
// the game runs (density_tune).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_H
#define WSMOD_FOLIAGE_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_foliage_feature;

#endif
